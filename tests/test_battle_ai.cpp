// The original's battle AI, ported into UnitAIBehavior, in a real battle: in real time an agent
// on "normal" behaviour behind cover pops up for a line of fire at an alien it sees and ducks
// back down when there is nothing left to shoot (TACP.EXE 0x6a730).
// Needs the fully extracted game data, so it is run by hand:
//   ./build/bin/test_battle_ai <common> <gamestate> \
//       --Framework.CD=data/cd.iso --Framework.Data=data
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/battle/ai/unitaibehavior.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battleunit.h"
#include "game/state/battle/battleunitmission.h"
#include "game/state/city/city.h"
#include "game/state/city/vehicle.h"
#include "game/state/gamestate.h"
#include "game/state/rules/agenttype.h"
#include "game/state/rules/battle/battlemap.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/shared/aequipment.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include "game/state/tilemap/tilemap.h"
#include "game/state/tilemap/tileobject_battleunit.h"
#include "game/state/tilemap/tileobject_shadow.h"
#include <cstdio>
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

const char *stanceName(BodyState s)
{
	switch (s)
	{
		case BodyState::Standing:
			return "standing";
		case BodyState::Kneeling:
			return "kneeling";
		case BodyState::Prone:
			return "prone";
		default:
			return "other";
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

void takeOff(sp<BattleUnit> u)
{
	u->retreated = true;
	if (u->shadowObject)
	{
		u->shadowObject->removeFromMap();
	}
	if (u->tileObject)
	{
		u->tileObject->removeFromMap();
	}
}

sp<UnitAIBehavior> behaviorAI(BattleUnit &u)
{
	for (auto &ai : u.aiList.aiList)
	{
		if (ai->type == UnitAI::Type::Behavior)
		{
			return std::static_pointer_cast<UnitAIBehavior>(ai);
		}
	}
	return nullptr;
}

// The rules that need no map
void checkRules(GameState &state, BattleUnit &agent)
{
	int h = agent.agent->type->bodyType->maxHeight;
	printf("  agent height %d: kneeling %d, prone %d\n", h, UnitAIBehavior::kneelHeight(agent),
	       UnitAIBehavior::proneHeight(agent));
	check(UnitAIBehavior::kneelHeight(agent) == h * 18 / 32, "kneeling height is 18/32 (0x4d2d0)");
	check(UnitAIBehavior::proneHeight(agent) == h * 6 / 32, "prone height is 6/32 (0x4d270)");
	// Standing and walking: ducks only to kneeling, so cover must top 4/5 of the kneeling height
	agent.setMovementMode(MovementMode::Walking);
	agent.setKneelingMode(KneelingMode::None);
	int k = UnitAIBehavior::kneelHeight(agent) * 4 / 5;
	check(!UnitAIBehavior::coverHides(agent, k) && UnitAIBehavior::coverHides(agent, k + 1),
	      "walking, cover hides it when higher than 4/5 of its kneeling height");
	check(UnitAIBehavior::duckStance(agent, 0) == BodyState::Kneeling,
	      "walking, it ducks to kneeling even behind low cover");
	check(UnitAIBehavior::distance2D({0, 0, 0}, {3, 1, 0}) == 7,
	      "distance 3 by 1 tiles is 7 half tiles (0x1f100)");
	check(UnitAIBehavior::distance3D({0, 0, 0}, {3, 1, 2}) == 9,
	      "with 2 levels up it is 7 + 4/2 = 9 (0x1f1f0)");
	std::ignore = state;
}

// Looks for a tile the agent can stand on with cover in front, and an empty tile 3-8 tiles on
// where the alien can stand and be shot at from up but not from ducked
bool placeBehindCover(GameState &state, Battle &battle, sp<BattleUnit> agent,
                      sp<BattleUnit> alien)
{
	auto &map = *battle.map;
	const Vec2<int> dirs[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
	for (int z = 0; z < map.size.z; z++)
	{
		for (int y = 0; y < map.size.y; y++)
		{
			for (int x = 0; x < map.size.x; x++)
			{
				Vec3<int> p{x, y, z};
				auto tile = map.getTile(p);
				if (!tile->getCanStand() || tile->getUnitIfPresent() || !tile->getPassable())
				{
					continue;
				}
				for (auto d : dirs)
				{
					agent->setPosition(state, tile->getRestingPosition(), true);
					agent->resetGoal();
					agent->setFacing(state, d);
					agent->goalFacing = d;
					int cover = UnitAIBehavior::coverHeight(*agent);
					if (cover < 0 || !UnitAIBehavior::coverHides(*agent, cover) ||
					    cover >= agent->agent->type->bodyType->maxHeight)
					{
						continue;
					}
					for (int k = 3; k <= 8; k++)
					{
						Vec3<int> q = p + Vec3<int>{d.x * k, d.y * k, 0};
						if (!map.isTileInBounds(q))
						{
							break;
						}
						auto qt = map.getTile(q);
						if (!qt->getCanStand() || qt->getUnitIfPresent() || !qt->getPassable())
						{
							continue;
						}
						alien->setPosition(state, qt->getRestingPosition(), true);
						alien->resetGoal();
						alien->setFacing(state, Vec2<int>{-d.x, -d.y});
						BodyState stance;
						if (!UnitAIBehavior::popStance(*agent, *alien, stance))
						{
							continue;
						}
						// Ducked, the cover must block the line
						auto ducked = agent->getMuzzleLocation(
						    UnitAIBehavior::duckStance(*agent, cover));
						if (agent->hasLineFromPosition(ducked, UnitAIBehavior::aimPoint(*alien)))
						{
							continue;
						}
						printf("    agent at %d,%d,%d facing %d,%d behind cover %d, alien %d "
						       "tiles on; pops to %s\n",
						       x, y, z, d.x, d.y, cover, k, stanceName(stance));
						return true;
					}
				}
			}
		}
	}
	return false;
}

bool freeTile(Battle &battle, Vec3<int> p)
{
	auto &map = *battle.map;
	if (!map.isTileInBounds(p))
	{
		return false;
	}
	auto t = map.getTile(p);
	return t->getCanStand() && t->getPassable() && !t->getUnitIfPresent();
}

void place(GameState &state, Battle &battle, sp<BattleUnit> u, Vec3<int> p, Vec2<int> facing)
{
	// Drop whatever it was doing (a deployment patrol, say)
	u->missions.clear();
	u->setPosition(state, battle.map->getTile(p)->getRestingPosition(), true);
	u->resetGoal();
	u->setFacing(state, facing);
	u->goalFacing = facing;
}

bool sees(GameState &state, BattleUnit &viewer, sp<BattleUnit> target)
{
	viewer.refreshUnitVision(state);
	return viewer.visibleUnits.count({&state, target->id}) > 0;
}

// Sight (TACP.EXE 0x72530): 25 tiles straight ahead, about 76 degrees either side of the facing
bool runSight(sp<GameState> state, sp<Battle> battle, sp<BattleUnit> agent, sp<BattleUnit> alien)
{
	auto &map = *battle->map;
	alien->setMovementMode(MovementMode::Walking);
	const Vec2<int> dirs[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
	for (int z = 0; z < map.size.z; z++)
	{
		for (int y = 0; y < map.size.y; y++)
		{
			for (int x = 0; x < map.size.x; x++)
			{
				Vec3<int> p{x, y, z};
				if (!freeTile(*battle, p))
				{
					continue;
				}
				for (auto d : dirs)
				{
					// Straight ahead at 22 tiles: beyond OpenApoc's old 20
					Vec3<int> far = p + Vec3<int>{d.x * 22, d.y * 22, 0};
					// 59 degrees off the facing: outside OpenApoc's old 45
					Vec3<int> side = p + Vec3<int>{d.x * 3 - d.y * 5, d.y * 3 + d.x * 5, 0};
					if (!freeTile(*battle, far) || !freeTile(*battle, side))
					{
						continue;
					}
					place(*state, *battle, agent, p, d);
					place(*state, *battle, alien, far, {-d.x, -d.y});
					if (!sees(*state, *agent, alien))
					{
						continue;
					}
					place(*state, *battle, alien, side, {-d.x, -d.y});
					if (!sees(*state, *agent, alien))
					{
						continue;
					}
					printf("    agent at %d,%d,%d facing %d,%d\n", p.x, p.y, p.z, d.x, d.y);
					check(true, "sees an alien 22 tiles straight ahead");
					check(true, "sees an alien 59 degrees off its facing, 5.8 tiles away");
					// Turned 90 degrees away, the alien is 149 degrees off its facing
					place(*state, *battle, agent, p, {d.y, -d.x});
					check(!sees(*state, *agent, alien), "doesn't see it once turned away from it");
					place(*state, *battle, agent, p, d);
					alien->setPosition(*state, map.getTile(far)->getRestingPosition(), true);
					return true;
				}
			}
		}
	}
	printf("    no open line here\n");
	return false;
}

// Evasive: with an enemy far enough off facing it, the agent runs back to the best spot near it
// to fight from (0x673a0, 0x691b0, 0x66fd0)
bool runEvasive(sp<GameState> state, sp<Battle> battle, sp<BattleUnit> agent,
                sp<BattleUnit> alien)
{
	auto &map = *battle->map;
	agent->behavior_mode = BattleUnit::BehaviorMode::Evasive;
	// Walking, so any running comes from the AI
	agent->setMovementMode(MovementMode::Walking);
	StateRef<BattleUnit> alienRef{state.get(), alien->id};
	agent->setFocus(*state, alienRef);
	const Vec2<int> dirs[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
	Vec3<int> start, spot;
	bool found = false;
	for (int z = 0; z < map.size.z && !found; z++)
	{
		for (int y = 0; y < map.size.y && !found; y++)
		{
			for (int x = 0; x < map.size.x && !found; x++)
			{
				Vec3<int> p{x, y, z};
				if (!freeTile(*battle, p))
				{
					continue;
				}
				for (auto d : dirs)
				{
					Vec3<int> q = p + Vec3<int>{d.x * 9, d.y * 9, 0};
					if (!freeTile(*battle, q))
					{
						continue;
					}
					place(*state, *battle, agent, p, d);
					place(*state, *battle, alien, q, {-d.x, -d.y});
					UnitAIBehavior::findSpot(*state, *agent, alien, false);
					if (!agent->aiSpotSet || agent->aiSpot == p ||
					    !UnitAIBehavior::shouldFallBack(*state, *agent, alien))
					{
						continue;
					}
					start = p;
					spot = agent->aiSpot;
					found = true;
					break;
				}
			}
		}
	}
	if (!found)
	{
		printf("    no spot to fall back to here\n");
		return false;
	}
	printf("    evasive agent at %d,%d,%d, alien 9 tiles off; spot %d,%d,%d\n", start.x, start.y,
	       start.z, spot.x, spot.y, spot.z);
	agent->aiSpotSet = false;
	bool ran = false, moved = false, reached = false;
	for (int i = 0; i < 8 * 10; i++)
	{
		state->update(TICKS_PER_SECOND / 8);
		Vec3<int> pos = agent->position;
		moved = moved || pos != start;
		ran = ran || agent->current_movement_state == MovementState::Running;
		reached = reached || (agent->aiSpotSet && pos == agent->aiSpot && pos != start);
		if (getenv("AI_DEBUG") && i % 4 == 0)
		{
			printf("    t%d: at %d,%d,%d spot %d %d,%d,%d moving %d running %d\n", i, pos.x,
			       pos.y, pos.z, (int)agent->aiSpotSet, agent->aiSpot.x, agent->aiSpot.y,
			       agent->aiSpot.z, (int)agent->isMoving(), (int)agent->aiRunning);
		}
	}
	check(moved, "an evasive agent falls back from an enemy facing it");
	check(reached, "to the spot the original's search picks");
	check(ran, "running");
	check(agent->movement_mode == MovementMode::Walking,
	      "without changing the movement mode the player set");

	// A player's order is followed for 60 ticks of the original before the evasive AI takes
	// over again
	auto before = state->gameTime.getTicks();
	agent->notifyPlayerOrder(*state, false, start);
	check(agent->aiObeyUntil == before + 60 * TICKS_MULTIPLIER,
	      "an order in a fight holds off the evasive AI for (0 + 1) x 40 + 20 ticks");
	check(!agent->aiRunning, "and resets the AI's running");
	return true;
}

// Aggressive: ordered to attack an enemy it can't shoot, the agent goes after it, running when
// it has nothing to shoot with (0x66e10, 0x401c0, 0x65d70); one that can shoot stays put
bool runAggressive(sp<GameState> state, sp<Battle> battle, sp<BattleUnit> agent,
                   sp<BattleUnit> alien)
{
	auto &map = *battle->map;
	agent->behavior_mode = BattleUnit::BehaviorMode::Aggressive;
	// Walking, so any running comes from the AI
	agent->setMovementMode(MovementMode::Walking);
	StateRef<BattleUnit> alienRef{state.get(), alien->id};
	const Vec2<int> dirs[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
	Vec3<int> start, at;
	bool found = false;
	for (int z = 0; z < map.size.z && !found; z++)
	{
		for (int y = 0; y < map.size.y && !found; y++)
		{
			for (int x = 0; x < map.size.x && !found; x++)
			{
				Vec3<int> p{x, y, z};
				if (!freeTile(*battle, p))
				{
					continue;
				}
				for (auto d : dirs)
				{
					// Open ground all the way to the alien 6 tiles off
					bool open = true;
					for (int k = 1; k <= 6 && open; k++)
					{
						open = freeTile(*battle, p + Vec3<int>{d.x * k, d.y * k, 0});
					}
					if (!open)
					{
						continue;
					}
					Vec3<int> q = p + Vec3<int>{d.x * 6, d.y * 6, 0};
					// The alien first: placing the agent refreshes what it sees
					place(*state, *battle, alien, q, {-d.x, -d.y});
					place(*state, *battle, agent, p, d);
					if (!agent->hasLineFromPosition(agent->getMuzzleLocation(BodyState::Standing),
					                                UnitAIBehavior::aimPoint(*alien)) ||
					    !agent->hasLineFromPosition(agent->getMuzzleLocation(BodyState::Kneeling),
					                                UnitAIBehavior::aimPoint(*alien)) ||
					    !agent->visibleUnits.count(alienRef))
					{
						continue;
					}
					start = p;
					at = q;
					found = true;
					break;
				}
			}
		}
	}
	if (!found)
	{
		printf("    no open ground here\n");
		return false;
	}
	printf("    aggressive agent at %d,%d,%d, alien at %d,%d,%d\n", start.x, start.y, start.z,
	       at.x, at.y, at.z);

	if (getenv("AI_DEBUG"))
	{
		printf("    agent sees %d units, side sees alien %d, facing %d,%d, conscious %d\n",
		       (int)agent->visibleUnits.size(),
		       (int)battle->visibleEnemies[agent->owner].count(alienRef), agent->facing.x,
		       agent->facing.y, (int)alien->isConscious());
	}
	// Nothing to shoot with: it goes after the target
	agent->fire_permission_mode = BattleUnit::FirePermissionMode::CeaseFire;
	agent->setFocus(*state, alienRef);
	agent->notifyPlayerOrder(*state, true);
	int startDistance = UnitAIBehavior::distance3D(agent->position, alien->position);
	bool ran = false;
	int closest = startDistance;
	for (int i = 0; i < 8 * 10; i++)
	{
		state->update(TICKS_PER_SECOND / 8);
		ran = ran || agent->current_movement_state == MovementState::Running;
		closest = std::min(closest, UnitAIBehavior::distance3D(agent->position, alien->position));
		if (getenv("AI_DEBUG") && i % 4 == 0)
		{
			Vec3<int> pos = agent->position, apos = alien->position;
			printf("    t%d: at %d,%d,%d alien %d,%d,%d seen %d (own %d) body %s facing %d,%d "
			       "moving %d running %d\n",
			       i, pos.x, pos.y, pos.z, apos.x, apos.y, apos.z,
			       (int)battle->visibleEnemies[agent->owner].count(alienRef),
			       (int)agent->visibleUnits.count(alienRef), stanceName(agent->current_body_state),
			       agent->facing.x, agent->facing.y, (int)agent->isMoving(),
			       (int)agent->aiRunning);
		}
	}
	printf("    distance %d half tiles at the start, %d at the closest\n", startDistance,
	       closest);
	check(closest < startDistance, "with nothing to shoot with it goes after the target");
	check(closest < 6, "until it is within 3 tiles of it");
	check(ran, "running, as it has nothing to shoot with");
	check(agent->movement_mode == MovementMode::Walking,
	      "without changing the movement mode the player set");
	// Armed again, and close enough to shoot it: it stays and fires
	Vec3<int> stood = agent->position;
	agent->fire_permission_mode = BattleUnit::FirePermissionMode::AtWill;
	for (int i = 0; i < 8 * 3; i++)
	{
		state->update(TICKS_PER_SECOND / 8);
	}
	check((Vec3<int>)agent->position == stood,
	      "an aggressive agent that can shoot the target stays where it is");

	return true;
}

// Normal: an agent at its spot next to cover with no line of fire at its target steps out to the
// next tile that has one, and runs back once there's nothing to shoot (0x69c30)
bool runSidestep(sp<GameState> state, sp<Battle> battle, sp<BattleUnit> agent,
                 sp<BattleUnit> alien)
{
	auto &map = *battle->map;
	agent->setMovementMode(MovementMode::Walking);
	StateRef<BattleUnit> alienRef{state.get(), alien->id};
	const Vec2<int> dirs[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}};
	Vec3<int> start, peek, at;
	bool found = false;
	for (int z = 0; z < map.size.z && !found; z++)
	{
		for (int y = 0; y < map.size.y && !found; y++)
		{
			for (int x = 0; x < map.size.x && !found; x++)
			{
				Vec3<int> p{x, y, z};
				if (!freeTile(*battle, p))
				{
					continue;
				}
				for (auto d : dirs)
				{
					for (int k = 4; k <= 6 && !found; k++)
					{
						Vec3<int> q = p + Vec3<int>{d.x * k, d.y * k, 0};
						if (!freeTile(*battle, q))
						{
							continue;
						}
						place(*state, *battle, alien, q, {-d.x, -d.y});
						place(*state, *battle, agent, p, d);
						if (!UnitAIBehavior::nextToCover(*agent, p) ||
						    UnitAIBehavior::lineFrom(*agent, p, *alien) ||
						    !UnitAIBehavior::findPeekTile(*state, *agent, *alien, peek))
						{
							continue;
						}
						start = p;
						at = q;
						found = true;
					}
					if (found)
					{
						break;
					}
				}
			}
		}
	}
	if (!found)
	{
		printf("    no place to step out from here\n");
		return false;
	}
	printf("    agent at %d,%d,%d, alien at %d,%d,%d, steps out to %d,%d,%d\n", start.x, start.y,
	       start.z, at.x, at.y, at.z, peek.x, peek.y, peek.z);
	// It's at its spot, and its side knows where the alien is (the alien is its target)
	agent->aiSpotSet = true;
	agent->aiSpot = start;
	agent->setFocus(*state, alienRef);
	battle->visibleUnits[agent->owner].insert(alienRef);
	battle->visibleEnemies[agent->owner].insert(alienRef);
	auto ai = behaviorAI(*agent);
	bool stepped = false, fired = false;
	for (int i = 0; i < 8 * 6; i++)
	{
		// Keep the spot search from moving the spot while the test runs
		agent->aiSpotSet = true;
		agent->aiSpot = start;
		battle->visibleEnemies[agent->owner].insert(alienRef);
		state->update(TICKS_PER_SECOND / 8);
		Vec3<int> pos = agent->position;
		stepped = stepped || (pos != start && ai->peekState == UnitAIBehavior::PeekState::Peeking);
		fired = fired || (stepped && agent->isAttacking());
		if (getenv("AI_DEBUG") && i % 4 == 0)
		{
			printf("    t%d: at %d,%d,%d peek %d attacking %d\n", i, pos.x, pos.y, pos.z,
			       (int)ai->peekState, (int)agent->isAttacking());
		}
	}
	check(stepped, "a normal agent with no line from its spot steps out to a tile with one");
	check(fired, "and fires from there");
	// The alien goes: it runs back to its spot
	takeOff(alien);
	bool ran = false;
	for (int i = 0; i < 8 * 6; i++)
	{
		agent->aiSpotSet = true;
		agent->aiSpot = start;
		state->update(TICKS_PER_SECOND / 8);
		ran = ran || agent->current_movement_state == MovementState::Running;
	}
	check((Vec3<int>)agent->position == start, "with nothing to shoot it goes back to its spot");
	check(ran, "running");
	return true;
}

bool runUfo(const UString &typeId, int scenario)
{
	auto state = loadState();
	if (!state)
	{
		check(false, "loaded the game");
		return true;
	}
	StateRef<VehicleType> type{state.get(), typeId};
	printf("UFO %s\n", typeId.c_str());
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
		return true;
	}
	auto battle = state->current_battle;
	Battle::enterBattle(*state);
	battle->mode = Battle::Mode::RealTime;

	// One X-COM agent and one alien; everyone else off the map
	sp<BattleUnit> agent, alien;
	for (auto &u : battle->units)
	{
		auto &unit = u.second;
		if (!agent && unit->owner == state->getPlayer() &&
		    unit->agent->isBodyStateAllowed(BodyState::Kneeling) && !unit->isLarge())
		{
			agent = unit;
			continue;
		}
		if (!alien && unit->owner == state->getAliens() && !unit->isLarge())
		{
			alien = unit;
			continue;
		}
		takeOff(unit);
	}
	if (!agent || !alien)
	{
		printf("    no agent or alien to use\n");
		if (agent)
		{
			takeOff(agent);
		}
		return false;
	}
	// The alien stands still and takes the shots: no AI of its own, and no orders from its
	// side's tactical AI
	alien->aiList.aiList.clear();
	battle->aiBlock.aiList.clear();
	alien->agent->modified_stats.health = 10000;
	alien->agent->current_stats.health = 10000;

	static bool rulesChecked = false;
	if (!rulesChecked)
	{
		checkRules(*state, *agent);
		rulesChecked = true;
	}
	if (scenario == 1)
	{
		return runEvasive(state, battle, agent, alien);
	}
	if (scenario == 4)
	{
		return runSight(state, battle, agent, alien);
	}
	if (scenario == 3)
	{
		return runSidestep(state, battle, agent, alien);
	}
	if (scenario == 2)
	{
		return runAggressive(state, battle, agent, alien);
	}

	if (!placeBehindCover(*state, *battle, agent, alien))
	{
		printf("    no cover to test here\n");
		return false;
	}
	auto ai = behaviorAI(*agent);
	if (!ai)
	{
		check(false, "the agent has a behaviour AI");
		return true;
	}
	check(agent->behavior_mode == BattleUnit::BehaviorMode::Normal,
	      "an agent starts on normal behaviour, as in the original (0x15384)");
	BodyState popTo;
	UnitAIBehavior::popStance(*agent, *alien, popTo);
	BodyState duckTo = UnitAIBehavior::duckStance(*agent, UnitAIBehavior::coverHeight(*agent));

	// Let it see the alien and fight, then take the alien away
	bool popped = false, upInStance = false, sawAlien = false, ducked = false, down = false;
	auto step = [&](int i) {
		state->update(TICKS_PER_SECOND / 8);
		sawAlien = sawAlien || agent->visibleEnemies.count({state.get(), alien});
		popped = popped || ai->coverState == UnitAIBehavior::CoverState::Popped;
		upInStance = upInStance || (popped && agent->current_body_state == popTo);
		ducked = ducked || (popped && agent->aiStanceSet && agent->aiStance == duckTo);
		down = down || (ducked && agent->current_body_state == duckTo);
		if (getenv("AI_DEBUG") && i % 4 == 0)
		{
			printf("    t%d: sees %d attacking %d body %s facing %d,%d cover %d state %d AI "
			       "stance %s\n",
			       i, (int)agent->visibleEnemies.size(), (int)agent->isAttacking(),
			       stanceName(agent->current_body_state), agent->facing.x, agent->facing.y,
			       UnitAIBehavior::coverHeight(*agent), (int)ai->coverState,
			       agent->aiStanceSet ? stanceName(agent->aiStance) : "unset");
		}
	};
	for (int i = 0; i < 8 * 8; i++)
	{
		step(i);
	}
	if (!sawAlien)
	{
		printf("    the agent never saw the alien here\n");
		return false;
	}
	check(popped, "the agent behind cover pops up for a line of fire");
	check(upInStance, "it takes the stance that has the line (kneeling if that is enough)");
	takeOff(alien);
	for (int i = 8 * 8; i < 8 * 14; i++)
	{
		step(i);
	}
	check(ducked, "with nothing left to shoot it ducks back behind the cover");
	check(down, "and gets down into that stance before it stands down");
	printf("    after: body %s, AI stance %s\n", stanceName(agent->current_body_state),
	       agent->aiStanceSet ? stanceName(agent->aiStance) : "unset");
	check(!agent->aiStanceSet, "no longer alert, it drops the AI's stance");
	check(agent->current_body_state == BodyState::Standing,
	      "and goes back to the stance its modes give (standing)");

	// Moving off drops the AI's stance
	agent->setAIStance(BodyState::Kneeling);
	agent->setMission(*state, BattleUnitMission::gotoLocation(
	                              *agent, (Vec3<int>)agent->position + Vec3<int>{0, 0, 0}));
	check(!agent->aiStanceSet, "an order to move drops the AI's stance");
	// So does a new stance mode
	agent->setAIStance(BodyState::Kneeling);
	agent->setMovementMode(MovementMode::Running);
	check(!agent->aiStanceSet, "a new stance mode drops the AI's stance");
	return true;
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
	const char *names[] = {"normal: duck and pop", "evasive: fall back to a spot",
	                       "aggressive: go after the target", "normal: step out for a shot",
	                       "sight: range and cone"};
	for (int scenario = 0; scenario < 5; scenario++)
	{
		printf("== %s\n", names[scenario]);
		bool tested = false;
		for (auto &t : ufoTypes)
		{
			const char *only = getenv("UFO_TYPE");
			if (only && t != only)
			{
				continue;
			}
			if (runUfo(t, scenario))
			{
				tested = true;
				break;
			}
		}
		check(tested, "found a battle to test it in");
	}

	printf(failures == 0 ? "ALL CHECKS PASSED\n" : "SOME CHECKS FAILED\n");
	return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
