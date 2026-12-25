// Standalone harness (not a ctest): plays parts of the real game in a hidden window and saves
// screenshots (screenshotNNN.png in the working folder), to look at what the tests can't judge.
//
//   OPENAPOC_HIDDEN_WINDOW=1 VIEW=skirmish PLAY="wait 1000; shot; click 300 200" test_play_view
//       <difficulty> <gamestate>
//
// VIEW=skirmish opens the skirmish screen and feeds it PLAY: wait MS, shot, click X Y, key CODE,
// quit. VIEW=leap has a Brainsucker leap at an agent beside it, on open floor, up a level and over
// something in the way (UFO_TYPE picks the map). VIEW=dogfight films a Valkyrie against a UFO.
// VIEW=turns plays TURNS rounds turn-based (SEED, UFO_TYPE), ending the player's turns with the
// E key, and prints how long each turn takes in real time.
#include "forms/ui.h"
#include "framework/configfile.h"
#include "framework/event.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "framework/stage.h"
#include "game/state/battle/ai/unitai.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battleunit.h"
#include "game/state/battle/battleunitmission.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/vehicle.h"
#include "game/state/city/vehiclemission.h"
#include "game/state/gamestate.h"
#include "game/state/gametime.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/shared/agent.h"
#include "game/state/tilemap/collision.h"
#include "game/state/tilemap/tilemap.h"
#include "game/state/tilemap/tileobject_battleunit.h"
#include "game/state/tilemap/tileobject_shadow.h"
#include "game/state/tilemap/tileobject_vehicle.h"
#include "game/ui/skirmish/skirmish.h"
#include "game/ui/tileview/battleview.h"
#include "game/ui/tileview/cityview.h"
#include "library/strings.h"
#include <glm/glm.hpp>
#include <SDL.h>
#include <SDL_main.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <random>
#include <sstream>
#include <thread>

using namespace OpenApoc;

namespace
{

void shoot()
{
	auto e = new KeyboardEvent(EVENT_KEY_DOWN);
	e->keyboard().KeyCode = SDLK_PRINTSCREEN;
	fw().pushEvent(e);
}

void press(int code)
{
	for (auto type : {EVENT_KEY_DOWN, EVENT_KEY_UP})
	{
		auto e = new KeyboardEvent(type);
		e->keyboard().KeyCode = code;
		fw().pushEvent(e);
	}
}

// Plays the PLAY script with real input events from its own thread
void playScript(std::string script)
{
	std::stringstream all(script);
	std::string line;
	while (std::getline(all, line, ';'))
	{
		std::stringstream s(line);
		std::string what;
		int a = 0, b = 0;
		s >> what >> a >> b;
		if (what == "wait")
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(a));
		}
		else if (what == "shot")
		{
			shoot();
			std::this_thread::sleep_for(std::chrono::milliseconds(700));
		}
		else if (what == "key")
		{
			press(a);
		}
		else if (what == "click")
		{
			for (auto type : {EVENT_MOUSE_MOVE, EVENT_MOUSE_DOWN, EVENT_MOUSE_UP})
			{
				auto e = new MouseEvent(type);
				e->mouse().X = a;
				e->mouse().Y = b;
				e->mouse().DeltaX = e->mouse().DeltaY = 0;
				e->mouse().WheelVertical = e->mouse().WheelHorizontal = 0;
				e->mouse().Button = type == EVENT_MOUSE_MOVE ? 0 : SDL_BUTTON(SDL_BUTTON_LEFT);
				fw().pushEvent(e);
				std::this_thread::sleep_for(std::chrono::milliseconds(120));
			}
		}
		else if (what == "quit")
		{
			break;
		}
	}
	fw().shutdownFramework();
}

class FilmStage : public Stage
{
  protected:
	sp<GameState> state;
	int frame = 0;
	int hold = 0;
	// Holds the game still for a few frames, as the screenshot is read back at the next one
	void film()
	{
		shoot();
		hold = 6;
	}
	virtual void step() = 0;
	virtual Stage &view() = 0;

