#include "game/state/city/roadroutes.h"
#include "framework/data.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace OpenApoc
{

namespace
{
// Where the routes are in UFO2P.EXE as a file: the points of the first route (memory address
// 0xd50a0), followed by the others in table order, and then the table (0xd6a00) of 16 entries of
// 8 bytes: a pointer, then the number of points and the route's speed. The CD (1997, 1702206
// bytes) and Steam (1705790 bytes) versions hold the same data at different places.
constexpr size_t POINTS_OFFSETS[] = {0x136744, 0x137544};
constexpr size_t TABLE_AFTER_POINTS = 0xd6a00 - 0xd50a0;
constexpr int ROUTE_COUNT = 16;
// A route point is 4 words: x and y in 32nds of a tile, height, and facing in eighths of a turn
constexpr size_t POINT_SIZE = 8;
constexpr float TILE_STEPS = 32.0f;
constexpr double EIGHTH_TURN = 3.14159265358979323846 / 4.0;

int16_t readWord(const char *data, size_t offset)
{
	int16_t value;
	std::memcpy(&value, data + offset, sizeof(value));
	return value;
}

bool onSide(int x, int y, int side)
{
	switch (side)
	{
		case 0:
			return y == 0;
		case 1:
			return x == 31;
		case 2:
			return y == 31;
		default:
			return x == 0;
	}
}
} // namespace

RoadRoutePoint RoadRoute::at(float progress) const
{
	if (points.empty())
	{
		return {};
	}
	const float position =
	    std::min(std::max(progress, 0.0f), 1.0f) * static_cast<float>(points.size() - 1);
	const size_t index = std::min(static_cast<size_t>(position), points.size() - 1);
	if (index + 1 >= points.size())
	{
		return points.back();
	}
	const float part = position - static_cast<float>(index);
	RoadRoutePoint point;
	point.offset = points[index].offset * (1.0f - part) + points[index + 1].offset * part;
	point.facing = part < 0.5f ? points[index].facing : points[index + 1].facing;
	return point;
}

const RoadRoutes *RoadRoutes::get()
{
	static bool loaded = false;
	static RoadRoutes routes;
	static bool valid = false;
	if (loaded)
	{
		return valid ? &routes : nullptr;
	}
	loaded = true;

	auto file = fw().data->fs.open("xcom3/ufoexe/ufo2p.exe");
	if (!file)
	{
		LogWarning("Road routes: can't open ufo2p.exe, road vehicles drive in straight lines");
		return nullptr;
	}
	auto data = file.readAll();
	const size_t size = file.size();
	for (auto pointsOffset : POINTS_OFFSETS)
	{
		RoadRoutes found;
		if (found.read(data.get(), size, pointsOffset))
		{
			routes = std::move(found);
			valid = true;
			return &routes;
		}
	}
	LogWarning("Road routes: ufo2p.exe isn't a known version, road vehicles drive in straight "
	           "lines");
	return nullptr;
}

bool RoadRoutes::read(const char *data, size_t size, size_t pointsOffset)
{
	const size_t tableOffset = pointsOffset + TABLE_AFTER_POINTS;
	if (tableOffset + ROUTE_COUNT * 8 > size)
	{
		return false;
	}
	size_t offset = pointsOffset;
	for (int i = 0; i < ROUTE_COUNT; i++)
	{
		const int count = readWord(data, tableOffset + i * 8 + 4);
		const int speed = readWord(data, tableOffset + i * 8 + 6);
		const int entrySide = i % 4;
		const int exitSide = i / 4;
		if (count < 2 || count > 100 || speed < 0 || speed > 10 ||
		    offset + count * POINT_SIZE > tableOffset)
		{
			return false;
		}
		RoadRoute route;
		route.turnSpeed = speed;
		for (int p = 0; p < count; p++)
		{
			const int x = readWord(data, offset);
			const int y = readWord(data, offset + 2);
			const int facing = readWord(data, offset + 6);
			offset += POINT_SIZE;
			if (x < 0 || x > 31 || y < 0 || y > 31 || facing < 0 || facing > 7)
			{
				return false;
			}
			route.points.push_back({{(x + 0.5f) / TILE_STEPS, (y + 0.5f) / TILE_STEPS},
			                        static_cast<float>(facing * EIGHTH_TURN)});
		}
		const int firstX = readWord(data, offset - count * POINT_SIZE);
		const int firstY = readWord(data, offset - count * POINT_SIZE + 2);
		const int lastX = readWord(data, offset - POINT_SIZE);
		const int lastY = readWord(data, offset - POINT_SIZE + 2);
		if (!onSide(firstX, firstY, entrySide) || !onSide(lastX, lastY, exitSide))
		{
			return false;
		}
		routes.push_back(std::move(route));
	}
	return true;
}

int RoadRoutes::sideOf(Vec3<int> from, Vec3<int> to)
{
	if (std::abs(from.z - to.z) > 1)
	{
		return -1;
	}
	const Vec3<int> step = {to.x - from.x, to.y - from.y, 0};
	if (step == Vec3<int>{0, -1, 0})
	{
		return 0;
	}
	if (step == Vec3<int>{1, 0, 0})
	{
		return 1;
	}
	if (step == Vec3<int>{0, 1, 0})
	{
		return 2;
	}
	if (step == Vec3<int>{-1, 0, 0})
	{
		return 3;
	}
	return -1;
}

Vec3<int> RoadRoutes::neighbour(Vec3<int> tile, int side)
{
	static const Vec3<int> steps[4] = {{0, -1, 0}, {1, 0, 0}, {0, 1, 0}, {-1, 0, 0}};
	return tile + steps[side % 4];
}

} // namespace OpenApoc
