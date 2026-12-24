#pragma once

namespace OpenApoc
{

// The side of a unit or craft a hit is on, in the original game (TACP.EXE 0x631e0, UFO2P.EXE
// 0x5ba00): 0 its front, 1 its right, 2 its back, 3 its left. It goes by where the hit is, in
// voxels east and north of the middle, and not by the way the shot was going. The facing is in
// eighths of a turn clockwise from north.
inline int hitSide(int east, int north, int facing)
{
	int octant;
	if (east > 0)
	{
		if (north > 0)
		{
			octant = north > east ? 1 : 2;
		}
		else
		{
			octant = -north > east ? 4 : 3;
		}
	}
	else if (north > 0)
	{
		octant = north > -east ? 0 : 7;
	}
	else
	{
		octant = -north > -east ? 5 : 6;
	}
	return ((octant - facing + 8) % 8) / 2;
}

} // namespace OpenApoc
