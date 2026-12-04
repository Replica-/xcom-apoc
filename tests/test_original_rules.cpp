// Checks rules that were changed to match the original X-COM: Apocalypse:
// - agents train once a day, not hourly (#613)
// - injured agents don't train
// - trained accuracy stops at 96 and psi stats at their hard caps
// - X-COM's vehicles are numbered per type, separately from other organisations (#1404)

#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/vehicle.h"
#include "game/state/gamestate.h"
#include "game/state/rules/city/facilitytype.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include <iostream>

using namespace OpenApoc;

namespace
{

int failures = 0;

void check(bool cond, const std::string &what)
{
	std::cout << (cond ? "  PASS: " : "  FAIL: ") << what << "\n";
	if (!cond)
	{
		failures++;
	}
}

// A soldier who can train and is at their home base
StateRef<Agent> findTrainableSoldierAtHome(GameState &state)
{
	for (auto &a : state.agents)
	{
		auto &agent = a.second;
		if (agent->owner == state.getPlayer() && agent->type->role == AgentType::Role::Soldier &&
		    agent->type->canTrain && agent->getBaseIfAtHome())
		{
			return {&state, a.first};
		}
	}
	return {};
}

bool sameStats(const AgentStats &a, const AgentStats &b)
{
	return a.health == b.health && a.accuracy == b.accuracy && a.reactions == b.reactions &&
	       a.speed == b.speed && a.stamina == b.stamina && a.strength == b.strength &&
	       a.psi_energy == b.psi_energy && a.psi_attack == b.psi_attack &&
	       a.psi_defence == b.psi_defence;
}

void testTrainingDaily(GameState &state)
{
	std::cout << "Case: training happens once a day\n";
	auto agent = findTrainableSoldierAtHome(state);
	if (!agent)
	{
		check(false, "found a trainable soldier at their home base");
		return;
	}
	auto base = agent->getBaseIfAtHome();
	if (base->getCapacityTotal(FacilityType::Capacity::Training) == 0)
	{
		std::cout << "  SKIP: starting base has no training area\n";
		return;
	}
	agent->assignTraining(TrainingAssignment::Physical);
	agent->modified_stats.health = agent->current_stats.health;

	// Hourly updates never train
	auto before = agent->current_stats;
	for (int hour = 0; hour < 24; hour++)
	{
		agent->updateHourly(state);
	}
	check(sameStats(before, agent->current_stats), "24 hourly updates don't change any stat");

	// Each midnight is one roll: every stat rises by at most one step
	for (int day = 0; day < 30; day++)
	{
		auto prev = agent->current_stats;
		agent->updateDaily(state);
		auto &now = agent->current_stats;
		bool oneStep = now.health - prev.health <= 1 && now.accuracy - prev.accuracy <= 1 &&
		               now.reactions - prev.reactions <= 1 && now.speed - prev.speed <= 1 &&
		               now.strength - prev.strength <= 1 && now.stamina - prev.stamina <= 10;
		if (!oneStep)
		{
			check(false, "a single day raises each stat by at most one step");
			return;
		}
		agent->modified_stats.health = agent->current_stats.health;
	}
	check(true, "a single day raises each stat by at most one step (30 days)");
	check(!sameStats(before, agent->current_stats), "30 days of training improve something");
}

void testInjuredDontTrain(GameState &state)
{
	std::cout << "Case: injured agents don't train\n";
	auto agent = findTrainableSoldierAtHome(state);
	if (!agent)
	{
		check(false, "found a trainable soldier at their home base");
		return;
	}
	agent->assignTraining(TrainingAssignment::Physical);
	agent->modified_stats.health = std::max(1, agent->current_stats.health - 5);
	auto before = agent->current_stats;
	for (int day = 0; day < 30; day++)
	{
		agent->updateDaily(state);
	}
	check(sameStats(before, agent->current_stats), "30 days of training change nothing");
	agent->modified_stats.health = agent->current_stats.health;
}

void testCaps(GameState &state)
{
	std::cout << "Case: training caps\n";
	auto agent = findTrainableSoldierAtHome(state);
	if (!agent)
	{
		check(false, "found a trainable soldier");
		return;
	}
	agent->current_stats.accuracy = 96;
	agent->trainPhysical(state, TICKS_PER_DAY * 200);
	check(agent->current_stats.accuracy == 96, "accuracy never trains past 96");

	agent->initial_stats.psi_energy = 60;
	agent->initial_stats.psi_attack = 60;
	agent->initial_stats.psi_defence = 60;
	agent->current_stats.psi_energy = 99;
	agent->current_stats.psi_attack = 99;
	agent->current_stats.psi_defence = 98;
	agent->trainPsi(state, TICKS_PER_DAY * 200);
	check(agent->current_stats.psi_energy <= 100, "psi energy capped at 100");
	check(agent->current_stats.psi_attack <= 100, "psi attack capped at 100");
	check(agent->current_stats.psi_defence <= 99, "psi defence capped at 99");
}

void testVehicleNumbering(GameState &state)
{
	std::cout << "Case: X-COM vehicles are numbered separately\n";
	auto player = state.getPlayer();
	StateRef<Organisation> other;
	for (auto &o : state.organisations)
	{
		if (o.first != player.id && o.first != state.getAliens().id)
		{
			other = {&state, o.first};
			break;
		}
	}
	auto &city = state.current_city;
	auto type = StateRef<VehicleType>{&state, state.vehicle_types.begin()->first};

	auto first = city->createVehicle(state, type, player);
	for (int i = 0; i < 5; i++)
	{
		city->createVehicle(state, type, other);
	}
	auto second = city->createVehicle(state, type, player);

	auto numberOf = [](const UString &name)
	{
		auto pos = name.rfind(' ');
		return std::stoi(name.substr(pos + 1));
	};
	std::cout << "  first: \"" << first->name << "\", second: \"" << second->name << "\"\n";
	check(numberOf(second->name) == numberOf(first->name) + 1,
	      "the next X-COM vehicle of a type is numbered one higher, whatever other "
	      "organisations bought in between");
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
	auto common_name = config().getString("common");
	auto gamestate_name = config().getString("gamestate");
	if (common_name.empty() || gamestate_name.empty())
	{
		std::cerr << "Must provide common and gamestate\n";
		config().showHelp();
		return EXIT_FAILURE;
	}

	Framework fw("OpenApoc", false);

	auto state = mksp<GameState>();
	if (!state->loadGame(common_name) || !state->loadGame(gamestate_name))
	{
		LogError("Failed to load gamestate");
		return EXIT_FAILURE;
	}
	state->startGame();
	state->initState();
	state->fillPlayerStartingProperty();

	testTrainingDaily(*state);
	testInjuredDontTrain(*state);
	testCaps(*state);
	testVehicleNumbering(*state);

	std::cout << (failures == 0 ? "ALL CHECKS PASSED\n" : "SOME CHECKS FAILED\n");
	return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
