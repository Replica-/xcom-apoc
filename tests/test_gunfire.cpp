// The original's reaction to gunfire (TACP.EXE 0x9e960) and its 8-way facing (0x4f190), against
// cases its own code produced in an emulator (tools/re/gunfire_golden.py)
#include "game/state/battle/enemymemory.h"
#include "game/state/battle/gunfire.h"
#include <cstdio>

using namespace OpenApoc;

namespace
{
struct Case
{
	int shooter[3];
	int listener[3];
	int conscious, otherSide, knows, player, atRest, spitter, line, shooterHeight, listenerHeight;
	// The facing the original gave the listener, or -1, and the heights above each unit's position
	// of the ends of the eye line it asked for, or -1
	int facing, fromHeight, toHeight;
};
#include "gunfire_golden.inc"
} // namespace

int main()
{
	int failures = 0;
	int n = 0;
	int heardFailures = 0;
	int blastFailures = 0;
	for (auto &c : CASES)
	{
		GunfireListener l;
		l.conscious = c.conscious;
		l.otherSide = c.otherSide;
		l.knowsShooter = c.knows;
		l.tile = {c.listener[0], c.listener[1], c.listener[2]};
		l.playerUnit = c.player;
		l.atRest = c.atRest;
		l.spitter = c.spitter;
		const Vec3<int> shooter = {c.shooter[0], c.shooter[1], c.shooter[2]};
		const bool asks = turnsToGunfire(l, shooter);
		const int facing =
		    asks && c.line
		        ? facingTowards({l.tile.x, l.tile.y}, {shooter.x, shooter.y})
		        : -1;
		// The line runs from half the shooter's height to 4/5 of the listener's
		const int from = asks ? c.shooterHeight / 2 : -1;
		const int to = asks ? c.listenerHeight * 4 / 5 : -1;
		if (facing != c.facing || from != c.fromHeight || to != c.toHeight)
		{
			if (failures++ < 10)
			{
				printf("case %d: got facing %d heights %d %d, the original %d, %d %d\n", n, facing,
				       from, to, c.facing, c.fromHeight, c.toHeight);
			}
		}
		// The shooter is in block 5, with links to 6 and 7, and goes at speed 9
		const auto &heard = HEARD[n];
		const bool hears = canHear(l, shooter) && heard[0] <= 7;
		if ((hears ? 0 : -1) != heard[1] || (hears ? 9 : -1) != heard[2])
		{
			if (heardFailures++ < 10)
			{
				printf("case %d: %s, the original notes %d %d\n", n, hears ? "heard" : "not heard",
				       heard[1], heard[2]);
			}
		}
		// A blast there of its own making: heard the same way, but the sighting is older
		const auto &blast = BLASTS[n];
		const int age = hears ? blastSightingAge(blast[0], blast[1]) : -1;
		if (age != blast[2] || facing != blast[3])
		{
			if (blastFailures++ < 10)
			{
				printf("case %d: blast noted %d ticks ago, facing %d, the original %d, %d\n", n, age,
				       facing, blast[2], blast[3]);
			}
		}
		n++;
	}
	// 0x9b485: standing, an enemy is forgotten after 834 ticks; at speed 10 after 250
	const bool memory = remembersEnemy(833, 0) && !remembersEnemy(834, 0) &&
	                    remembersEnemy(833, 3) && remembersEnemy(249, 10) &&
	                    !remembersEnemy(250, 10);
	if (!memory)
	{
		printf("an enemy isn't remembered for the right time\n");
	}
	int facingFailures = 0;
	for (int y = -12; y <= 12; y++)
	{
		for (int x = -12; x <= 12; x++)
		{
			const int got = facingTowards({100, 100}, {100 + x, 100 + y});
			const int want = FACINGS[(y + 12) * 25 + x + 12];
			if (got != want && facingFailures++ < 10)
			{
				printf("facing %d,%d: got %d, the original %d\n", x, y, got, want);
			}
		}
	}
	printf("%d cases, %d differ, %d heard otherwise, %d blasts differ; 625 facings, %d differ\n", n,
	       failures, heardFailures, blastFailures, facingFailures);
	return failures || heardFailures || blastFailures || !memory || facingFailures ? 1 : 0;
}
