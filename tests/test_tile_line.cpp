// Checks walkTileLine against TACP.EXE's eye-to-eye line (0x68570): tools/re/tileline_golden.py
// runs the original routine in an emulator over a made-up world and writes tileline_golden.inc,
// and this runs the same lines over the same world and expects the same answer.
#include "framework/logger.h"
#include "game/state/tilemap/tileline.h"
#include <cstdint>
#include <cstdio>

using namespace OpenApoc;

namespace
{
const int NX = 60, NY = 50, NZ = 3;

uint32_t H(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
{
	uint32_t h = (a * 73856093u) ^ (b * 19349663u) ^ (c * 83492791u) ^ (d * 2654435761u) ^
	             (e * 97531u);
	h ^= h >> 15;
	h *= 0x2c1b3c6du;
	h ^= h >> 12;
	h *= 0x297a2d39u;
	h ^= h >> 15;
	return h;
}

int slotId(int tx, int ty, int tz, int slot)
{
	uint32_t v = H(tx, ty, tz, 5, slot) % 1000;
	if (v < (slot ? 150u : 300u))
	{
		return 1 + (v * 7919 + slot) % 16;
	}
	return 0;
}

struct Record
{
	int door, closed, floor, gravlift, cost, height;
};

Record record(int table, int id)
{
	if (id == 0)
	{
		return {0, 0, 0, 0, 0, 0};
	}
	auto h = [&](int k) { return H(table, id, k, 31, 17); };
	return {h(1) % 5 == 0,       h(2) % 2 == 0,          h(3) % 3 != 0,
	        h(4) % 7 == 0,       h(5) % 3 == 0 ? 255 : 1 + (int)(h(6) % 10), (int)(h(7) % 40)};
}

// Slots 1 to 3 are the left wall, the right wall and the feature (0x68f50)
int partHeight(int mode, int x, int y, int z)
{
	if (x < 0 || y < 0 || z < 0 || x >= NX || y >= NY || z >= NZ)
	{
		return 0;
	}
	int id = slotId(x, y, z, mode);
	if (id == 0)
	{
		return 0;
	}
	auto r = record(mode, id);
	bool blocks = r.cost == 255 || (mode != 3 && r.door && r.closed);
	return blocks ? r.height : 0;
}

bool solidFloor(int x, int y, int z)
{
	if (x < 0 || y < 0 || z < 0 || x >= NX || y >= NY || z >= NZ)
	{
		return false;
	}
	auto r = record(0, slotId(x, y, z, 0));
	return r.floor && !r.gravlift;
}

struct Golden
{
	int x0, y0, z0, x1, y1, z1, clear;
};

const Golden golden[] = {
#include "tileline_golden.inc"
};
} // namespace

int main(int, char **)
{
	int failures = 0, clear = 0;
	for (auto &g : golden)
	{
		bool r = walkTileLine({g.x0, g.y0, g.z0}, {g.x1, g.y1, g.z1}, {NX, NY, NZ}, partHeight,
		                      solidFloor);
		clear += r ? 1 : 0;
		if ((r ? 1 : 0) != g.clear)
		{
			failures++;
			if (failures <= 10)
			{
				LogError("Line {0},{1},{2} to {3},{4},{5}: expected {6}, got {7}", g.x0, g.y0,
				         g.z0, g.x1, g.y1, g.z1, g.clear, (int)r);
			}
		}
	}
	LogInfo("{0} lines, {1} clear, {2} differ", (int)(sizeof(golden) / sizeof(golden[0])), clear,
	        failures);
	return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
