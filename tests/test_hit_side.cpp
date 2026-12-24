// The part of a unit (TACP.EXE 0x631e0) and the side of a craft (UFO2P.EXE 0x5ba00) a shot hits,
// against cases the originals' own code produced in an emulator (tools/re/hitside_golden.py)
#include "framework/logger.h"
#include "game/state/battle/battleunit.h"
#include "game/state/hitside.h"
#include <cstdio>

using namespace OpenApoc;

namespace
{
struct UnitHit
{
	// Stance 0 standing, 1 kneeling, 2 lying down. Part 0 legs, 1 body, 2 left arm, 3 right arm,
	// 4 head; drawn at random if rolls isn't 0
	int x, y, z, width, height, facing, kind, stance, part, rolls;
};
struct CraftHit
{
	// 0 front, 1 back, 2 right, 3 left
	int x, y, width, facing, side;
};
#include "hitside_golden.inc"
} // namespace

int main()
{
	int failures = 0, n = 0;
	for (auto &c : UNITS)
	{
		const int side = hitSide(c.x - c.width / 2, c.width / 2 - c.y, c.facing);
		const int got = BattleUnit::partHit(side, c.z, c.height, c.kind, c.stance);
		// -1: drawn at random
		const int wanted = c.rolls ? -1 : c.part;
		if (got != wanted && failures++ < 10)
		{
			printf("unit case %d: got %d, the original %d\n", n, got, wanted);
		}
		n++;
	}
	static const int sides[] = {0, 2, 1, 3};
	for (auto &c : CRAFT)
	{
		const int got = sides[hitSide(c.x - c.width / 2, c.width / 2 - c.y, c.facing)];
		if (got != c.side && failures++ < 10)
		{
			printf("craft case %d: got %d, the original %d\n", n, got, c.side);
		}
		n++;
	}
	printf("%d of %d cases differ\n", failures, n);
	return failures || n == 0 ? 1 : 0;
}
