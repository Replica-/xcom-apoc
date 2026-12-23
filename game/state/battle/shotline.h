#pragma once

#include "library/vec.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace OpenApoc
{

// TACP.EXE 0x635e0, the original's judgement of a shot: who else it would catch. Positions are in
// the original's units, 24 a tile across and 40 a level up.

// The original's distance in whole tiles (0x49b00): twice the longest side plus the other two
inline int shotTileDistance(Vec3<int> d)
{
	int a = std::abs(d.x), b = std::abs(d.y), c = std::abs(d.z);
	return a + b + c + std::max({a, b, c});
}

// Whether a unit is close enough to the line of a shot to be caught by it. muzzle and aim are the
// ends of the shot, dispersion the shooter's (the percentage the weapon's accuracy falls short of
// 100), feet the unit's position, height and width (its size in tiles) its body
inline bool shotLineCrosses(Vec3<int> muzzle, Vec3<int> aim, int dispersion, Vec3<int> feet,
                            int height, int width)
{
	int ax = aim.x - muzzle.x, ay = aim.y - muzzle.y, az = aim.z - muzzle.z;
	int bx = feet.x - muzzle.x, by = feet.y - muzzle.y;
	int middle = feet.z + height / 2 - muzzle.z;
	// Behind the shooter
	if (ax * bx + ay * by <= 0)
	{
		return false;
	}
	float aimLength = static_cast<float>(std::sqrt(static_cast<double>(ax * ax + ay * ay)));
	float length = static_cast<float>(std::sqrt(static_cast<double>(bx * bx + by * by)));
	float spread = static_cast<float>(dispersion * 0.001);
	double inverse = 1.0 / static_cast<double>(length);
	// Across: the sine of the angle between the two against half the unit's width and the spread
	float across = static_cast<float>(width * 24 * 0.5 * inverse + spread);
	double sine = static_cast<double>(std::abs(ay * bx - ax * by)) /
	              (static_cast<double>(length) * aimLength);
	if (!(sine < across))
	{
		return false;
	}
	// Up and down: the difference of the two slopes, the same way
	double up = height * 0.5 * inverse + spread;
	return up > std::fabs(static_cast<double>(az) / aimLength -
	                      static_cast<double>(middle) / length);
}

// Who a shot would catch, by what the shooter's organisation thinks of them
struct ShotTally
{
	// Above 50, below -50 and between
	int friends = 0;
	int enemies = 0;
	int others = 0;
	// The attitudes taken away from nothing: catching enemies raises it, friends lower it
	int score = 0;

	void add(int attitude)
	{
		score -= attitude;
		if (attitude > 50)
		{
			friends++;
		}
		else if (attitude < -50)
		{
			enemies++;
		}
		else
		{
			others++;
		}
	}

	// Whether a unit fires anyway, by its behaviour setting, 0 evasive to 2 aggressive
	// (0x60f0e, and the same for a target on the unit's list of those seen at 0x61220)
	bool allows(int behaviour) const
	{
		switch (behaviour)
		{
			case 0:
				return friends == 0;
			case 2:
				return score > -100;
			default:
				return score >= 0 || friends == 0;
		}
	}
};

} // namespace OpenApoc
