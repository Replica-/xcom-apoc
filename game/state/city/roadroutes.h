#pragma once

#include "library/vec.h"
#include <vector>

namespace OpenApoc
{

// The original game's routes for road vehicles across a flat road tile (UFO2P.EXE, the table at
// 0xd6a00 and the points from 0xd50a0). There is one route for each side a vehicle enters by and
// each side it leaves by. Sides are 0 north (-y), 1 east (+x), 2 south (+y), 3 west (-x).
// Entering and leaving by the same side is the original's turn round on the spot.
struct RoadRoutePoint
{
	// Where the vehicle is in the tile, 0 to 1 on each axis
	Vec2<float> offset;
	// Which way it faces, in radians (0 north, clockwise)
	float facing = 0.0f;
};

struct RoadRoute
{
	std::vector<RoadRoutePoint> points;
	// The speed a vehicle slows to on this route; 0 for a straight route, which has no limit
	int turnSpeed = 0;

	// The point a vehicle is at when it has gone 'progress' (0 to 1) of the way along
	RoadRoutePoint at(float progress) const;
};

class RoadRoutes
{
  public:
	// The routes, read from the player's ufo2p.exe the first time; nullptr when that file is
	// missing or a different version
	static const RoadRoutes *get();

	const RoadRoute &route(int entrySide, int exitSide) const
	{
		return routes[entrySide + 4 * exitSide];
	}

	// The side of tile 'from' that tile 'to' is on; -1 if 'to' isn't a neighbour on one of
	// the four sides, at the same level or one up or down (a road up or down a hill)
	static int sideOf(Vec3<int> from, Vec3<int> to);
	// The neighbour of 'tile' on 'side'
	static Vec3<int> neighbour(Vec3<int> tile, int side);
	static int opposite(int side) { return (side + 2) % 4; }

  private:
	std::vector<RoadRoute> routes;
	// Reads the routes from the file's bytes, with the first route's points at 'pointsOffset'
	bool read(const char *data, size_t size, size_t pointsOffset);
};

} // namespace OpenApoc
