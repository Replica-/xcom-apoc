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
#include "game/state/battle/ai/unitaibehavior.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battledoor.h"
#include "game/state/battle/battleexplosion.h"
#include "game/state/battle/battlehazard.h"
#include "game/state/battle/battlescanner.h"
#include "game/state/battle/battleunit.h"
#include "game/state/city/agentmission.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/economyinfo.h"
#include "game/state/city/facility.h"
#include "game/state/city/scenery.h"
#include "game/state/rules/city/scenerytiletype.h"
#include "game/state/city/vehicle.h"
#include "game/state/city/vequipment.h"
#include "game/state/gamestate.h"
#include "game/state/rules/aequipmenttype.h"
#include "game/state/rules/agenttype.h"
#include "game/state/rules/battle/battlecommonsamplelist.h"
#include "game/state/rules/battle/battlemap.h"
#include "game/state/rules/battle/damage.h"
#include "game/state/rules/battle/battlemapsector.h"
#include "game/state/rules/battle/battlemaptileset.h"
#include "game/state/rules/city/facilitytype.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/shared/agent.h"
#include "game/state/tilemap/tileobject_vehicle.h"
#include "game/state/shared/doodad.h"
#include "game/state/shared/organisation.h"
#include "game/state/shared/projectile.h"
#include "game/state/tilemap/collision.h"
#include <algorithm>
#include <climits>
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
	// Natural armour is stored legs, body, left arm, right arm, head (TACP.EXE 0x1fefe); the
	// Skeletoid's is 14, 16, 14, 14, 15
	StateRef<AgentType> skeletoid = {&state, "AGENTTYPE_SKELETOID"};
	check(skeletoid->armor.at(BodyPart::Legs) == 14 && skeletoid->armor.at(BodyPart::Body) == 16 &&
	          skeletoid->armor.at(BodyPart::Helmet) == 15,
	      "the Skeletoid's natural armour is 14 on the legs, 16 on the body and 15 on the head");
}

void testBattleDifficulty(GameState &state)
{
	std::cout << "Case: battle units by difficulty\n";
	// TACP.EXE 0x1fb07
	StateRef<AgentType> anthropod = {&state, "AGENTTYPE_ANTHROPOD"};
	auto a = state.agent_generator.createAgent(state, state.getAliens(), anthropod);
	a->current_stats.health = 50;
	a->current_stats.reactions = 50;
	a->current_stats.accuracy = 50;
	a->current_stats.psi_energy = 90;
	a->current_stats.psi_defence = 20;
	a->current_stats.bravery = 40;
	a->applyBattleDifficulty(4);
	check(a->current_stats.health == 58 && a->modified_stats.health == 58,
	      "health rises 16% on the hardest difficulty");
	check(a->current_stats.reactions == 58, "reactions rise 16%");
	check(a->current_stats.accuracy == 58, "dispersion falls 16%: 50 accuracy becomes 58");
	check(a->current_stats.psi_energy == 97, "psi energy rises 8%");
	check(a->current_stats.psi_defence == 29, "psi defence gains 8 points, then 4%");
	check(a->current_stats.bravery == 40, "bravery isn't raised");
	a->modified_stats.health = 0;

	// TACP.EXE 0xb1548
	for (std::string id :
	     {"AGENTTYPE_MULTIWORM_EGG", "AGENTTYPE_CHRYSALIS", "AGENTTYPE_QUEENSPAWN",
	      "AGENTTYPE_X-COM_BASE_TURRET_LASER", "AGENTTYPE_X-COM_BASE_TURRET_DISRUPTOR"})
	{
		check(StateRef<AgentType>(&state, id)->freezesInsteadOfPanicking(),
		      id + " freezes instead of panicking");
	}
	check(!anthropod->freezesInsteadOfPanicking(), "an Anthropod panics as usual");
	// TACP.EXE's battle type 21 is the base turret, not the Corporate Boss
	check(!StateRef<AgentType>(&state, "AGENTTYPE_CORPORATE_BOSS")->freezesInsteadOfPanicking(),
	      "a Corporate Boss panics as usual");

	// TACP.EXE type table at 0x2b0054, entry 5, and 0x243d9: base turrets carry a Megapol plasma
	// gun with two spare pods, or a disruptor gun
	StateRef<AgentType> turret = {&state, "AGENTTYPE_X-COM_BASE_TURRET_LASER"};
	check(turret->min_stats.accuracy == 40 && turret->max_stats.health == 500,
	      "a base turret has 40 accuracy and 500 health");
	check(turret->armor.at(BodyPart::Body) == 35, "a base turret has 35 natural armour");
	StateRef<AEquipmentType> plasma = {&state, "AEQUIPMENTTYPE_X-COM_BASE_TURRET_LASER"};
	StateRef<AEquipmentType> pod = {&state, "AEQUIPMENTTYPE_MEGAPOL_PLASMA_POD"};
	check(plasma->damage == pod->damage && plasma->accuracy == pod->accuracy &&
	          plasma->fire_delay == pod->fire_delay && plasma->max_ammo == 3 * pod->max_ammo &&
	          plasma->damage_type == pod->damage_type,
	      "the plasma turret fires as a Megapol plasma gun, with three pods");
	StateRef<AEquipmentType> disruptor = {&state, "AEQUIPMENTTYPE_X-COM_BASE_TURRET_DISRUPTOR"};
	StateRef<AEquipmentType> gun = {&state, "AEQUIPMENTTYPE_DISRUPTOR_GUN"};
	check(disruptor->damage == gun->damage && disruptor->accuracy == gun->accuracy &&
	          disruptor->fire_delay == gun->fire_delay && disruptor->max_ammo == gun->max_ammo,
	      "the disruptor turret fires as a disruptor gun");
}

void testBattleExperience(GameState &state)
{
	std::cout << "Case: improvement after a battle\n";
	// TACP.EXE 0xb2510
	// A human: androids can't train
	auto agent = state.agent_generator.createAgent(
	    state, state.getPlayer(), StateRef<AgentType>{&state, "AGENTTYPE_X-COM_AGENT_HUMAN"});
	auto unit = mksp<BattleUnit>();
	unit->agent = agent;
	auto run = [&](int bravery, int killScore, int staminaSpent)
	{
		agent->current_stats.bravery = bravery;
		agent->current_stats.stamina = 600;
		agent->current_stats.speed = 50;
		unit->experience = BattleUnitExperience();
		unit->experience.killScore = killScore;
		unit->experience.staminaSpent = staminaSpent;
		unit->processExperience(state);
	};
	run(20, 12, 0);
	check(agent->current_stats.bravery == 30, "bravery 20 rises with a kill score of 12");
	run(20, 11, 0);
	check(agent->current_stats.bravery == 20, "bravery 20 stays with a kill score of 11");
	run(0, 100, 0);
	check(agent->current_stats.bravery == 0, "no bravery never rises");
	// 600 internal is 60 of the original's points; spending 600 of them raises it by 10
	run(50, 0, 6000);
	check(agent->current_stats.stamina == 700, "stamina rises by spent / maximum");
	check(agent->current_stats.speed == 50, "speed doesn't rise (the original loses the gain)");
	unit->agent = nullptr;
	agent->modified_stats.health = 0;
}

void testMindShield(GameState &state)
{
	std::cout << "Case: mind shield\n";
	// TACP.EXE 0x65bab
	auto agent = state.agent_generator.createAgent(
	    state, state.getPlayer(), StateRef<AgentType>{&state, "AGENTTYPE_X-COM_AGENT_HUMAN"});
	agent->current_stats.psi_defence = 40;
	agent->updateModifiedStats();
	check(agent->modified_stats.psi_defence == 40, "no shield, no bonus");
	StateRef<AEquipmentType> shield = {&state, "AEQUIPMENTTYPE_MIND_SHIELD"};
	auto item = agent->addEquipmentByType(state, shield, EquipmentSlotType::RightHand, true);
	check(item != nullptr, "a mind shield fits in the right hand");
	agent->updatePsiDefence();
	check(agent->modified_stats.psi_defence == 70, "a mind shield in hand adds 30");
	if (item)
	{
		agent->removeEquipment(state, item);
	}
	check(agent->modified_stats.psi_defence == 70,
	      "the bonus stays when the shield is put away, to wear off a point a second");
	agent->modified_stats.health = 0;
}

void testTwoMedikits(GameState &state)
{
	std::cout << "Case: a medikit in each hand\n";
	// TACP.EXE 0xa3828, unit bytes +0x480 to +0x486: each hand's medikit treats its own body part
	auto agent = state.agent_generator.createAgent(
	    state, state.getPlayer(), StateRef<AgentType>{&state, "AGENTTYPE_X-COM_AGENT_HUMAN"});
	StateRef<AEquipmentType> medikit = {&state, "AEQUIPMENTTYPE_MEDI-KIT"};
	auto left = agent->addEquipmentByType(state, medikit, EquipmentSlotType::LeftHand, true);
	auto right = agent->addEquipmentByType(state, medikit, EquipmentSlotType::RightHand, true);
	check(left && right, "a medikit fits in each hand");

	auto previousBattle = state.current_battle;
	state.current_battle = mksp<Battle>();
	state.current_battle->mode = Battle::Mode::RealTime;
	auto unit = mksp<BattleUnit>();
	unit->agent = agent;
	unit->fatalWounds[BodyPart::Legs] = 1;
	unit->fatalWounds[BodyPart::Body] = 1;
	unit->useMedikit(state, BodyPart::Legs);
	unit->useMedikit(state, BodyPart::Body);
	check(unit->isHealing && unit->isSecondHealing, "two body parts are treated at once");
	unit->updateWoundsAndHealing(state, TICKS_PER_MEDIKIT_HEAL);
	check(unit->fatalWounds[BodyPart::Legs] == 0 && unit->fatalWounds[BodyPart::Body] == 0,
	      "both wounds close after 150 ticks");

	// With one medikit, the second order replaces the first
	if (right)
	{
		agent->removeEquipment(state, right);
	}
	unit->fatalWounds[BodyPart::Legs] = 1;
	unit->fatalWounds[BodyPart::Body] = 1;
	unit->useMedikit(state, BodyPart::Legs);
	unit->useMedikit(state, BodyPart::Body);
	check(unit->isHealing && !unit->isSecondHealing && unit->healingBodyPart == BodyPart::Body,
	      "one medikit treats one body part");
	state.current_battle = previousBattle;
	agent->modified_stats.health = 0;
}

