#pragma once

#include "library/vec.h"
#include <algorithm>
#include <vector>

namespace OpenApoc
{

// The original game's rules for road vehicles meeting on the road (UFO2P.EXE 0x31fd0, which
// runs 0x324b0, 0x32190 and 0x32000 for a vehicle in that order). They work on the records the
// original keeps for each vehicle, here as RoadTrafficVehicle: where it is, the route it is on
// across its tile (side in + 4 * side out, 0 to 15: 2, 7, 8 and 13 are the straights, 0, 5, 10
// and 15 the turns round on the spot), how far along it is, and the next route.
struct RoadTrafficVehicle
{
	// The order of the vehicle records: where two are equal in every other way, the later one gives
	// way
	int slot = 0;
	// The record is in use (+0x02 is 0), the vehicle is on the road (+0x10a is -1), and the city
	bool active = true;
	bool onRoad = true;
	int city = 0;
	// The tile it is on (+0x30), and the tile its route goes to next (+0xec)
	Vec3<int> tile = {0, 0, 0};
	Vec3<int> nextTile = {0, 0, 0};
	// The route it is on (+0x62), how far along it, in 4ths of a point (+0x64), its heading, a side
	// (+0x66)
	int route = 0;
	int progress = 0;
	int heading = 0;
	// Its speed (+0x6e) and full speed (+0x100)
	int speed = 0;
	int fullSpeed = 0;
	// The route it takes on the next tile, or -1 (+0xf8), and the heading it will have on it (+0xfa)
	int nextRoute = -1;
	int nextHeading = 0;
	// The speed it should go at (+0x102) and whether it is held up (+0x104)
	int aimSpeed = 0;
	bool held = false;
};

class RoadTraffic
{
  public:
	// Whether the tile at 'tile' is a junction (the original reads byte 1 of the tile type)
	// The rules for vehicle 'index' of 'all' (0x31fd0): clears its held-up mark, then runs the
	// three rules below. Returns nothing; the vehicle's aimSpeed and held are what change
	template <typename IsJunction>
	static void update(std::vector<RoadTrafficVehicle> &all, size_t index, IsJunction isJunction)
	{
		all[index].held = false;
		enter(all, index, isJunction(all[index].nextTile));
		follow(all, index, isJunction(all[index].nextTile));
		queue(all, index);
	}

	// Two vehicles going to the same junction (0x324b0): the one that is not held up, is faster, is
	// further along, or comes later in the records, goes first; the other slows to 2 (and is held
	// up) if their next routes cross (or one has none). 'junction': the tile it is going to is one.
	// Returns whether it gives way
	static bool enter(std::vector<RoadTrafficVehicle> &all, size_t index, bool junction)
	{
		auto &v = all[index];
		bool gaveWay = false;
		if (junction)
		{
			for (size_t i = 0; i < all.size(); i++)
			{
				auto &o = all[i];
				if (i == index || !o.active || !o.onRoad || o.city != v.city ||
				    o.nextTile != v.nextTile)
				{
					continue;
				}
				bool goesFirst = !o.held;
				if (v.speed < o.speed)
				{
					goesFirst = true;
				}
				if (v.speed == o.speed)
				{
					if (v.progress < o.progress)
					{
						goesFirst = true;
					}
					if (v.progress == o.progress && v.slot > o.slot)
					{
						goesFirst = true;
					}
				}
				if (!goesFirst)
				{
					continue;
				}
				// Behind a vehicle on the same route and tile that it would otherwise be held
				// back by (0x32000 does that)
				if (v.tile == o.tile && v.route == o.route && v.progress > o.progress)
				{
					continue;
				}
				bool cross = v.nextRoute == -1 || o.nextRoute == -1 ||
				             crosses(v.nextRoute, o.nextRoute);
				if (!cross)
				{
					continue;
				}
				if (v.aimSpeed > 2)
				{
					v.aimSpeed = 2;
				}
				v.held = true;
				gaveWay = true;
				break;
			}
		}
		if (v.aimSpeed > v.fullSpeed)
		{
			v.aimSpeed = v.fullSpeed;
		}
		return gaveWay;
	}

