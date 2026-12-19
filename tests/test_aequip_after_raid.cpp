// Standalone harness (not a ctest) recreating #588: the game crashed after a raid on Megapol,
// while the craft flew home, when the player opened an agent's equipment screen from the city and
// clicked a second agent. The save from the issue is long gone, so this plays it out afresh:
// three agents raid a Megapol building in their craft for a minute of real time, the battle ends
// and they fly home, and the equipment screen is opened on one of them and switched to each agent
// in turn, a few times over, drawn every frame. It renders in a hidden window:
//
//   OPENAPOC_HIDDEN_WINDOW=1 test_aequip_after_raid <common> <gamestate> [seconds of raid]
#include "forms/ui.h"
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "framework/stage.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battleunit.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/vehicle.h"
#include "game/state/city/vehiclemission.h"
#include "game/state/gamestate.h"
#include "game/state/gametime.h"
#include "game/state/rules/agenttype.h"
#include "game/state/rules/battle/battlemap.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include "game/ui/general/aequipscreen.h"
#include "library/strings.h"
#include <SDL.h>
#include <SDL_main.h>
#include <cstdio>

using namespace OpenApoc;

namespace
{

// The equipment screen, clicking through the agents every few frames as the player did
class ClickScreen : public AEquipScreen
{
	std::vector<sp<Agent>> agents;
	int frame = 0;
	size_t clicks = 0;

  public:
	ClickScreen(sp<GameState> state, std::vector<sp<Agent>> agents)
	    : AEquipScreen(state, agents.front()), agents(agents)
	{
	}
	void update() override
	{
		AEquipScreen::update();
		if (++frame % 5 != 0)
		{
			return;
		}
		auto &agent = agents[clicks % agents.size()];
		printf("  click %zu: %s (%s)\n", clicks, agent->name.c_str(),
		       agent->currentVehicle    ? agent->currentVehicle->name.c_str()
		       : agent->currentBuilding ? agent->currentBuilding->name.c_str()
		                                : "nowhere");
		selectAgent(agent);
		if (++clicks >= agents.size() * 4)
		{
			printf("Clicked through every agent 4 times without a crash\n");
			fw().shutdownFramework();
		}
	}
};

// Stands in for the city view under the screen, and opens the screen at once
class BaseStage : public Stage
{
	sp<GameState> state;
	std::vector<sp<Agent>> agents;
	bool pushed = false;

  public:
	BaseStage(sp<GameState> state, std::vector<sp<Agent>> agents) : state(state), agents(agents) {}
	void begin() override {}
	void pause() override {}
	void resume() override {}
	void finish() override {}
	void eventOccurred(Event *) override {}
	bool isTransition() override { return false; }
	void update() override
	{
		if (!pushed)
		{
			pushed = true;
			fw().stageQueueCommand({StageCmd::Command::PUSH, mksp<ClickScreen>(state, agents)});
		}
	}
	void render() override {}
};

} // namespace

int main(int argc, char **argv)
{
	config().addPositionalArgument("common", "Common gamestate to load");
	config().addPositionalArgument("gamestate", "Gamestate to load");
	config().addPositionalArgument("seconds", "Seconds of the raid");
	if (config().parseOptions(argc, argv))
	{
		return EXIT_FAILURE;
	}
	int seconds = config().getString("seconds").empty()
	                  ? 60
	                  : Strings::toInteger(config().getString("seconds"));
	setvbuf(stdout, nullptr, _IONBF, 0);
	{
		up<Framework> fw(new Framework(UString(argv[0]), true));
		auto state = mksp<GameState>();
		if (!state->loadGame(config().getString("common")) ||
		    !state->loadGame(config().getString("gamestate")))
		{
			printf("Failed to load the game\n");
			return EXIT_FAILURE;
		}
		state->startGame();
		state->initState();
		state->fillPlayerStartingProperty();
		state->fillOrgStartingProperty();

		StateRef<Organisation> megapol{state.get(), "ORG_MEGAPOL"};
		StateRef<Building> building;
		for (auto &b : state->current_city->buildings)
		{
			if (b->owner == megapol && b->battle_map)
			{
				building = {state.get(), b};
				break;
			}
		}
		StateRef<Vehicle> craft;
		for (auto &v : state->vehicles)
		{
			if (v.second->owner == state->getPlayer() && v.second->getMaxPassengers() >= 3)
			{
				craft = {state.get(), v.first};
				break;
			}
		}
		if (!building || !craft)
		{
			printf("No Megapol building or no X-COM craft\n");
			return EXIT_FAILURE;
		}
		// Three soldiers go on the raid in the craft; the rest stay at the base
		std::list<StateRef<Agent>> raiders;
		std::vector<sp<Agent>> everyone;
		for (auto &a : state->agents)
		{
			if (a.second->type->role != AgentType::Role::Soldier ||
			    a.second->owner != state->getPlayer())
			{
				continue;
			}
			everyone.push_back(a.second);
			if (raiders.size() < 3)
			{
				a.second->enterVehicle(*state, craft);
				raiders.emplace_back(state.get(), a.first);
			}
		}
		printf("Raid on %s with %zu agents in %s; %zu soldiers in all\n", building.id.c_str(),
		       raiders.size(), craft->name.c_str(), everyone.size());
		megapol->current_relations[state->getPlayer()] = -100.0f;
		Battle::beginBattle(*state, false, megapol, raiders, nullptr, nullptr, nullptr, craft,
		                    building);
		if (!state->current_battle)
		{
			printf("The raid didn't start\n");
			return EXIT_FAILURE;
		}
		state->current_battle->setMode(Battle::Mode::RealTime);
		Battle::enterBattle(*state);
		for (int i = 0; i < seconds * 8; i++)
		{
			state->update(TICKS_PER_SECOND / 8);
		}
		int down = 0;
		for (auto &u : state->current_battle->units)
		{
			if (u.second->owner == state->getPlayer() && !u.second->isConscious())
			{
				down++;
			}
		}
		printf("Raid over after %d s, %d agents down\n", seconds, down);
		Battle::finishBattle(*state);
		Battle::exitBattle(*state);
		// In the air with its agents: the battle leaves the craft where it was, at the base, so
		// it's sent off (to the raided building) and the screen opened once it's flying
		if (craft->currentBuilding)
		{
			auto destination =
			    craft->currentBuilding == craft->homeBuilding ? building : craft->homeBuilding;
			craft->setMission(*state, VehicleMission::gotoBuilding(*state, *craft, destination));
		}
		for (int i = 0; i < 8 * 60 && craft->currentBuilding; i++)
		{
			state->update(TICKS_PER_SECOND / 8);
		}
		for (int i = 0; i < 8 * 5; i++)
		{
			state->update(TICKS_PER_SECOND / 8);
		}
		printf("%s is %s\n", craft->name.c_str(),
		       craft->currentBuilding ? "in a building" : "flying");
		fw->run(mksp<BaseStage>(state, everyone));
		UI::unload();
	}
	return 0;
}