void testSixthArmourSlot(GameState &state)
{
	std::cout << "Case: the sixth armour slot of units without limbs\n";
	// TACP.EXE 0x1fefe copies six armour words into the unit; units without limbs (armour kind 2)
	// use the sixth, which a blast hits one time in six (0x7d5de). The Multiworm's is 3.
	StateRef<AgentType> multiwormType = {&state, "AGENTTYPE_MULTIWORM"};
	check(multiwormType->armorSixth == 3, "the Multiworm's sixth armour slot is 3");

	auto makeUnit = [&state](const char *type, const char *id)
	{
		auto agent =
		    state.agent_generator.createAgent(state, state.getAliens(), {&state, type});
		agent->current_stats.health = agent->modified_stats.health = 1000;
		auto unit = mksp<BattleUnit>();
		unit->agent = agent;
		unit->id = id;
		unit->genericHitSounds = state.battle_common_sample_list->genericHitSounds;
		state.current_battle->units[unit->id] = unit;
		return unit;
	};
	auto previousBattle = state.current_battle;
	state.current_battle = mksp<Battle>();
	state.current_battle->mode = Battle::Mode::RealTime;
	auto worm = makeUnit("AGENTTYPE_MULTIWORM", "BATTLEUNIT_SIXTH_WORM");
	auto skeletoid = makeUnit("AGENTTYPE_SKELETOID", "BATTLEUNIT_SIXTH_SKELETOID");

	int wormSixth = 0, skeletoidSixth = 0;
	for (int i = 0; i < 600; i++)
	{
		BodyPart part;
		wormSixth += worm->pickBlastSlot(state, part) ? 1 : 0;
		skeletoidSixth += skeletoid->pickBlastSlot(state, part) ? 1 : 0;
	}
	check(wormSixth > 50 && wormSixth < 150, "a blast hits a Multiworm's sixth slot about 1 in 6");
	check(skeletoidSixth == 0, "a unit with limbs has no sixth slot");

	// A hit there wears the sixth slot's armour, not the body's
	worm->applyDamage(state, 40, {&state, "DAMAGETYPE_EXPLOSIVE"}, BodyPart::Body,
	                  DamageSource::Blast, nullptr, true);
	check(worm->sixthArmorWear > 0 && worm->naturalArmorWear[BodyPart::Body] == 0 &&
	          worm->agent->getHealth() < 1000,
	      "a blast on the sixth slot wears its armour and hurts the unit");

	state.current_battle = previousBattle;
	worm->agent->modified_stats.health = 0;
	skeletoid->agent->modified_stats.health = 0;
}

void testGasDoses(GameState &state)
{
	std::cout << "Case: gas doses to units\n";
	// TACP.EXE 0x7b090: once a second, smoke stuns by density/16 + 1, stun gas by density + 32,
	// and alien gas does density + 16 damage; a 2-second hazard update gives two doses
	auto agent = state.agent_generator.createAgent(
	    state, state.getPlayer(), StateRef<AgentType>{&state, "AGENTTYPE_X-COM_AGENT_HUMAN"});
	agent->current_stats.health = agent->modified_stats.health = 1000;
	auto previousBattle = state.current_battle;
	state.current_battle = mksp<Battle>();
	state.current_battle->mode = Battle::Mode::RealTime;
	auto unit = mksp<BattleUnit>();
	unit->agent = agent;
	unit->id = "BATTLEUNIT_GAS_TEST";
	state.current_battle->units[unit->id] = unit;
	StateRef<BattleUnit> ref = {&state, unit->id};

	BattleHazard gas;
	gas.densityGas = true;
	gas.damageType = {&state, "DAMAGETYPE_STUN_GAS"};
	gas.power = 20;
	gas.applyGasToUnit(state, ref, 2);
	check(unit->stunDamage > 0 && unit->stunDamage <= 2 * 52 && agent->getHealth() == 1000,
	      "stun gas stuns by at most density + 32 a second and does no damage");
	unit->stunDamage = 250;
	gas.applyGasToUnit(state, ref, 2);
	check(unit->stunDamage == 250, "a stun gas dose that would pass 255 is skipped");

	gas.damageType = {&state, "DAMAGETYPE_SMOKE"};
	gas.power = 63;
	unit->stunDamage = 0;
	gas.applyGasToUnit(state, ref, 2);
	check(unit->stunDamage <= 2 * 4 && agent->getHealth() == 1000,
	      "smoke stuns by at most density/16 + 1 a second");
	unit->stunDamage = 254;
	gas.applyGasToUnit(state, ref, 2);
	check(unit->stunDamage == 254 && agent->getHealth() >= 1000 - 2 * 2,
	      "smoke at full stun does half its dose as damage instead");

	gas.damageType = {&state, "DAMAGETYPE_TOXIN_A"};
	gas.power = 10;
	unit->stunDamage = 0;
	gas.applyGasToUnit(state, ref, 2);
	check(agent->getHealth() < 1000 && agent->getHealth() >= 1000 - 2 * 26,
	      "alien gas does at most density + 16 damage a second");

	// TACP.EXE 0x7b0e7: a burning unit takes (strength + 19) / 20 a second, and it drops by 4
	int health = agent->getHealth();
	unit->burningStrength = 40;
	unit->fireDebuffTicksAccumulated = 0;
	unit->updateStateAndStats(state, TICKS_PER_FIRE_EFFECT);
	check(unit->burningStrength == 36 && agent->getHealth() >= health - 2,
	      "burning at 40 does at most 2 damage a second and drops to 36");
	gas.damageType = {&state, "DAMAGETYPE_SMOKE"};
	gas.power = 1;
	gas.applyGasToUnit(state, ref, 2);
	check(unit->burningStrength == 36 - 2 * 8, "smoke smothers burning by 8 a second");

	// TACP.EXE 0xbae4e / 0xb95c2: in turn-based play the doses come with TU spent,
	// (TU * 400 / max TU) / 16 of them, so a whole turn's TU is 25
	state.current_battle->mode = Battle::Mode::TurnBased;
	agent->current_stats.time_units = 40;
	unit->burningStrength = 40;
	unit->fireDebuffTicksAccumulated = 0;
	unit->updateStateAndStats(state, TICKS_PER_TURN);
	check(unit->burningStrength == 40, "turn-based burning doesn't tick with time");
	unit->applyGasDoses(state, 1);
	check(unit->burningStrength == 40, "1 TU of 40 is no dose");
	unit->applyGasDoses(state, 2);
	check(unit->burningStrength == 36, "2 TU of 40 is one dose");
	unit->burningStrength = 100;
	unit->applyGasDoses(state, 40);
	check(unit->burningStrength == 0, "a whole turn's TU is 25 doses");
	unit->burningStrength = 0;

	state.current_battle = previousBattle;
	agent->modified_stats.health = 0;
}

void testEquipmentOrder(GameState &state)
{
	std::cout << "Case: equipment listed in the original's table order\n";
	// #740: each type keeps its position in the original's table, armour after weapons
	std::set<int> orders;
	int lastWeapon = -1, firstArmor = INT_MAX, inTable = 0;
	for (auto &t : state.agent_equipment)
	{
		// Alien bodies and base turrets aren't in the original's item table and come after it
		if (t.second->listOrder == AEquipmentType::NOT_IN_TABLE)
		{
			continue;
		}
		inTable++;
		if (!orders.insert(t.second->listOrder).second)
		{
			std::cout << "  shared position " << t.second->listOrder << ": " << t.first << "\n";
		}
		if (t.second->type == AEquipmentType::Type::Weapon &&
		    t.second->manufacturer->id != "ORG_ALIEN")
		{
			lastWeapon = std::max(lastWeapon, t.second->listOrder);
		}
		if (t.second->type == AEquipmentType::Type::Armor)
		{
			firstArmor = std::min(firstArmor, t.second->listOrder);
		}
	}
	check(inTable > 50 && (int)orders.size() == inTable,
	      "every item type in the original's table has its own position");
	check(lastWeapon < firstArmor, "weapons come before armour");
}

// The original's sight range and cone (TACP.EXE 0x1f1f0, 0x4ae20, 0x63100)
void testSightRules()
{
	using BU = BattleUnit;
	Vec3<float> o = {10.5f, 10.5f, 1.0f};
	check(BU::originalDistance(o, o + Vec3<float>{24.9f, 0, 0}) < BU::SIGHT_RANGE &&
	          BU::originalDistance(o, o + Vec3<float>{25.0f, 0, 0}) >= BU::SIGHT_RANGE,
	      "sight reaches just under 25 tiles straight ahead");
	check(BU::originalDistance(o, o + Vec3<float>{16.6f, 16.6f, 0}) < BU::SIGHT_RANGE &&
	          BU::originalDistance(o, o + Vec3<float>{16.7f, 16.7f, 0}) >= BU::SIGHT_RANGE,
	      "and just under 16.7 tiles diagonally");
	check(BU::originalDistance(o, o + Vec3<float>{0, 0, 14.9f}) < BU::SIGHT_RANGE &&
	          BU::originalDistance(o, o + Vec3<float>{0, 0, 15.0f}) >= BU::SIGHT_RANGE,
	      "and 15 levels straight up");
	check(BU::compassPoint16(1, 0) == 0 && BU::compassPoint16(1, 1) == 2 &&
	          BU::compassPoint16(0, 1) == 4 && BU::compassPoint16(-1, 0) == 8 &&
	          BU::compassPoint16(0, -1) == 12 && BU::compassPoint16(1, -1) == 14,
	      "the compass has 16 points, the facings on every other one");
	// Within 3 points of the facing: up to the slope of 4 (76 degrees)
	auto off = [](float dx, float dy)
	{
		int d = std::abs(BU::compassPoint16(dx, dy) - BU::compassPoint16(1, 0));
		return d > 8 ? 16 - d : d;
	};
	check(off(1.0f, 3.9f) == 3 && off(1.0f, 4.1f) == 4 && off(1.0f, -3.9f) == 3,
	      "a unit facing east sees out to about 76 degrees either side");
}

// The original's target choice (TACP.EXE 0x67b60): (2000 - d)^2 / 1000, then x 1.2 if the enemy
// targets the unit, x 1.3 for the current target, x 1.75 for the one it was ordered to attack
void testTargetScore()
{
	using AI = UnitAIBehavior;
	check(AI::targetScore(0, false, false, false) == 4000,
	      "an enemy right by the unit scores 4000");
	// 20 tiles straight ahead is 480 of the original's units
	check(AI::targetScore(480, false, false, false) == 2310, "one 20 tiles off scores 2310");
	check(AI::targetScore(480, true, false, false) == 2772 &&
	          AI::targetScore(480, false, true, false) == 3003 &&
	          AI::targetScore(480, false, false, true) == 4042,
	      "x 1.2 if it targets the unit, x 1.3 if it's the target, x 1.75 if ordered to attack it");
	check(AI::targetScore(480, true, true, true) == 6305, "rounded down after each step");
	check(AI::targetScore(480, false, false, true) > AI::targetScore(0, false, false, false),
	      "the enemy the unit was ordered to attack 20 tiles off beats one right by it");
	// 0x67eb4 and 0x67edd: the last unit to hit it (+0x288) and its remembered threat (+0x289)
	check(AI::targetScore(480, false, false, false, true, false) == 3003 &&
	          AI::targetScore(480, false, false, false, false, true) == 2772,
	      "x 1.3 for the last unit to hit it, x 1.2 for its remembered threat");
	check(AI::targetScore(480, true, true, true, true, true) == 9833,
	      "all five in the original's order: 2772, 3603, 4323, 5619, 9833");
}

