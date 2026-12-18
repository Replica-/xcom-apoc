// Investigates the stairs bugs (#1352, #1465, #502): units walking through staircases, off the
// top of a flight into the space under the landing, or the other way round. The original
// (TACP.EXE 0x4b6a0) refuses a same-level step onto a solid floor that rises more than 21/40,
// or drops more than 21/40 where the head would be in a floor above the tile entered.
// Needs the fully extracted game data, so it is run by hand:
//   MAP=<battle map name part> HISTOGRAM=1 ./build/bin/test_battle_stairs <common> <gamestate> \
//       --Framework.CD=data/cd.iso --Framework.Data=data
// HISTOGRAM=1 counts the moves by floor height change and those the original refuses, and fails
// if any is; without it the first staircases of the map are dumped. The other modes:
//   REGION="x0 y0 x1 y1 z0 z1" [WALLS=1]   a slab of the map's heights
//   MOVES="x y z x y z; ..."               whether the unit may step between two tiles
//   REACHFILE=<file>                       with HISTOGRAM=1, writes the tiles the agent can reach
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battleunit.h"
#include "game/state/battle/battleunitmission.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/vehicle.h"
#include "game/state/gamestate.h"
#include "game/state/rules/agenttype.h"
#include "game/state/rules/battle/battlemap.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include "game/state/tilemap/tilemap.h"
#include "game/state/tilemap/tileobject_battleunit.h"
#include "game/state/tilemap/tileobject_shadow.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <list>
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace OpenApoc;

namespace
{
int envInt(const char *name, int fallback)
{
	const char *v = getenv(name);
	return v ? atoi(v) : fallback;
}

sp<GameState> loadState()
{
	auto state = mksp<GameState>();
	if (!state->loadGame(config().getString("common")) ||
	    !state->loadGame(config().getString("gamestate")))
	{
		return nullptr;
	}
	state->rng.seed(424242ULL);
	state->startGame();
	state->initState();
	state->fillPlayerStartingProperty();
	state->fillOrgStartingProperty();
	return state;
}

void takeOff(sp<BattleUnit> u)
{
	u->retreated = true;
	if (u->shadowObject)
	{
		u->shadowObject->removeFromMap();
	}
	if (u->tileObject)
	{
		u->tileObject->removeFromMap();
	}
}

bool startBattle(const UString &buildingId, sp<GameState> &state, sp<BattleUnit> &agent)
{
	state = loadState();
	if (!state)
	{
		return false;
	}
	StateRef<Building> building{state.get(), buildingId};
	std::list<StateRef<Agent>> playerAgents;
	for (auto &a : state->agents)
	{
		if (a.second->type->role == AgentType::Role::Soldier &&
		    a.second->owner == state->getPlayer())
		{
			playerAgents.emplace_back(state.get(), a.first);
		}
	}
	StateRef<Vehicle> playerCraft;
	for (auto &v : state->vehicles)
	{
		if (v.second->owner == state->getPlayer())
		{
			playerCraft = {state.get(), v.first};
			break;
		}
	}
	Battle::beginBattle(*state, false, building->owner, playerAgents, nullptr, nullptr, nullptr,
	                    playerCraft, building);
	if (!state->current_battle)
	{
		return false;
	}
	auto battle = state->current_battle;
	Battle::enterBattle(*state);
	agent = nullptr;
	for (auto &u : battle->units)
	{
		if (!agent && u.second->owner == state->getPlayer() && !u.second->isLarge())
		{
			agent = u.second;
			continue;
		}
		takeOff(u.second);
	}
	return agent != nullptr;
}
} // namespace

