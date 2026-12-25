// The original's map of danger (TACP.EXE 0x9b140) and the routes around it (0x9d250), against cases
// its own code produced in an emulator (tools/re/danger_golden.py)
#include "game/state/battle/dangermap.h"
#include "game/state/battle/enemymemory.h"
#include <cstdio>
#include <set>
#include <utility>

using namespace OpenApoc;

namespace
{
struct GoldenBlock
{
	int start[3], end[3], centre[3];
};
struct GoldenLink
{
	int block, walk, fly;
};
struct GoldenUnit
{
	int ownSide, block, age, speed, flies, armed, known;
};
struct GoldenRoute
{
	// result: 0 nowhere to go, 1 only part of the way, 2 all the way
	int from, to, flies, result;
	std::vector<int> route;
};
struct World
{
	std::vector<GoldenBlock> blocks;
	std::vector<std::vector<GoldenLink>> links;
	std::vector<std::pair<int, int>> sees;
	std::vector<GoldenUnit> units;
	std::vector<int> danger;
	std::vector<GoldenRoute> routes;
};
#include "danger_golden.inc"

Vec3<int> vec(const int (&v)[3]) { return {v[0], v[1], v[2]}; }
} // namespace

int main()
{
	int failures = 0, blocks = 0, routes = 0;
	for (auto &w : WORLDS)
	{
		const std::set<std::pair<int, int>> sees(w.sees.begin(), w.sees.end());
		std::array<BlockLinks, 2> links;
		std::vector<Vec3<int>> centres;
		for (size_t i = 0; i < w.blocks.size(); i++)
		{
			centres.push_back(vec(w.blocks[i].centre));
			links[0].emplace_back();
			links[1].emplace_back();
			for (auto &l : w.links[i])
			{
				links[0][i].push_back({l.block, l.walk});
				links[1][i].push_back({l.block, l.fly});
			}
		}
		auto seesBlock = [&](int a, int b)
		{
			auto &p = w.blocks[a];
			auto &q = w.blocks[b];
			return blocksLineUp(vec(p.start), vec(p.end), centres[a], vec(q.start), vec(q.end),
			                    centres[b]) &&
			       sees.count({a, b}) > 0;
		};
		std::vector<int> danger(w.blocks.size(), 0);
		for (auto &u : w.units)
		{
			if (u.ownSide && u.armed)
			{
				spreadDanger(danger, links[u.flies], u.block, 0, FRIEND_DANGER, seesBlock);
			}
			else if (!u.ownSide && u.known && remembersEnemy(u.age, u.speed))
			{
				spreadDanger(danger, links[u.flies], u.block, dangerReach(u.age, u.speed),
				             ENEMY_DANGER, seesBlock);
			}
		}
		for (size_t i = 0; i < danger.size(); i++)
		{
			blocks++;
			if (danger[i] != w.danger[i] && failures++ < 10)
			{
				printf("world %d block %d: danger %d, the original has %d\n",
				       (int)(&w - &WORLDS[0]), (int)i, danger[i], w.danger[i]);
			}
		}
		for (auto &r : w.routes)
		{
			routes++;
			bool arrives = false;
			const auto route =
			    findSafeBlockRoute(links[r.flies], centres, w.danger, r.from, r.to, arrives);
			if ((route != r.route || (r.from != r.to && arrives != (r.result == 2))) &&
			    failures++ < 10)
			{
				printf("world %d route %d to %d: %d steps, the original has %d\n",
				       (int)(&w - &WORLDS[0]), r.from, r.to, (int)route.size(),
				       (int)r.route.size());
			}
		}
	}
	printf("%d blocks and %d routes, %d failures\n", blocks, routes, failures);
	return failures ? 1 : 0;
}