  public:
	FilmStage(sp<GameState> state) : state(state) {}
	void begin() override { view().begin(); }
	void pause() override {}
	void resume() override {}
	void finish() override {}
	void eventOccurred(Event *) override {}
	bool isTransition() override { return false; }
	void render() override { view().render(); }
	void update() override
	{
		view().update();
		if (++frame < 10 || hold-- > 0)
		{
			return;
		}
		hold = 0;
		step();
	}
};

class LeapStage : public FilmStage
{
	struct Scene
	{
		const char *name;
		Vec3<int> from, to;
	};
	sp<BattleView> battleView;
	sp<BattleUnit> sucker, agent;
	std::vector<Scene> scenes;
	size_t scene = 0;
	int tick = -1;
	Vec3<float> start;

	Stage &view() override { return *battleView; }

	void place(sp<BattleUnit> u, Vec3<int> p, Vec2<int> facing)
	{
		auto &battle = *state->current_battle;
		u->missions.clear();
		// Nothing left over from the last leap
		u->falling = u->launched = u->bounced = false;
		u->collisionIgnoredTicks = 0;
		u->velocity = {0.0f, 0.0f, 0.0f};
		u->setBodyState(*state, BodyState::Standing);
		u->setMovementState(MovementState::None);
		u->setPosition(*state, battle.map->getTile(p)->getRestingPosition(), true);
		u->resetGoal();
		u->setFacing(*state, facing);
		u->goalFacing = facing;
	}

	bool tryAt(Vec3<int> from, Vec3<int> to)
	{
		const Vec2<int> gap{to.x - from.x, to.y - from.y};
		place(sucker, from, gap);
		place(agent, to, -gap);
		StateRef<BattleUnit> ref{state.get(), agent->id};
		state->current_battle->visibleEnemies[state->getAliens()] = {ref};
		return sucker->findBrainsuckerTarget(*state) == ref;
	}

	// Plays the leap without the camera; says whether it latched on, and whether it went through
	// anything solid on the way
	bool leap(bool &through)
	{
		static const std::set<TileObject::Type> solid = {
		    TileObject::Type::Ground, TileObject::Type::LeftWall, TileObject::Type::RightWall,
		    TileObject::Type::Feature};
		auto &map = *state->current_battle->map;
		through = false;
		const auto aim = sucker->getBrainsuckerAim(*agent);
		const auto from = sucker->position;
		std::string path;
		sucker->useBrainsucker(*state);
		for (int i = 0; i < 6 * TICKS_PER_SECOND; i++)
		{
			const auto before = sucker->position;
			const bool flew = sucker->falling;
			sucker->update(*state, 1);
			if (agent->brainSucker)
			{
				agent->brainSucker.clear();
				if (through)
				{
					report(from, aim, path, "landed, but through something");
				}
				return true;
			}
			if (flew && !sucker->falling)
			{
				path += format(" landed {{{0:.2f},{1:.2f},{2:.2f}}}", sucker->position.x,
				               sucker->position.y, sucker->position.z);
				break;
			}
			if (i % 12 == 0)
			{
				path += format(" {{{0:.2f},{1:.2f},{2:.2f}}}", sucker->position.x,
				               sucker->position.y, sucker->position.z);
			}
			if (sucker->falling && glm::length(sucker->position - before) > 0.0f)
			{
				const Vec3<float> feet{0.0f, 0.0f, 0.05f};
				auto c = map.findCollision(before + feet, sucker->position + feet, solid);
				// Not the stair it takes off from
				if (c && !through && c.position.z > from.z + 0.15f)
				{
					through = true;
					path += format(" [hits type {0} at {{{1:.2f},{2:.2f},{3:.2f}}}]",
					               (int)c.obj->getType(), c.position.x, c.position.y, c.position.z);
				}
			}
		}
		report(from, aim, path, "missed");
		return false;
	}