int main(int argc, char **argv)
{
	config().addPositionalArgument("common", "Common gamestate to load");
	config().addPositionalArgument("gamestate", "Gamestate to load");
	if (config().parseOptions(argc, argv))
	{
		return EXIT_FAILURE;
	}
	Framework fw("OpenApoc", false);
	config().set("OpenApoc.NewFeature.SeedRng", false);

	const char *wanted = getenv("MAP");
	UString buildingId;
	{
		auto state = loadState();
		if (!state)
		{
			return EXIT_FAILURE;
		}
		for (auto &b : state->buildings)
		{
			if (b.second->battle_map && !b.second->base && b.second->owner != state->getPlayer() &&
			    b.second->battle_map.id.find(wanted ? wanted : "28slums") != UString::npos)
			{
				buildingId = b.first;
				break;
			}
		}
	}
	sp<GameState> state;
	sp<BattleUnit> agent;
	if (buildingId.empty() || !startBattle(buildingId, state, agent))
	{
		LogError("No battle");
		return EXIT_FAILURE;
	}
	auto &map = *state->current_battle->map;
	BattleUnitTileHelper helper{map, *agent};

	// Can the unit step between two tiles: MOVES="x y z x y z; ..."
	if (const char *moves = getenv("MOVES"))
	{
		std::string list = moves;
		size_t pos = 0;
		while (pos < list.size())
		{
			size_t end = list.find(';', pos);
			if (end == std::string::npos)
			{
				end = list.size();
			}
			int a1, a2, a3, b1, b2, b3;
			if (sscanf(list.substr(pos, end - pos).c_str(), "%d %d %d %d %d %d", &a1, &a2, &a3, &b1,
			           &b2, &b3) == 6)
			{
				float cost = 0;
				bool jumped = false, door = false;
				const bool ok =
				    helper.canEnterTile(map.getTile(a1, a2, a3), map.getTile(b1, b2, b3), false,
				                        jumped, cost, door, true, true, true);
				printf("(%d,%d,%d) -> (%d,%d,%d): %s\n", a1, a2, a3, b1, b2, b3, ok ? "yes" : "no");
			}
			pos = end + 1;
		}
		return EXIT_SUCCESS;
	}

	// A slab of the map: REGION="x0 y0 x1 y1 z0 z1"
	if (const char *region = getenv("REGION"))
	{
		int x0, y0, x1, y1, z0, z1;
		sscanf(region, "%d %d %d %d %d %d", &x0, &y0, &x1, &y1, &z0, &z1);
		if (getenv("WALLS"))
		{
			printf("wall costs, left | right of each tile of level %d (255 = solid)\n", z0);
			for (int y = y0; y <= y1; y++)
			{
				printf("%3d  ", y);
				for (int x = x0; x <= x1; x++)
				{
					auto u = map.getTile(x, y, z0);
					printf(" %3d|%-3d", u->movementCostLeft, u->movementCostRight);
				}
				printf("\n");
			}
		}
		for (int z = z1; z >= z0; z--)
		{
			printf("level %d (height x40; S = can stand, L = lift, # = blocked, ^ = floor above)\n",
			       z);
			printf("     ");
			for (int x = x0; x <= x1; x++)
			{
				printf(" %3d   ", x);
			}
			printf("\n");
			for (int y = y0; y <= y1; y++)
			{
				printf("%3d  ", y);
				for (int x = x0; x <= x1; x++)
				{
					auto u = map.getTile(x, y, z);
					const bool slab = z + 1 < map.size.z && map.getTile(x, y, z + 1)->solidGround;
					printf(" %2d%c%c%c%c ", (int)std::lround(u->height * 40),
					       u->canStand ? 'S' : ' ', u->hasLift ? 'L' : ' ',
					       u->movementCostIn == 255 ? '#' : ' ', slab ? '^' : ' ');
				}
				printf("\n");
			}
		}
		return EXIT_SUCCESS;
	}

	// Every move between two tiles of one level, by how far the floor climbs or drops
	if (getenv("HISTOGRAM"))
	{
		std::map<int, int> byDelta;
		std::map<int, int> overSlab;
		int diagonals = 0, uneven = 0, height26 = 0;
		for (int z = 0; z + 1 < map.size.z; z++)
		{
			for (int y = 1; y + 1 < map.size.y; y++)
			{
				for (int x = 1; x + 1 < map.size.x; x++)
				{
					auto from = map.getTile(x, y, z);
					if (!from->canStand || from->movementCostIn == 255)
					{
						continue;
					}
					for (int dy = -1; dy <= 1; dy++)
					{
						for (int dx = -1; dx <= 1; dx++)
						{
							if (!dx && !dy)
							{
								continue;
							}
							auto to = map.getTile(x + dx, y + dy, z);
							float cost = 0;
							bool jumped = false, door = false;
							if (!to->canStand || !helper.canEnterTile(from, to, false, jumped, cost,
							                                          door, true, true, true))
							{
								continue;
							}
							const int delta = (int)std::lround((to->height - from->height) * 40);
							byDelta[delta]++;
							// The original (0x4b770) lets a diagonal step through only when the
							// floors of all four corner tiles are the same height
							if (dx && dy)
							{
								diagonals++;
								auto cornerX = map.getTile(x + dx, y, z);
								auto cornerY = map.getTile(x, y + dy, z);
								const auto h = [](Tile *t)
								{ return (int)std::lround(t->height * 40); };
								if (h(from) != h(to) || h(from) != h(cornerX) ||
								    h(from) != h(cornerY))
								{
									uneven++;
									overSlab[delta]++;
								}
							}
							// The original (TACP.EXE 0x4b6a0) refuses, onto a solid floor, a rise
							// of more than 21/40, and a drop of more than 21/40 where the head (32
							// high) at the height stepped from is in a floor above the tile entered
							auto aboveTo = map.getTile(x + dx, y + dy, z + 1);
							const int fromHeight = (int)std::lround(from->height * 40);
							if (to->solidGround &&
							    (delta > 21 ||
							     (delta < -21 && fromHeight + 32 > 40 && aboveTo->solidGround)))
							{
								overSlab[delta]++;
							}
						}
					}
				}
			}
		}
		// Tiles the agent can walk to from where it starts
		{
			std::set<Vec3<int>> seen;
			std::list<Vec3<int>> queue;
			const Vec3<int> start = (Vec3<int>)agent->position;
			seen.insert(start);
			queue.push_back(start);
			while (!queue.empty())
			{
				const auto cur = queue.front();
				queue.pop_front();
				for (int dz = -1; dz <= 1; dz++)
				{
					for (int dy = -1; dy <= 1; dy++)
					{
						for (int dx = -1; dx <= 1; dx++)
						{
							const Vec3<int> next = cur + Vec3<int>{dx, dy, dz};
							if ((!dx && !dy && !dz) || !map.tileIsValid(next) || seen.count(next))
							{
								continue;
							}
							float cost = 0;
							bool jumped = false, door = false;
							if (helper.canEnterTile(map.getTile(cur), map.getTile(next), false,
							                        jumped, cost, door, true, true, true))
							{
								seen.insert(next);
								queue.push_back(next);
							}
						}
					}
				}
			}
			printf("REACHABLE %d tiles from the start\n", (int)seen.size());
			if (const char *file = getenv("REACHFILE"))
			{
				FILE *f = fopen(file, "w");
				for (auto &t : seen)
				{
					fprintf(f, "%d %d %d\n", t.x, t.y, t.z);
				}
				fclose(f);
			}
		}
		for (int z = 0; z < map.size.z; z++)
		{
			for (int y = 0; y < map.size.y; y++)
			{
				for (int x = 0; x < map.size.x; x++)
				{
					height26 += (int)std::lround(map.getTile(x, y, z)->height * 40) == 26;
				}
			}
		}
		printf("DIAGONALS %d moves, %d with uneven corner floors; %d tiles 26/40 high\n", diagonals,
		       uneven, height26);
		printf("floor change of a move -> moves (of them refused by the original)\n");
		for (auto &d : byDelta)
		{
			printf("  %+3d/40: %6d (%d)\n", d.first, d.second, overSlab[d.first]);
		}
		int through = 0;
		for (auto &d : overSlab)
		{
			through += d.second;
		}
		printf("REFUSED-BY-ORIGINAL %d moves\n", through);

		// A small flyer has flags 3, not 1, so every drop of more than 21/40 is refused as well
		{
			BattleUnitTileHelper flyerHelper{map, BattleUnitType::SmallFlyer};
			int flyerSteps = 0, flyerBad = 0;
			const auto h = [](Tile *t) { return (int)std::lround(t->height * 40); };
			for (int z = 0; z + 1 < map.size.z; z++)
			{
				for (int y = 1; y + 1 < map.size.y; y++)
				{
					for (int x = 1; x + 1 < map.size.x; x++)
					{
						auto from = map.getTile(x, y, z);
						for (int dy = -1; dy <= 1; dy++)
						{
							for (int dx = -1; dx <= 1; dx++)
							{
								if (!dx && !dy)
								{
									continue;
								}
								auto to = map.getTile(x + dx, y + dy, z);
								float cost = 0;
								bool jumped = false, door = false;
								if (!flyerHelper.canEnterTile(from, to, false, jumped, cost, door, true,
								                              true, true))
								{
									continue;
								}
								flyerSteps++;
								bool bad = to->solidGround && std::abs(h(to) - h(from)) > 21;
								if (dx && dy && (h(from) != h(to) ||
								                 h(from) != h(map.getTile(x + dx, y, z)) ||
								                 h(from) != h(map.getTile(x, y + dy, z))))
								{
									bad = true;
								}
								flyerBad += bad;
							}
						}
					}
				}
			}
			printf("SMALL FLYER: %d same-level steps allowed, %d refused by the original\n",
			       flyerSteps, flyerBad);
			through += flyerBad;
		}

		// The same for a large unit. TACP.EXE 0xb3940 puts each pair of its 2x2 footprint's tiles
		// through the small unit's check (a rise over 21/40 and a drop over 21/40 are refused,
		// and diagonals over uneven floors): two pairs for a straight step, three for a diagonal.
		// The footprint of a large unit here is this tile and the ones before it on each axis
		{
			BattleUnitTileHelper largeHelper{map, BattleUnitType::LargeWalker};
			int largeSteps = 0, largeBad = 0;
			for (int z = 0; z + 1 < map.size.z; z++)
			{
				for (int y = 2; y + 1 < map.size.y; y++)
				{
					for (int x = 2; x + 1 < map.size.x; x++)
					{
						auto from = map.getTile(x, y, z);
						for (int dy = -1; dy <= 1; dy++)
						{
							for (int dx = -1; dx <= 1; dx++)
							{
								if ((!dx && !dy) || x + dx < 1 || y + dy < 1)
								{
									continue;
								}
								auto to = map.getTile(x + dx, y + dy, z);
								float cost = 0;
								bool jumped = false, door = false;
								if (!to->canStand ||
								    !largeHelper.canEnterTile(from, to, false, jumped, cost, door,
								                              true, true, true))
								{
									continue;
								}
								largeSteps++;
								std::vector<std::pair<int, int>> cells;
								if (!dx)
									cells = {{0, 0}, {1, 0}};
								else if (!dy)
									cells = {{0, 0}, {0, 1}};
								else if (dx > 0 && dy < 0)
									cells = {{0, 0}, {1, 0}, {1, 1}};
								else if (dx > 0)
									cells = {{0, 0}, {1, 0}, {0, 1}};
								else if (dy > 0)
									cells = {{0, 0}, {0, 1}, {1, 1}};
								else
									cells = {{0, 0}, {1, 0}, {0, 1}};
								const auto h = [](Tile *t) { return (int)std::lround(t->height * 40); };
								bool bad = false;
								for (auto &c : cells)
								{
									const int ax = x - 1 + c.first, ay = y - 1 + c.second;
									auto a = map.getTile(ax, ay, z);
									auto b = map.getTile(ax + dx, ay + dy, z);
									if (b->solidGround && std::abs(h(b) - h(a)) > 21)
									{
										bad = true;
									}
									if (dx && dy &&
									    (h(a) != h(b) || h(a) != h(map.getTile(ax + dx, ay, z)) ||
									     h(a) != h(map.getTile(ax, ay + dy, z))))
									{
										bad = true;
									}
								}
								largeBad += bad;
							}
						}
					}
				}
			}
			printf("LARGE UNIT: %d same-level steps allowed, %d refused by the original\n",
			       largeSteps, largeBad);
			through += largeBad;
		}
		return through == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
	}

	// Steps: floor you can stand on that is neither the bottom nor the top of a level
	int shown = 0;
	const int wantedShown = getenv("SHOW") ? atoi(getenv("SHOW")) : 2;
	std::set<std::pair<int, int>> done;
	for (int z = 0; z + 1 < map.size.z && shown < wantedShown; z++)
	{
		for (int y = 1; y + 1 < map.size.y && shown < wantedShown; y++)
		{
			for (int x = 1; x + 1 < map.size.x && shown < wantedShown; x++)
			{
				auto t = map.getTile(x, y, z);
				if (!t->canStand || t->hasLift)
				{
					continue;
				}
				// The top of a staircase: a step with a way up to the level above
				bool wayUp = false;
				for (int d = 0; d < 4; d++)
				{
					const int dx = d == 0 ? 1 : d == 1 ? -1 : 0;
					const int dy = d == 2 ? 1 : d == 3 ? -1 : 0;
					auto up = map.getTile(x + dx, y + dy, z + 1);
					float cost = 0;
					bool jumped = false, door = false;
					wayUp = wayUp || (up->canStand && !up->hasLift && t->height < 0.9f &&
					                  helper.canEnterTile(t, up, false, jumped, cost, door, true,
					                                      true, true));
				}
				if (!wayUp)
				{
					continue;
				}
				// Skip stairs near ones already shown
				bool near = false;
				for (auto &d : done)
				{
					near = near || (std::abs(d.first - x) < 8 && std::abs(d.second - y) < 8);
				}
				if (near)
				{
					continue;
				}
				done.insert({x, y});
				shown++;
				printf("== step at (%d,%d,%d), height %.3f\n", x, y, z, t->height);
				for (int dz = 1; dz >= -1; dz--)
				{
					printf("  level %d (height x40, S = can stand, L = lift)\n", z + dz);
					for (int yy = y - 4; yy <= y + 4; yy++)
					{
						printf("   ");
						for (int xx = x - 4; xx <= x + 4; xx++)
						{
							if (!map.tileIsValid({xx, yy, z + dz}))
							{
								printf("  .   ");
								continue;
							}
							auto u = map.getTile(xx, yy, z + dz);
							printf(" %2d%c%c%c", (int)std::lround(u->height * 40),
							       u->canStand ? 'S' : ' ', u->hasLift ? 'L' : ' ',
							       u->movementCostIn == 255 ? '#' : ' ');
						}
						printf("\n");
					}
				}
				printf("  moves out of each tile around the step (to x-y-z offsets):\n");
				for (int yy = y - 2; yy <= y + 2; yy++)
				{
					for (int xx = x - 2; xx <= x + 2; xx++)
					{
						auto from = map.getTile(xx, yy, z);
						if (!from->canStand)
						{
							continue;
						}
						printf("   (%d,%d) h%2d:", xx - x, yy - y,
						       (int)std::lround(from->height * 40));
						for (int dz = -1; dz <= 1; dz++)
						{
							for (int dy = -1; dy <= 1; dy++)
							{
								for (int dx = -1; dx <= 1; dx++)
								{
									if (!dx && !dy && !dz)
									{
										continue;
									}
									Vec3<int> p{xx + dx, yy + dy, z + dz};
									if (!map.tileIsValid(p))
									{
										continue;
									}
									float cost = 0;
									bool jumped = false, door = false;
									if (helper.canEnterTile(from, map.getTile(p), false, jumped,
									                        cost, door, true, true, true))
									{
										printf(" %c%c%c",
										       dx < 0   ? '-'
										       : dx > 0 ? '+'
										                : '0',
										       dy < 0   ? '-'
										       : dy > 0 ? '+'
										                : '0',
										       dz < 0   ? 'v'
										       : dz > 0 ? '^'
										                : '=');
									}
								}
							}
						}
						printf("\n");
					}
				}
			}
		}
	}
	return EXIT_SUCCESS;
}
