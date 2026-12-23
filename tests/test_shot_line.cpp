// The original's judgement of who a shot would catch (TACP.EXE 0x635e0) against cases run through
// the original routine by tools/re/shotline_golden.py
#include "framework/logger.h"
#include "game/state/battle/shotline.h"
#include <cstdio>

using namespace OpenApoc;

namespace
{
struct Case
{
	// Shooter position and height, target the same, bystander the same with its width
	int sx, sy, sz, sh, tx, ty, tz, th, ox, oy, oz, oh, ow;
	// Dispersion, whether the eye line reaches, the bystander's side and whether it is seen
	int dispersion, line, sameSide, seen, attitude;
	// What the original made of it
	int friends, enemies, others, score;
};

const Case CASES[] = {
#include "shotline_golden.inc"
};

Vec3<int> tileOf(Vec3<int> v) { return {v.x / 24, v.y / 24, v.z / 40}; }
} // namespace

int main()
{
	int failures = 0, total = 0;
	for (auto &c : CASES)
	{
		// The muzzle and the aim point are four fifths of each unit's height up
		Vec3<int> shooter{c.sx, c.sy, c.sz}, target{c.tx, c.ty, c.tz}, other{c.ox, c.oy, c.oz};
		Vec3<int> muzzle = shooter + Vec3<int>{0, 0, c.sh * 4 / 5};
		Vec3<int> aim = target + Vec3<int>{0, 0, c.th * 4 / 5};
		int reach = 2 * shotTileDistance(tileOf(target) - tileOf(shooter));

		ShotTally tally;
		auto consider = [&](Vec3<int> feet, int height, int width, int attitude)
		{
			if (shotTileDistance(tileOf(feet) - tileOf(shooter)) < reach && c.line &&
			    shotLineCrosses(muzzle, aim, c.dispersion, feet, height, width))
			{
				tally.add(attitude);
			}
		};
		consider(target, c.th, 1, -100);
		if (c.sameSide || c.seen)
		{
			consider(other, c.oh, c.ow, c.sameSide ? 100 : c.attitude);
		}

		if (tally.friends != c.friends || tally.enemies != c.enemies || tally.others != c.others ||
		    tally.score != c.score)
		{
			if (failures++ < 10)
			{
				printf("case %d: port %d %d %d %d, original %d %d %d %d\n", total, tally.friends,
				       tally.enemies, tally.others, tally.score, c.friends, c.enemies, c.others,
				       c.score);
			}
		}
		total++;
	}
	printf("%d of %d cases differ\n", failures, total);

	// The settings' limits (0x60f0e-0x60fdc)
	ShotTally mixed;
	mixed.add(-100);
	mixed.add(100);
	ShotTally outnumbered = mixed;
	outnumbered.add(100);
	if (mixed.allows(0) || !mixed.allows(1) || !mixed.allows(2) || outnumbered.allows(1) ||
	    outnumbered.allows(2))
	{
		printf("the behaviour settings' limits are wrong\n");
		failures++;
	}
	return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
