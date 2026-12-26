#pragma once

#include "library/vec.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <vector>

namespace OpenApoc
{

// How a squad that is sent somewhere spreads over the tiles there (TACP.EXE 0x9c600)
enum class SquadFormation
{
	// OpenApoc's own, for the player's orders
	Default,
	// Each unit on the side of the place that it comes from (0xa2500)
	Surround,
	// In single file: the nearest unit leads and each of the others follows the one before it
	// (0xa1ae0, 0x401c0)
	File,
	// Spread out around the place in the order they come (0xa1f60)
	Spread
};

// The tiles around the place, nearest ring first (0x1b2448, 0x1b246c): 0 to 3 the diagonal ones
// next to it, 4 to 7 two straight away, 8 to 11 two diagonally, 12 to 15 four straight, 16 to 19
// three diagonally. -1 is the place itself
static constexpr int FORMATION_SPOTS = 20;
static constexpr int FORMATION_NONE = -2;

inline Vec2<int> formationOffset(int spot)
{
	static const Vec2<int> diagonal[4] = {{1, -1}, {1, 1}, {-1, 1}, {-1, -1}};
	static const Vec2<int> straight[4] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
	if (spot < 0 || spot >= FORMATION_SPOTS)
	{
		return {0, 0};
	}
	switch (spot / 4)
	{
		case 0:
			return diagonal[spot % 4];
		case 1:
			return straight[spot % 4] * 2;
		case 2:
			return diagonal[spot % 4] * 2;
		case 3:
			return straight[spot % 4] * 4;
		default:
			return diagonal[spot % 4] * 3;
	}
}

// How far apart two tiles of a level are to the original (0x1f100)
inline int formationDistance(Vec2<int> a, Vec2<int> b)
{
	const int x = std::abs(a.x - b.x), y = std::abs(a.y - b.y);
	return 2 * std::max(x, y) + std::min(x, y);
}

// Whether a unit that follows another has got close enough to one that has stopped (0x40319)
inline bool formationCloseEnough(Vec3<int> a, Vec3<int> b)
{
	const int across = formationDistance({a.x, a.y}, {b.x, b.y}), up = 2 * std::abs(a.z - b.z);
	return std::max(across, up) + std::min(across, up) / 2 < 6;
}

// The order a unit coming from this direction (0 north, clockwise) looks for its side of the place
// in: next to it, then further off
inline std::vector<int> formationSide(int direction)
{
	const int half = direction / 2;
	const auto diagonal = [&](int ring, bool ahead)
	{
		// Coming straight it takes the diagonal before, then the one after
		return ring * 4 + (ahead ? half : (half + 3) % 4);
	};
	std::vector<int> spots;
	for (int ring = 0; ring < 4; ring++)
	{
		if (ring % 2 == 0)
		{
			if (direction % 2 == 0)
			{
				spots.push_back(diagonal(ring, false));
			}
			spots.push_back(diagonal(ring, true));
		}
		else
		{
			spots.push_back(ring * 4 + half);
			if (direction % 2 == 1)
			{
				spots.push_back(ring * 4 + (half + 1) % 4);
			}
		}
	}
	return spots;
}

// Gives each unit its spot, in the order they are in: -1 is the place itself, FORMATION_NONE none.
// isFree(unit, spot) says whether the unit can stand there and get to it from the place;
// direction(from, to) is the original's 8-way direction
template <typename IsFree, typename Direction>
std::vector<int> formationSpots(SquadFormation formation, const std::vector<Vec2<int>> &units,
                                IsFree isFree, Direction direction)
{
	std::vector<int> result(units.size(), FORMATION_NONE);
	if (units.empty())
	{
		return result;
	}
	std::vector<size_t> order(units.size());
	for (size_t i = 0; i < order.size(); i++)
	{
		order[i] = i;
	}
	std::array<bool, FORMATION_SPOTS> taken = {};
	if (formation == SquadFormation::Surround && units.size() > 2 && units.size() <= 6)
	{
		// Those nearest to the first one choose first (0xa2559)
		std::stable_sort(order.begin() + 1, order.end(),
		                 [&](size_t a, size_t b) {
			                 return formationDistance(units[0], units[a]) <
			                        formationDistance(units[0], units[b]);
		                 });
	}
	int next = 0;
	for (size_t i = 0; i < order.size(); i++)
	{
		const size_t unit = order[i];
		int spot = FORMATION_NONE;
		auto tryOut = [&](int s)
		{
			if (spot == FORMATION_NONE && !taken[s] && isFree(unit, s))
			{
				spot = s;
				taken[s] = true;
			}
		};
		if (i == 0 && isFree(unit, -1))
		{
			result[unit] = -1;
			continue;
		}
		if (formation == SquadFormation::Surround)
		{
			for (const int s : formationSide(direction(units[0], units[unit])))
			{
				tryOut(s);
			}
			// Then any that is left, but for the last, which the original finds and then drops
			// (0xa2efc)
			for (int s = 0; s < FORMATION_SPOTS - 1; s++)
			{
				tryOut(s);
			}
		}
		else
		{
			while (next < FORMATION_SPOTS - 1 && spot == FORMATION_NONE)
			{
				tryOut(next++);
			}
		}
		// With nothing left it goes to the place itself; if it can't, the rest get no order either
		if (spot == FORMATION_NONE)
		{
			if (!isFree(unit, -1))
			{
				break;
			}
			spot = -1;
		}
		result[unit] = spot;
	}
	return result;
}

} // namespace OpenApoc
