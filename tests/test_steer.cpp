// How craft steer round enemies (UFO2P.EXE 0x38e10), against cases its own code produced in an
// emulator (tools/re/steer_golden.py)
#include "game/state/city/steer.h"
#include <cstdio>

using namespace OpenApoc;

namespace
{
struct Other
{
	int tile[2];
	int hostile, armed, crashed, arrived, fired, attacked, target;
};
struct Case
{
	int tile[2], goal[2];
	int facing, keep, onlyTarget, hardHit, count;
	// The point the original steered for, or -999 if it kept to its way
	int point[2];
	Other others[5];
};
#include "steer_golden.inc"
} // namespace

int main()
{
	int failures = 0, n = 0, steered = 0;
	for (auto &c : CASES)
	{
		SteerRequest r;
		r.tile = {c.tile[0], c.tile[1]};
		r.goal = {c.goal[0], c.goal[1]};
		r.facing = c.facing;
		r.keep = c.keep;
		r.onlyTarget = c.onlyTarget;
		r.hardHit = c.hardHit;
		std::vector<SteerCraft> others;
		for (int i = 0; i < c.count; i++)
		{
			auto &o = c.others[i];
			SteerCraft s;
			s.tile = {o.tile[0], o.tile[1]};
			s.hostile = o.hostile;
			s.armed = o.armed;
			s.crashed = o.crashed;
			s.arrived = o.arrived;
			s.firedOnUs = o.fired;
			s.attacked = o.attacked;
			s.target = o.target;
			others.push_back(s);
		}
		int score[8], radius = 0;
		Vec2<int> got = {-999, -999};
		if (steerScores(r, others, score, radius))
		{
			got = r.tile + STEER_RING[steerBest(score)] * radius;
			steered++;
		}
		if (got.x != c.point[0] || got.y != c.point[1])
		{
			if (failures++ < 10)
			{
				printf("case %d: got %d,%d, the original %d,%d\n", n, got.x, got.y, c.point[0],
				       c.point[1]);
			}
		}
		n++;
	}
	printf("%d of %d cases differ (%d steer)\n", failures, n, steered);
	return failures || n == 0 ? 1 : 0;
}
