// Investigates #1327 and #1023: the route a move order gets between nearby tiles of a real
// battle, against an exhaustive search of the same map with no iteration limit.
// Needs the fully extracted game data, so it is run by hand:
//   ./build/bin/test_battle_paths <common> <gamestate> \
//       --Framework.CD=data/cd.iso --Framework.Data=data
// BUILDINGS=n sets how many buildings to fight in (default 8), SAMPLES=n the pairs in each,
// REACH=n and LEVELS=n how far apart a pair may be (default 6 across, 1 level).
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
#include <cstdio>
#include <cstdlib>
#include <list>
#include <set>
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

struct Totals
{
	int pairs = 0;
	int missed = 0;
	int longer = 0;
	// Time the move routes took, in milliseconds
	double total = 0.0;
	double worst = 0.0;
	// Targets with no way there, where the whole reachable map gets searched
	int unreachable = 0;
	double unreachableWorst = 0.0;
};

void runBuilding(const UString &buildingId, Totals &totals, std::set<UString> &mapsSeen)
{
	auto state = loadState();
	if (!state)
	{
		return;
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
		return;
	}
	auto battle = state->current_battle;
	Battle::enterBattle(*state);

	sp<BattleUnit> agent;
	for (auto &u : battle->units)
	{
		if (!agent && u.second->owner == state->getPlayer() && !u.second->isLarge())
		{
			agent = u.second;
			continue;
		}
		takeOff(u.second);
	}
	if (!agent)
	{
		return;
	}
	mapsSeen.insert(building->battle_map.id);

	auto &map = *battle->map;
	BattleUnitTileHelper helper{map, *agent};

	std::vector<Vec3<int>> floor;
	for (int z = 0; z < map.size.z; z++)
	{
		for (int y = 0; y < map.size.y; y++)
		{
			for (int x = 0; x < map.size.x; x++)
			{
				auto tile = map.getTile(x, y, z);
				if (tile->getCanStand() && helper.canEnterTile(nullptr, tile))
				{
					floor.emplace_back(x, y, z);
				}
			}
		}
	}

	const int samples = envInt("SAMPLES", 300);
	const int reach = envInt("REACH", 6);
	Totals mine;
	std::srand(1234);
	int printed = 0;
	for (int tries = 0; tries < samples * 20 && mine.pairs < samples && !floor.empty(); tries++)
	{
		const auto from = floor[std::rand() % floor.size()];
		const auto to = floor[std::rand() % floor.size()];
		if (from == to || std::abs(from.x - to.x) > reach || std::abs(from.y - to.y) > reach ||
		    std::abs(from.z - to.z) > envInt("LEVELS", 1))
		{
			continue;
		}
		float bestCost = 0.0f;
		auto best =
		    map.findShortestPath(from, to, 1000000u, helper, false, false, true, false, &bestCost);
		if (best.empty() || best.back() != to)
		{
			if (mine.unreachable < 20)
			{
				const auto start = std::chrono::steady_clock::now();
				battle->findShortestPath(from, to, helper, false, false, true,
				                         map.size.x * map.size.y * map.size.z, true);
				mine.unreachableWorst =
				    std::max(mine.unreachableWorst, std::chrono::duration<double, std::milli>(
				                                        std::chrono::steady_clock::now() - start)
				                                        .count());
				mine.unreachable++;
			}
			continue;
		}
		mine.pairs++;
		// As BattleUnitMission::setPathTo asks for it
		float cost = 0.0f;
		const auto before = std::chrono::steady_clock::now();
		auto path =
		    battle->findShortestPath(from, to, helper, false, false, true,
		                             map.size.x * map.size.y * map.size.z, true, false, &cost);
		const double ms =
		    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - before)
		        .count();
		mine.total += ms;
		mine.worst = std::max(mine.worst, ms);
		const bool missed = path.empty() || path.back() != to;
		const bool longer = !missed && cost > bestCost * 1.5f + 8.0f;
		mine.missed += missed ? 1 : 0;
		mine.longer += longer ? 1 : 0;
		if ((missed || longer) && printed < 3)
		{
			printed++;
			printf("    %s (%d,%d,%d)->(%d,%d,%d): best %d tiles cost %.0f, game %d tiles cost "
			       "%.0f\n",
			       missed ? "missed" : "longer", from.x, from.y, from.z, to.x, to.y, to.z,
			       (int)best.size(), bestCost, (int)path.size(), cost);
		}
	}
	printf("%s (%s): %d pairs, %d missed, %d much longer\n", building->name.c_str(),
	       building->battle_map.id.c_str(), mine.pairs, mine.missed, mine.longer);
	totals.pairs += mine.pairs;
	totals.missed += mine.missed;
	totals.longer += mine.longer;
	totals.total += mine.total;
	totals.worst = std::max(totals.worst, mine.worst);
	totals.unreachable += mine.unreachable;
	totals.unreachableWorst = std::max(totals.unreachableWorst, mine.unreachableWorst);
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

	// One building for each battle map
	std::vector<UString> buildings;
	{
		auto state = loadState();
		if (!state)
		{
			LogError("Failed to load the game");
			return EXIT_FAILURE;
		}
		std::set<UString> maps;
		for (auto &b : state->buildings)
		{
			if (b.second->battle_map && !b.second->base && b.second->owner != state->getPlayer() &&
			    maps.insert(b.second->battle_map.id).second)
			{
				buildings.push_back(b.first);
			}
		}
	}

	Totals totals;
	std::set<UString> mapsSeen;
	const int wanted = envInt("BUILDINGS", 8);
	for (auto &b : buildings)
	{
		if ((int)mapsSeen.size() >= wanted)
		{
			break;
		}
		runBuilding(b, totals, mapsSeen);
		fflush(stdout);
	}
	printf("TOTAL: %d maps, %d pairs, %d missed, %d much longer\n", (int)mapsSeen.size(),
	       totals.pairs, totals.missed, totals.longer);
	printf("TIME: %.2f ms a route, worst %.1f ms\n",
	       totals.pairs ? totals.total / totals.pairs : 0.0, totals.worst);
	printf("UNREACHABLE: %d targets, worst %.1f ms\n", totals.unreachable, totals.unreachableWorst);
	return totals.pairs > 0 && totals.missed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