// Who an alien picks with the Entropy launcher (TACP.EXE 0x6bee0)
void testEntropyTargets(GameState &state)
{
	std::cout << "Case: Entropy launcher targets\n";
	check(state.agent_equipment.find(UnitAIBehavior::ENTROPY_LAUNCHER) !=
	          state.agent_equipment.end(),
	      "the Entropy launcher's id is right");
	auto isTarget = [&](const UString &type)
	{
		if (state.agent_types.find(type) == state.agent_types.end())
		{
			check(false, format("agent type {0} exists", type));
			return false;
		}
		auto agent = mksp<Agent>();
		agent->type = {&state, type};
		auto unit = mksp<BattleUnit>();
		unit->agent = {&state, agent};
		return UnitAIBehavior::entropyTarget(*unit);
	};
	bool all = true;
	for (auto t : {"AGENTTYPE_X-COM_AGENT_HUMAN", "AGENTTYPE_X-COM_AGENT_HYBRID",
	               "AGENTTYPE_X-COM_BIOCHEMIST", "AGENTTYPE_X-COM_MECHANIC",
	               "AGENTTYPE_X-COM_QUANTUM_PHYSICIST", "AGENTTYPE_POLICE",
	               "AGENTTYPE_CHIEF_OF_POLICE", "AGENTTYPE_CULTIST", "AGENTTYPE_CULT_LEADER",
	               "AGENTTYPE_POLITICIAN", "AGENTTYPE_CORPORATE_HOOD", "AGENTTYPE_GANGSTER",
	               "AGENTTYPE_GANG_LEADER", "AGENTTYPE_BUILDING_SECURITY"})
	{
		all = isTarget(t) && all;
	}
	check(all, "X-COM's agents and scientists, police, cults, politicians, corporate hoods, "
	           "gangs and security are targets");
	bool none = true;
	for (auto t : {"AGENTTYPE_X-COM_AGENT_ANDROID", "AGENTTYPE_ANDROID", "AGENTTYPE_ALIEN_GREY",
	               "AGENTTYPE_CORPORATE_BOSS", "AGENTTYPE_CIVILIAN_MALE_1",
	               "AGENTTYPE_ANTHROPOD", "AGENTTYPE_MULTIWORM"})
	{
		none = !isTarget(t) && none;
	}
	check(none, "androids, Greys, the corporate boss, civilians and aliens aren't");
}

void testCraftDamage(GameState &state)
{
	std::cout << "Case: damage to craft\n";
	StateRef<VehicleType> type{&state, "VEHICLETYPE_VALKYRIE_INTERCEPTOR"};
	auto city = state.current_city;
	auto craft = city->placeVehicle(state, type, state.getPlayer(), Vec3<float>{60.5f, 60.5f, 9.5f},
	                                0.0f);
	const int full = type->health;
	craft->health = full;
	craft->shield = 10;
	craft->applyDamage(state, 9, 0.0f);
	check(craft->shield == 1 && craft->health == full, "a shield takes a hit it can hold");
	craft->applyDamage(state, 30, 5.0f);
	check(craft->shield == 0 && craft->health == full - 25,
	      "the hit that breaks it does its full damage, less the armour (0x57b0f)");
	// The side is where the shot lands (0x5ba00), whichever way it was going
	{
		auto &armour = craft->type->armour;
		const auto kept = armour;
		using Side = VehicleType::ArmourDirection;
		// Only one side is armoured at a time, against everything
		auto stops = [&](Side side, Vec3<float> at)
		{
			for (auto s : {Side::Front, Side::Rear, Side::Left, Side::Right, Side::Top, Side::Bottom})
			{
				armour[s] = s == side ? 10000.0f : 0.0f;
			}
			craft->health = full;
			craft->shield = 0;
			Collision hit;
			hit.projectile = mksp<Projectile>();
			hit.projectile->damage = 10;
			hit.projectile->velocity = {0.0f, 0.0f, -1.0f};
			hit.position = craft->tileObject->getCenter() + at;
			bool sound = false;
			craft->handleCollision(state, hit, sound);
			return craft->health == full;
		};
		craft->facing = 0.0f;
		const float edge = (float)(type->height / 2) / 16.0f;
		check(stops(Side::Front, {0.0f, -0.3f, 0.1f}) && stops(Side::Rear, {0.0f, 0.3f, 0.1f}) &&
		          stops(Side::Right, {0.3f, 0.0f, 0.1f}) && stops(Side::Left, {-0.3f, 0.0f, 0.1f}),
		      "a craft facing north has its front to the north and its right to the east");
		check(stops(Side::Top, {0.1f, 0.1f, edge - 0.03f}) &&
		          stops(Side::Bottom, {0.1f, 0.1f, -edge}),
		      "its highest layer is the top and its lowest the bottom");
		// The rim of the top: the outermost voxel of its shape on a diagonal
		float rim = 0.0f;
		for (int i = 1; i < 16; i++)
		{
			const Vec3<float> at = {i / 32.0f, i / 32.0f, edge - 0.03f};
			if (craft->tileObject->isHitInsideRim(craft->tileObject->getCenter() + at))
			{
				rim = (i + 1) / 32.0f;
			}
		}
		check(rim > 0.0f && !stops(Side::Top, {rim, rim, edge - 0.03f}),
		      "at the rim of the top a hit is on the side");
		armour = kept;
		craft->health = full;
	}
	// 0x58890: over 15% of what it has left in one update sends one with a teleporter off
	craft->equipment.clear();
	craft->health = 200;
	craft->recentDamage = 0;
	craft->missions.clear();
	StateRef<VEquipmentType> teleporter;
	for (auto &e : state.vehicle_equipment)
	{
		if (e.second->teleporting)
		{
			teleporter = {&state, e.first};
		}
	}
	if (!teleporter)
	{
		check(false, "there is a teleporter");
		return;
	}
	auto jumps = [&](int damage)
	{
		craft->health = 200;
		craft->setPosition(Vec3<float>{60.5f, 60.5f, 9.5f});
		craft->goalPosition = craft->position;
		craft->applyDamage(state, damage, 0.0f);
		craft->update(state, 1);
		return std::abs(craft->position.x - 60.5f) + std::abs(craft->position.y - 60.5f) > 1.5f;
	};
	check(!jumps(60), "a craft without a teleporter stays where a hard hit finds it");
	auto item = mksp<VEquipment>();
	item->type = teleporter;
	craft->equipment.push_back(item);
	check(!jumps(20), "with one, a light hit doesn't move it");
	int jumped = 0;
	bool near = true;
	for (int i = 0; i < 20; i++)
	{
		jumped += jumps(60) ? 1 : 0;
		near = near && std::abs(craft->position.x - 60.5f) <= 25.0f &&
		       std::abs(craft->position.y - 60.5f) <= 25.0f;
	}
	check(jumped >= 17 && near, format("a hard one does, up to 25 tiles off ({0} of 20)", jumped));
	craft->die(state, true);
}

// The part of a unit a shot hits (TACP.EXE 0x631e0)
void testBodyParts(GameState &state)
{
	std::cout << "Case: body part hit\n";
	auto agent = mksp<Agent>();
	agent->type = {&state, "AGENTTYPE_X-COM_AGENT_HUMAN"};
	auto unit = mksp<BattleUnit>();
	unit->agent = {&state, agent};
	unit->position = {10.5f, 10.5f, 1.0f};
	unit->facing = {0, -1};
	unit->current_body_state = BodyState::Standing;
	auto hit = [&](float x, float y, float height)
	{
		bool sixth = false;
		return unit->determineBodyPartHit(
		    state,
		    unit->position +
		        Vec3<float>{x, y, height * (float)unit->getCurrentHeight() / 40.0f},
		    sixth);
	};
	// Facing north; north is -y and east +x
	check(hit(0.05f, -0.3f, 0.45f) == BodyPart::Legs && hit(0.05f, -0.3f, 0.55f) == BodyPart::Body,
	      "standing, the lower half is the legs");
	check(hit(0.05f, -0.3f, 0.75f) == BodyPart::Body && hit(0.05f, -0.3f, 0.85f) == BodyPart::Helmet,
	      "and the top fifth the head");
	check(hit(0.3f, 0.05f, 0.6f) == BodyPart::RightArm &&
	          hit(-0.3f, 0.05f, 0.6f) == BodyPart::LeftArm &&
	          hit(0.05f, 0.3f, 0.6f) == BodyPart::Body,
	      "from its sides the arms are hit, from behind the body");
	unit->facing = {1, 0};
	check(hit(0.3f, 0.05f, 0.6f) == BodyPart::Body && hit(0.05f, 0.3f, 0.6f) == BodyPart::RightArm,
	      "the sides turn with the unit");
	unit->facing = {0, -1};
	unit->current_body_state = BodyState::Kneeling;
	check(hit(0.05f, -0.3f, 0.35f) == BodyPart::Legs &&
	          hit(0.05f, -0.3f, 0.45f) == BodyPart::Body &&
	          hit(0.05f, -0.3f, 0.8f) == BodyPart::Helmet,
	      "kneeling, the legs are the lowest two fifths and the head the top quarter");
	unit->current_body_state = BodyState::Prone;
	bool sidesBody = true, backLegs = true, frontRest = true;
	int heads = 0;
	for (int i = 0; i < 3000; i++)
	{
		sidesBody = sidesBody && hit(0.3f, 0.05f, 0.5f) == BodyPart::Body;
		backLegs = backLegs && hit(0.05f, 0.3f, 0.5f) == BodyPart::Legs;
		auto part = hit(0.05f, -0.3f, 0.5f);
		heads += part == BodyPart::Helmet ? 1 : 0;
		frontRest = frontRest && part != BodyPart::Legs && part != BodyPart::Body;
	}
	check(sidesBody && backLegs, "prone, the legs are hit from behind and the body from the sides");
	check(frontRest && heads > 850 && heads < 1150,
	      format("and from the front the head a third of the time, else an arm ({0} of 3000)", heads));
}

void testCivilianCount(GameState &state)
{
	std::cout << "Case: number of civilians\n";
	// Our map has a border of 20 tiles. Buildings of CITYMAP1.BLD: the first corner
	// and the value at +0xc
	struct Known
	{
		int x, y, value;
	};
	static const Known known[] = {{6, 7, 844},   {12, 13, 1359}, {6, 19, 1848},
	                              {25, 3, 864},  {25, 11, 846},  {36, 7, 1722}};
	sp<Building> sample;
	int found = 0;
	for (auto &b : state.current_city->buildings)
	{
		for (auto &k : known)
		{
			if (b->bounds.p0.x == k.x + 20 && b->bounds.p0.y == k.y + 20)
			{
				sample = b.getSp();
				const int got = b->getFullValue();
				found += got == k.value ? 1 : 0;
				if (got != k.value)
				{
					std::cout << "    " << b.id << ": " << got << ", not " << k.value
					          << "\n";
				}
			}
		}
	}
	check(found == 6, format("a building's size is the original's ({0} of 6)", found));
	if (!sample)
	{
		return;
	}
	const auto time = state.gameTime;
	const auto function = sample->function;
	const int size = sample->getFullValue();
	int steps = 0;
	for (int step : {250, 500, 750, 1000, 1500, 2000})
	{
		steps += size > step ? 1 : 0;
	}
	static const int shares[] = {0, 15, 30, 45, 60, 75, 90, 100, 120, 150};
	auto at = [&](unsigned hour)
	{
		state.gameTime = GameTime(hour * TICKS_PER_HOUR);
		return sample->getCivilianCount(state, 20);
	};
	sample->function = {&state, "BUILDINGFUNCTION_HOTEL"};
	check(at(12) == std::min(20, 20 * shares[(steps + 6) * 9 / 15] / 100) &&
	          at(10) == 20 * shares[(steps + 3) * 9 / 15] / 100 &&
	          at(17) == 20 * shares[(steps + 1) * 9 / 15] / 100 &&
	          at(2) == 20 * shares[steps * 9 / 15] / 100,
	      "most at noon, then in working hours, the day and the night");
	sample->function = {&state, "BUILDINGFUNCTION_TEMPLE_OF_SIRIUS"};
	check(at(12) == 0, "none in the Temple of Sirius");
	sample->function = function;
	state.gameTime = time;
	const int investment = sample->investment;
	bool right = true;
	const std::pair<int, UString> kinds[] = {
	    {8, "UPPER_CLASS"}, {4, "TYPE_CIVILIAN"}, {3, "LOWER_CLASS"}};
	for (auto &k : kinds)
	{
		sample->investment = k.first;
		for (int i = 0; i < 50; i++)
		{
			right = right && sample->pickCivilianType(state).id.find(k.second) != UString::npos;
		}
	}
	sample->investment = investment;
	check(right, "rich, middling and poor buildings have their own kinds of people");
	Building farm;
	farm.function = {&state, "BUILDINGFUNCTION_ALIEN_FARM"};
	Building food;
	food.function = {&state, "BUILDINGFUNCTION_FOOD_CHAMBER"};
	bool greys = true;
	for (int i = 0; i < 200; i++)
	{
		const int count = food.getGreyCount(state, 20);
		greys = greys && count >= 5 && count <= 15 && farm.getGreyCount(state, 20) == 0;
	}
	check(greys, "only the Food Chamber has Greys, a quarter to three quarters of the units");
}

