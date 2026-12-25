#pragma once

#include "library/vec.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <vector>

namespace OpenApoc
{

// The original's map of danger (TACP.EXE 0x9b140): how dangerous each line of sight block is to a
// side, and the routes its squads take around that (0x9d250). Costs and distances are the
// original's, 8 for a step to the next tile, 12 for a diagonal one.

// A way from one block to another. Cost 0 is one that the kind of unit can't take
struct BlockLink
{
	int block = 0;
	int cost = 0;
};
// The links of every block, for one kind of unit
using BlockLinks = std::vector<std::vector<BlockLink>>;

// What the danger of an enemy the side knows of, and of a unit of its own that holds a loaded
// weapon, add up to. Both come from the tables of what each weapon did to each armour, which the
// game ships with at 50 for nearly everything
static constexpr int ENEMY_DANGER = 800;
static constexpr int FRIEND_DANGER = -50;

// How far a known enemy may have gone, from the age of the sighting in ticks and its speed
inline int dangerReach(int64_t age, int speed)
{
	return (int)std::min<int64_t>(250, age * std::max(3, speed) / 10);
}

// Shares out the danger of a unit over the blocks it can have got to, and gives as much to every
// block next to one of those and in its sight
template <typename SeesBlock>
void spreadDanger(std::vector<int> &danger, const BlockLinks &links, int start, int reach, int total,
                  SeesBlock seesBlock)
{
	std::vector<int> distance(links.size(), 250);
	std::vector<std::vector<int>> atDistance(std::max(1, reach));
	std::vector<int> reached = {start};
	distance[start] = 0;
	atDistance[0].push_back(start);
	for (int d = 0; d < reach; d++)
	{
		// A way that can't be taken costs 0 here, so it adds blocks at the distance looked at. The
		// original only goes on from as many as there were at first, picked at random; this takes
		// the first ones
		auto &blocks = atDistance[d];
		for (size_t left = blocks.size(); left > 0; left--)
		{
			const int block = blocks.front();
			for (auto &link : links[block])
			{
				const int to = d + link.cost;
				if (to >= distance[link.block] || to >= reach)
				{
					continue;
				}
				if (distance[link.block] == 250)
				{
					reached.push_back(link.block);
				}
				distance[link.block] = to;
				atDistance[to].push_back(link.block);
			}
			blocks.front() = blocks.back();
			blocks.pop_back();
		}
	}
	const int share = total / (int)reached.size();
	std::vector<bool> done(links.size(), false);
	auto add = [&](int block)
	{
		if (!done[block])
		{
			danger[block] += share;
			done[block] = true;
		}
	};
	for (const int block : reached)
	{
		add(block);
		for (auto &link : links[block])
		{
			if (!done[link.block] && seesBlock(block, link.block))
			{
				add(link.block);
			}
		}
	}
}

// Whether two blocks are lined up and near enough for one to be in sight of the other, before the
// line between their middles is looked at (0x9b9e0). Ends are inclusive
inline bool blocksLineUp(Vec3<int> startA, Vec3<int> endA, Vec3<int> centreA, Vec3<int> startB,
                         Vec3<int> endB, Vec3<int> centreB)
{
	const auto gap = centreB - centreA;
	if (std::abs(gap.x) > 15 || std::abs(gap.y) > 15 || std::abs(gap.z) > 15)
	{
		return false;
	}
	auto within = [](int v, int low, int high) { return v >= low && v <= high; };
	auto eitherEnd = [&](int a1, int a2, int b1, int b2)
	{ return within(a1, b1, b2) || within(a2, b1, b2); };
	return eitherEnd(startA.x, endA.x, startB.x, endB.x) ||
	       eitherEnd(startA.y, endA.y, startB.y, endB.y) ||
	       eitherEnd(startA.x + startA.y, endA.x + endA.y, startB.x + startB.y,
	                 endB.x + endB.y) ||
	       eitherEnd(startA.y - endA.x, endA.y - startA.x, startB.y - endB.x,
	                 endB.y - startB.x) ||
	       eitherEnd(startA.z, endA.z, startB.z, endB.z);
}

// 0x49b00: 2 for a tile along one axis, 3 across two, 4 across three
inline int blockDistance(Vec3<int> from, Vec3<int> to)
{
	std::array<int, 3> d = {std::abs(to.x - from.x), std::abs(to.y - from.y),
	                        std::abs(to.z - from.z)};
	std::sort(d.begin(), d.end());
	return 4 * d[0] + 3 * (d[1] - d[0]) + 2 * (d[2] - d[1]);
}

// The route from one block to another that keeps clear of danger (0x9d250), without the first
// block. Each step costs as many times more as an eighth of the danger of the block it leaves. A
// route that costs 250 or more isn't found; then it's the way to the block nearest the goal, and
// 'arrives' is false. The original also makes blocks that others of the squad are heading through
// cost more, which is left out.
inline std::vector<int> findSafeBlockRoute(const BlockLinks &links,
                                           const std::vector<Vec3<int>> &centres,
                                           const std::vector<int> &danger, int from, int to,
                                           bool &arrives)
{
	static constexpr int LIMIT = 250;
	static constexpr int MOST = 20;
	std::vector<int> distance(links.size(), LIMIT), previous(links.size(), -1);
	std::vector<std::array<int, MOST>> blocks(LIMIT);
	std::vector<int> count(LIMIT, 0);
	distance[from] = 0;
	blocks[0][0] = from;
	count[0] = 1;
	arrives = from == to;
	int nearest = -1;
	int nearestGap = 0x7fffffff;
	for (int d = 0; d < distance[to]; d++)
	{
		int left = count[d];
		for (int i = 0; i < left; i++)
		{
			const int block = blocks[d][0];
			const int gapHere = blockDistance(centres[block], centres[to]);
			const int factor = std::max(0, danger[block]) / 8 + 1;
			for (auto &link : links[block])
			{
				if (link.cost == 0)
				{
					continue;
				}
				const int further = blockDistance(centres[link.block], centres[to]) - gapHere;
				const int next = d + std::max(0, (further * 4 / 2 + link.cost) / 4 * factor);
				if (next >= distance[link.block])
				{
					continue;
				}
				distance[link.block] = next;
				previous[link.block] = block;
				if (count[next] < MOST)
				{
					blocks[next][count[next]++] = link.block;
					left += next == d;
				}
				else
				{
					blocks[next][MOST - 1] = link.block;
				}
				const auto gap = centres[link.block] - centres[to];
				const int gapSquared = gap.x * gap.x + gap.y * gap.y + gap.z * gap.z;
				if (gapSquared < nearestGap)
				{
					nearestGap = gapSquared;
					nearest = link.block;
					arrives = arrives || link.block == to;
				}
			}
			count[d]--;
			blocks[d][0] = blocks[d][count[d]];
		}
	}
	std::vector<int> route;
	for (int block = nearest; block != -1 && block != from; block = previous[block])
	{
		route.push_back(block);
	}
	std::reverse(route.begin(), route.end());
	return route;
}

} // namespace OpenApoc
