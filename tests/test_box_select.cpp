// Standalone harness (not a ctest) for dragging a box over the battlescape to select units. It
// raids a Megapol building, opens the battle view and feeds it mouse events: a box over the whole
// map, a box over one soldier, a plain click and a ctrl-box. It renders in a hidden window:
//
//   OPENAPOC_HIDDEN_WINDOW=1 test_box_select <common> <gamestate>
#include "forms/ui.h"
#include "framework/configfile.h"
#include "framework/event.h"
#include "framework/framework.h"
#include "framework/keycodes.h"
#include "framework/stage.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battleunit.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/vehicle.h"
#include "game/state/gamestate.h"
#include "game/state/rules/agenttype.h"
#include "game/state/rules/battle/battlemap.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include "game/ui/tileview/battleview.h"
#include <SDL.h>
#include <SDL_main.h>
#include <algorithm>
#include <cstdio>

using namespace OpenApoc;

namespace
{

int failures = 0;

void check(bool ok, const char *what)
{
	printf("%s: %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
	{
		failures++;
	}
}

void mouse(BattleView &view, EventTypes type, Vec2<float> at)
{
	MouseEvent e(type);
	e.mouse().X = (int)at.x;
	e.mouse().Y = (int)at.y;
	e.mouse().DeltaX = e.mouse().DeltaY = 0;
	e.mouse().WheelVertical = e.mouse().WheelHorizontal = 0;
	e.mouse().Button = SDL_BUTTON(SDL_BUTTON_LEFT);
	view.eventOccurred(&e);
}

void drag(BattleView &view, Vec2<float> from, Vec2<float> to)
{
	mouse(view, EVENT_MOUSE_MOVE, from);
	mouse(view, EVENT_MOUSE_DOWN, from);
	mouse(view, EVENT_MOUSE_MOVE, to);
	mouse(view, EVENT_MOUSE_UP, to);
}

void key(BattleView &view, EventTypes type, int code)
{
	KeyboardEvent e(type);
	e.keyboard().KeyCode = code;
	e.keyboard().ScanCode = 0;
	e.keyboard().Modifiers = 0;
	view.eventOccurred(&e);
}

// Runs the checks over a few frames of the real view
class Driver : public Stage
{
	sp<GameState> state;
	sp<BattleView> view;
	int frame = 0;

  public:
	Driver(sp<GameState> state) : state(state) {}
	void begin() override {}
	void pause() override {}
	void resume() override {}
	void finish() override {}
	void eventOccurred(Event *) override {}
	bool isTransition() override { return false; }
	void render() override
	{
		if (view)
		{
			view->render();
		}
	}
	void update() override
	{
		if (!view)
		{
			view = mksp<BattleView>(state);
			view->begin();
		}
		view->update();
		if (++frame != 5)
		{
			return;
		}
		auto &battle = *state->current_battle;
		auto &selected = battle.battleViewSelectedUnits;
		std::vector<sp<BattleUnit>> soldiers;
		for (auto &u : battle.units)
		{
			if (u.second->owner == state->getPlayer() && u.second->isConscious())
			{
				soldiers.push_back(u.second);
			}
		}
		const size_t expected = std::min(soldiers.size(), (size_t)6);
		check(expected >= 2, "the raid put at least two soldiers on the map");
		view->setScreenCenterTile(soldiers.front()->position);
		view->setZLevel((int)soldiers.front()->position.z + 1);
		for (auto &u : soldiers)
		{
			const auto p = view->tileToOffsetScreenCoords(Vec3<float>{u->position});
			printf("  soldier on floor %.2f at screen %.0f,%.0f\n", u->position.z, p.x, p.y);
		}
		const Vec2<float> corner{5.0f, 5.0f};
		const Vec2<float> farCorner{(float)fw().displayGetWidth() - 5,
		                            (float)fw().displayGetHeight() * 0.6f};
		auto at = [this](const sp<BattleUnit> &u)
		{ return view->tileToOffsetScreenCoords(Vec3<float>{u->position}); };

		selected.clear();
		drag(*view, corner, farCorner);
		check(selected.size() == expected, "a box over the map selects the squad");

		selected.clear();
		const Vec2<float> first = at(soldiers.front());
		drag(*view, first - Vec2<float>{10, 30}, first + Vec2<float>{10, 5});
		bool hasFirst = false;
		for (auto &u : selected)
		{
			hasFirst = hasFirst || u.getSp() == soldiers.front();
		}
		check(hasFirst, "a small box selects the soldier under it");

		const size_t before = selected.size();
		drag(*view, corner, corner + Vec2<float>{40, 40});
		check(selected.size() == before, "an empty box leaves the selection alone");

		selected.clear();
		const Vec2<float> body = first - Vec2<float>{0, 12};
		mouse(*view, EVENT_MOUSE_MOVE, first);
		mouse(*view, EVENT_MOUSE_DOWN, first);
		check(selected.empty(), "nothing happens while the button is held");
		mouse(*view, EVENT_MOUSE_UP, first);
		check(!selected.empty(), "a click still selects on release");

		const size_t clicked = selected.size();
		key(*view, EVENT_KEY_DOWN, SDLK_LCTRL);
		view->update();
		drag(*view, corner, farCorner);
		key(*view, EVENT_KEY_UP, SDLK_LCTRL);
		check(selected.size() == expected && selected.size() >= clicked,
		      "a ctrl-box adds to the selection");

		// Part of a squad: a box round one soldier or two leaves the rest out, and marks them
		// before the button is released
		auto isSelected = [&](const sp<BattleUnit> &u)
		{
			return std::any_of(selected.begin(), selected.end(),
			                   [&](const StateRef<BattleUnit> &s) { return s.getSp() == u; });
		};
		size_t inBox = 0;
		Vec2<float> low = first - Vec2<float>{10, 30}, high = first + Vec2<float>{10, 5};
		selected.clear();
		mouse(*view, EVENT_MOUSE_MOVE, corner);
		drag(*view, corner, farCorner);
		mouse(*view, EVENT_MOUSE_DOWN, low);
		mouse(*view, EVENT_MOUSE_MOVE, high);
		inBox = selected.size();
		check(isSelected(soldiers.front()) && inBox < expected,
		      "a box round part of the squad selects only that part, while it is dragged");
		mouse(*view, EVENT_MOUSE_MOVE, farCorner);
		check(selected.size() > inBox, "a bigger box marks more of them at once");
		mouse(*view, EVENT_MOUSE_MOVE, high);
		check(selected.size() == inBox, "and a smaller one lets them go");
		mouse(*view, EVENT_MOUSE_UP, high);
		check(selected.size() == inBox, "they stay selected on release");

		// Turn based: no box, and a click acts at once
		battle.mode = Battle::Mode::TurnBased;
		selected.clear();
		drag(*view, corner, farCorner);
		check(selected.empty(), "no box in turn based play");
		mouse(*view, EVENT_MOUSE_MOVE, first);
		mouse(*view, EVENT_MOUSE_DOWN, first);
		check(!selected.empty(), "where a click selects as the button goes down");
		mouse(*view, EVENT_MOUSE_UP, first);
		battle.mode = Battle::Mode::RealTime;

		printf("%d failures\n", failures);
		fw().shutdownFramework();
	}
};

} // namespace

int main(int argc, char **argv)
{
	config().addPositionalArgument("common", "Common gamestate to load");
	config().addPositionalArgument("gamestate", "Gamestate to load");
	if (config().parseOptions(argc, argv))
	{
		return EXIT_FAILURE;
	}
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
		std::list<StateRef<Agent>> raiders;
		for (auto &a : state->agents)
		{
			if (a.second->type->role == AgentType::Role::Soldier &&
			    a.second->owner == state->getPlayer() && raiders.size() < 3)
			{
				a.second->enterVehicle(*state, craft);
				raiders.emplace_back(state.get(), a.first);
			}
		}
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
		state->update(1);
		fw->run(mksp<Driver>(state));
		UI::unload();
	}
	return failures ? EXIT_FAILURE : 0;
}