void testGuardCount(GameState &state)
{
	std::cout << "Case: number of guards\n";
	// UFO2P.EXE 0xaf803: the average times 75 to 125 per cent, rounded down, at most 20
	StateRef<Organisation> megapol = {&state, "ORG_MEGAPOL"};
	const int saved = megapol->average_guards;
	megapol->average_guards = 4;
	int counts[21] = {};
	for (int i = 0; i < 5100; i++)
	{
		counts[megapol->getGuardCount(state)]++;
	}
	check(counts[3] + counts[4] + counts[5] == 5100 && counts[3] > 2250 && counts[4] > 2250 &&
	          counts[5] < 200,
	      format("an average of 4 gives 3 or 4 alike and 5 rarely ({0}, {1}, {2})", counts[3],
	             counts[4], counts[5]));
	megapol->average_guards = 40;
	check(megapol->getGuardCount(state) == 20, "there are never more than 20");
	megapol->average_guards = saved;
}

void testExplosionSpread()
{
	std::cout << "Case: explosion spread\n";
	// TACP.EXE 0x7c600: at least a tenth of the power (plus one) is lost per tile
	check(BattleExplosion::getOriginalDepletionRate(100, 5) == 11,
	      "a slow-fading blast of 100 loses 11 a tile");
	check(BattleExplosion::getOriginalDepletionRate(100, 20) == 20,
	      "a fast-fading blast keeps its own rate");
	check(BattleExplosion::getOriginalDepletionRate(50, 5) == 5, "exactly a tenth is kept");
	// TACP.EXE table at 0x293178
	check(BattleExplosion::getStepLossSixteenths({1, 0, 0}) == 16, "a straight step costs 16/16");
	check(BattleExplosion::getStepLossSixteenths({-1, 1, 0}) == 22, "a diagonal step costs 22/16");
	check(BattleExplosion::getStepLossSixteenths({0, 0, -1}) == 26, "a step down costs 26/16");
	check(BattleExplosion::getStepLossSixteenths({0, 1, 1}) == 30,
	      "a step up and across costs 30/16");
	check(BattleExplosion::getStepLossSixteenths({1, 1, 1}) == 34,
	      "a step up and diagonally costs 34/16");
	// Reach: the blast goes on while it has power left
	int d = BattleExplosion::getOriginalDepletionRate(100, 5);
	int straight = 0, diagonal = 0;
	for (int p = 100 - d; p > 0; p -= d)
		straight++;
	int dd = d * BattleExplosion::getStepLossSixteenths({1, 1, 0}) / 16;
	for (int p = 100 - dd; p > 0; p -= dd)
		diagonal++;
	check(straight == 9 && diagonal == 6,
	      "a blast of 100 reaches 9 tiles straight and 6 diagonally");
}

void testRelations(GameState &state)
{
	std::cout << "Case: relation bands and the long-term relation\n";
	using R = Organisation::Relation;
	// UFO2P.EXE 0x940e0
	check(Organisation::getRelationBand(-50) == R::Hostile &&
	          Organisation::getRelationBand(-49) == R::Unfriendly,
	      "-50 is hostile, -49 unfriendly");
	check(Organisation::getRelationBand(-25) == R::Unfriendly &&
	          Organisation::getRelationBand(-24) == R::Neutral,
	      "-25 is unfriendly, -24 neutral");
	check(Organisation::getRelationBand(25) == R::Friendly &&
	          Organisation::getRelationBand(75) == R::Allied,
	      "25 is friendly, 75 allied");

	// UFO2P.EXE 0x93c60: the text names the long-term band, "formerly" if the current one differs
	StateRef<Organisation> megapol = {&state, "ORG_MEGAPOL"};
	auto player = state.getPlayer();
	auto savedCurrent = megapol->current_relations;
	auto savedLongTerm = megapol->long_term_relations;
	megapol->current_relations[player] = 30;
	megapol->long_term_relations[player] = 30;
	check(megapol->getRelationText(player) == "Megapol: friendly with: X-COM",
	      "a steady relation is named as it is");
	megapol->current_relations[player] = 0;
	check(megapol->getRelationText(player) == "Megapol: formerly friendly with: X-COM",
	      "a relation that has fallen out of its long-term band is 'formerly'");
	megapol->current_relations = savedCurrent;
	megapol->long_term_relations = savedLongTerm;

	// UFO2P.EXE 0xb5430: a taken over organisation's units are armed three levels higher, up to
	// the last of the twelve sets
	const int savedLevel = megapol->tech_level;
	const bool savedTakenOver = megapol->takenOver;
	megapol->takenOver = false;
	megapol->tech_level = 2;
	check(megapol->getEquipmentLevel(state) == 2, "guards are armed at their owner's tech level");
	megapol->takenOver = true;
	check(megapol->getEquipmentLevel(state) == 5, "and three higher once it is taken over");
	megapol->tech_level = 11;
	check(megapol->getEquipmentLevel(state) == 12, "but no higher than the last set");
	megapol->tech_level = savedLevel;
	megapol->takenOver = savedTakenOver;
}

void testVehiclePurchase(GameState &state)
{
	std::cout << "Case: organisations buy combat vehicles\n";
	StateRef<Organisation> megapol = {&state, "ORG_MEGAPOL"};
	StateRef<Organisation> sirius = {&state, "ORG_CULT_OF_SIRIUS"};
	StateRef<VehicleType> policeCar = {&state, "VEHICLETYPE_POLICE_CAR"};
	StateRef<VehicleType> griffon = {&state, "VEHICLETYPE_GRIFFON_AFV"};
	// UFO2P.EXE 0x127804, 0x127874 and 0x127914
	check(megapol->vehicleBudgetPercent == 55, "Megapol spends 55% of its money on vehicles");
	check(sirius->vehicleBudgetPercent == 30, "the Cult of Sirius spends 30%");
	check(megapol->vehicleShoppingList.size() == 20 && sirius->vehicleShoppingList.size() == 20,
	      "the game picks from all 20 entries of a shopping list (random(19) is inclusive)");
	{
		StateRef<VehicleType> hawk = {&state, "VEHICLETYPE_HAWK_AIR_WARRIOR"};
		auto count = [&](StateRef<Organisation> o)
		{ return std::count(o->vehicleShoppingList.begin(), o->vehicleShoppingList.end(), hawk); };
		check(count(sirius) == 5 && count(megapol) == 3,
		      "Hawks are 5 of 20 for most, 3 of 20 for Megapol");
	}
	check(megapol->vehicleBuyLimit[griffon] == 1 && megapol->vehicleBuyLimit[policeCar] == 15,
	      "Megapol may own 1 Griffon and 15 police cars");
	check(megapol->vehiclePark.count(policeCar) == 0,
	      "combat vehicles are bought, not topped up to a fleet size");

	auto savedBalance = megapol->balance;
	auto savedRelations = megapol->current_relations;
	for (auto &o : state.organisations)
	{
		megapol->current_relations[{&state, o.first}] = 0;
	}
	int cheapest = 0;
	for (auto &type : megapol->vehicleShoppingList)
	{
		auto &economy = state.economy[type.id];
		int price = economy.currentPrice > 0 ? economy.currentPrice : economy.basePrice;
		cheapest = cheapest == 0 ? price : std::min(cheapest, price);
	}
	// Just too little at 55%, but enough once one enemy adds 2%
	megapol->balance = cheapest * 100 / 56;
	check(megapol->buyCombatVehicles(state) == 0, "nothing is bought that the share can't pay");
	megapol->current_relations[state.getPlayer()] = -60;
	int spent = megapol->buyCombatVehicles(state);
	check(spent == cheapest, "each enemy, X-COM included, adds 2% to the share");
	megapol->current_relations[state.getPlayer()] = 0;

	megapol->balance = 1000000;
	spent = megapol->buyCombatVehicles(state);
	check(spent > 0 && spent <= 550000, "at most the share is spent");
	check(megapol->balance == 1000000 - spent, "only what is bought is taken from the funds");
	// The limit is on the stock at home (0x170ec0): craft out in the city don't count
	std::map<StateRef<VehicleType>, int> owned;
	for (auto &v : state.vehicles)
	{
		if (v.second->owner == megapol && v.second->currentBuilding)
		{
			owned[v.second->type]++;
		}
	}
	bool withinLimits = true;
	for (auto &entry : owned)
	{
		auto limit = megapol->vehicleBuyLimit.find(entry.first);
		if (limit != megapol->vehicleBuyLimit.end() && entry.second > limit->second)
		{
			withinLimits = false;
		}
	}
	check(withinLimits, "no type goes past its limit");

	megapol->balance = savedBalance;
	megapol->current_relations = savedRelations;
}

