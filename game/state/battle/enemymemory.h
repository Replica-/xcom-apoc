#pragma once

#include "library/vec.h"
#include <cstdint>

namespace OpenApoc
{

// What a side remembers of an enemy it has seen or heard (TACP.EXE unit fields +0x2c2, +0x332 and
// +0x386, one of each for every side)
struct KnownEnemy
{
	// When it was last seen or heard, in ticks of the game's clock
	uint64_t ticks = 0;
	// The line of sight block it was in
	int block = -1;
	// How fast it was going, 0 when it was heard firing
	int speed = 0;
	// Seen, and able to fly; one that was only heard counts as walking (+0x36a)
	bool flies = false;
};

// Whether a side still remembers an enemy (TACP.EXE 0x9b485 to 0x9b4b8). 'age' is in the
// original's ticks, 36 a second. The faster it was going the sooner it's forgotten.
inline bool remembersEnemy(int64_t age, int speed)
{
	return age * (speed > 3 ? speed : 3) / 10 < 250;
}

} // namespace OpenApoc
