// Investigates #1351 in a real battle: UFO doors should open when a unit walks into them, like
// building doors. Starts a battle at each UFO, lists its doors and walks an X-COM agent to one.
// Needs the fully extracted game data, so it is run by hand:
//   ./build/bin/test_ufo_doors <common> <gamestate> \
//       --Framework.CD=data/cd.iso --Framework.Data=data
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battledoor.h"
#include "game/state/battle/battlemappart.h"
#include "game/state/battle/battleunit.h"
#include "game/state/battle/battleunitmission.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/rules/battle/battlemapsector.h"
#include "game/state/city/vehicle.h"
#include "game/state/gamestate.h"
#include "game/state/rules/agenttype.h"
#include "game/state/rules/battle/battlemap.h"
#include "game/state/rules/battle/battlemapparttype.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include "game/state/tilemap/tilemap.h"
#include "game/state/tilemap/tileobject_battleunit.h"
#include "game/state/tilemap/tileobject_shadow.h"
#include <cstdio>
#include <iostream>
#include <list>

using namespace OpenApoc;

namespace
{
int failures = 0;
void check(bool ok, const char *what)
{
	printf("  %s: %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok)
	{
		failures++;
	}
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

void runUfo(const UString &typeId)
{
	auto state = loadState();
	if (!state)
	{
		check(false, "loaded the game");
		return;
	}
	StateRef<VehicleType> type{state.get(), typeId};
	std::cout << "UFO " << typeId << "\n";
	auto ufo = state->current_city->placeVehicle(*state, type, state->getAliens(),
	                                             Vec3<float>{50.5f, 50.5f, 2.5f});
	StateRef<Vehicle> ufoRef{state.get(), ufo};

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
	Battle::beginBattle(*state, false, state->getAliens(), playerAgents, nullptr, playerCraft,
	                    ufoRef);
	if (!state->current_battle)
	{
		check(false, "the UFO battle starts");
		return;
	}
	auto battle = state->current_battle;
	Battle::enterBattle(*state);

	// Start positions (TACP.EXE 0xa3b60, 0xa4e70): every unit placed, no two on one tile, X-COM
	// facing the map's centre and the others facing away
	{
		std::map<Vec3<int>, int> onTile;
		int placed = 0, unplaced = 0, facingOk = 0;
		for (auto &u : battle->units)
		{
			auto unit = u.second;
			if (unit->position.x < 0)
			{
				unplaced++;
				continue;
			}
			placed++;
			onTile[(Vec3<int>)unit->position]++;
			const int dx = battle->size.x / 2 - (int)unit->position.x;
			const int dy = battle->size.y / 2 - (int)unit->position.y;
			const int dir = unit->owner == state->getPlayer()
			                    ? Battle::originalDirection(dx, dy)
			                    : Battle::originalDirection(-dx, -dy);
			static const Vec2<int> DIRS[8] = {{0, -1}, {1, -1}, {1, 0},  {1, 1},
			                                  {0, 1},  {-1, 1}, {-1, 0}, {-1, -1}};
			if (unit->facing == DIRS[dir] || !unit->agent->isFacingAllowed(DIRS[dir]))
			{
				facingOk++;
			}
		}
		int shared = 0;
		for (auto &t : onTile)
		{
			if (t.second > 1)
			{
				shared++;
			}
		}
		printf("    %d units placed, %d not, %d tiles shared, %d facing as the original\n", placed,
		       unplaced, shared, facingOk);
		check(unplaced == 0 && shared == 0, "every unit starts on a tile of its own");
		check(facingOk == placed, "units face toward or away from the centre");
	}

	// Count door parts on the map, and how many are linked to a door
	int doorParts = 0, linkedParts = 0, openable = 0;
	for (auto &mp : battle->map_parts)
	{
		if (mp->type->door)
		{
			doorParts++;
			if (mp->door)
			{
				linkedParts++;
			}
			if (mp->type->alternative_map_part)
			{
				openable++;
			}
		}
	}
	printf("    %d door parts, %d linked to a door, %d with an open state; %d doors\n", doorParts,
	       linkedParts, openable, (int)battle->doors.size());
	if (doorParts == 0)
	{
		return;
	}
	check(linkedParts == doorParts, "every door part belongs to a door");
	check(openable == doorParts, "every door part has an open state");

	// Take the aliens out of the picture, and off the map so they don't hold doors open
	for (auto &u : battle->units)
	{
		if (u.second->owner != state->getPlayer())
		{
			u.second->retreated = true;
			if (u.second->shadowObject)
			{
				u.second->shadowObject->removeFromMap();
			}
			if (u.second->tileObject)
			{
				u.second->tileObject->removeFromMap();
			}
		}
	}
	// Every door starts closed
	for (auto &d : battle->doors)
	{
		check(!d.second->open, "the door starts closed");
	}
	sp<BattleUnit> walker;
	for (auto &u : battle->units)
	{
		if (u.second->owner == state->getPlayer() && !u.second->retreated)
		{
			walker = u.second;
			break;
		}
	}
	if (!walker)
	{
		check(false, "an X-COM unit to walk");
		return;
	}

	// Walk to each door in turn until one is reached
	for (auto &d : battle->doors)
	{
		auto door = d.second;
		sp<BattleMapPart> part;
		for (auto &w : door->mapParts)
		{
			part = w.lock();
			if (part)
			{
				break;
			}
		}
		if (!part)
		{
			continue;
		}
		Vec3<int> doorTile = (Vec3<int>)part->position;
		printf("    door %s at %d,%d,%d (%s wall), part %s\n", d.first.c_str(), doorTile.x,
		       doorTile.y, doorTile.z, door->right ? "right" : "left", part->type.id.c_str());
		// Put the unit two tiles from the door, then walk it through
		Vec3<int> step = door->right ? Vec3<int>{0, 1, 0} : Vec3<int>{1, 0, 0};
		Vec3<int> before = doorTile - step;
		Vec3<int> start = doorTile + step * 2;
		walker->setPosition(*state, battle->map->getTile(start)->getRestingPosition(), true);
		walker->resetGoal();
		battle->update(*state, TICKS_PER_SECOND);
		walker->setMission(*state, BattleUnitMission::gotoLocation(*walker, before));
		bool opened = false;
		for (int i = 0; i < 20 * 4; i++)
		{
			battle->update(*state, TICKS_PER_SECOND / 4);
			opened = opened || door->open;
			if (i % 8 == 0)
			{
				printf("    %.1fs: unit %.2f,%.2f,%.2f door open %d anim %d\n", i / 4.0f,
				       walker->position.x, walker->position.y, walker->position.z, (int)door->open,
				       door->animationTicksRemaining);
			}
		}
		check(opened, "the door opens when a unit walks through it");

		// Walk on, away from the door: it closes behind the unit
		Vec3<int> further = before - (door->right ? Vec3<int>{0, 2, 0} : Vec3<int>{2, 0, 0});
		walker->setMission(*state, BattleUnitMission::gotoLocation(*walker, further));
		bool closed = false;
		for (int i = 0; i < 20 * 4 && !closed; i++)
		{
			battle->update(*state, TICKS_PER_SECOND / 4);
			closed = !door->open && door->animationTicksRemaining == 0;
		}
		printf("    walker at %.2f,%.2f,%.2f (wanted %d,%d,%d)\n", walker->position.x,
		       walker->position.y, walker->position.z, further.x, further.y, further.z);
		check(closed, "the door closes again once the unit has gone");
		break;
	}
}
// The Spawning Chamber (TACP.EXE 0xa4e20): the Queenspawn starts in a priority-4 civilian block
// and the eggs in priority-1 civilian blocks
void runSpawningChamber()
{
	auto state = loadState();
	if (!state)
	{
		check(false, "loaded the game");
		return;
	}
	StateRef<Building> chamber;
	for (auto &c : state->cities)
	{
		for (auto &b : c.second->buildings)
		{
			if (b->function && b->function.id == "BUILDINGFUNCTION_SPAWNING_CHAMBER")
			{
				chamber = b;
				break;
			}
		}
		if (chamber)
		{
			break;
		}
	}
	std::cout << "Spawning Chamber " << (chamber ? chamber.id : UString("(none)")) << "\n";
	if (!chamber)
	{
		check(false, "a Spawning Chamber in the game");
		return;
	}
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
	std::map<StateRef<AgentType>, int> aliens = {
	    {{state.get(), "AGENTTYPE_QUEENSPAWN"}, 1},
	    {{state.get(), "AGENTTYPE_MULTIWORM_EGG"}, 8},
	    {{state.get(), "AGENTTYPE_MULTIWORM"}, 4}};
	const int guards = 0, civilians = 0;
	Battle::beginBattle(*state, false, state->getAliens(), playerAgents, &aliens, &guards,
	                    &civilians, playerCraft, chamber);
	if (!state->current_battle)
	{
		check(false, "the Spawning Chamber battle starts");
		return;
	}
	auto battle = state->current_battle;
	Battle::enterBattle(*state);
	auto inBlock = [&](const sp<BattleUnit> &u, int priority)
	{
		const Vec3<int> pos = (Vec3<int>)u->position;
		for (auto &lb : battle->losBlocks)
		{
			if (lb->spawn_type == SpawnType::Civilian && lb->spawn_priority == priority &&
			    pos.x >= lb->start.x && pos.x < lb->end.x && pos.y >= lb->start.y &&
			    pos.y < lb->end.y && pos.z >= lb->start.z && pos.z < lb->end.z)
			{
				return true;
			}
		}
		return false;
	};
	int queens = 0, queensOk = 0, eggs = 0, eggsOk = 0, leftOut = 0;
	std::map<Vec3<int>, int> onTile;
	for (auto &p : battle->units)
	{
		auto u = p.second;
		if (u->retreated)
		{
			leftOut++;
			continue;
		}
		onTile[(Vec3<int>)u->position]++;
		if (u->agent->type.id == "AGENTTYPE_QUEENSPAWN")
		{
			queens++;
			queensOk += inBlock(u, 4) ? 1 : 0;
			printf("    Queenspawn at %.1f,%.1f,%.1f\n", u->position.x, u->position.y,
			       u->position.z);
		}
		else if (u->agent->type.id == "AGENTTYPE_MULTIWORM_EGG")
		{
			eggs++;
			eggsOk += inBlock(u, 1) ? 1 : 0;
		}
	}
	int shared = 0;
	for (auto &t : onTile)
	{
		shared += t.second > 1 ? 1 : 0;
	}
	printf("    %d Queenspawn (%d in a priority-4 block), %d eggs (%d in priority-1 blocks), %d "
	       "left out, %d tiles shared\n",
	       queens, queensOk, eggs, eggsOk, leftOut, shared);
	check(queens == 1 && queensOk == 1, "the Queenspawn starts in a priority-4 civilian block");
	check(eggs > 0 && eggsOk == eggs, "the eggs start in priority-1 civilian blocks");
	check(shared == 0, "no two units start on one tile");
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

	std::vector<UString> ufoTypes;
	{
		auto state = loadState();
		if (!state)
		{
			LogError("Failed to load gamestate");
			return EXIT_FAILURE;
		}
		for (auto &t : state->vehicle_types)
		{
			if (t.second->battle_map)
			{
				ufoTypes.push_back(t.first);
			}
		}
	}
	for (auto &t : ufoTypes)
	{
		// UFO_TYPE=VEHICLETYPE_... runs just that UFO
		const char *only = getenv("UFO_TYPE");
		if (only && t != only)
		{
			continue;
		}
		runUfo(t);
	}
	if (!getenv("UFO_TYPE"))
	{
		runSpawningChamber();
	}

	printf(failures == 0 ? "ALL CHECKS PASSED\n" : "SOME CHECKS FAILED\n");
	return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