void testBattleMapSizes(GameState &state)
{
	std::cout << "Case: battle map sizes\n";
	// UFO2P.EXE 0xb44c0: the size comes from table 0xdffbc by the number of units, civilians
	// counting half: 30 or more the third size, 15 or more the second, else the first
	auto slums = state.battle_maps["BATTLEMAP_28slums"];
	auto makeParticipants = [&](int others, int civilians)
	{
		std::list<StateRef<Agent>> list;
		for (int i = 0; i < others; i++)
		{
			auto a = mksp<Agent>();
			a->owner = state.getPlayer();
			auto id = format("AGENT_MAPSIZE_TEST_{0}", i);
			state.agents[id] = a;
			list.emplace_back(&state, id);
		}
		for (int i = 0; i < civilians; i++)
		{
			auto a = mksp<Agent>();
			a->owner = state.getCivilian();
			auto id = format("AGENT_MAPSIZE_TEST_CIV_{0}", i);
			state.agents[id] = a;
			list.emplace_back(&state, id);
		}
		return list;
	};
	auto cleanup = [&](std::list<StateRef<Agent>> &list)
	{
		for (auto &a : list)
		{
			state.agents.erase(a.id);
		}
	};
	auto small = makeParticipants(10, 0);
	check(slums->getOriginalBattleSize(state, small) == Vec3<int>{1, 1, 1},
	      "a small battle in the slums is 1x1x1 chunks");
	cleanup(small);
	auto withCivilians = makeParticipants(10, 10);
	check(slums->getOriginalBattleSize(state, withCivilians) == Vec3<int>{1, 1, 1},
	      "civilians count half: 10 + 10 / 2 is still the first size");
	cleanup(withCivilians);
	auto large = makeParticipants(30, 0);
	check(slums->getOriginalBattleSize(state, large) == Vec3<int>{1, 2, 1},
	      "30 units in the slums make a 1x2x1 map");
	check(state.battle_maps["BATTLEMAP_06office"]->getOriginalBattleSize(state, large) ==
	          Vec3<int>{3, 3, 1},
	      "30 units in an office block make a 3x3x1 map");

	// OpenApoc's generator can build every map at each of the original's sizes
	bool allMade = true;
	for (auto &m : state.battle_maps)
	{
		for (int count : {0, 15, 30})
		{
			auto participants = makeParticipants(count, 0);
			auto forced = m.second->getOriginalBattleSize(state, participants);
			cleanup(participants);
			// The base is laid out from the base's facilities instead. The alien buildings fill
			// their 3x3 with the filler sectors of 59ALIEN1 or 60ALIEN2 (UFO2P.EXE 0xb0fb1).
			if (forced.x == 0 || m.first == "BATTLEMAP_37base")
			{
				continue;
			}
			std::vector<sp<BattleMapSector>> secMap;
			Vec3<int> size;
			if (!m.second->generateMap(secMap, size, state, BattleMap::GenerationSize::Normal,
			                           &forced))
			{
				std::cout << "  could not make " << m.first << " at " << forced.x << "x" << forced.y
				          << "x" << forced.z << "\n";
				allMade = false;
			}
		}
	}
	check(allMade, "every map can be made at the original's sizes");

	// The filler sectors use the host building's tile numbers; every one they name must exist
	bool fillersResolve = true;
	int fillerSectors = 0;
	for (auto mapName : {"39incub", "40spawn", "41food", "42megapd", "43sleep", "44organ", "45farm",
	                     "46contrl", "47maint"})
	{
		BattleMapTileset tileset;
		if (!tileset.loadTileset(state, BattleMapTileset::getTilesetPath() + "/" + mapName))
		{
			fillersResolve = false;
			continue;
		}
		auto map = state.battle_maps[format("BATTLEMAP_{0}", mapName)];
		for (auto &sector : map->sectors)
		{
			if (sector.first.substr(0, 4) != "SECA")
			{
				continue;
			}
			fillerSectors++;
			BattleMapSectorTiles tiles;
			if (!tiles.loadSector(state, BattleMapSectorTiles::getMapSectorPath() + "/" +
			                                 sector.second->sectorTilesName))
			{
				fillersResolve = false;
				continue;
			}
			for (auto *parts : {&tiles.initial_grounds, &tiles.initial_left_walls,
			                    &tiles.initial_right_walls, &tiles.initial_features})
			{
				for (auto &p : *parts)
				{
					if (tileset.map_part_types.find(p.second.id) == tileset.map_part_types.end())
					{
						if (fillersResolve)
						{
							std::cout << "  missing " << p.second.id << " in " << mapName << "\n";
						}
						fillersResolve = false;
					}
				}
			}
		}
	}
	check(fillerSectors == 140, "the alien buildings have the 140 filler sectors");
	check(fillersResolve, "every tile the filler sectors use is in their building's tileset");
	cleanup(large);
}

void testRetreatThreshold(GameState &state)
{
	std::cout << "Case: damaged craft head home\n";
	// UFO2P.EXE 0x5db20 and table 0x12d950: the type's constitution times 75/50/25/15%
	Vehicle v;
	v.type = {&state, "VEHICLETYPE_HAWK_AIR_WARRIOR"};
	const int constitution = v.type->health;
	v.attackMode = Vehicle::AttackMode::Evasive;
	check(v.getRetreatThreshold() == constitution * 75 / 100, "evasive craft turn back at 75%");
	v.attackMode = Vehicle::AttackMode::Defensive;
	check(v.getRetreatThreshold() == constitution * 50 / 100, "defensive at 50%");
	v.attackMode = Vehicle::AttackMode::Standard;
	check(v.getRetreatThreshold() == constitution * 25 / 100, "standard at 25%");
	v.attackMode = Vehicle::AttackMode::Aggressive;
	check(v.getRetreatThreshold() == constitution * 15 / 100, "aggressive at 15%");
}

void testSquadSides()
{
	std::cout << "Case: X-COM squads enter from their own sides\n";
	// TACP.EXE 0xa51d0: within 6 tiles of the edge, clear of the corners (end is exclusive)
	const Vec3<int> mapSize = {48, 48, 4};
	check(Battle::getSpawnBlockSides({10, 0, 0}, {20, 4, 1}, mapSize) == 1,
	      "a block along the top edge is on the north side");
	check(Battle::getSpawnBlockSides({44, 10, 0}, {48, 20, 1}, mapSize) == 2,
	      "a block along the right edge is on the east side");
	check(Battle::getSpawnBlockSides({10, 44, 0}, {20, 48, 1}, mapSize) == 4,
	      "a block along the bottom edge is on the south side");
	check(Battle::getSpawnBlockSides({0, 10, 0}, {4, 20, 1}, mapSize) == 8,
	      "a block along the left edge is on the west side");
	check(Battle::getSpawnBlockSides({0, 0, 0}, {4, 4, 1}, mapSize) == 0,
	      "a corner block is on no side");
	check(Battle::getSpawnBlockSides({20, 20, 0}, {24, 24, 1}, mapSize) == 0,
	      "a block in the middle is on no side");

	check(Battle::getSpawnBlockSides({0, 0, 0}, {4, 4, 1}, mapSize, true) == (1 | 8),
	      "with one squad a corner block is on both its sides");

	// TACP.EXE 0xa3fd0: a free allowed side each, searched north, south, east, west
	int used = 0;
	int first = Battle::pickSquadSide(1 | 4, used, 0);
	int second = Battle::pickSquadSide(1 | 4, used, 0);
	check(first == 1 && second == 4, "two squads take the two allowed sides");
	int third = Battle::pickSquadSide(1 | 4, used, 3);
	check(third == 0, "a third squad gets no side");
	int none = 0;
	check(Battle::pickSquadSide(0, none, 2) == 0, "no side when the map allows none");
	used = 0;
	check(Battle::pickSquadSide(15, used, 1) == 4, "slot 1 is the south side");
	used = 0;
	check(Battle::pickSquadSide(15, used, 2) == 2, "slot 2 is the east side");

	// TACP.EXE 0xa40b0: on to the next free side, allowed or not, giving the old one up
	used = 1 | 4;
	check(Battle::handOverSquadSide(used, 1) == 2 && used == (4 | 2),
	      "north hands over to east past the taken south side");
	used = 1 | 4 | 2;
	check(Battle::handOverSquadSide(used, 0) == 8, "a squad with no side takes the free one");
	used = 15;
	check(Battle::handOverSquadSide(used, 8) == -1 && used == 7, "no free side: -1");

	// TACP.EXE 0x4f190: 8 directions, 0 north, clockwise, split at a slope of 2
	check(Battle::originalDirection(0, -5) == 0 && Battle::originalDirection(5, -5) == 1 &&
	          Battle::originalDirection(5, 0) == 2 && Battle::originalDirection(5, 5) == 3 &&
	          Battle::originalDirection(0, 5) == 4 && Battle::originalDirection(-5, 5) == 5 &&
	          Battle::originalDirection(-5, 0) == 6 && Battle::originalDirection(-5, -5) == 7,
	      "the 8 directions");
	check(Battle::originalDirection(2, -5) == 0 && Battle::originalDirection(3, -5) == 1,
	      "north turns north-east past a slope of 2");
}

void testMassAttack(GameState &state)
{
	std::cout << "Case: mass UFO attack after the Control Chamber falls\n";
	// UFO2P.EXE 0x709d0: up to 20, one of each type in turn, probes left out
	std::map<UString, int> plenty = {{"VEHICLETYPE_ALIEN_PROBE", 10},
	                                 {"VEHICLETYPE_ALIEN_SCOUT", 10},
	                                 {"VEHICLETYPE_ALIEN_BOMBER", 3},
	                                 {"VEHICLETYPE_ALIEN_MOTHERSHIP", 1}};
	auto attackers = GameState::pickMassAttack(plenty);
	std::map<UString, int> counts;
	for (auto &a : attackers)
	{
		counts[a]++;
	}
	check(attackers.size() == 14, "every scout, bomber and mothership goes (14 UFOs)");
	check(counts["VEHICLETYPE_ALIEN_PROBE"] == 0, "no probes go");
	check(attackers.size() >= 3 && attackers[0] == "VEHICLETYPE_ALIEN_SCOUT" &&
	          attackers[1] == "VEHICLETYPE_ALIEN_BOMBER" &&
	          attackers[2] == "VEHICLETYPE_ALIEN_MOTHERSHIP",
	      "the types take turns, smallest first");
	std::map<UString, int> many = {{"VEHICLETYPE_ALIEN_SCOUT", 30},
	                               {"VEHICLETYPE_ALIEN_DESTROYER", 30}};
	check(GameState::pickMassAttack(many).size() == 20, "no more than 20 UFOs go");
	std::map<UString, int> few = {{"VEHICLETYPE_ALIEN_PROBE", 20}, {"VEHICLETYPE_ALIEN_SCOUT", 9}};
	check(GameState::pickMassAttack(few).empty(), "with fewer than 10 there is no mass attack");

	// UFO2P.EXE 0x6d4b9: the launch doesn't take the UFOs off the fleet (0x709d0 only reads its
	// counts; normal missions take theirs off at 0x6d1aa)
	StateRef<City> human{&state, "CITYMAP_HUMAN"};
	StateRef<City> alien{&state, "CITYMAP_ALIEN"};
	auto fleet = [&](const StateRef<City> &city)
	{
		std::map<UString, int> m;
		for (auto &v : state.vehicles)
		{
			if (v.second->owner == state.getAliens() && v.second->city == city)
			{
				m[v.second->type.id]++;
			}
		}
		return m;
	};
	auto total = [](const std::map<UString, int> &m)
	{
		int n = 0;
		for (auto &e : m)
		{
			n += e.second;
		}
		return n;
	};
	for (int i = 0; i < 12; i++)
	{
		alien->placeVehicle(state, {&state, "VEHICLETYPE_ALIEN_SCOUT"}, state.getAliens(),
		                    Vec3<float>{40.0f + i, 50.0f, alien->size.z - 1.0f}, 0.0f);
	}
	auto alienBefore = fleet(alien);
	int expected = (int)GameState::pickMassAttack(alienBefore).size();
	int humanBefore = total(fleet(human));
	auto savedCity = state.current_city;
	state.current_city = human;
	state.alienMassAttack = true;
	state.invasion();
	state.current_city = savedCity;
	check(expected >= 10, "the alien city has enough UFOs for a mass attack");
	check(total(fleet(human)) - humanBefore == expected,
	      format("the mass attack sends {0} UFOs to the city", expected));
	check(fleet(alien) == alienBefore, "and the alien fleet keeps every UFO it had");
	check(!state.alienMassAttack, "the mass attack is over once launched");

	// UFO2P.EXE 0xb52e5 and 0x6edd5: the same building (function 7) stops UFO growth
	auto controlChamber = state.building_functions.find("BUILDINGFUNCTION_CONTROL_CHAMBER");
	auto organicFactory = state.building_functions.find("BUILDINGFUNCTION_ORGANIC_FACTORY");
	check(controlChamber != state.building_functions.end() && controlChamber->second->spawnsUfos &&
	          (organicFactory == state.building_functions.end() ||
	           !organicFactory->second->spawnsUfos),
	      "destroying the Control Chamber, not the Organic Factory, stops UFO growth");

	// UFO2P.EXE 0x6d439: a day plus up to 47 hours plus up to an hour
	uint64_t shortest = ~(uint64_t)0, longest = 0;
	for (int i = 0; i < 2000; i++)
	{
		auto delay = state.rollInvasionDelay();
		shortest = delay < shortest ? delay : shortest;
		longest = delay > longest ? delay : longest;
	}
	check(shortest >= 24 * TICKS_PER_HOUR && longest <= 72 * TICKS_PER_HOUR &&
	          longest > 60 * TICKS_PER_HOUR,
	      "UFOs launch every 24 to 72 hours");
}

