#pragma once

#include "library/vec.h"

namespace OpenApoc
{

// What the original does with the units around one that fires (TACP.EXE 0x9e960, called by
// 0x5c640 as the shot sounds): a unit of another side, within 10 tiles, that hasn't spotted the
// shooter, and that the player commands, turns to face it if it is standing still and there is an
// eye-to-eye line from the shooter to it. The Spitter doesn't turn.
struct GunfireListener
{
	bool conscious = true;
	// Another side than the shooter's (+0x20)
	bool otherSide = true;
	// That side has already spotted the shooter (the shooter's +0x25e)
	bool knowsShooter = false;
	Vec3<int> tile = {0, 0, 0};
	// Commanded by the player (+0x24)
	bool playerUnit = true;
	// Standing on the tile it is heading for (+0x214)
	bool atRest = true;
	// Unit kind 8 (+0)
	bool spitter = false;
};

// Whether the listener is one that can hear a shot, or a step (0x9ec00), from there. To learn where
// it came from it must also be in the same line of sight block or one linked to it.
inline bool canHear(const GunfireListener &listener, Vec3<int> from)
{
	const Vec3<int> d = from - listener.tile;
	return !listener.spitter && listener.conscious && listener.otherSide &&
	       !listener.knowsShooter && d.x * d.x + d.y * d.y + d.z * d.z < 100;
}

// A blast is heard as if from the unit that caused it (0x9ee90, called by 0x587aa as the explosion
// starts), but its side thinks that unit is where the blast is. The sighting counts as this many
// ticks old, so that the unit may be as far from there as the blast reaches.
inline int blastSightingAge(int power, int depletionRate)
{
	return depletionRate > 0 && power > 0 ? ((power - 1) / depletionRate + 1) * 80 / 3 : 0;
}

// Whether the listener turns, leaving aside the eye line, which the caller checks
inline bool turnsToGunfire(const GunfireListener &listener, Vec3<int> shooterTile)
{
	return canHear(listener, shooterTile) && listener.playerUnit && listener.atRest;
}

// The one of 8 facings from 'from' to 'to' (TACP.EXE 0x4f190): 0 is north (towards -y), then
// clockwise. A direction on the border between two goes to the one the original picks.
inline int facingTowards(Vec2<int> from, Vec2<int> to)
{
	const int x = to.x - from.x;
	const int y = to.y - from.y;
	if (y - 2 * x < 0 && y + 2 * x <= 0)
	{
		return 0;
	}
	if (2 * x + y > 0 && 2 * y + x <= 0)
	{
		return 1;
	}
	if (2 * y + x > 0 && 2 * y - x <= 0)
	{
		return 2;
	}
	if (2 * y - x > 0 && y - 2 * x <= 0)
	{
		return 3;
	}
	if (y - 2 * x > 0 && y + 2 * x >= 0)
	{
		return 4;
	}
	if (2 * x + y < 0 && 2 * y + x >= 0)
	{
		return 5;
	}
	if (2 * y + x < 0 && 2 * y - x >= 0)
	{
		return 6;
	}
	return 7;
}

} // namespace OpenApoc
