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
#include "game/state/battle/battle.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/economyinfo.h"
#include "game/state/city/facility.h"
#include "game/state/city/vehicle.h"
#include "game/state/gamestate.h"
#include "game/state/rules/city/facilitytype.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include <cmath>
#include <iostream>
#include <map>
#include <set>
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
		Agent::updateHalfHourly(state);
		Agent::updateHalfHourly(state);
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
			Agent::updateHalfHourly(state);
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
	agent->trainingPhysicalPoints = 0;
	auto before = agent->current_stats;
	for (int day = 0; day < 30; day++)
	{
		// Still wounded today (they heal at midnight)
		agent->modified_stats.health = std::max(1, agent->current_stats.health - 5);
		for (int halfHour = 0; halfHour < 48; halfHour++)
		{
			Agent::updateHalfHourly(state);
		}
		agent->updateDaily(state);
	}
	check(agent->trainingPhysicalPoints == 0, "an injured agent earns no training points");
	check(sameStats(before, agent->current_stats), "30 days of training change nothing");
	agent->modified_stats.health = agent->current_stats.health;
}

void testHealing(GameState &state)
{
	std::cout << "Case: healing at midnight\n";
	auto agent = findTrainableSoldierAtHome(state);
	if (!agent)
	{
		check(false, "found a soldier at their home base");
		return;
	}
	auto base = agent->getBaseIfAtHome();
	if (base->getCapacityTotal(FacilityType::Capacity::Medical) == 0)
	{
		std::cout << "  SKIP: starting base has no medical bay\n";
		return;
	}
	for (auto &a : state.agents)
	{
		a.second->modified_stats.health = a.second->current_stats.health;
		a.second->healingPoints = 0;
	}
	agent->trainingAssignment = TrainingAssignment::None;
	agent->recentlyFought = false;
	int wounded = std::max(1, agent->current_stats.health - 30);
	agent->modified_stats.health = wounded;

	for (int halfHour = 0; halfHour < 47; halfHour++)
	{
		Agent::updateHalfHourly(state);
	}
	check(agent->modified_stats.health == wounded, "nothing heals during the day");
	Agent::updateHalfHourly(state);
	check(agent->healingPoints == 960, "a day in a medical bay under capacity earns 960 points");
	agent->updateDaily(state);
	check(agent->modified_stats.health == std::min(agent->current_stats.health, wounded + 20),
	      "midnight heals 960 / 48 = 20 HP");
	check(agent->healingPoints == 0, "midnight spends the medical points");

	// An agent who fought today doesn't heal until the next day
	agent->modified_stats.health = wounded;
	agent->recentlyFought = true;
	Agent::updateHalfHourly(state);
	check(agent->healingPoints == 0, "an agent who fought today earns no medical points");
	agent->recentlyFought = false;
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
		Agent::updateHalfHourly(state);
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
	Agent::updateHalfHourly(state);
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

void testRecruits(GameState &state)
{
	std::cout << "Case: daily recruits\n";
	auto player = state.getPlayer();
	StateRef<Organisation> mutants = {&state, "ORG_MUTANT_ALLIANCE"};
	StateRef<Organisation> self = {&state, "ORG_S_E_L_F_"};

	// The starting staff are all human
	bool allHuman = true;
	for (auto &a : state.agents)
	{
		if (a.second->owner == player && a.second->type->role == AgentType::Role::Soldier &&
		    a.second->type->id != "AGENTTYPE_X-COM_AGENT_HUMAN")
		{
			allHuman = false;
		}
	}
	check(allHuman, "the starting soldiers are all human");

	// Average new recruits of each type a day, over `days` days
	auto averages = [&](int days)
	{
		std::map<UString, int> created;
		for (int day = 0; day < days; day++)
		{
			std::set<UString> before;
			for (auto &a : state.agents)
			{
				before.insert(a.first);
			}
			Organisation::updateLeavingApplicants(state);
			for (auto &o : state.organisations)
			{
				o.second->updateHirableAgents(state);
			}
			for (auto &a : state.agents)
			{
				if (!before.count(a.first))
				{
					created[a.second->type->id]++;
				}
			}
		}
		std::map<UString, float> result;
		for (auto &c : created)
		{
			result[c.first] = (float)c.second / days;
		}
		return result;
	};
	auto near = [](float value, float expected) { return std::abs(value - expected) < 0.2f; };

	mutants->current_relations[player] = 0;
	self->current_relations[player] = 30;
	auto a = averages(400);
	std::cout << "  per day: human " << a["AGENTTYPE_X-COM_AGENT_HUMAN"] << ", hybrid "
	          << a["AGENTTYPE_X-COM_AGENT_HYBRID"] << ", android "
	          << a["AGENTTYPE_X-COM_AGENT_ANDROID"] << ", biochemist "
	          << a["AGENTTYPE_X-COM_BIOCHEMIST"] << ", engineer " << a["AGENTTYPE_X-COM_MECHANIC"]
	          << ", physicist " << a["AGENTTYPE_X-COM_QUANTUM_PHYSICIST"] << "\n";
	check(near(a["AGENTTYPE_X-COM_AGENT_HUMAN"], 1.5f), "1.5 human soldiers a day");
	check(near(a["AGENTTYPE_X-COM_BIOCHEMIST"], 1.5f) &&
	          near(a["AGENTTYPE_X-COM_MECHANIC"], 1.5f) &&
	          near(a["AGENTTYPE_X-COM_QUANTUM_PHYSICIST"], 1.5f),
	      "1.5 scientists of each kind a day");
	check(near(a["AGENTTYPE_X-COM_AGENT_HYBRID"], 0.5f) &&
	          near(a["AGENTTYPE_X-COM_AGENT_ANDROID"], 0.5f),
	      "half a hybrid and half an android a day, whatever the (non-negative) relation");

	// Applicants leave at rand(0..n/3+1) a day, so the pool settles: about 2.5 soldiers arrive a
	// day, and a pool of about a dozen loses as many
	int soldierApplicants = 0;
	for (auto &ag : state.agents)
	{
		soldierApplicants += !ag.second->isDead() && ag.second->owner != player &&
		                     ag.second->type->role == AgentType::Role::Soldier &&
		                     ag.second->owner->hirableAgentTypes.count(ag.second->type);
	}
	std::cout << "  soldier applicants waiting: " << soldierApplicants << "\n";
	check(soldierApplicants > 3 && soldierApplicants < 40,
	      "the soldier applicant pool settles at a dozen or so");

	mutants->current_relations[player] = -1;
	a = averages(100);
	check(a["AGENTTYPE_X-COM_AGENT_HYBRID"] == 0.0f,
	      "no hybrids while the Mutant Alliance's relation is below 0");
	mutants->current_relations[player] = 0;
}

void testVehicleRepair(GameState &state)
{
	std::cout << "Case: vehicle repair bays\n";
	auto player = state.getPlayer();
	StateRef<Base> base;
	for (auto &b : state.player_bases)
	{
		if (b.second->getCapacityTotal(FacilityType::Capacity::Repair) > 0)
		{
			base = {&state, b.first};
			break;
		}
	}
	if (!base)
	{
		std::cout << "  SKIP: no base with a repair bay\n";
		return;
	}
	auto &city = base->building->city;
	int capacity = base->getCapacityTotal(FacilityType::Capacity::Repair);

	// Park `count` damaged vehicles at the base (and repair everything else there)
	std::vector<sp<Vehicle>> parked;
	auto type = StateRef<VehicleType>{&state, "VEHICLETYPE_HOVERBIKE"};
	auto park = [&](int count)
	{
		for (auto &v : base->building->currentVehicles)
		{
			auto veh = v;
			veh->health = veh->getMaxHealth();
		}
		while ((int)parked.size() < count)
		{
			auto v = city->placeVehicle(state, type, player, base->building);
			v->homeBuilding = base->building;
			parked.push_back(v);
		}
		for (int i = 0; i < (int)parked.size(); i++)
		{
			parked[i]->health = i < count ? 1 : parked[i]->getMaxHealth();
		}
	};

	park(1);
	city->repairVehicles(state);
	check(parked[0]->getHealth() == 1 + std::min(12, capacity),
	      "a lone damaged vehicle gains 12 an hour per bay, but never more than 12");

	int many = capacity + 1;
	park(many);
	city->repairVehicles(state);
	bool allRepaired = true;
	for (int i = 0; i < many; i++)
	{
		allRepaired = allRepaired && parked[i]->getHealth() == 1 + std::max(1, capacity / many);
	}
	check(allRepaired,
	      "more damaged vehicles than repair points: every one still gains at least 1");
}

void testAgentNames(GameState &state)
{
	std::cout << "Case: agent names\n";
	auto &gen = state.agent_generator;
	check(gen.nationality_second_names.size() == 6 && gen.nationality_first_names.size() == 6,
	      "the original's six nationalities of names are loaded");

	// Which nationality each name belongs to, and whether a first name is female
	std::map<UString, UString> surnameNation, firstNation;
	std::set<UString> femaleNames;
	for (auto &n : gen.nationality_second_names)
	{
		for (auto &s : n.second)
		{
			surnameNation[s] = n.first;
		}
	}
	for (auto &n : gen.nationality_first_names)
	{
		for (auto &g : n.second)
		{
			for (auto &f : g.second)
			{
				firstNation[f] = n.first;
				if (g.first == AgentType::Gender::Female)
				{
					femaleNames.insert(f);
				}
			}
		}
	}

	auto player = state.getPlayer();
	StateRef<AgentType> human = {&state, "AGENTTYPE_X-COM_AGENT_HUMAN"};
	StateRef<AgentType> android = {&state, "AGENTTYPE_X-COM_AGENT_ANDROID"};
	int known = 0, sameNation = 0, genderMatches = 0, androidFemaleNames = 0, total = 300;
	// Each agent is retired once checked: the original never has more than 180 agents, and hundreds
	// of living test agents would crowd out the same-nationality names through the redraws
	for (int i = 0; i < total; i++)
	{
		auto a = gen.createAgent(state, player, human);
		a->modified_stats.health = 0;
		auto space = a->name.find(' ');
		auto first = a->name.substr(0, space), last = a->name.substr(space + 1);
		if (firstNation.count(first) && surnameNation.count(last))
		{
			known++;
			sameNation += firstNation[first] == surnameNation[last];
			genderMatches +=
			    femaleNames.count(first) == (a->gender == AgentType::Gender::Female ? 1u : 0u);
		}
		auto b = gen.createAgent(state, player, android);
		b->modified_stats.health = 0;
		androidFemaleNames += femaleNames.count(b->name.substr(0, b->name.find(' ')));
	}
	// A name in use by a living agent is drawn again
	std::set<UString> names;
	std::vector<StateRef<Agent>> living;
	const int livingCount = 150;
	for (int i = 0; i < livingCount; i++)
	{
		living.push_back(gen.createAgent(state, player, human));
		names.insert(living.back()->name);
	}
	for (auto &a : living)
	{
		a->modified_stats.health = 0;
	}
	std::cout << "  " << sameNation << " of " << total << " first names match the surname\n";
	check(known == total, "every name is one of the original's");
	check(genderMatches == total, "men get men's first names and women women's");
	// 71/101 match by choice, and 1 in 6 of the rest by chance: about 75%
	check(sameNation > total * 65 / 100 && sameNation < total * 85 / 100,
	      "about three quarters of first names match the surname's nationality");
	check(androidFemaleNames > 0, "androids can have any first name");
	check((int)names.size() == livingCount, "no two living agents share a name");
}

void testFunding(GameState &state)
{
	std::cout << "Case: weekly funding\n";
	auto player = state.getPlayer();
	auto government = state.getGovernment();
	auto savedScore = state.weekScore, savedTotal = state.totalScore;
	auto savedIncome = player->income, savedBalance = player->balance;
	auto savedGovBalance = government->balance;
	bool savedTerminated = state.fundingTerminated;

	auto modifierFor = [&](int rating)
	{
		state.weekScore.reset();
		state.weekScore.tacticalMissions = rating;
		return state.calculateFundingModifier();
	};
	// The original's bands (UFO2P.EXE 0x94d0c): the most extreme band passed counts
	check(modifierFor(0) == 0, "a rating of 0 leaves funding alone");
	check(modifierFor(-1) == -15, "a rating below 0 cuts funding by 1/15");
	check(modifierFor(-2000) == -4, "a rating below -1600 cuts funding by 1/4");
	check(modifierFor(-500) == -10, "a rating below -400 cuts funding by 1/10");
	check(modifierFor(400) == 0, "a rating of exactly 400 leaves funding alone");
	check(modifierFor(401) == 20, "a rating above 400 raises funding by 1/20");
	check(modifierFor(10000) == 5, "a rating above 6400 raises funding by 1/5");
	check(modifierFor(20000) == 4, "a rating above 12800 raises funding by 1/4");

	// The income set last week is paid, and next week's is set from this week's rating
	state.totalScore.reset();
	state.fundingTerminated = false;
	player->income = 100000;
	player->balance = 0;
	government->balance = 10000000;
	modifierFor(10000);
	state.weeklyPlayerUpdate();
	int overheads = -player->balance + 100000;
	check(player->income == 120000, "a good week raises next week's income by 1/5");
	check(government->balance == 10000000 - 120000,
	      "the government pays next week's income at once");

	// The government can only give half of what it has
	player->income = 100000;
	player->balance = 0;
	government->balance = 150000;
	modifierFor(0);
	state.weeklyPlayerUpdate();
	check(player->balance == 100000 - overheads, "the income set last week is paid in full");
	check(player->income == 75000, "next week's income is at most half the government's money");

	player->income = 100000;
	government->balance = -10;
	state.weeklyPlayerUpdate();
	check(player->income == 0, "a government in debt gives nothing");

	state.weekScore = savedScore;
	state.totalScore = savedTotal;
	player->income = savedIncome;
	player->balance = savedBalance;
	government->balance = savedGovBalance;
	state.fundingTerminated = savedTerminated;
}

void testTakeover(GameState &state)
{
	std::cout << "Case: alien takeover\n";
	// An org nobody has infiltrated yet, with no aliens in its buildings
	sp<Organisation> org;
	for (auto &o : state.organisations)
	{
		if (o.first == state.getPlayer().id || o.first == state.getAliens().id ||
		    o.second->takenOver)
		{
			continue;
		}
		bool aliens = false;
		for (auto &b : o.second->buildings)
		{
			for (auto &c : b->current_crew)
			{
				aliens = aliens || c.second > 0;
			}
		}
		if (!aliens)
		{
			org = o.second;
			break;
		}
	}
	check(org != nullptr, "found an org with no aliens");
	if (!org)
	{
		return;
	}
	auto savedInfiltration = org->infiltrationValue;
	auto savedDifficulty = state.difficulty;

	// UFO2P.EXE 0x6fe10: rand(0..100) < infiltration - 100
	org->infiltrationValue = 100;
	for (int i = 0; i < 1000 && !org->takenOver; i++)
	{
		org->takeOver(state);
	}
	check(!org->takenOver, "an org with infiltration 100 is never taken over");

	// UFO2P.EXE 0x6fd20: no aliens, so only the 1 lost every other hour, whatever the difficulty
	state.difficulty = 4;
	org->infiltrationValue = 50;
	org->updateInfiltration(state);
	bool oddHour = state.gameTime.getHours() % 2;
	check(org->infiltrationValue == (oddHour ? 49 : 50),
	      "with no aliens, infiltration only falls by 1 in odd hours");

	org->infiltrationValue = savedInfiltration;
	state.difficulty = savedDifficulty;

	// UFO2P.EXE 0x6f5b3: a queenspawn lays a multiworm egg every hour
	auto building = state.cities["CITYMAP_HUMAN"]->buildings.front();
	auto savedCrew = building->current_crew;
	building->current_crew.clear();
	StateRef<AgentType> queen = {&state, "AGENTTYPE_QUEENSPAWN"};
	StateRef<AgentType> egg = {&state, "AGENTTYPE_MULTIWORM_EGG"};
	building->current_crew[queen] = 2;
	building->alienGrowth(state);
	check(building->current_crew[queen] == 2 && building->current_crew[egg] == 2,
	      "two queenspawn lay two eggs in an hour");
	building->current_crew = savedCrew;
}

void testLeadershipBonus()
{
	std::cout << "Case: leadership bonus\n";
	// TACP.EXE 0x234ea
	BattleScore score;
	score.combatRating = 100;
	score.casualtyPenalty = -10;
	check(score.getLeadershipBonus() == 70, "a penalty of 10 leaves 70% of the ratings as bonus");
	score.casualtyPenalty = -33;
	check(score.getLeadershipBonus() == 1, "a penalty of 33 still leaves 1%");
	score.casualtyPenalty = -40;
	check(score.getLeadershipBonus() == 0, "a penalty past 33 gives no bonus rather than a loss");

	// TACP.EXE 0x2333a: civilians killed lower the combat rating but not the bonus's base
	score.casualtyPenalty = -10;
	score.friendlyFire = -30;
	check(score.getCombatRating() == 70,
	      "killing civilians worth 30 lowers the combat rating by 30");
	check(score.getLeadershipBonus() == 70, "the bonus counts only the score won from hostiles");
	check(score.getTotal() == 70 - 10 + 70, "the total uses the lowered combat rating");
}

void testOverheads(GameState &state)
{
	std::cout << "Case: weekly overheads\n";
	// UFO2P.EXE 0x99050: facilities still being built cost nothing
	auto player = state.getPlayer();
	auto base = state.player_bases.begin()->second;
	sp<Facility> facility;
	for (auto &f : base->facilities)
	{
		if (f->type->weeklyCost > 0 && f->buildTime == 0)
		{
			facility = f;
			break;
		}
	}
	check(facility != nullptr, "found a finished facility with upkeep");
	if (!facility)
	{
		return;
	}
	bool savedTerminated = state.fundingTerminated;
	auto savedBalance = player->balance;
	state.fundingTerminated = true;

	player->balance = 0;
	state.weeklyPlayerUpdate();
	int finishedCosts = -player->balance;

	facility->buildTime = 5;
	player->balance = 0;
	state.weeklyPlayerUpdate();
	int buildingCosts = -player->balance;
	facility->buildTime = 0;

	check(finishedCosts - buildingCosts == facility->type->weeklyCost,
	      "a facility still being built has no weekly upkeep");

	state.fundingTerminated = savedTerminated;
	player->balance = savedBalance;
}

void testAgentScore(GameState &state)
{
	std::cout << "Case: agent score\n";
	// TACP.EXE 0xb296b: each promotion raises what the unit is worth by 2
	StateRef<AgentType> human = {&state, "AGENTTYPE_X-COM_AGENT_HUMAN"};
	auto a = state.agent_generator.createAgent(state, state.getPlayer(), human);
	check(a->getScore() == human->score, "a rookie is worth its type's score");
	a->rank = Rank::Captain;
	check(a->getScore() == human->score + 8, "a captain, four promotions up, is worth 8 more");
	a->modified_stats.health = 0;
}

void testArmorKind(GameState &state)
{
	std::cout << "Case: armour kind\n";
	// Byte +0x45 of the agent type record: 0 worn armour, 1 natural with limbs, 2 no limbs.
	// Only kinds 0 and 1 have head and arm hits capped (TACP.EXE 0x5f5f7)
	auto kind = [&state](const char *id) { return StateRef<AgentType>{&state, id}->armorKind; };
	check(kind("AGENTTYPE_X-COM_AGENT_HUMAN") == 0, "X-COM agents wear their armour");
	check(kind("AGENTTYPE_ANTHROPOD") == 1, "Anthropods have natural armour and limbs");
	check(kind("AGENTTYPE_BRAINSUCKER") == 2, "Brainsuckers have no limbs");
	check(kind("AGENTTYPE_QUEENSPAWN") == 2, "the Queenspawn has no limbs");
}

void testMarket(GameState &state)
{
	std::cout << "Case: weekly market\n";
	// UFO2P.EXE 0x96ab0 (stock) and 0x96c10 (price)
	auto make = [](int week, int minStock, int maxStock, int stock, int price)
	{
		EconomyInfo e;
		e.weekAvailable = week;
		e.basePrice = 100;
		e.minStock = minStock;
		e.maxStock = maxStock;
		e.currentStock = stock;
		e.currentPrice = price;
		return e;
	};

	// An item X-COM makes, with none on the market: nothing changes
	auto e = make(0, 0, 10, 0, 100);
	e.update(state, true);
	check(e.currentPrice == 100 && e.currentStock == 0,
	      "an X-COM item nobody has sold keeps its price");

	// A glut of an X-COM item: price falls 10-15%, stock sells off by at least 1/8
	bool pricesOk = true, stockOk = true;
	for (int i = 0; i < 200; i++)
	{
		e = make(0, 0, 10, 40, 100);
		e.update(state, true);
		// The price follows the stock left after this week's selling off
		if (e.currentStock >= 20)
			pricesOk = pricesOk && e.currentPrice >= 85 && e.currentPrice <= 90;
		else
			pricesOk = pricesOk && e.currentPrice >= 90 && e.currentPrice <= 95;
		stockOk = stockOk && e.currentStock <= 35 && e.currentStock >= 35 - 35 / 5 - 28 / 3;
	}
	check(pricesOk,
	      "an X-COM item's price falls 10-15% at twice the maximum stock, 5-10% at the maximum");
	check(stockOk, "the market sells off at least 1/8 of an X-COM item's stock a week");

	e = make(0, 0, 10, 40, 52);
	e.update(state, true);
	check(e.currentPrice == 50, "prices never go below half the base price");

	// An item not yet on sale with stock below its average still gets 3% dearer each week
	e = make(99, 10, 20, 0, 100);
	e.update(state, false);
	check(e.currentPrice == 103 && e.currentStock == 0, "short stock raises the price by 3%");
	e = make(99, 10, 20, 16, 100);
	e.update(state, false);
	check(e.currentPrice == 99, "stock 1 over the average lowers the price by 1%");
	e = make(99, 10, 20, 0, 199);
	e.update(state, false);
	check(e.currentPrice == 200, "prices never go above twice the base price");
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
	testHealing(*state);
	testOverCapacity(*state);
	testCaps(*state);
	testVehicleNumbering(*state);
	testRecruits(*state);
	testVehicleRepair(*state);
	testAgentNames(*state);
	testFunding(*state);
	testTakeover(*state);
	testLeadershipBonus();
	testAgentScore(*state);
	testArmorKind(*state);
	testMarket(*state);
	testOverheads(*state);

	std::cout << (failures == 0 ? "ALL CHECKS PASSED\n" : "SOME CHECKS FAILED\n");
	return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