void testArmourSets(GameState &state)
{
	std::cout << "Case: armour sets on the Ufopaedia page\n";
	// UFO2P.EXE 0x8b89f lists a set's five pieces with their armour values (table 0x139d34)
	std::map<UString, std::vector<int>> sets;
	std::map<UString, int> weights;
	for (auto &t : state.agent_equipment)
	{
		if (t.second->type == AEquipmentType::Type::Armor && t.second->manufacturer)
		{
			sets[t.second->manufacturer.id].push_back(t.second->armor);
			weights[t.second->manufacturer.id] += t.second->weight;
		}
	}
	auto sum = [](const std::vector<int> &v)
	{
		int s = 0;
		for (int x : v)
			s += x;
		return s;
	};
	check(sets["ORG_MARSEC"].size() == 5 && sum(sets["ORG_MARSEC"]) == 36 + 35 + 32 + 32 + 38,
	      "Marsec armour is five pieces of 36, 35, 32, 32 and 38");
	check(sets["ORG_X-COM"].size() == 5 && sum(sets["ORG_X-COM"]) == 65 + 75 + 65 + 65 + 75,
	      "X-COM armour is five pieces of 65, 75, 65, 65 and 75");
	check(weights["ORG_MARSEC"] == 6 + 12 + 5 + 5 + 4, "Marsec armour weighs 32 in all");
	check(sets["ORG_MEGAPOL"].size() == 5 && sum(sets["ORG_MEGAPOL"]) == 42 + 45 + 38 + 38 + 44,
	      "Megapol armour is five pieces of 42, 45, 38, 38 and 44");
}

