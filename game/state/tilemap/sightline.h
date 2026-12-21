#pragma once

#include "library/vec.h"
#include <algorithm>
#include <cstdlib>
#include <vector>

namespace OpenApoc
{

// What enterCost returns for a tile with no smoke or gas, and for one on fire
constexpr int SIGHT_NO_HAZARD = -1;
constexpr int SIGHT_FIRE = -2;

// The original's line of sight between two units (TACP.EXE 0x73780), in its own units: 24 voxels
// across a tile and 40 up. The line is a 3D Bresenham line: the horizontal line, whose long axis
// is x or y, and over it a second line that decides when the height changes. It costs 2 a step,
// 3 when it steps diagonally across, and 2 more for each step up or down. Every second step it
// looks at the voxel it stands on, and when it has entered a new tile, adds that tile's smoke or
// gas. It's blocked at the first voxel that is set, and fails when its cost reaches the limit,
// which is the sight range: 1200, or 1800 for a Psimorph. A target with a cloaking field starts
// the line at 600. A line that ends in the target's own voxel isn't blocked by it.
struct SightLineResult
{
	// The line reached its end
	bool reached = false;
	// The line met a set voxel (also set when that voxel was the last)
	bool blocked = false;
	// Where it met it, in voxels, and the tile the line was in before it
	Vec3<int> hitVoxel = {0, 0, 0};
	Vec3<int> hitTile = {0, 0, 0};
	// What kind of part it was, as the original's slot: 0 ground, 1 left wall, 2 right wall, 3
	// feature; set by TileMap::findSightLine, -1 when it isn't known
	int hitSlot = -1;
	// The voxel it met was in a tile the line hadn't looked at before (that tile is the last of
	// tiles, when they are recorded)
	bool hitNewTile = false;
	// What the line has cost so far
	int cost = 0;
	// The tiles it looked at, in order
	std::vector<Vec3<int>> tiles;
};

// isSet(voxel) tells if a voxel of the map blocks sight; enterCost(tile) is the smoke and gas that
// a line entering a tile in the map pays: SIGHT_NO_HAZARD for none, SIGHT_FIRE for fire
template <typename IsSet, typename EnterCost>
SightLineResult walkSightLine(Vec3<int> from, Vec3<int> to, Vec3<int> mapSize, int startCost,
                              int limit, IsSet isSet, EnterCost enterCost,
                              bool recordTiles = false)
{
	SightLineResult result;
	result.cost = startCost;
	if (from == to)
	{
		result.reached = true;
		return result;
	}
	// idiv in the original truncates towards zero, as does C++
	auto tileOf = [](Vec3<int> v) { return Vec3<int>{v.x / 24, v.y / 24, v.z / 40}; };

	// The horizontal line (0x1ed10)
	const int sx = from.x <= to.x ? 1 : -1, sy = from.y <= to.y ? 1 : -1;
	const int dx = std::abs(to.x - from.x), dy = std::abs(to.y - from.y);
	int stepMajorX = 0, stepMajorY = 0, hMajor, hMinor;
	if (dx >= dy)
	{
		stepMajorX = sx;
		hMajor = dx;
		hMinor = dy;
	}
	else
	{
		stepMajorY = sy;
		hMajor = dy;
		hMinor = dx;
	}
	int hErr = hMajor;
	const int hMinor2 = 2 * hMinor, hMajor2 = 2 * hMajor;

	// The vertical line over it (0x1ef90)
	const int sz = from.z <= to.z ? 1 : -1;
	const int dz = std::abs(to.z - from.z);
	const int horizontalLength = hMajor;
	int vMajor, vMinor, stepMajorZ = 0;
	bool horizontalIsMajor = false;
	if (dz >= horizontalLength)
	{
		vMajor = dz;
		vMinor = horizontalLength;
		stepMajorZ = sz;
	}
	else
	{
		vMajor = horizontalLength;
		vMinor = dz;
		horizontalIsMajor = true;
	}
	int vErr = vMajor;
	const int vMinor2 = 2 * vMinor, vMajor2 = 2 * vMajor;

	Vec3<int> p = from;
	Vec3<int> prevTile = tileOf(from);
	int cost = startCost;
	int phase = 1;
	int lastHazardCost = 0;
	while (cost < limit)
	{
		// The vertical line
		vErr -= vMinor2;
		bool horizontalStepsAlone;
		if (vErr > 0)
		{
			p.z += stepMajorZ;
			horizontalStepsAlone = true;
			if (stepMajorZ != 0)
			{
				cost += 2;
			}
		}
		else
		{
			vErr += vMajor2;
			p.z += sz;
			horizontalStepsAlone = false;
			cost += 2;
		}
		// The horizontal line steps whenever the vertical one says so, or all the time when it
		// is the long one
		if (!horizontalStepsAlone || horizontalIsMajor)
		{
			hErr -= hMinor2;
			if (hErr > 0)
			{
				p.x += stepMajorX;
				p.y += stepMajorY;
				cost += 2;
			}
			else
			{
				hErr += hMajor2;
				p.x += sx;
				p.y += sy;
				cost += 3;
			}
		}
		// Every second step it looks at the voxel
		phase--;
		if (phase == -1)
		{
			phase = 1;
		}
		if (phase == 0)
		{
			if (p.z < 0)
			{
				break;
			}
			auto tile = tileOf(p);
			const bool inside = p.x >= 0 && p.y >= 0 && tile.x < mapSize.x && tile.y < mapSize.y &&
			                    tile.z < mapSize.z;
			if (tile != prevTile)
			{
				// The smoke is looked up by tile even when the voxel itself is off the map by
				// less than a tile (-23 is in tile 0, as the original divides towards zero)
				if (tile.x >= 0 && tile.y >= 0 && tile.z >= 0 && tile.x < mapSize.x &&
				    tile.y < mapSize.y && tile.z < mapSize.z)
				{
					// Smoke and gas add their own cost. A tile on fire (-1) runs the same code
					// without setting it first, so it adds whatever the line added last (0x73e4b
					// reads [esp+0x54]); with none yet, the original has stack garbage, taken as 0
					int c = enterCost(tile);
					if (c == SIGHT_FIRE)
					{
						c = lastHazardCost;
					}
					if (c >= 0)
					{
						lastHazardCost = c;
						cost += c;
					}
					if (recordTiles)
					{
						result.tiles.push_back(tile);
					}
				}
			}
			if (inside && isSet(p))
			{
				result.blocked = true;
				result.hitVoxel = p;
				result.hitNewTile = tile != prevTile;
				// The tile the line was in before it, on each axis it was still moving up in
				result.hitTile = tile;
				if (prevTile.x < tile.x)
				{
					result.hitTile.x--;
				}
				if (prevTile.y < tile.y)
				{
					result.hitTile.y--;
				}
				if (prevTile.z < tile.z)
				{
					result.hitTile.z--;
				}
			}
			prevTile = tile;
		}
		if (p == to)
		{
			result.reached = true;
			break;
		}
		if (result.blocked)
		{
			break;
		}
	}
	result.cost = cost;
	return result;
}

} // namespace OpenApoc
