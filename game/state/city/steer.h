#pragma once

#include "library/vec.h"
#include <algorithm>
#include <cstdlib>
#include <vector>

namespace OpenApoc
{

// How the original steers a craft round the enemies about it (UFO2P.EXE 0x38e10, called before
// each step is planned). Nothing in it looks at shots coming in.
struct SteerCraft
{
	Vec2<int> tile = {0, 0};
	// Relation of -50 or less (0x92270)
	bool hostile = true;
	bool armed = true;
	// In the city and not inside a building
	bool about = true;
	// Falling or down (+0x271)
	bool crashed = false;
	// It has got where it was going (+0x107) ...
	bool arrived = false;
	// ... and its kind has fired on the steering craft lately (+0x136 by type)
	bool firedOnUs = false;
	// The craft the steering one is ordered after (+0xd0), and the one it fires at (+0x158)
	bool attacked = false;
	bool target = false;
};

struct SteerRequest
{
	Vec2<int> tile = {0, 0};
	// Where it is going: the attacked craft's tile when it has one
	Vec2<int> goal = {0, 0};
	// Eighths of a turn clockwise from north
	int facing = 0;
	// The distance its attack mode keeps, in tiles
	int keep = 8;
	// The evasive mode minds only the craft it fires at
	bool onlyTarget = false;
	// A UFO that lost over a tenth of its health since its last update looks further out
	bool hardHit = false;
};

static const Vec2<int> STEER_RING[8] = {{0, -1}, {1, -1}, {1, 0},  {1, 1},
                                        {0, 1},  {-1, 1}, {-1, 0}, {-1, -1}};

// The original's distance across (0x5cdc0): twice the longer gap plus the shorter
inline int steerDistance(Vec2<int> a, Vec2<int> b)
{
	const int x = std::abs(a.x - b.x), y = std::abs(a.y - b.y);
	return 2 * std::max(x, y) + std::min(x, y);
}

// Fills in how good each of the 8 directions is and how far off the points are. False if nothing
// about makes it leave its way.
inline bool steerScores(const SteerRequest &r, const std::vector<SteerCraft> &others, int (&score)[8],
                        int &radius)
{
	const int kept = 2 * r.keep + 4;
	int nearest = 1000;
	bool any = false;
	// Whether an armed enemy is one it minds
	auto minds = [&](const SteerCraft &o)
	{
		const int away = steerDistance(r.tile, o.tile);
		if (r.onlyTarget)
		{
			return o.target && o.about && !o.crashed &&
			       (away < r.keep + 2 || (r.hardHit && away < 15));
		}
		return o.about && o.hostile && o.armed && (!o.arrived || o.firedOnUs) &&
		       (away <= kept || (r.hardHit && away <= 30));
	};
	for (auto &o : others)
	{
		if (minds(o) && !o.crashed)
		{
			any = true;
			nearest = std::min(nearest, steerDistance(r.tile, o.tile));
		}
	}
	if (!any)
	{
		return false;
	}
	radius = std::max(4, std::min(nearest, 5));
	for (int i = 0; i < 8; i++)
	{
		const Vec2<int> point = r.tile + STEER_RING[i] * radius;
		score[i] = -steerDistance(r.goal, point);
		for (auto &o : others)
		{
			// Once it is steering, the ones that are down count too
			if (!minds(o))
			{
				continue;
			}
			const int away = steerDistance(o.tile, point);
			// The craft it is after it wants at the distance it keeps, and no further
			if (o.attacked)
			{
				score[i] += away > kept ? kept : away - 4 * (kept - away);
			}
			else
			{
				score[i] += away;
			}
		}
		const int turn = std::abs(r.facing - i);
		score[i] -= 2 * (turn > 4 ? 8 - turn : turn);
	}
	return true;
}

// The best of them; the first in case of a tie
inline int steerBest(const int (&score)[8])
{
	int best = 0;
	for (int i = 1; i < 8; i++)
	{
		if (score[i] > score[best])
		{
			best = i;
		}
	}
	return best;
}

} // namespace OpenApoc
