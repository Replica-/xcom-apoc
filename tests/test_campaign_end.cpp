// The end of the game, from the first visit to the alien dimension to the victory: each alien
// building is researched, raided and its objective destroyed in turn. Needs the full game data,
// so it is run by hand: test_campaign_end <common gamestate> <gamestate>
#include "framework/configfile.h"
#include "framework/framework.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battlemappart.h"
#include "game/state/battle/battleunit.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/research.h"
#include "game/state/city/vehicle.h"
#include "game/state/gameevent.h"
#include "game/state/gamestate.h"
#include "game/state/rules/agenttype.h"
#include "game/state/rules/battle/battlemapparttype.h"
#include "game/state/rules/battle/damage.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include "game/state/tilemap/tileobject_battleunit.h"
#include "game/state/tilemap/tileobject_shadow.h"
#include <cstdio>
#include <list>

using namespace OpenApoc;

namespace
{
int failures = 0;
bool check(bool ok, const UString &what)
{
	printf("  %s: %s\n", ok ? "PASS" : "FAIL", what.c_str());
	if (!ok)
	{
		failures++;
	}
	return ok;
}

StateRef<ResearchTopic> topic(GameState &state, const UString &id)
{
	return {&state, id};
}

// Whether a lab could start on the topic now
bool open(GameState &state, const StateRef<ResearchTopic> &t)
{
	return t->dependencies.satisfied({&state, state.player_bases.begin()->first});
}

// Researches a topic and whatever it needs first, each only once it is open. A hidden topic
// stands for something that happens in the game and can't be researched
bool research(GameState &state, StateRef<ResearchTopic> t)
{
	if (t->isComplete())
	{
		return true;
	}
	if (t->hidden)
	{
		printf("    still waiting for %s\n", t.id.c_str());
		return false;
	}
	for (auto &group : t->dependencies.research)
	{
		for (auto &d : group.topics)
		{
			if (!research(state, {&state, d.id}))
			{
				return false;
			}
		}
	}
	if (!open(state, t))
	{
		printf("    %s isn't open\n", t.id.c_str());
		return false;
	}
	t->forceComplete();
	return true;
}

// A craft that can pass the dimension gates, from shooting down and recovering the UFOs whose
// parts it takes
void checkCraft(GameState &state)
{
	printf("== a craft for the alien dimension\n");
	auto craft = topic(state, "RESEARCH_BIO-TRANSPORT");
	check(!open(state, craft), "it can't be researched at the start");
	for (auto &id : {"VEHICLETYPE_ALIEN_TRANSPORTER", "VEHICLETYPE_ALIEN_FAST_ATTACK_SHIP"})
	{
		// What recovering one unlocks (Battle::exitBattle)
		for (auto &u : state.vehicle_types[id]->researchUnlock)
		{
			u->forceComplete();
		}
	}
	check(research(state, craft), "after recovering two kinds of UFO its research can be done");
	check(open(state, topic(state, "MANUFACTURE_BIO-TRANSPORT")), "it can then be built");
	check(state.vehicle_types["VEHICLETYPE_BIOTRANS"]->canEnterDimensionGate,
	      "and passes the dimension gates");
}

bool raid(GameState &state, StateRef<Building> building)
{
	std::list<StateRef<Agent>> agents;
	for (auto &a : state.agents)
	{
		if (a.second->type->role == AgentType::Role::Soldier &&
		    a.second->owner == state.getPlayer())
		{
			agents.emplace_back(&state, a.first);
		}
	}
	StateRef<Vehicle> craft;
	for (auto &v : state.vehicles)
	{
		if (v.second->owner == state.getPlayer())
		{
			craft = {&state, v.first};
			break;
		}
	}
	Battle::beginBattle(state, false, building->owner, agents, nullptr, nullptr, nullptr, craft,
	                    building);
	if (!check(!!state.current_battle, "a raid starts"))
	{
		return false;
	}
	auto battle = state.current_battle;
	check(battle->isAlienBuildingObjective(), "it is a raid on an alien building");
	battle->setMode(Battle::Mode::RealTime);
	Battle::enterBattle(state);
	int closed = 0;
	for (int side = 1; side <= 8; side *= 2)
	{
		closed += (battle->closedEntranceSides & side) ? 1 : 0;
	}
	// The 2x2 main chamber sits in a corner of the 3x3 map
	check(closed == (building->victory ? 0 : 2),
	      format("{0} of the map's sides are closed to X-COM", closed));
	const auto unitsBefore = battle->units.size();
	battle->spawnReinforcements(state);
	check(battle->reinforcementsInterval > 0 && battle->units.size() == unitsBefore + 1,
	      format("one alien arrives as reinforcement, every {0} seconds",
	             battle->reinforcementsInterval / TICKS_PER_SECOND));
	// The defenders are taken off, so that only the objective is left to do. The Spawning
	// Chamber's objective is units (the Queenspawn and its eggs), which are killed below
	std::list<sp<BattleUnit>> objectiveUnits;
	for (auto &u : battle->units)
	{
		auto &unit = u.second;
		if (unit->owner == state.getPlayer())
		{
			continue;
		}
		if (unit->agent->type->missionObjective)
		{
			objectiveUnits.push_back(unit);
			continue;
		}
		unit->retreated = true;
		if (unit->shadowObject)
		{
			unit->shadowObject->removeFromMap();
		}
		if (unit->tileObject)
		{
			unit->tileObject->removeFromMap();
		}
	}

	// The objective is destroyed by damage, with the strongest explosive there is, so that a part
	// no weapon can hurt shows up
	StateRef<DamageType> explosive;
	int power = 0;
	for (auto &e : state.agent_equipment)
	{
		auto &t = *e.second;
		if (t.damage_type && t.damage_type->explosive && t.damage > power &&
		    t.manufacturer != state.getAliens())
		{
			power = t.damage;
			explosive = t.damage_type;
		}
	}
	int parts = 0, standing = 0;
	for (auto &mp : battle->map_parts)
	{
		if (mp->type->missionObjective && !mp->destroyed)
		{
			parts++;
		}
	}
	check(parts > 0 || !objectiveUnits.empty(),
	      format("the map has its objective ({0} parts, {1} units)", parts,
	             (int)objectiveUnits.size()));
	check(battle->getOutcome(state) == 0, "the objective keeps the battle going");
	for (auto &unit : objectiveUnits)
	{
		unit->agent->modified_stats.health = 0;
	}
	for (auto &mp : battle->map_parts)
	{
		if (mp->type->missionObjective && !mp->destroyed)
		{
			mp->applyDamage(state, power, explosive);
		}
	}
	for (int i = 0; i < 30 * 10; i++)
	{
		state.update(TICKS_PER_SECOND / 10);
		if (battle->buildingDisabled)
		{
			break;
		}
	}
	for (auto &mp : battle->map_parts)
	{
		if (mp->type->missionObjective && !mp->destroyed && mp->tileObject && !mp->falling)
		{
			if (standing++ == 0)
			{
				printf("    still standing: %s, constitution %d, against %d\n",
				       mp->type.id.c_str(), mp->type->constitution, power);
			}
		}
	}
	check(standing == 0,
	      format("explosives of power {0} destroy it ({1} left)", power, standing));
	// Reinforcements that arrived meanwhile have to go as well
	int reinforcements = 0;
	for (auto &u : battle->units)
	{
		auto &unit = u.second;
		if (unit->owner != state.getPlayer() && !unit->retreated && !unit->isDead())
		{
			reinforcements++;
			unit->retreated = true;
			if (unit->shadowObject)
			{
				unit->shadowObject->removeFromMap();
			}
			if (unit->tileObject)
			{
				unit->tileObject->removeFromMap();
			}
		}
	}
	if (reinforcements)
	{
		printf("    %d reinforcements had arrived\n", reinforcements);
	}
	battle->checkMissionEnd(state, false);
	const bool won = check(battle->playerWon && battle->missionEndTimer > 0, "the raid is won");
	if (!won)
	{
		printf("    outcome %d, objective gone %d, won %d, timer %u\n", battle->getOutcome(state),
		       (int)battle->tryDisableBuilding(), (int)battle->playerWon,
		       (unsigned)battle->missionEndTimer);
		for (auto &u : battle->units)
		{
			auto &unit = u.second;
			if (!unit->isDead() && (unit->owner != state.getPlayer()) && !unit->retreated)
			{
				printf("    up: %s %s\n", u.first.c_str(), unit->agent->type.id.c_str());
			}
		}
	}
	Battle::finishBattle(state);
	Battle::exitBattle(state);
	return won;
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

	auto state = mksp<GameState>();
	if (!state->loadGame(config().getString("common")) ||
	    !state->loadGame(config().getString("gamestate")))
	{
		return EXIT_FAILURE;
	}
	state->rng.seed(424242ULL);
	state->startGame();
	state->initState();
	state->fillPlayerStartingProperty();
	state->fillOrgStartingProperty();
	StateRef<City> alienCity{state.get(), "CITYMAP_ALIEN"};
	checkCraft(*state);

	auto dimension = topic(*state, "RESEARCH_THE_ALIEN_DIMENSION");
	auto first = topic(*state, "RESEARCH_ALIEN_BUILDING_0");
	check(!open(*state, dimension) && !open(*state, first),
	      "nothing about the alien dimension can be researched at the start");
	check(!Vehicle::nextAlienBuilding(*state, alienCity), "no alien building is known");
	// Going there for the first time
	auto humanCity = state->current_city;
	state->setCurrentCity(alienCity);
	state->setCurrentCity(humanCity);
	check(open(*state, dimension), "a visit opens the research on the alien dimension");
	dimension->forceComplete();

	UString last;
	for (int i = 0; i < 10; i++)
	{
		auto research = topic(*state, format("RESEARCH_ALIEN_BUILDING_{0}", i));
		printf("== building %d\n", i);
		if (!check(open(*state, research), "its research is open"))
		{
			break;
		}
		if (i < 9)
		{
			check(!open(*state, topic(*state, format("RESEARCH_ALIEN_BUILDING_{0}", i + 1))),
			      "the next one's isn't yet");
		}
		printf("    %d man hours\n", research->man_hours);
		research->forceComplete();
		auto building = Vehicle::nextAlienBuilding(*state, alienCity);
		if (!check(building && building->accessTopic == research, "craft head for it"))
		{
			break;
		}
		printf("    %s\n", building->name.c_str());
		last = building->function.id;
		state->eventFromBattle = GameEventType::MissionCompletedBuildingAlien;
		if (!raid(*state, building))
		{
			break;
		}
		const bool victory = state->eventFromBattle == GameEventType::GameWon;
		check(victory == (i == 9), i == 9 ? "the game is won" : "the game goes on");
	}
	check(last == "BUILDINGFUNCTION_DIMENSION_GATE_GENERATOR",
	      "the last building is the Dimension Gate Generator");
	printf("%d failures\n", failures);
	return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
