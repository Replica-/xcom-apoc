// Runs the staff orders of the hire/fire and transfer screens on a new game, then the city for
// some days, and checks that every reference to an agent still resolves.
//
// Upstream reports: #505, #605 (crash transferring scientists), #748 (staff fired at one base
// and hired at another kept their place in the old lab), #1300 ("Agent not found" after a
// transfer through the hire screen). The orders below are the same calls that
// RecruitScreen::executeOrders and TransferScreen::executeOrders make.

#include "framework/configfile.h"
#include "framework/filesystem.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/facility.h"
#include "game/state/city/research.h"
#include "game/state/city/vehicle.h"
#include "game/state/gamestate.h"
#include "game/state/gametime.h"
#include "game/state/rules/city/baselayout.h"
#include "game/state/rules/city/facilitytype.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include "library/strings.h"
#include <algorithm>
#include <iostream>
#include <sstream>
#include <thread>

using namespace OpenApoc;

namespace
{

int failures = 0;

void fail(const UString &what)
{
	LogError("FAIL: {0}", what);
	failures++;
}

StateRef<Building> makeSecondBase(GameState &state)
{
	for (auto &b : state.current_city->buildings)
	{
		if (b->base_layout && !b->base && !b->initialInfiltration && b->owner != state.getPlayer())
		{
			StateRef<Building> building = b;
			auto base = mksp<Base>(state, building);
			base->startingBase(state);
			base->name = "Base 2";
			UString id = Base::getPrefix() + "2";
			state.player_bases[id] = base;
			building->owner = state.getPlayer();
			building->base = {&state, id};
			return building;
		}
	}
	return {};
}

StateRef<Lab> findLab(GameState &state, StateRef<Base> base, ResearchTopic::Type type)
{
	for (auto &f : base->facilities)
	{
		if (f->lab && f->lab->type == type)
		{
			return f->lab;
		}
	}
	return {};
}

sp<Facility> facilityOf(GameState &state, StateRef<Lab> lab, StateRef<Base> *baseOut = nullptr)
{
	for (auto &b : state.player_bases)
	{
		for (auto &f : b.second->facilities)
		{
			if (f->lab == lab)
			{
				if (baseOut)
				{
					*baseOut = {&state, b.first};
				}
				return f;
			}
		}
	}
	return nullptr;
}

std::vector<StateRef<Agent>> staffAt(GameState &state, StateRef<Building> home,
                                     AgentType::Role role)
{
	std::vector<StateRef<Agent>> result;
	for (auto &a : state.agents)
	{
		if (a.second->owner == state.getPlayer() && a.second->type->role == role &&
		    a.second->homeBuilding == home)
		{
			result.push_back({&state, a.first});
		}
	}
	return result;
}

void assign(StateRef<Lab> lab, StateRef<Agent> agent)
{
	agent->lab_assigned = lab;
	lab->assigned_agents.push_back(agent);
}

// RecruitScreen::executeOrders, list 8 (fired)
void fire(GameState &state, StateRef<Agent> agent)
{
	agent->die(state, true);
	agent->handleDeath(state);
}

// RecruitScreen::executeOrders and TransferScreen::executeOrders, staff to another base
void transfer(GameState &state, StateRef<Agent> agent, StateRef<Building> to)
{
	if (agent->lab_assigned)
	{
		StateRef<Lab> lab{&state, agent->lab_assigned};
		agent->lab_assigned->removeAgent(lab, agent);
	}
	agent->transfer(state, to);
}

bool agentExists(const GameState &state, const UString &id)
{
	return state.agents.find(id) != state.agents.end();
}

void checkReferences(GameState &state, const UString &when)
{
	for (auto &l : state.research.labs)
	{
		StateRef<Lab> lab{&state, l.first};
		StateRef<Base> base;
		auto facility = facilityOf(state, lab, &base);
		if (!facility)
		{
			fail(format("{0}: lab {1} is in no facility", when, l.first));
			continue;
		}
		if ((int)l.second->assigned_agents.size() > facility->type->capacityAmount)
		{
			fail(format("{0}: lab {1} has {2} staff, room for {3}", when, l.first,
			            l.second->assigned_agents.size(), facility->type->capacityAmount));
		}
		for (auto &a : l.second->assigned_agents)
		{
			if (!agentExists(state, a.id))
			{
				fail(format("{0}: lab {1} holds missing agent {2}", when, l.first, a.id));
				continue;
			}
			if (a->lab_assigned != lab)
			{
				fail(format("{0}: lab {1} holds {2}, who is assigned elsewhere", when, l.first,
				            a.id));
			}
			if (!a->homeBuilding || a->homeBuilding->base != base)
			{
				fail(format("{0}: lab {1} holds {2}, who lives at another base", when, l.first,
				            a.id));
			}
		}
	}
	for (auto &a : state.agents)
	{
		if (a.second->lab_assigned)
		{
			if (state.research.labs.find(a.second->lab_assigned.id) == state.research.labs.end())
			{
				fail(format("{0}: {1} is assigned to missing lab {2}", when, a.first,
				            a.second->lab_assigned.id));
				continue;
			}
			auto &list = a.second->lab_assigned->assigned_agents;
			if (std::find_if(list.begin(), list.end(), [&](const StateRef<Agent> &r)
			                 { return r.id == a.first; }) == list.end())
			{
				fail(format("{0}: {1} is assigned to {2} but not on its list", when, a.first,
				            a.second->lab_assigned.id));
			}
		}
	}
	for (auto &b : state.current_city->buildings)
	{
		for (auto &a : b->currentAgents)
		{
			if (!agentExists(state, a.id))
			{
				fail(format("{0}: building {1} holds missing agent {2}", when, b.id, a.id));
			}
		}
	}
	for (auto &v : state.vehicles)
	{
		for (auto &a : v.second->currentAgents)
		{
			if (!agentExists(state, a.id))
			{
				fail(format("{0}: vehicle {1} holds missing agent {2}", when, v.first, a.id));
			}
		}
	}
	for (auto &c : state.cities)
	{
		for (auto *selection :
		     {&c.second->cityViewSelectedSoldiers, &c.second->cityViewSelectedCivilians,
		      &c.second->cityViewSelectedBios, &c.second->cityViewSelectedPhysics,
		      &c.second->cityViewSelectedEngineers})
		{
			for (auto &a : *selection)
			{
				if (!agentExists(state, a.id))
				{
					fail(format("{0}: city {1} has missing agent {2} selected", when, c.first,
					            a.id));
				}
			}
		}
	}
}

void runCity(GameState &state, unsigned hours)
{
	for (unsigned h = 0; h < hours; h++)
	{
		auto end = state.gameTime.getTicks() + TICKS_PER_HOUR;
		while (state.gameTime.getTicks() < end)
		{
			if (state.canTurbo() && end - state.gameTime.getTicks() >= TICKS_PER_MINUTE * 5)
			{
				state.updateTurbo();
			}
			else
			{
				state.update(TICKS_PER_SECOND);
			}
			state.cleanUpDeathNote();
		}
		checkReferences(state, format("hour {0}", h + 1));
		if (failures > 20)
		{
			return;
		}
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
	auto gamestateName = config().getString("gamestate");
	auto commonName = config().getString("common");
	if (gamestateName.empty() || commonName.empty())
	{
		std::cerr << "Must provide common and gamestate\n";
		config().showHelp();
		return EXIT_FAILURE;
	}

	Framework fw("OpenApoc", false);

	auto state = mksp<GameState>();
	if (!state->loadGame(commonName) || !state->loadGame(gamestateName))
	{
		LogError("Failed to load the gamestate");
		return EXIT_FAILURE;
	}
	state->startGame();
	state->initState();
	state->fillPlayerStartingProperty();

	auto &s = *state;
	auto player = s.getPlayer();
	auto base1 = s.current_base;
	auto home1 = base1->building;
	auto home2 = makeSecondBase(s);
	if (!home2)
	{
		LogError("No building for a second base");
		return EXIT_FAILURE;
	}
	StateRef<Base> base2 = home2->base;

	// Fill every lab at the first base, and start research where there's a topic to do
	for (auto [type, role] :
	     {std::pair{ResearchTopic::Type::BioChem, AgentType::Role::BioChemist},
	      std::pair{ResearchTopic::Type::Physics, AgentType::Role::Physicist},
	      std::pair{ResearchTopic::Type::Engineering, AgentType::Role::Engineer}})
	{
		auto lab = findLab(s, base1, type);
		if (!lab)
		{
			LogError("Base 1 has no lab of type {0}", (int)type);
			return EXIT_FAILURE;
		}
		auto capacity = facilityOf(s, lab)->type->capacityAmount;
		for (auto &a : staffAt(s, home1, role))
		{
			if ((int)lab->assigned_agents.size() >= capacity)
			{
				break;
			}
			assign(lab, a);
		}
		if (type != ResearchTopic::Type::Engineering)
		{
			for (auto &t : s.research.topics)
			{
				if (t.second->type == type && !t.second->isComplete() && !t.second->current_lab &&
				    t.second->required_lab_size == lab->size &&
				    t.second->dependencies.satisfied(base1))
				{
					Lab::setResearch(lab, {&s, t.first}, state);
					break;
				}
			}
		}
		LogInfo("Lab {0}: {1} staff, project \"{2}\"", lab.id, lab->assigned_agents.size(),
		        lab->current_project ? lab->current_project->name : UString("none"));
	}
	checkReferences(s, "after assigning");

	auto bioLab = findLab(s, base1, ResearchTopic::Type::BioChem);
	auto physLab = findLab(s, base1, ResearchTopic::Type::Physics);
	auto engLab = findLab(s, base1, ResearchTopic::Type::Engineering);
	auto physLab2 = findLab(s, base2, ResearchTopic::Type::Physics);

	// Orders, as one confirm of the hire/fire screen and one of the transfer screen:
	// - #748: a physicist in a lab goes to base 2 (fired at base 1, hired at base 2 in the hire
	//   screen is a transfer)
	// - an engineer in a lab goes to base 2 by the transfer screen
	// - a biochemist in a lab is fired
	// - a soldier sitting in a craft at base 1 is fired, and one selected in the city view
	// - a new physicist is hired into base 2
	if (physLab->assigned_agents.empty() || engLab->assigned_agents.empty() ||
	    bioLab->assigned_agents.size() < 2)
	{
		LogError("Not enough staff in the labs to test with");
		return EXIT_FAILURE;
	}
	auto movedPhysicist = physLab->assigned_agents.front();
	auto movedEngineer = engLab->assigned_agents.front();
	auto firedBiochemist = bioLab->assigned_agents.front();
	auto physBefore = physLab->assigned_agents.size();
	auto engBefore = engLab->assigned_agents.size();
	auto bioBefore = bioLab->assigned_agents.size();

	auto soldiers = staffAt(s, home1, AgentType::Role::Soldier);
	if (soldiers.size() < 2)
	{
		LogError("Not enough soldiers to test with");
		return EXIT_FAILURE;
	}
	auto soldierInCraft = soldiers[0];
	auto selectedSoldier = soldiers[1];
	StateRef<Vehicle> craft;
	for (auto &v : s.vehicles)
	{
		if (v.second->owner == player && v.second->currentBuilding == home1 &&
		    v.second->getMaxPassengers() > v.second->getPassengers())
		{
			craft = {&s, v.first};
			break;
		}
	}
	if (craft)
	{
		soldierInCraft->enterVehicle(s, craft);
	}
	else
	{
		LogWarning("No craft at base 1 with room; firing a soldier in the base instead");
	}
	s.current_city->cityViewSelectedSoldiers.push_back(selectedSoldier);
	s.current_city->cityViewSelectedBios.push_back(firedBiochemist);

	StateRef<Agent> hiredPhysicist;
	for (auto &a : s.agents)
	{
		if (a.second->owner != player && a.second->type->role == AgentType::Role::Physicist &&
		    a.second->owner->hirableAgentTypes.count(a.second->type))
		{
			hiredPhysicist = {&s, a.first};
			break;
		}
	}

	auto movedPhysicistId = movedPhysicist.id;
	auto firedIds = std::vector<UString>{firedBiochemist.id, soldierInCraft.id, selectedSoldier.id};

	transfer(s, movedPhysicist, home2);
	if (hiredPhysicist)
	{
		hiredPhysicist->hire(s, home2);
	}
	fire(s, firedBiochemist);
	fire(s, soldierInCraft);
	fire(s, selectedSoldier);
	s.cleanUpDeathNote();
	transfer(s, movedEngineer, home2);

	checkReferences(s, "after the orders");
	for (auto &id : firedIds)
	{
		if (agentExists(s, id))
		{
			fail(format("fired agent {0} is still in the game", id));
		}
	}
	if (physLab->assigned_agents.size() != physBefore - 1 ||
	    engLab->assigned_agents.size() != engBefore - 1 ||
	    bioLab->assigned_agents.size() != bioBefore - 1)
	{
		fail("a lab didn't lose the staff member who left it");
	}

	// Let the transferred and hired staff walk over, and research run
	runCity(s, 72);

	if (movedPhysicist->currentBuilding != home2)
	{
		fail(format("transferred physicist {0} hasn't reached base 2", movedPhysicistId));
	}
	if (movedEngineer->currentBuilding != home2)
	{
		fail(format("transferred engineer {0} hasn't reached base 2", movedEngineer.id));
	}
	if (hiredPhysicist && hiredPhysicist->currentBuilding != home2)
	{
		fail(format("hired physicist {0} hasn't reached base 2", hiredPhysicist.id));
	}
	// #748: the old lab doesn't get its staff member back when they arrive
	if (physLab->assigned_agents.size() != physBefore - 1)
	{
		fail(format("base 1's physics lab has {0} staff after the transfer arrived, expected {1}",
		            physLab->assigned_agents.size(), physBefore - 1));
	}

	// The arrivals can be put to work at base 2, and the old lab can take a new member
	if (physLab2 && movedPhysicist->currentBuilding == home2)
	{
		assign(physLab2, movedPhysicist);
	}
	for (auto &a : staffAt(s, home1, AgentType::Role::Physicist))
	{
		if (!a->lab_assigned)
		{
			assign(physLab, a);
			break;
		}
	}
	checkReferences(s, "after reassigning");
	runCity(s, 24);

	// Dismantle a staffed lab with no project (the base screen allows it), then fire one of its
	// staff. Base::destroyFacility used to leave the lab in the game with its staff list.
	if (physLab2 && !physLab2->assigned_agents.empty())
	{
		if (physLab2->current_project)
		{
			Lab::setResearch(physLab2, {&s, ""}, state);
		}
		auto staffMember = physLab2->assigned_agents.front();
		auto labId = physLab2.id;
		auto facility = facilityOf(s, physLab2);
		base2->destroyFacility(s, facility->pos);
		if (s.research.labs.find(labId) != s.research.labs.end())
		{
			fail(format("dismantled lab {0} is still in the game", labId));
		}
		if (!staffMember->lab_assigned.id.empty())
		{
			fail(format("{0} is still assigned to dismantled lab {1}", staffMember.id, labId));
		}
		fire(s, staffMember);
		s.cleanUpDeathNote();
		checkReferences(s, "after dismantling a lab and firing its staff");
	}
	else
	{
		fail("no staffed physics lab at base 2 to dismantle");
	}

	// An older save: a lab that is in no facility, holding a fired agent; a real lab holding a
	// fired agent; and an agent assigned to a lab that is gone. Loading must clean all of it up.
	// These are taken out of the running state again once it is saved, as a lab holding a
	// missing agent crashes when the state is destroyed.
	auto orphan = mksp<Lab>();
	orphan->type = ResearchTopic::Type::BioChem;
	auto orphanId = Lab::generateObjectID(s);
	s.research.labs[orphanId] = orphan;
	orphan->assigned_agents.push_back({&s, UString("AGENT_999999")});
	bioLab->assigned_agents.push_back({&s, UString("AGENT_999998")});
	StateRef<Agent> strandedAgent;
	for (auto &a : staffAt(s, home1, AgentType::Role::BioChemist))
	{
		if (a->lab_assigned)
		{
			Lab::removeAgent(a->lab_assigned, a);
			a->lab_assigned = {&s, UString("LAB_999999")};
			strandedAgent = a;
			break;
		}
	}
	auto undoOldSave = [&]()
	{
		orphan->assigned_agents.clear();
		s.research.labs.erase(orphanId);
		bioLab->assigned_agents.remove_if([](const StateRef<Agent> &a)
		                                  { return a.id == "AGENT_999998"; });
		if (strandedAgent)
		{
			strandedAgent->lab_assigned.clear();
		}
	};

	// Save and load, and check again
	std::stringstream ss;
	ss << "openapoc_test_staff_orders-" << std::this_thread::get_id();
	auto tempPath = fs::temp_directory_path() / ss.str();
	UString path(tempPath.string());
	const bool saved = s.saveGame(path);
	undoOldSave();
	if (!saved)
	{
		fail("saving");
	}
	else
	{
		auto loaded = mksp<GameState>();
		if (!loaded->loadGame(path))
		{
			fail("loading");
		}
		else
		{
			loaded->initState();
			checkReferences(*loaded, "after loading");
		}
		fs::remove(tempPath);
	}

	if (failures)
	{
		LogError("test_staff_orders: {0} failure(s)", failures);
		return EXIT_FAILURE;
	}
	LogInfo("test_staff_orders: all checks passed");
	return EXIT_SUCCESS;
}