	int reported = 0;
	void report(Vec3<float> from, Vec3<float> aim, const std::string &path, const char *what)
	{
		if (getenv("LEAP_TRACE") && reported++ % 25 == 0)
		{
			printf("%s: from {%.2f,%.2f,%.2f} aim {%.2f,%.2f,%.2f}:%s\n", what, from.x, from.y,
			       from.z, aim.x, aim.y, aim.z, path.c_str());
		}
	}

	void findScenes()
	{
		auto &map = *state->current_battle->map;
		static const std::set<TileObject::Type> solid = {
		    TileObject::Type::LeftWall, TileObject::Type::RightWall, TileObject::Type::Feature};
		auto free = [&](Vec3<int> p)
		{
			if (!map.isTileInBounds(p))
			{
				return false;
			}
			auto t = map.getTile(p);
			return t->getCanStand() && t->getPassable() && !t->getUnitIfPresent() && !t->hasLift;
		};
		// By height of the target over the Brainsucker, open and with something between
		std::map<std::pair<int, bool>, std::array<int, 4>> count;
		std::map<std::pair<int, bool>, bool> filmed;
		// All over the map, in a shuffled order
		std::vector<Vec3<int>> tiles;
		for (int z = 0; z < map.size.z; z++)
		{
			for (int y = 1; y < map.size.y - 1; y++)
			{
				for (int x = 1; x < map.size.x - 1; x++)
				{
					tiles.push_back({x, y, z});
				}
			}
		}
		std::shuffle(tiles.begin(), tiles.end(), std::mt19937(7));
		{
			{
				for (const auto &from : tiles)
				{
					if (!free(from))
					{
						continue;
					}
					for (int dz = -3; dz <= 3; dz++)
					{
						for (auto gap : {Vec3<int>{1, 0, dz}, {0, 1, dz}, {-1, 0, dz}, {0, -1, dz},
						                 {1, 1, dz}, {-1, 1, dz}})
						{
							const auto to = from + gap;
							if (!free(to))
							{
								continue;
							}
							// A low straight line says whether something stands between them
							const Vec3<float> middle{0.5f, 0.5f, 0.2f};
							const bool blocked =
							    (bool)map.findCollision(Vec3<float>(from) + middle,
							                            Vec3<float>(to) + middle, solid);
							auto &c = count[{dz, blocked}];
							// Going up needs open air over the Brainsucker, coming down over the target
							const auto &low = dz > 0 ? from : to;
							bool roof = false;
							for (int up = 1; up <= std::abs(dz) && !roof; up++)
							{
								roof = map.getTile(low + Vec3<int>{0, 0, up})->getCanStand();
							}
							if (roof)
							{
								continue;
							}
							if (c[0] >= 150)
							{
								continue;
							}
							c[0]++;
							if (!tryAt(from, to))
							{
								static int refused = 0;
								if (getenv("LEAP_TRACE") && !blocked && dz <= 2 && refused++ % 8 == 0)
								{
									const auto aim = sucker->getBrainsuckerAim(*agent);
									printf("refused: from {%.2f,%.2f,%.2f} aim {%.2f,%.2f,%.2f}",
									       sucker->position.x, sucker->position.y, sucker->position.z,
									       aim.x, aim.y, aim.z);
									for (auto &column : {from, to})
									{
										printf(" | column");
										for (int cz = std::min(from.z, to.z);
										     cz < std::min(map.size.z, std::max(from.z, to.z) + 3); cz++)
										{
											auto t = map.getTile(column.x, column.y, cz);
											printf(" %d:%s%.2f", cz, t->getCanStand() ? "stand" : "",
											       t->getRestingPosition().z);
											for (auto &o : t->ownedObjects)
											{
												printf("/%d", (int)o->getType());
											}
										}
									}
									printf("\n");
								}
								continue;
							}
							c[1]++;
							bool through = false;
							const bool landed = leap(through);
							c[2] += landed;
							c[3] += through;
							if (landed && !through && !filmed[{dz, blocked}] &&
							    (dz == 0 || dz == 1))
							{
								filmed[{dz, blocked}] = true;
								scenes.push_back({blocked ? "over something" : "open", from, to});
							}
						}
					}
				}
			}
		}
		for (auto &c : count)
		{
			printf("target %+d levels, %s: %d pairs, leaps at %d, lands %d, through something %d\n",
			       c.first.first, c.first.second ? "something between" : "open", c.second[0],
			       c.second[1], c.second[2], c.second[3]);
		}
		for (auto &s : scenes)
		{
			printf("scene %s from {%d,%d,%d} to {%d,%d,%d}\n", s.name, s.from.x, s.from.y, s.from.z,
			       s.to.x, s.to.y, s.to.z);
		}
	}