void testRaidMissions(GameState &state)
{
	std::cout << "Case: organisation raid missions\n";
	// UFO2P.EXE 0x6fdd0: the infiltration graph keeps 55 days besides the current value
	{
		StateRef<Organisation> org = {&state, "ORG_MARSEC"};
		auto savedHistory = org->infiltrationHistory;
		for (int day = 0; day < 70; day++)
		{
			org->infiltrationValue = day;
			org->updateDailyInfiltrationHistory();
		}
		check(org->infiltrationHistory.size() == 55 && org->infiltrationHistory.front() == 69 &&
		          org->infiltrationHistory.back() == 15,
		      "the infiltration history keeps the last 55 days");
		org->infiltrationHistory = savedHistory;
		org->infiltrationValue = 0;
	}
	auto &rules = state.organisation_raid_rules;
	// UFO2P.EXE 0x92ef5: at most 2 craft, armed flyers in table order, police hovercar first
	check(rules.max_attack_vehicles == 2, "an illegal flyer mission sends at most 2 craft");
	check(!rules.attack_vehicle_types.empty() &&
	          rules.attack_vehicle_types.front().id == "VEHICLETYPE_POLICE_HOVERCAR" &&
	          rules.attack_vehicle_types.size() == 5,
	      "the armed flyers are the police hovercar, Phoenix, hoverbike, Valkyrie and Hawk");

	// UFO2P.EXE 0x636d0: harder difficulties pick further right in the tables
	auto savedDifficulty = state.difficulty;
	double means[2] = {0, 0};
	bool inRange = true;
	for (int d = 0; d < 2; d++)
	{
		state.difficulty = d == 0 ? 0 : 4;
		for (int i = 0; i < 2000; i++)
		{
			int column = Organisation::rollRaidMissionColumn(state);
			inRange = inRange && column >= 0 && column <= 9;
			means[d] += column / 2000.0;
		}
	}
	state.difficulty = savedDifficulty;
	check(inRange, "the column is always 0-9");
	check(means[0] > 4.0 && means[0] < 5.0, "on the easiest difficulty the column averages 4.5");
	check(means[1] > 6.5, "on the hardest it leans to the right");

	// UFO2P.EXE 0x930cd: the target turns against the attacker's worst enemy
	StateRef<Organisation> megapol = {&state, "ORG_MEGAPOL"};
	StateRef<Organisation> sirius = {&state, "ORG_CULT_OF_SIRIUS"};
	StateRef<Organisation> marsec = {&state, "ORG_MARSEC"};
	StateRef<Building> target;
	for (auto &b : state.cities["CITYMAP_HUMAN"]->buildings)
	{
		if (b->owner == marsec)
		{
			target = b;
			break;
		}
	}
	check((bool)target, "Marsec owns a building");
	if (target)
	{
		auto savedMegapol = megapol->current_relations;
		auto savedMarsec = marsec->current_relations;
		for (auto &o : state.organisations)
		{
			megapol->current_relations[{&state, o.first}] = 0;
		}
		megapol->current_relations[sirius] = -90;
		marsec->current_relations[megapol] = 10;
		marsec->current_relations[sirius] = 0;
		Organisation::RaidMission incite(0, OrganisationRaid::Type::Incite, target);
		incite.execute(state, {&state, "CITYMAP_HUMAN"}, megapol);
		check(marsec->getRelationTo(sirius) == -25,
		      "the target's relation to the attacker's worst enemy drops by 25");
		marsec->current_relations[sirius] = 20;
		incite.execute(state, {&state, "CITYMAP_HUMAN"}, megapol);
		check(marsec->getRelationTo(sirius) == 20, "unless it likes that enemy more");
		megapol->current_relations = savedMegapol;
		marsec->current_relations = savedMarsec;
	}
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

// The original moves its clock on by the speed setting in 36ths of a second a frame, at one frame
// a BIOS clock tick (1193182 / 65536 a second). Our frame rate must not change the game's speed.
void testFramePacer()
{
	std::cout << "Frame pacing:\n";
	auto ticksIn = [](unsigned speed, unsigned fps, unsigned seconds)
	{
		FramePacer pacer;
		uint64_t ticks = 0;
		for (unsigned frame = 0; frame < fps * seconds; frame++)
		{
			ticks += pacer.ticksForFrame(speed, fps);
		}
		return ticks;
	};
	const unsigned seconds = 3600;
	// Exact game ticks in an hour of real time at a speed, whatever the frame rate
	auto perHour = [&](unsigned speed)
	{ return uint64_t(speed) * TICKS_MULTIPLIER * 1193182 * seconds / 65536; };
	for (unsigned fps : {30u, 60u, 144u, 240u})
	{
		for (unsigned speed : {1u, 2u, 4u, 6u})
		{
			check(ticksIn(speed, fps, seconds) == perHour(speed),
			      format("speed {} at {} fps gives {} ticks an hour", speed, fps, perHour(speed)));
		}
		check(ticksIn(0, fps, seconds) == 0, format("paused at {} fps gives no ticks", fps));
	}
	// Speed 2 is about real time: 3600 game seconds and 41 more an hour
	const uint64_t speed2Hour = ticksIn(2, 60, seconds);
	check(speed2Hour / TICKS_PER_SECOND == 3641,
	      format("an hour at speed 2 is {} game seconds", speed2Hour / TICKS_PER_SECOND));
	// At 60 fps, speed 1 gives 1 or 2 ticks a frame, never a long gap
	FramePacer pacer;
	unsigned least = UINT_MAX, most = 0;
	for (int frame = 0; frame < 600; frame++)
	{
		unsigned t = pacer.ticksForFrame(1, 60);
		least = std::min(least, t);
		most = std::max(most, t);
	}
	check(least == 1 && most == 2,
	      format("speed 1 at 60 fps: {} to {} ticks a frame", least, most));
}

// City combat (UFO2P.EXE 0x5bcb0 modules, 0x5bda0 spread)
void testVehicleAccuracy(GameState &state)
{
	std::cout << "Craft accuracy:\n";
	// Targeting modules: the Nth best divided by N
	std::vector<sp<VEquipmentType>> modules;
	for (auto &pair : state.vehicle_equipment)
	{
		if (pair.second->type == EquipmentSlotType::VehicleGeneral &&
		    pair.second->accuracy_modifier > 0)
		{
			modules.push_back(pair.second);
		}
	}
	std::sort(modules.begin(), modules.end(),
	          [](const sp<VEquipmentType> &a, const sp<VEquipmentType> &b)
	          { return a->accuracy_modifier < b->accuracy_modifier; });
	check(!modules.empty(), format("{} kinds of targeting module", modules.size()));
	if (!modules.empty())
	{
		auto best = modules.front();
		const int one = 100 - best->accuracy_modifier;
		auto anyType = state.vehicle_types.begin()->second;
		std::vector<sp<VEquipmentType>> fitted = {best};
		check(anyType->getAccuracy(fitted.begin(), fitted.end()) == one,
		      format("one {} gives {}%", best->name, one));
		fitted = {best, best, best};
		const int three = std::min(100, one + one / 2 + one / 3);
		check(anyType->getAccuracy(fitted.begin(), fitted.end()) == three,
		      format("three give {}% (1 + 1/2 + 1/3)", three));
	}
	// Spread: the weapon's inaccuracy, x75% stopped, x115% at speed, x7 at a cloaked craft
	check(Vehicle::getShotSpread(40, 0, 10, false, 0, true) == 30, "stopped: 40 -> 30");
	check(Vehicle::getShotSpread(40, 5, 10, false, 0, true) == 34, "slow: 40 -> 34");
	check(Vehicle::getShotSpread(40, 10, 10, false, 0, true) == 46, "full speed: 40 -> 46");
	check(Vehicle::getShotSpread(40, 10, 10, true, 0, true) == 322, "at a cloaked craft: x7");
	check(Vehicle::getShotSpread(40, 10, 10, false, 50, true) == 23, "a 50% module halves it");
	// Vanilla: the original's inverted rule
	check(Vehicle::getShotSpread(40, 10, 10, false, 0, false) == 0,
	      "vanilla: no module never misses");
	check(Vehicle::getShotSpread(40, 10, 10, false, 30, false) == 13,
	      "vanilla: a 30% module keeps 30% of it");
}

// UFO2P.EXE 0x5c880: an owner that isn't hostile to X-COM passes over a Transtellar craft
// carrying an X-COM agent
void testTaxiNotTargeted(GameState &state)
{
	std::cout << "Case: a taxi carrying X-COM agents\n";
	StateRef<City> human{&state, "CITYMAP_HUMAN"};
	StateRef<Organisation> transport, shooterOrg;
	for (auto &o : state.organisations)
	{
		StateRef<Organisation> ref{&state, o.first};
		if (o.second->providesTransportationServices)
		{
			transport = ref;
		}
		else if (!shooterOrg && ref != state.getPlayer() && ref != state.getAliens() &&
		         ref != state.getCivilian())
		{
			shooterOrg = ref;
		}
	}
	StateRef<Agent> agent;
	for (auto &a : state.agents)
	{
		if (a.second->owner == state.getPlayer())
		{
			agent = {&state, a.first};
			break;
		}
	}
	if (!human || !transport || !shooterOrg || !agent)
	{
		check(false, "found a city, Transtellar, another organisation and an X-COM agent");
		return;
	}
	auto savedToTransport = shooterOrg->current_relations[transport];
	auto savedToPlayer = shooterOrg->current_relations[state.getPlayer()];
	shooterOrg->current_relations[transport] = -100;
	shooterOrg->current_relations[state.getPlayer()] = 0;
	auto shooter = human->placeVehicle(state, {&state, "VEHICLETYPE_POLICE_HOVERCAR"}, shooterOrg,
	                                   Vec3<float>{30.5f, 30.5f, 6.5f}, 0.0f);
	auto taxi = human->placeVehicle(state, {&state, "VEHICLETYPE_AIRTAXI"}, transport,
	                                Vec3<float>{33.5f, 30.5f, 6.5f}, 0.0f);
	auto picks = [&]()
	{
		auto t = shooter->findBestTarget(state);
		return t && t->getVehicle() == taxi;
	};
	check(picks(), "an organisation hostile to Transtellar picks its empty taxi");
	taxi->currentAgents.insert(agent);
	check(!picks(), "but not with an X-COM agent aboard, while it isn't hostile to X-COM");
	shooterOrg->current_relations[state.getPlayer()] = -100;
	check(picks(), "one hostile to X-COM picks the taxi anyway");
	taxi->currentAgents.erase(agent);
	shooterOrg->current_relations[transport] = savedToTransport;
	shooterOrg->current_relations[state.getPlayer()] = savedToPlayer;
}

// A UFO flies after the craft it picked, if that craft is armed (UFO2P.EXE 0x58eb0)
void testUfoChase(GameState &state)
{
	std::cout << "Case: a UFO chasing the craft it picked\n";
	StateRef<City> human{&state, "CITYMAP_HUMAN"};
	StateRef<VEquipmentType> gun;
	for (auto &e : state.vehicle_equipment)
	{
		if (e.second->type == EquipmentSlotType::VehicleWeapon)
		{
			gun = {&state, e.first};
			break;
		}
	}
	if (!human || !gun)
	{
		check(false, "found the city and a craft weapon");
		return;
	}
	auto ufo = human->placeVehicle(state, {&state, "VEHICLETYPE_ALIEN_SCOUT"}, state.getAliens(),
	                               Vec3<float>{40.5f, 40.5f, 8.5f}, 0.0f);
	auto taxi = human->placeVehicle(state, {&state, "VEHICLETYPE_AIRTAXI"}, state.getCivilian(),
	                                Vec3<float>{44.5f, 40.5f, 8.5f}, 0.0f);
	auto hawk = human->placeVehicle(state, {&state, "VEHICLETYPE_HAWK_AIR_WARRIOR"},
	                                state.getPlayer(), Vec3<float>{40.5f, 45.5f, 8.5f}, 0.0f);
	for (auto it = taxi->equipment.begin(); it != taxi->equipment.end();)
	{
		if ((*it)->type->type == EquipmentSlotType::VehicleWeapon)
		{
			it = taxi->equipment.erase(it);
		}
		else
		{
			++it;
		}
	}
	if (!Vehicle::isArmed(*hawk))
	{
		hawk->addEquipment(state, gun);
	}
	check(!Vehicle::isArmed(*taxi) && Vehicle::isArmed(*hawk), "the taxi is unarmed, the Hawk armed");
	ufo->clearMissions(state);
	auto chasing = [&](const sp<Vehicle> &t)
	{
		return !ufo->missions.empty() &&
		       ufo->missions.front().type == VehicleMission::MissionType::AttackVehicle &&
		       !ufo->missions.front().cancelled && ufo->missions.front().targetVehicle.get() == t.get();
	};
	ufo->fireTarget = taxi;
	ufo->updateUfoChase(state);
	check(ufo->missions.empty(), "an unarmed pick isn't chased");
	ufo->fireTarget = hawk;
	ufo->updateUfoChase(state);
	check(chasing(hawk), "an armed pick is chased");
	ufo->fireTarget = taxi;
	ufo->updateUfoChase(state);
	check(!ufo->missions.empty() && ufo->missions.front().cancelled,
	      "the chase ends when the pick changes");
	ufo->popFinishedMissions(state);
	check(ufo->missions.empty(), "and comes off the list");

	// Only UFOs chase on their own (mode 6 is the only one with the chase byte, 0x12d905)
	auto police = human->placeVehicle(state, {&state, "VEHICLETYPE_POLICE_HOVERCAR"},
	                                  state.getAliens(), Vec3<float>{48.5f, 40.5f, 8.5f}, 0.0f);
	police->clearMissions(state);
	police->fireTarget = hawk;
	police->updateUfoChase(state);
	check(police->missions.empty(), "other craft don't chase what they pick");
	for (auto &v : {ufo, taxi, hawk, police})
	{
		v->die(state, true);
	}
}

// Picking a target (UFO2P.EXE 0x58930)
void testVehicleTargetChoice()
{
	std::cout << "Craft target choice:\n";
	check(Vehicle::targetSearchRange(Vehicle::AttackMode::Defensive) == 8 &&
	          Vehicle::targetSearchRange(Vehicle::AttackMode::Standard) == 15 &&
	          Vehicle::targetSearchRange(Vehicle::AttackMode::Aggressive) == 40,
	      "search ranges 8, 15 and 40 tiles");
	const Vec3<float> us{10, 10, 5};
	// 2 tiles away is -64; 3 tiles is -96
	check(Vehicle::targetScore(us, {12, 10, 5}, false, {}, 0) == -64, "2 tiles away scores -64");
	check(Vehicle::targetScore(us, {10, 10, 7}, false, {}, 0) == -32,
	      "2 levels up counts 16 a level");
	check(Vehicle::targetScore(us, {13, 10, 5}, true, {}, 0) == 104,
	      "a craft attacking us gets 200");
	check(Vehicle::targetScore(us, {13, 10, 5}, false, {20, 20}, 5) == 204,
	      "each weapon adds 10 x (damage - our jamming)");

	// Weapon range and aim-ahead at a craft (0x59e20)
	check(Vehicle::weaponDistance(us, {12, 11, 5}) == 64.0f &&
	          Vehicle::weaponDistance(us, {10, 10, 8}) == 48.0f,
	      "weapon distance is the largest gap, 32 a tile and 16 a level");
	{
		// 1 voxel a tick east: a city update (2 x TICKS_MULTIPLIER ticks) moves it 8 voxels
		Vec3<float> velocity = {(float)TICK_SCALE, 0.0f, 0.0f};
		float perUpdate = 2.0f * TICKS_MULTIPLIER / 32.0f;
		auto led = Vehicle::leadTarget(us, velocity, 100.0f, 30);
		check(std::abs(led.x - (10.0f + 3 * perUpdate)) < 0.001f && led.y == 10.0f,
		      "a shot 100 away at speed 30 leads by 3 updates of movement");
		check(Vehicle::leadTarget(us, velocity, 29.0f, 30) == us,
		      "a target closer than one update's flight isn't led");
	}
	using AM = Vehicle::AttackMode;
	check(Vehicle::keepsOrderedTarget(AM::Standard, false) &&
	          Vehicle::keepsOrderedTarget(AM::Aggressive, false),
	      "standard and aggressive craft keep an ordered target that isn't hostile");
	check(!Vehicle::keepsOrderedTarget(AM::Defensive, false) &&
	          !Vehicle::keepsOrderedTarget(AM::Evasive, false) &&
	          Vehicle::keepsOrderedTarget(AM::Defensive, true),
	      "defensive and evasive craft drop it unless it is hostile");

	// Where a shot at a building aims (0x5a5a0)
	{
		Rect<int> bounds = {20, 20, 24, 24};
		std::set<Vec3<int>> parts = {{21, 22, 3}, {21, 22, 6}, {23, 23, 2}, {20, 20, 0}};
		Vec3<int> tile;
		check(Vehicle::buildingAimTile(parts, bounds, {21, 22}, tile) &&
		          tile == Vec3<int>{21, 22, 3},
		      "a building shot takes the lowest part of its column");
		check(Vehicle::buildingAimTile(parts, bounds, {22, 21}, tile) &&
		          tile == Vec3<int>{23, 23, 2},
		      "with none there, it scans on from that column");
		std::set<Vec3<int>> groundOnly = {{20, 20, 0}, {22, 21, 0}};
		check(Vehicle::buildingAimTile(groundOnly, bounds, {23, 23}, tile) &&
		          tile == Vec3<int>{20, 20, 0},
		      "failing that, the highest part from the building's corner");
		check(!Vehicle::buildingAimTile({}, bounds, {20, 20}, tile), "no parts, no shot");
	}
}

// Battle map sector layout (UFO2P.EXE 0xb0f70, pickers 0xb1820 and 0xb1a00)
void testSectorLayout(GameState &state)
{
	std::cout << "Battle map sector layout:\n";
	std::vector<Vec3<int>> sizes = {{1, 1, 1}, {2, 2, 1}, {2, 2, 1}, {1, 1, 1}, {4, 1, 1}};
	std::vector<int> uses = {1, 1, 1, 1, 1};
	Vec3<int> map = {3, 3, 1};
	check(BattleMap::countOriginalCandidates(sizes, uses, map, true) == 2 &&
	          BattleMap::countOriginalCandidates(sizes, uses, map, false) == 4,
	      "candidates fit the map: 2 of the largest, 4 in all");
	check(BattleMap::pickOriginalSector(sizes, uses, map, true, 0) == 1 &&
	          BattleMap::pickOriginalSector(sizes, uses, map, true, 1) == 1 &&
	          BattleMap::pickOriginalSector(sizes, uses, map, true, 2) == 2,
	      "rolls 0 and 1 both give the first largest sector, 2 the second");
	check(BattleMap::pickOriginalSector(sizes, uses, map, false, 0) == 0 &&
	          BattleMap::pickOriginalSector(sizes, uses, map, false, 2) == 1 &&
	          BattleMap::pickOriginalSector(sizes, uses, map, false, 4) == 3,
	      "the filler counts down through every sector that fits");
	uses[1] = 0;
	check(BattleMap::pickOriginalSector(sizes, uses, map, true, 0) == 2,
	      "a sector with no uses left isn't picked");

	// Every map laid out at its own largest size: sectors inside the map, never overlapping
	int maps = 0, complete = 0;
	bool tidy = true;
	for (auto &m : state.battle_maps)
	{
		auto size = m.second->max_battle_size;
		if (m.second->sectors.empty() || size.x <= 0 || size.y <= 0 || size.z <= 0)
		{
			continue;
		}
		maps++;
		std::vector<sp<BattleMapSector>> secMap;
		if (m.second->generateOriginalLayout(secMap, size, state))
		{
			complete++;
		}
		std::vector<int> cover(size.x * size.y * size.z, 0);
		for (int z = 0; z < size.z; z++)
			for (int y = 0; y < size.y; y++)
				for (int x = 0; x < size.x; x++)
				{
					auto &s = secMap[x + y * size.x + z * size.x * size.y];
					if (!s)
						continue;
					if (x + s->size.x > size.x || y + s->size.y > size.y || z + s->size.z > size.z)
					{
						tidy = false;
						continue;
					}
					for (int dz = 0; dz < s->size.z; dz++)
						for (int dy = 0; dy < s->size.y; dy++)
							for (int dx = 0; dx < s->size.x; dx++)
								if (++cover[(x + dx) + (y + dy) * size.x +
								            (z + dz) * size.x * size.y] > 1)
									tidy = false;
				}
	}
	printf("    %d of %d maps complete at their largest size\n", complete, maps);
	check(tidy, "laid-out sectors stay on the map and never overlap");
}

// Craft between dimensions (UFO2P.EXE 0x3ac90 entering, 0x6eef0 arriving)
void testGateTravel(GameState &state)
{
	std::cout << "Travel through the gates:\n";
	check(Vehicle::ticksToDimensionArrival(0) == TICKS_PER_DAY &&
	          Vehicle::ticksToDimensionArrival(TICKS_PER_DAY - 1) == 1 &&
	          Vehicle::ticksToDimensionArrival(3 * TICKS_PER_DAY + 100) == TICKS_PER_DAY - 100,
	      "a craft comes out at the start of the next day");

	auto alienCity = StateRef<City>{&state, "CITYMAP_ALIEN"};
	auto human = StateRef<City>{&state, "CITYMAP_HUMAN"};
	check(alienCity->initial_portals.front() == Vec3<int>{94, 43, 9},
	      "alien gate 0 is the original's slot 0, linked to human gate 0");

	// Which alien building an arriving craft heads for
	std::vector<std::pair<StateRef<ResearchTopic>, unsigned>> saved;
	auto complete = [&](const UString &id)
	{
		StateRef<ResearchTopic> t = {&state, id};
		saved.emplace_back(t, t->man_hours_progress);
		t->man_hours_progress = t->man_hours;
	};
	auto topicOf = [](StateRef<Building> b) { return b ? b->accessTopic.id : UString("none"); };
	bool noneAtFirst = !Vehicle::nextAlienBuilding(state, alienCity);
	complete("RESEARCH_ALIEN_BUILDING_0");
	auto first = Vehicle::nextAlienBuilding(state, alienCity);
	complete("RESEARCH_UNLOCK_ALIEN_BUILDING_1");
	auto afterWin = Vehicle::nextAlienBuilding(state, alienCity);
	complete("RESEARCH_ALIEN_BUILDING_1");
	auto second = Vehicle::nextAlienBuilding(state, alienCity);
	printf("    %s, then %s after its mission, then %s\n", topicOf(first).c_str(),
	       topicOf(afterWin).c_str(), topicOf(second).c_str());
	for (auto it = saved.rbegin(); it != saved.rend(); it++)
	{
		it->first->man_hours_progress = it->second;
	}
	check(noneAtFirst && topicOf(first) == "RESEARCH_ALIEN_BUILDING_0" && !afterWin &&
	          topicOf(second) == "RESEARCH_ALIEN_BUILDING_1",
	      "an arriving craft heads for the first researched building whose mission isn't won");

	// A craft chasing one that dies stops, and goes home once no alien craft is left
	auto hawk = human->placeVehicle(state, {&state, "VEHICLETYPE_HAWK_AIR_WARRIOR"},
	                                state.getPlayer(), Vec3<float>{60.5f, 60.5f, 9.5f});
	auto ufo = human->placeVehicle(state, {&state, "VEHICLETYPE_ALIEN_PROBE"}, state.getAliens(),
	                               Vec3<float>{60.5f, 70.5f, 9.5f});
	if (!hawk || !ufo)
	{
		check(false, "placed a Hawk and a UFO");
		return;
	}
	hawk->setMission(state,
	                 VehicleMission::attackVehicle(state, *hawk, StateRef<Vehicle>{&state, ufo}));
	bool otherAliens = false;
	for (auto &v : state.vehicles)
	{
		otherAliens = otherAliens || (v.second != ufo && v.second->owner == state.getAliens() &&
		                              v.second->city == human && v.second->tileObject);
	}
	ufo->die(state, true);
	bool stopped = hawk->missions.empty() ||
	               hawk->missions.front().type != VehicleMission::MissionType::AttackVehicle;
	bool goesHome = !hawk->missions.empty() &&
	                hawk->missions.front().type == VehicleMission::MissionType::GotoBuilding;
	printf("    other alien craft in the city: %d, heading home: %d\n", (int)otherAliens,
	       (int)goesHome);
	check(stopped, "a craft whose target dies stops chasing it");
	check(otherAliens || goesHome, "with no alien craft left in the city, it heads home");
}

// The human city's dimension gates (UFO2P.EXE 0x6eb10 placement, 0x70790 movement)
void testPortals(GameState &state)
{
	std::cout << "Dimension gates:\n";
	auto city = StateRef<City>{&state, "CITYMAP_HUMAN"};
	auto anchorOf = [](const sp<Doodad> &d)
	{
		return Vec3<int>{(int)floorf(d->position.x), (int)floorf(d->position.y),
		                 (int)floorf(d->position.z)};
	};
	bool placedOk = true, movedOk = true, someMoved = false;
	for (int run = 0; run < 20; run++)
	{
		for (auto &p : city->portals)
		{
			p->remove(state);
		}
		city->portals.clear();
		city->generatePortals(state);
		if (city->portals.size() != 3)
		{
			placedOk = false;
			continue;
		}
		std::vector<Vec3<int>> before;
		for (auto &p : city->portals)
		{
			auto a = anchorOf(p);
			before.push_back(a);
			placedOk = placedOk && a.x >= 20 && a.x <= 117 && a.y >= 20 && a.y <= 117 && a.z >= 2 &&
			           a.z <= 7 && city->canPlacePortal(a);
		}
		city->generatePortals(state);
		const int range = City::portalMoveRange(state.gameTime.getWeek());
		for (size_t i = 0; i < city->portals.size() && i < before.size(); i++)
		{
			auto a = anchorOf(city->portals[i]);
			someMoved = someMoved || a != before[i];
			if (a != before[i])
			{
				movedOk = movedOk && std::abs(a.x - before[i].x) <= range &&
				          std::abs(a.y - before[i].y) <= range && a.x >= 10 && a.x <= 130 &&
				          a.y >= 10 && a.y <= 130 && a.z >= 2 && a.z <= 8 &&
				          city->canPlacePortal(a);
			}
		}
		movedOk = movedOk && city->portals.size() == 3;
	}
	check(placedOk, "three gates start on the original's map, levels 2 to 7, clear of scenery");
	check(movedOk && someMoved,
	      "a move keeps each gate within 2 x week + 15 tiles, levels 2 to 8, clear of scenery");
	check(!state.cities[StateRef<City>{&state, "CITYMAP_ALIEN"}.id]->initial_portals.empty(),
	      "the alien city's gates are fixed");
}

void testBuildingRebuild(GameState &state)
{
	std::cout << "Building rebuild:\n";
	auto city = state.current_city;
	auto player = state.getPlayer();
	// An organisation's building with more tiles than its rebuilding rate
	sp<Building> building;
	std::vector<sp<Scenery>> tiles;
	for (auto &b : city->buildings)
	{
		if (b->owner == player || !b->owner || b->owner->rebuildingRate == 0)
		{
			continue;
		}
		tiles.clear();
		for (auto &s : city->scenery)
		{
			if (s->isAlive() && !s->damaged && s->type->value > 0 &&
			    b->bounds.within(Vec2<int>{s->initialPosition.x, s->initialPosition.y}))
			{
				tiles.push_back(s);
			}
		}
		if ((int)tiles.size() > (int)b->owner->rebuildingRate + 3)
		{
			building = b.getSp();
			break;
		}
	}
	check(building != nullptr, "found an organisation's building to damage");
	if (!building)
	{
		return;
	}
	auto owner = building->owner;
	const int rate = owner->rebuildingRate;
	const int damagedCount = rate + 3;
	tiles.resize(damagedCount);
	for (auto &s : tiles)
	{
		s->damaged = true;
	}
	const int balanceBefore = owner->balance;
	int restored = city->rebuildBuildings(state);
	int cost = 0, stillDamaged = 0;
	for (auto &s : tiles)
	{
		if (s->damaged)
		{
			stillDamaged++;
		}
		else
		{
			cost += 1000 * s->type->value;
		}
	}
	std::cout << "  " << owner->name << " rate " << rate << ": restored " << restored << ", "
	          << stillDamaged << " left, paid " << (balanceBefore - owner->balance) << "\n";
	check(restored == rate && stillDamaged == 3,
	      "an organisation restores up to its rebuilding rate per pass");
	check(balanceBefore - owner->balance == cost,
	      "each restored tile costs 1000 x its type's value");
	restored = city->rebuildBuildings(state);
	check(restored == 3, "the next pass restores the rest");
	owner->balance = balanceBefore;

	// X-COM isn't charged
	for (auto &b : city->buildings)
	{
		if (b->owner != player)
		{
			continue;
		}
		for (auto &s : city->scenery)
		{
			if (s->isAlive() && !s->damaged && s->type->value > 0 &&
			    b->bounds.within(Vec2<int>{s->initialPosition.x, s->initialPosition.y}))
			{
				s->damaged = true;
				const int playerBefore = player->balance;
				restored = city->rebuildBuildings(state);
				check(restored == 1 && !s->damaged && player->balance == playerBefore,
				      "X-COM's buildings are rebuilt free");
				return;
			}
		}
	}
}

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

	testFramePacer();
	testVehicleAccuracy(*state);
	testTaxiNotTargeted(*state);
	testUfoChase(*state);
	testEntropyTargets(*state);
	testVehicleTargetChoice();
	testPortals(*state);
	testBuildingRebuild(*state);
	testSectorLayout(*state);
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
	testBattleDifficulty(*state);
	testBattleExperience(*state);
	testMindShield(*state);
	testEquipmentOrder(*state);
	testTwoMedikits(*state);
	testGasDoses(*state);
	testSixthArmourSlot(*state);
	testBodyParts(*state);
	testCraftDamage(*state);
	testGuardCount(*state);
	testCivilianCount(*state);
	testExplosionSpread();
	testSightRules();
	testTargetScore();
	testMarket(*state);
	testOverheads(*state);
	testRelations(*state);
	testRaidMissions(*state);
	testArmourSets(*state);
	testRetreatThreshold(*state);
	testMassAttack(*state);
	testSquadSides();
	testBattleMapSizes(*state);
	// Last, as it adds vehicles to the city
	testVehiclePurchase(*state);
	testGateTravel(*state);

	std::cout << (failures == 0 ? "ALL CHECKS PASSED\n" : "SOME CHECKS FAILED\n");
	return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