	// A vehicle on the tile this one goes to (0x32190): one going the same way caps this one's
	// speed at its own, and stops it if it has none; one in a junction this one goes to, on a
	// route that crosses its next one, slows it to 2, or stops it if that one has stopped.
	// Returns whether the vehicle should stop
	static bool follow(std::vector<RoadTrafficVehicle> &all, size_t index, bool junction)
	{
		auto &v = all[index];
		bool stop = false;
		bool slowed = false;
		for (size_t i = 0; i < all.size() && !stop; i++)
		{
			auto &o = all[i];
			if (i == index || !o.active || !o.onRoad || o.city != v.city || v.nextTile != o.tile)
			{
				continue;
			}
			if (v.nextHeading == o.heading)
			{
				v.aimSpeed = std::min(v.aimSpeed, o.speed);
				v.aimSpeed = std::min(v.aimSpeed, o.aimSpeed);
				if (!junction && v.aimSpeed == 0 && !slowed && isStraight(o.route))
				{
					// A vehicle that has gone more than 18 points along the tile, or one that
					// would be over 18 points from this one's place when this one's tile ends
					// and its own is just begun, lets this one creep at 2
					if (o.progress / 4 > 0x12)
					{
						v.aimSpeed = 2;
					}
					else if (isStraight(v.route) &&
					         routeLength(v.route) - v.progress / 4 + o.progress / 4 > 0x12)
					{
						v.aimSpeed = 2;
					}
				}
				if (v.aimSpeed < 2)
				{
					slowed = true;
				}
				v.held = true;
				if (v.aimSpeed == 0)
				{
					stop = true;
					break;
				}
			}
			if (!junction)
			{
				continue;
			}
			bool conflict = v.nextRoute == -1;
			if (!conflict)
			{
				int theirs = o.route;
				if (theirs == 0 || theirs == 5 || theirs == 10 ||
				    (theirs == 15 && o.progress / 4 >= 0x20))
				{
					// A vehicle turning round counts as on the straight of its side
					theirs = theirs == 0 ? 2 : theirs == 5 ? 7 : theirs == 10 ? 8 : 13;
				}
				conflict = crosses(v.nextRoute, theirs);
			}
			if (conflict)
			{
				if (v.aimSpeed > 2)
				{
					v.aimSpeed = 2;
				}
				if (o.aimSpeed == 0)
				{
					v.aimSpeed = 0;
				}
				v.held = true;
				stop = true;
			}
		}
		if (v.aimSpeed > v.fullSpeed)
		{
			v.aimSpeed = v.fullSpeed;
		}
		return stop;
	}

	// A vehicle ahead on this one's route and tile (0x32000): this one stops. 'Ahead' is further
	// along, or as far along and earlier in the records. Returns whether it stops
	static bool queue(std::vector<RoadTrafficVehicle> &all, size_t index)
	{
		auto &v = all[index];
		for (size_t i = 0; i < all.size(); i++)
		{
			auto &o = all[i];
			if (i == index || !o.active || !o.onRoad || o.city != v.city || o.tile != v.tile ||
			    o.heading != v.heading)
			{
				continue;
			}
			if (!(v.progress < o.progress || (v.progress == o.progress && v.slot < o.slot)))
			{
				continue;
			}
			// The original's test for a gap between them (progress / 4 above 0x12, and only
			// then letting the vehicle go at 2) is followed by one that is always true, which
			// stops it
			v.aimSpeed = 0;
			v.held = true;
			return true;
		}
		return false;
	}

	// The points in a route (the table at 0xd6a00)
	static int routeLength(int route)
	{
		static const int lengths[16] = {54, 19, 32, 34, 34, 54, 19, 32, 32, 34, 54, 19, 19, 32, 34, 54};
		return lengths[route & 15];
	}
	static bool isStraight(int route) { return route == 2 || route == 7 || route == 8 || route == 13; }
	// Whether a vehicle going on route 'mine' crosses the way of one on 'theirs' (the table at
	// 0xe6a30, 16 by 16, 1 for a conflict)
	static bool crosses(int mine, int theirs);
};

} // namespace OpenApoc