	void step() override
	{
		if (scene >= scenes.size())
		{
			fw().shutdownFramework();
			return;
		}
		auto &s = scenes[scene];
		if (tick < 0)
		{
			tryAt(s.from, s.to);
			battleView->setZLevel(std::max(s.from.z, s.to.z) + 1);
			battleView->setScreenCenterTile(Vec3<float>(s.from) + Vec3<float>{0.5f, 0.5f, 0.0f});
			state->current_battle->visibleUnits[state->getPlayer()] = {{state.get(), sucker->id}};
			sucker->useBrainsucker(*state);
			start = sucker->position;
			tick = 0;
			film();
			return;
		}
		// A picture every 5 ticks from take-off, and two of it sitting on the head
		const bool was = (bool)agent->brainSucker;
		static int inAir = 0, after = 0;
		sucker->update(*state, 1);
		tick++;
		inAir = sucker->falling ? inAir + 1 : 0;
		if (sucker->falling && inAir % 5 == 1)
		{
			printf("  scene %d tick %d at {%.2f,%.2f,%.2f}\n", (int)scene, tick, sucker->position.x,
			       sucker->position.y, sucker->position.z);
			film();
		}
		after = was ? after + 1 : 0;
		if (after == 2 || after == 30)
		{
			printf("  scene %d on the head\n", (int)scene);
			film();
		}
		if (after > 30 || tick > 6 * TICKS_PER_SECOND)
		{
			agent->brainSucker.clear();
			after = 0;
			scene++;
			tick = -1;
		}
	}

  public:
	LeapStage(sp<GameState> state, sp<BattleUnit> sucker, sp<BattleUnit> agent)
	    : FilmStage(state), battleView(mksp<BattleView>(state)), sucker(sucker), agent(agent)
	{
		findScenes();
		battleView->setUpdateSpeed(BattleUpdateSpeed::Pause);
	}
};

// The battle screen, saying whether it is hidden
class TurnView : public BattleView
{
  public:
	using BattleView::BattleView;
	bool hidden() const { return hideDisplay; }
};

// Plays turns with nobody at the controls and times them
class TurnStage : public FilmStage
{
	using Clock = std::chrono::steady_clock;
	sp<TurnView> battleView;
	UString side;
	int round = 0, frames = 0, hiddenFrames = 0, switches = 0;
	bool wasHidden = false, filmed = false, clicked = false;
	Clock::time_point turnStart, lastFrame;
	uint64_t gameStart = 0;
	double hiddenMs = 0, longest = 0;

