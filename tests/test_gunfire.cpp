// The original's reaction to gunfire (TACP.EXE 0x9e960) and its 8-way facing (0x4f190), against
// cases its own code produced in an emulator (tools/re/gunfire_golden.py)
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
		n++;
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
	printf("%d cases, %d differ; 625 facings, %d differ\n", n, failures, facingFailures);
	return failures || facingFailures ? 1 : 0;
}
