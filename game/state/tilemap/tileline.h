#pragma once

#include "library/vec.h"
#include <algorithm>
#include <cstdlib>

namespace OpenApoc
{

// The original's eye-to-eye line, which the AI uses (TACP.EXE 0x68570). Unlike the sight line
// (0x73780) it walks whole tiles, not voxels, with the same pair of Bresenham lines (0x1ed10,
// 0x1ef90) over the tiles of the two ends. The points are in the original's voxels, 24 across a
// tile and 40 up.
//
// Each step to a new tile is checked by the height of what stands on the edge it crosses, against
// the height the line has there (the line's voxel height from end to end, shared out by the steps
// taken so far, modulo 40): the line is blocked when that is at most the height of the wall or
// feature. A change of level is blocked by a floor: the one of the tile entered going up, of the
// tile left going down. The line gives up when its cost reaches 100, 2 a step, 3 across a
// diagonal and 2 more for a change of level (so about 50 tiles).
//
// partHeight(mode, x, y, z) is the height (+0x51) of a part that blocks, 0 for none or one that
// doesn't (0x68f50): mode 1 the "left" wall on the tile's west edge, 2 the "right" wall on its
// north edge, 3 the feature. A wall counts when its movement cost is 255 (+0x4f is -1) or it is a
// closed door; a feature when its movement cost is 255.
// solidFloor(x, y, z) is true for a floor that isn't a gravlift (+0x47 set, +0x48 not).
// Both are called with tiles that may be outside the map.

// The height of what blocks a step from one tile to a neighbour (0x68bd0). z is a tile level
template <typename PartHeight>
int tileLineEdgeHeight(int x0, int y0, int x1, int y1, int z, Vec2<int> mapSize,
                       PartHeight partHeight)
{
	int dir = 0;
	if (x0 == x1 && y0 > y1)
		dir = 0;
	else if (x0 < x1 && y0 > y1)
		dir = 1;
	else if (x0 < x1 && y0 == y1)
		dir = 2;
	else if (x0 < x1 && y0 < y1)
		dir = 3;
	else if (x0 == x1 && y0 < y1)
		dir = 4;
	else if (x0 > x1 && y0 < y1)
		dir = 5;
	else if (x0 > x1 && y0 == y1)
		dir = 6;
	else if (x0 > x1 && y0 > y1)
		dir = 7;
	int r = 0;
	switch (dir)
	{
		case 0:
			return partHeight(2, x0, y0, z);
		case 1:
			r = partHeight(2, x0, y0, z);
			if (r != 0)
				return r;
			if (x0 + 1 < mapSize.x)
			{
				r = partHeight(1, x0 + 1, y0, z);
				if (r == 0)
					r = partHeight(2, x0 + 1, y0, z);
			}
			if (r != 0)
				return r;
			return partHeight(1, x1, y1, z);
		case 2:
			return partHeight(1, x1, y1, z);
		case 3:
			if (y0 + 1 < mapSize.y)
				r = partHeight(2, x0, y0 + 1, z);
			if (r == 0 && x0 + 1 < mapSize.x)
				r = partHeight(1, x0 + 1, y0, z);
			if (r != 0)
				return r;
			r = partHeight(1, x1, y1, z);
			if (r != 0)
				return r;
			return partHeight(2, x1, y1, z);
		case 4:
			return partHeight(2, x1, y1, z);
		case 5:
			r = partHeight(1, x0, y0, z);
			if (r == 0 && y0 + 1 < mapSize.y)
			{
				r = partHeight(1, x0, y0 + 1, z);
				if (r == 0)
					r = partHeight(2, x0, y0 + 1, z);
			}
			if (r != 0)
				return r;
			return partHeight(2, x1, y1, z);
		case 6:
			return partHeight(1, x0, y0, z);
		default:
			r = partHeight(1, x0, y0, z);
			if (r == 0)
				r = partHeight(2, x0, y0, z);
			if (r == 0 && x0 - 1 >= 0)
				r = partHeight(2, x0 - 1, y0, z);
			if (r == 0 && y0 - 1 >= 0)
				r = partHeight(1, x0, y0 - 1, z);
			return r;
	}
}

// mapSize is the map's size in tiles
template <typename PartHeight, typename SolidFloor>
bool walkTileLine(Vec3<int> from, Vec3<int> to, Vec3<int> mapSize, PartHeight partHeight,
                  SolidFloor solidFloor)
{
	const int top = mapSize.z * 40 - 1;
	if (from.z >= mapSize.z * 40)
	{
		from.z = top;
	}
	if (to.z >= mapSize.z * 40)
	{
		to.z = top;
	}
	// idiv truncates towards zero, as does C++
	const Vec3<int> a = {from.x / 24, from.y / 24, from.z / 40};
	const Vec3<int> b = {to.x / 24, to.y / 24, to.z / 40};
	if (a == b)
	{
		return true;
	}
	// What stands in the tile it starts in
	if (from.z % 40 <= partHeight(3, a.x, a.y, a.z))
	{
		return false;
	}

	// The horizontal line over the tiles (0x1ed10)
	const int sx = a.x <= b.x ? 1 : -1, sy = a.y <= b.y ? 1 : -1;
	const int dx = std::abs(b.x - a.x), dy = std::abs(b.y - a.y);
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
	const int sz = a.z <= b.z ? 1 : -1;
	const int dz = std::abs(b.z - a.z);
	int vMajor, vMinor, stepMajorZ = 0;
	bool horizontalIsMajor = false;
	if (dz >= hMajor)
	{
		vMajor = dz;
		vMinor = hMajor;
		stepMajorZ = sz;
	}
	else
	{
		vMajor = hMajor;
		vMinor = dz;
		horizontalIsMajor = true;
	}
	int vErr = vMajor;
	const int vMinor2 = 2 * vMinor, vMajor2 = 2 * vMajor;

	const int total = dx + dy + dz;
	const int dzVoxels = to.z - from.z;
	Vec3<int> prev = a, cur = a;
	int cost = 0;
	do
	{
		bool horizontalStepsAlone;
		vErr -= vMinor2;
		if (vErr > 0)
		{
			cur.z += stepMajorZ;
			horizontalStepsAlone = true;
			if (stepMajorZ != 0)
			{
				cost += 2;
			}
		}
		else
		{
			vErr += vMajor2;
			cur.z += sz;
			horizontalStepsAlone = false;
			cost += 2;
		}
		if (!horizontalStepsAlone || horizontalIsMajor)
		{
			hErr -= hMinor2;
			if (hErr > 0)
			{
				cur.x += stepMajorX;
				cur.y += stepMajorY;
				cost += 2;
			}
			else
			{
				hErr += hMajor2;
				cur.x += sx;
				cur.y += sy;
				cost += 3;
			}
		}
		if (cur != prev)
		{
			bool blocked = false;
			// The height of the line over this step, from end to end by the steps taken
			auto lineHeight = [&]() {
				int d = std::abs(cur.x - a.x) + std::abs(cur.y - a.y) + std::abs(cur.z - a.z);
				return d * dzVoxels / total + from.z;
			};
			if (cur.z == prev.z)
			{
				int h = lineHeight();
				blocked = h % 40 <= tileLineEdgeHeight(prev.x, prev.y, cur.x, cur.y, cur.z,
				                                       {mapSize.x, mapSize.y}, partHeight) ||
				          h % 40 <= partHeight(3, cur.x, cur.y, cur.z);
			}
			else
			{
				// A change of level: a floor in the way
				if (cur.z > prev.z)
				{
					blocked = solidFloor(cur.x, cur.y, cur.z);
				}
				else
				{
					blocked = solidFloor(prev.x, prev.y, prev.z);
				}
				if (cur.x != prev.x || cur.y != prev.y)
				{
					int h = lineHeight();
					int level = h / 40;
					blocked = blocked ||
					          h % 40 <= tileLineEdgeHeight(prev.x, prev.y, cur.x, cur.y, level,
					                                       {mapSize.x, mapSize.y}, partHeight) ||
					          h % 40 <= partHeight(3, cur.x, cur.y, level);
				}
			}
			prev = cur;
			if (blocked)
			{
				return false;
			}
		}
		if (cur == b)
		{
			return true;
		}
	} while (cost < 100);
	return false;
}

} // namespace OpenApoc