	static double ms(Clock::duration d)
	{
		return std::chrono::duration<double, std::milli>(d).count();
	}
	Stage &view() override { return *battleView; }
	void eventOccurred(Event *e) override
	{
		// The popup about new enemies and the like is left to the message log
		battleView->eventOccurred(e);
	}
	// A box on top stops the game: say so
	void pause() override { printf("    something opened over the battle\n"); }
	void step() override
	{
		auto &battle = *state->current_battle;
		const auto now = Clock::now();
		if (battle.currentActiveOrganisation.id != side)
		{
			if (!side.empty())
			{
				printf("  turn %d: %s took %.0f ms, %.1f game s, %d frames, hidden %.0f ms in %d "
				       "frames, went hidden %d times, longest frame %.0f ms\n",
				       (int)battle.currentTurn, side.c_str(), ms(now - turnStart),
				       (double)(state->gameTime.getTicks() - gameStart) / TICKS_PER_SECOND, frames,
				       hiddenMs, hiddenFrames, switches, longest);
			}
			side = battle.currentActiveOrganisation.id;
			turnStart = lastFrame = now;
			gameStart = state->gameTime.getTicks();
			frames = hiddenFrames = switches = 0;
			hiddenMs = longest = 0;
			wasHidden = clicked = false;
			if (side == state->getPlayer().id && ++round > atoi(getenv("TURNS") ? getenv("TURNS") : "8"))
			{
				fw().shutdownFramework();
				return;
			}
		}
		const double frameMs = ms(now - lastFrame);
		lastFrame = now;
		frames++;
		longest = std::max(longest, frameMs);
		if (battleView->hidden())
		{
			hiddenFrames++;
			hiddenMs += frameMs;
			switches += !wasHidden;
			if (!filmed)
			{
				filmed = true;
				shoot();
			}
		}
		wasHidden = battleView->hidden();
		if (battle.missionEndTimer > 0)
		{
			printf("  the battle is over\n");
			fw().shutdownFramework();
		}
		else if (side == state->getPlayer().id && !clicked && frames > 5)
		{
			clicked = true;
			press(SDLK_e);
		}
		else if (ms(now - turnStart) > 60000)
		{
			printf("  %s's turn doesn't end\n", side.c_str());
			fw().shutdownFramework();
		}
	}

  public:
	TurnStage(sp<GameState> state) : FilmStage(state), battleView(mksp<TurnView>(state)) {}
};

class DogfightStage : public FilmStage
{
	sp<CityView> cityView;
	sp<Vehicle> craft, ufo;
	int ticks = 0;
	int shots = 0;

	Stage &view() override { return *cityView; }
	void step() override
	{
		const int between = getenv("SHOT_TICKS") ? atoi(getenv("SHOT_TICKS")) : TICKS_PER_SECOND;
		if (shots >= 12 || !craft->tileObject || !ufo->tileObject)
		{
			fw().shutdownFramework();
			return;
		}
		craft->health = craft->type->health;
		ufo->health = ufo->type->health;
		state->update(TICKS_MULTIPLIER);
		cityView->setScreenCenterTile((craft->position + ufo->position) / 2.0f);
		ticks += TICKS_MULTIPLIER;
		if (ticks % between < TICKS_MULTIPLIER)
		{
			shots++;
			printf("shot %d: craft {%.1f,%.1f,%.1f} ufo {%.1f,%.1f,%.1f} gap %.1f, %d projectiles\n",
			       shots, craft->position.x, craft->position.y, craft->position.z, ufo->position.x,
			       ufo->position.y, ufo->position.z, glm::length(craft->position - ufo->position),
			       (int)state->current_city->projectiles.size());
			film();
		}
	}

  public:
	DogfightStage(sp<GameState> state) : FilmStage(state), cityView(mksp<CityView>(state))
	{
		auto &city = *state->current_city;
		craft = city.placeVehicle(*state, {state.get(), "VEHICLETYPE_VALKYRIE_INTERCEPTOR"},
		                          state->getPlayer(), Vec3<float>{60.5f, 70.5f, 9.5f});
		ufo = city.placeVehicle(*state, {state.get(), "VEHICLETYPE_ALIEN_ASSAULT_SHIP"},
		                        state->getAliens(), Vec3<float>{72.5f, 70.5f, 9.5f});
		for (auto &pair : {std::make_pair(craft, ufo), std::make_pair(ufo, craft)})
		{
			auto &v = pair.first;
			v->equipDefaultEquipment(*state);
			v->setMission(*state, VehicleMission::attackVehicle(*state, *v,
			                                                    {state.get(), pair.second}));
		}
	}
};

