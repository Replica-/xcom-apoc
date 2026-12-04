// Checks rules that were changed to match the original X-COM: Apocalypse:
// - agents train once a day, not hourly (#613)
// - training points: 2 x min(10, 10 x capacity / trainees) a half hour, 160 buy a roll at
//   midnight (UFO2P.EXE 0x6bec0, 0x6c020)
// - injured agents don't train, and don't count towards a facility's load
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
#include <vector>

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
	agent->trainingPhysicalPoints = 0;

	// Hourly updates and half-hourly points never train
	auto before = agent->current_stats;
	for (int hour = 0; hour < 24; hour++)
	{
		agent->updateHourly(state);
		Agent::updateTrainingPoints(state);
		Agent::updateTrainingPoints(state);
	}
	check(sameStats(before, agent->current_stats),
	      "a day of hourly updates doesn't change any stat");
	check(agent->trainingPhysicalPoints >= 160, "a day of training earns a roll's 160 points");

	// Each midnight is one roll: every stat rises by at most one step
	for (int day = 0; day < 30; day++)
	{
		auto prev = agent->current_stats;
		for (int halfHour = 0; halfHour < 48; halfHour++)
		{
			Agent::updateTrainingPoints(state);
		}
		agent->updateDaily(state);
		if (agent->trainingPhysicalPoints != 0)
		{
			check(false, "midnight spends the training points");
			return;
		}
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
	agent->trainingPhysicalPoints = 0;
	auto before = agent->current_stats;
	for (int day = 0; day < 30; day++)
	{
		for (int halfHour = 0; halfHour < 48; halfHour++)
		{
			Agent::updateTrainingPoints(state);
		}
		agent->updateDaily(state);
	}
	check(agent->trainingPhysicalPoints == 0, "an injured agent earns no training points");
	check(sameStats(before, agent->current_stats), "30 days of training change nothing");
	agent->modified_stats.health = agent->current_stats.health;
}

void testOverCapacity(GameState &state)
{
	std::cout << "Case: over-capacity training\n";
	auto agent = findTrainableSoldierAtHome(state);
	if (!agent)
	{
		check(false, "found a trainable soldier at their home base");
		return;
	}
	auto base = agent->getBaseIfAtHome();
	int capacity = base->getCapacityTotal(FacilityType::Capacity::Training);
	if (capacity == 0)
	{
		std::cout << "  SKIP: starting base has no training area\n";
		return;
	}
	// Everyone else at the base stops training
	for (auto &a : state.agents)
	{
		a.second->trainingAssignment = TrainingAssignment::None;
	}

	// Fill the training area to `count` trainees and return the points one of them earns in a
	// half hour
	std::vector<StateRef<Agent>> extra;
	auto pointsWith = [&](int count)
	{
		while ((int)extra.size() + 1 < count)
		{
			// Same type as the agent, so they can train (androids can't)
			auto a = state.agent_generator.createAgent(state, state.getPlayer(), agent->type);
			a->homeBuilding = agent->homeBuilding;
			a->currentBuilding = agent->homeBuilding;
			a->modified_stats.health = a->current_stats.health;
			extra.push_back(a);
		}
		for (int i = 0; i < (int)extra.size(); i++)
		{
			extra[i]->trainingAssignment =
			    i + 1 < count ? TrainingAssignment::Physical : TrainingAssignment::None;
		}
		agent->trainingAssignment = TrainingAssignment::Physical;
		agent->trainingPhysicalPoints = 0;
		Agent::updateTrainingPoints(state);
		return agent->trainingPhysicalPoints;
	};

	check(pointsWith(capacity) == 20, "at capacity, a half hour earns 2 x 10 points");
	check(pointsWith(capacity * 2) == 10, "at double capacity, it earns 2 x 5 points");
	check(pointsWith(capacity * 5) == 4, "at five times capacity, it earns 2 x 2 points");
	check(pointsWith(capacity * 6) == 2, "at six times capacity, it earns 2 x 1 point");

	// A wounded trainee doesn't count towards the facility's load
	pointsWith(capacity * 2);
	for (auto &a : extra)
	{
		a->modified_stats.health = a->current_stats.health - 1;
	}
	agent->trainingPhysicalPoints = 0;
	Agent::updateTrainingPoints(state);
	check(agent->trainingPhysicalPoints == 20, "wounded trainees don't count towards capacity");

	// 160 points buy one roll at midnight: 8 half hours at capacity, 5 days at six times capacity
	agent->trainingPhysicalPoints = 159;
	agent->updateDaily(state);
	check(agent->trainingPhysicalPoints == 159, "159 points don't buy a roll");
	agent->trainingPhysicalPoints = 960;
	agent->updateDaily(state);
	check(agent->trainingPhysicalPoints == 0, "midnight spends all the points on one roll");

	for (auto &a : extra)
	{
		a->trainingAssignment = TrainingAssignment::None;
		a->modified_stats.health = a->current_stats.health;
	}
	agent->trainingAssignment = TrainingAssignment::None;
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
	testOverCapacity(*state);
	testCaps(*state);
	testVehicleNumbering(*state);

	std::cout << (failures == 0 ? "ALL CHECKS PASSED\n" : "SOME CHECKS FAILED\n");
	return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
