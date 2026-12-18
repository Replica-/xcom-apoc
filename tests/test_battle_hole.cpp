// Checks that nothing falls out of the bottom of a battle map (#782: a body and its kit fell into
// a hole made by an explosion and the battle crashed). On real building maps it blows up the
// ground of level 0 at many places, drops an item on each hole and a dead unit's body above it,
// and runs the battle until they settle. Needs the fully extracted game data, so it is run by
// hand:
//   BUILDINGS=n HOLES=n TICKS=ticks-in-an-update ./build/bin/test_battle_hole <common> <gamestate>
//   \
//       --Framework.CD=data/cd.iso --Framework.Data=data
// Fails if a map's ground part has no destroyed-ground part to become, if an item ends below the
// floor or outside the map, or if the log reports anything falling off the end of the world.
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battleitem.h"
#include "game/state/battle/battlemappart.h"
#include "game/state/battle/battleunit.h"
#include "game/state/city/building.h"
#include "game/state/city/vehicle.h"
#include "game/state/gamestate.h"
#include "game/state/rules/agenttype.h"
#include "game/state/rules/battle/battlemap.h"
#include "game/state/shared/aequipment.h"
#include "game/state/shared/agent.h"
#include "game/state/tilemap/tilemap.h"
#include "game/state/tilemap/tileobject_battlemappart.h"
#include "game/state/tilemap/tileobject_battleunit.h"
#include <algorithm>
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

bool startBattle(const UString &buildingId, sp<GameState> &state)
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
	Battle::enterBattle(*state);
	return true;
}

int failures = 0;
void check(bool ok, const char *what)
{
	if (!ok)
	{
		failures++;
		printf("FAIL: %s\n", what);
	}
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

	const int maxBuildings = envInt("BUILDINGS", 6);
	const int holesPerMap = envInt("HOLES", 12);
	const unsigned ticksAnUpdate = std::max(1, envInt("TICKS", 1));

	std::vector<UString> buildings;
	std::set<UString> maps;
	{
		auto state = loadState();
		if (!state)
		{
			return EXIT_FAILURE;
		}
		for (auto &b : state->buildings)
		{
			if (b.second->battle_map && !b.second->base && b.second->owner != state->getPlayer() &&
			    maps.insert(b.second->battle_map.id).second)
			{
				buildings.push_back(b.first);
			}
		}
	}

	int tried = 0, holes = 0, noDestroyed = 0, escaped = 0;
	for (auto &id : buildings)
	{
		if (tried++ >= maxBuildings)
		{
			break;
		}
		sp<GameState> state;
		if (!startBattle(id, state))
		{
			printf("%s: no battle\n", id.c_str());
			continue;
		}
		auto battle = state->current_battle;
		auto &map = *battle->map;

		// The ground parts of level 0
		std::vector<sp<BattleMapPart>> grounds;
		for (int y = 0; y < map.size.y; y++)
		{
			for (int x = 0; x < map.size.x; x++)
			{
				for (auto &o : map.getTile(x, y, 0)->ownedObjects)
				{
					if (o->getType() == TileObject::Type::Ground)
					{
						grounds.push_back(
						    std::static_pointer_cast<TileObjectBattleMapPart>(o)->getOwner());
					}
				}
			}
		}
		int made = 0, missingHere = 0;
		std::vector<Vec2<float>> holeSpots;
		const size_t step = std::max<size_t>(1, grounds.size() / holesPerMap);
		for (size_t i = 0; i < grounds.size() && made < holesPerMap; i += step)
		{
			auto ground = grounds[i];
			if (!ground->type->destroyed_ground_tile)
			{
				missingHere++;
				continue;
			}
			const Vec3<float> at = ground->getPosition();
			ground->die(*state, true);
			if (getenv("DEBUG") && made < 2)
			{
				for (int z = 0; z < std::min(3, map.size.z); z++)
				{
					for (auto &o : map.getTile((int)at.x, (int)at.y, z)->ownedObjects)
					{
						if (o->getType() == TileObject::Type::Ground ||
						    o->getType() == TileObject::Type::Feature)
						{
							auto mp =
							    std::static_pointer_cast<TileObjectBattleMapPart>(o)->getOwner();
							printf(
							    "hole %d,%d z%d: type %d part %s alive %d damaged %d falling %d\n",
							    (int)at.x, (int)at.y, z, (int)o->getType(), mp->type.id.c_str(),
							    (int)mp->isAlive(), (int)mp->damaged, (int)mp->falling);
						}
					}
				}
			}
			// An item dropped from one level up, and one a bit higher still
			for (float h : {1.5f, 2.5f})
			{
				if (at.z + h >= map.size.z)
				{
					continue;
				}
				for (auto &t : state->agent_equipment)
				{
					if (t.second->type == AEquipmentType::Type::Grenade)
					{
						auto e = mksp<AEquipment>();
						e->type = {state.get(), t.first};
						auto item =
						    battle->placeItem(*state, e, {at.x + 0.5f, at.y + 0.5f, at.z + h});
						if (item)
						{
							item->collapse();
						}
						break;
					}
				}
			}
			holeSpots.push_back({at.x + 0.5f, at.y + 0.5f});
			made++;
			holes++;
		}
		if (missingHere)
		{
			noDestroyed += missingHere;
			printf("%s: %d ground parts of level 0 have no destroyed-ground part\n", id.c_str(),
			       missingHere);
		}
		// Units, some of them dead, dropped from the top of the map into the holes
		std::vector<sp<BattleUnit>> dropped;
		{
			size_t next = 0;
			for (auto &u : battle->units)
			{
				if (next >= holeSpots.size() || u.second->isLarge())
				{
					continue;
				}
				auto &spot = holeSpots[next];
				u.second->setPosition(*state, {spot.x, spot.y, map.size.z - 0.5f}, true);
				if (next % 2 == 1)
				{
					u.second->die(*state);
				}
				u.second->startFalling(*state);
				dropped.push_back(u.second);
				next++;
			}
		}
		// Let everything fall and settle
		for (int i = 0; i < 30 * (int)TICKS_PER_SECOND / ticksAnUpdate; i++)
		{
			battle->update(*state, ticksAnUpdate);
		}
		int bad = 0;
		for (auto &i : battle->items)
		{
			auto p = i->getPosition();
			if (p.z < 0 || p.x < 0 || p.y < 0 || p.x >= map.size.x || p.y >= map.size.y ||
			    p.z >= map.size.z)
			{
				bad++;
			}
		}
		for (auto &u : dropped)
		{
			auto p = u->getPosition();
			if (p.z < 0 || p.x < 0 || p.y < 0 || p.x >= map.size.x || p.y >= map.size.y ||
			    p.z >= map.size.z)
			{
				bad++;
			}
		}
		escaped += bad;
		printf("%s: %d holes, %d items, %d units dropped, %d outside the map\n", id.c_str(), made,
		       (int)battle->items.size(), (int)dropped.size(), bad);
	}
	printf("TOTAL: %d maps, %d holes, %d ground parts without a destroyed-ground part, %d items "
	       "outside the map\n",
	       tried, holes, noDestroyed, escaped);
	check(noDestroyed == 0, "every level 0 ground part can become a destroyed-ground part");
	check(escaped == 0, "no item or unit left the map");
	if (failures)
	{
		return EXIT_FAILURE;
	}
	printf("ALL CHECKS PASSED\n");
	return EXIT_SUCCESS;
}