// The skirmish screen draws the stage under it
class EmptyStage : public Stage
{
	sp<Stage> next;

  public:
	EmptyStage(sp<Stage> next) : next(next) {}
	void begin() override { fw().stageQueueCommand({StageCmd::Command::PUSH, next}); }
	void pause() override {}
	void resume() override {}
	void finish() override {}
	void eventOccurred(Event *) override {}
	void update() override {}
	void render() override {}
	bool isTransition() override { return false; }
};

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

// A battle in a UFO, entered with a squad of up to the given number
void startUfoBattle(sp<GameState> state, size_t squad, Battle::Mode mode)
{
	const char *kind = getenv("UFO_TYPE");
	auto ufo = state->current_city->placeVehicle(
	    *state, {state.get(), kind ? kind : "VEHICLETYPE_ALIEN_ASSAULT_SHIP"}, state->getAliens(),
	    Vec3<float>{50.5f, 50.5f, 2.5f});
	std::list<StateRef<Agent>> agents;
	for (auto &a : state->agents)
	{
		if (a.second->type->role == AgentType::Role::Soldier &&
		    a.second->owner == state->getPlayer() && agents.size() < squad)
		{
			agents.emplace_back(state.get(), a.first);
		}
	}
	StateRef<Vehicle> craft;
	for (auto &v : state->vehicles)
	{
		if (v.second->owner == state->getPlayer())
		{
			craft = {state.get(), v.first};
			break;
		}
	}
	Battle::beginBattle(*state, false, state->getAliens(), agents, nullptr, craft,
	                    {state.get(), ufo});
	state->current_battle->setMode(mode);
	Battle::enterBattle(*state);
}

sp<Stage> startLeap(sp<GameState> state)
{
	startUfoBattle(state, 1, Battle::Mode::RealTime);
	auto battle = state->current_battle;
	sp<BattleUnit> agent;
	for (auto &u : battle->units)
	{
		u.second->aiList.aiList.clear();
		if (u.second->owner == state->getPlayer() && !agent)
		{
			agent = u.second;
			continue;
		}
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
	auto sucker = battle->spawnUnit(*state, state->getAliens(),
	                                {state.get(), "AGENTTYPE_BRAINSUCKER"}, agent->position, {1, 0});
	sucker->aiList.aiList.clear();
	for (auto &v : battle->visibleTiles)
	{
		v.second.assign(v.second.size(), true);
	}
	battle->visibleUnits[state->getPlayer()].insert({state.get(), sucker->id});
	return mksp<LeapStage>(state, sucker, agent);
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
	setvbuf(stdout, nullptr, _IONBF, 0);
	const std::string what = getenv("VIEW") ? getenv("VIEW") : "skirmish";
	{
		up<Framework> fw(new Framework(UString(argv[0]), true));
		auto state = loadState();
		if (!state)
		{
			printf("Failed to load the game\n");
			return EXIT_FAILURE;
		}
		if (what == "skirmish")
		{
			std::thread player(playScript, getenv("PLAY") ? getenv("PLAY") : "wait 1500; shot");
			fw->run(mksp<EmptyStage>(mksp<Skirmish>(state)));
			player.join();
		}
		else if (what == "leap")
		{
			fw->run(startLeap(state));
		}
		else if (what == "turns")
		{
			if (getenv("SEED"))
			{
				state->rng.seed(atoi(getenv("SEED")));
			}
			startUfoBattle(state, 8, Battle::Mode::TurnBased);
			fw->run(mksp<TurnStage>(state));
		}
		else
		{
			fw->run(mksp<DogfightStage>(state));
		}
		UI::unload();
	}
	return 0;
}
