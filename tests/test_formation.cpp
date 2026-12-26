// The original's squad formations (TACP.EXE 0xa2500 and 0xa1f60) and when a unit that follows
// another stops (0x40319), against cases its own code produced in an emulator
// (tools/re/formation_golden.py)
#include "game/state/battle/formation.h"
#include "game/state/battle/battle.h"
#include <array>
#include <cstdio>
#include <set>
#include <utility>

using namespace OpenApoc;

namespace
{
struct FormationCase
{
	int formation;
	std::vector<Vec2<int>> units;
	std::set<std::pair<int, int>> blocked;
	std::vector<Vec2<int>> result;
};
#include "formation_golden.inc"
} // namespace

int main(int, char **)
{
	int wrong = 0, cases = 0;
	for (auto &c : FORMATIONS)
	{
		const auto spots = formationSpots(
		    (SquadFormation)c.formation, c.units,
		    [&c](size_t, int spot)
		    {
			    const auto at = formationOffset(spot);
			    return c.blocked.count({at.x, at.y}) == 0;
		    },
		    [](Vec2<int> from, Vec2<int> to)
		    { return Battle::originalDirection(to.x - from.x, to.y - from.y); });
		bool same = spots.size() == c.result.size();
		for (size_t i = 0; same && i < spots.size(); i++)
		{
			const auto at =
			    spots[i] == FORMATION_NONE ? Vec2<int>{99, 99} : formationOffset(spots[i]);
			same = at == c.result[i];
		}
		if (!same && wrong++ < 5)
		{
			printf("case %d (formation %d, %d units) differs\n", cases, c.formation,
			       (int)c.units.size());
		}
		cases++;
	}
	for (int x = 0; x < 6; x++)
	{
		for (int y = 0; y < 6; y++)
		{
			for (int z = 0; z < 4; z++)
			{
				if (formationCloseEnough({0, 0, 0}, {x, y, z}) != (CLOSE_ENOUGH.count({x, y, z}) > 0))
				{
					printf("close enough at %d %d %d differs\n", x, y, z);
					wrong++;
				}
			}
		}
	}
	printf("%d formations, %d differ\n", cases, wrong);
	return wrong ? 1 : 0;
}
