// The original's battle AI, ported into UnitAIBehavior, in a real battle: in real time an agent
// on "normal" behaviour behind cover pops up for a line of fire at an alien it sees and ducks
// back down when there is nothing left to shoot (TACP.EXE 0x6a730).
// Needs the fully extracted game data, so it is run by hand:
//   ./build/bin/test_battle_ai <common> <gamestate> \
//       --Framework.CD=data/cd.iso --Framework.Data=data
#include "tests/crashtrace.h"
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/battle/ai/aidecision.h"
#include "game/state/battle/ai/tacticalaivanilla.h"
#include "game/state/battle/ai/unitaibehavior.h"
#include "game/state/battle/ai/unitaidefault.h"
#include "game/state/battle/ai/unitaipsi.h"
#include "game/state/battle/ai/unitaivanilla.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battleitem.h"
#include "game/state/battle/battlehazard.h"
#include "game/state/battle/battleunit.h"
#include "game/state/battle/gunfire.h"
#include "game/state/battle/battlemappart.h"
#include "game/state/battle/battleunitmission.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/vehicle.h"
#include "game/state/gamestate.h"
#include "game/state/rules/agenttype.h"
#include "game/state/rules/battle/battlemap.h"
#include "game/state/rules/battle/damage.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/shared/aequipment.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include "game/state/shared/projectile.h"
#include "game/state/tilemap/collision.h"
#include "game/state/tilemap/tilemap.h"
#include "game/state/tilemap/tileobject_battleitem.h"
#include "game/state/tilemap/tileobject_battlemappart.h"
#include "game/state/tilemap/tileobject_battleunit.h"
#include "game/state/tilemap/tileobject_shadow.h"
#include <algorithm>
#include <cstdio>
#include <glm/glm.hpp>
#include <list>
#include <map>
#include <set>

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
						// The original only ducks and pops at the unit's spot (0x661ba), so
						// the spot search must pick this tile
						UnitAIBehavior::findSpot(state, *agent, alien, false);
						if (!agent->aiSpotSet || agent->aiSpot != p)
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

					// The map looks (0x74050, 0x75460): from the block centres in the map data
					bool centresInside = true;
					for (auto &lb : battle->losBlocks)
					{
						centresInside = centresInside && lb->contains(lb->centre);
					}
					check(centresInside, "every block's centre from the map data is inside it");
					auto &seen = battle->visibleBlocks.at(agent->owner);
					std::fill(seen.begin(), seen.end(), false);
					agent->refreshUnitVision(*state);
					int own = battle->getLosBlockID(p.x, p.y, p.z);
					int others = 0;
					bool inRange = true;
					for (int i = 0; i < (int)seen.size(); i++)
					{
						if (!seen[i] || i == own)
						{
							continue;
						}
						others++;
						auto &lb = *battle->losBlocks[i];
						// The nearest tile of a block it showed is within what the walk can cost
						int dx = std::max({lb.start.x - p.x, 0, p.x - (lb.end.x - 1)});
						int dy = std::max({lb.start.y - p.y, 0, p.y - (lb.end.y - 1)});
						inRange = inRange && std::max(dx, dy) <= 26;
					}
					check(seen[own], "the block it stands in is seen");
					check(others > 0, "it sees other blocks of the map from there");
					check(inRange, "no block beyond the walk's reach is shown");

					// The bodies of the dead (0x72ae0): once its eye-to-eye line reaches a dead
					// enemy's body, that body's block is shown
					std::fill(seen.begin(), seen.end(), false);
					alien->destroyed = true;
					agent->refreshUnitVision(*state);
					int bodyBlock = battle->getLosBlockID(alien->position.x, alien->position.y,
					                                      alien->position.z);
					check(seen[bodyBlock], "the block of a dead enemy in its eye line is shown");
					alien->destroyed = false;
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

// Turn-based play: the routine runs for the computer's units on their own turn (0x64f9e), with
// the widest spot search for everyone (0x6719a), and never for the player's units
bool runTurnBased(sp<GameState> state, sp<Battle> battle, sp<BattleUnit> agent,
                  sp<BattleUnit> alien)
{
	battle->mode = Battle::Mode::TurnBased;
	check(battle->currentPlayer == state->getPlayer(), "the player controls X-COM");
	check(UnitAIBehavior::spotSearchSize(*state, *agent, nullptr) == 9,
	      "in turn-based play a normal unit searches the widest square for a spot");

	// The player's turn: not for the player's units
	battle->currentActiveOrganisation = state->getPlayer();
	auto agentAI = behaviorAI(*agent);
	state->update(TICKS_PER_SECOND);
	if (agentAI)
	{
		agentAI->think(*state, *agent, false);
	}
	check(agentAI && !agentAI->active,
	      "on the player's turn the routine doesn't run for the player's units");

	// The aliens' turn: an alien falls back to its spot as an evasive unit (the routine is all
	// the AI the alien has here)
	battle->currentActiveOrganisation = state->getAliens();
	alien->aiList.aiList.clear();
	alien->aiList.aiList.push_back(mksp<UnitAIBehavior>());
	alien->agent->modified_stats.restoreTU();
	if (!runEvasive(state, battle, alien, agent))
	{
		return false;
	}
	auto alienAI = behaviorAI(*alien);
	check(alienAI && alienAI->active, "on the aliens' turn the routine runs for the aliens");
	if (agentAI)
	{
		agentAI->think(*state, *agent, false);
	}
	check(agentAI && !agentAI->active, "but still not for the player's units");

	// Reacting to the alien from where it could fall back (0xbd3e0): by behaviour, and by what
	// it can do
	const StateRef<BattleUnit> alienRef{state.get(), alien->id};
	auto &map = *battle->map;
	const Vec2<int> dirs[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
	alien->aiList.aiList.clear();
	auto stand = [&](Vec3<int> p, Vec3<int> q, Vec2<int> d)
	{
		agent->missions.clear();
		place(*state, *battle, agent, p, d);
		place(*state, *battle, alien, q, {-d.x, -d.y});
		agent->agent->modified_stats.restoreTU();
		agent->setMovementMode(MovementMode::Walking);
		agent->setFocus(*state, alienRef);
	};
	auto covers = [&](BattleUnit::BehaviorMode mode, WeaponStatus status)
	{
		agent->behavior_mode = mode;
		return UnitAIBehavior::reactionCover(*state, *agent, alien, status) != nullptr;
	};
	using Mode = BattleUnit::BehaviorMode;
	for (int i = 0; i < map.size.x * map.size.y * map.size.z; i++)
	{
		const Vec3<int> p{i % map.size.x, i / map.size.x % map.size.y,
		                  i / map.size.x / map.size.y};
		for (auto d : dirs)
		{
			const Vec3<int> q = p + Vec3<int>{d.x * 9, d.y * 9, 0};
			if (!freeTile(*battle, p) || !freeTile(*battle, q))
			{
				continue;
			}
			stand(p, q, d);
			if (!sees(*state, *agent, alien) || !covers(Mode::Evasive, WeaponStatus::NotFiring))
			{
				continue;
			}
			const Vec3<int> spot = agent->aiSpot;
			check(covers(Mode::Normal, WeaponStatus::NotFiring),
			      "a normal unit that can't fire runs for cover as its reaction");
			check(!covers(Mode::Aggressive, WeaponStatus::NotFiring),
			      "an aggressive one never does");
			agent->agent->modified_stats.time_units = 0;
			check(!covers(Mode::Evasive, WeaponStatus::NotFiring),
			      "nor one without the time units for it");

			// In play: it reacts to the alien, gets to the spot and does nothing more
			battle->currentActiveOrganisation = state->getAliens();
			agent->behavior_mode = Mode::Evasive;
			agent->aiList.aiList.clear();
			agent->aiList.aiList.push_back(mksp<UnitAIDefault>());
			stand(p, q, d);
			agent->refreshUnitVision(*state);
			battle->interruptQueue.clear();
			battle->interruptUnits.clear();
			battle->giveInterruptChanceToUnit(*state, alienRef, {state.get(), agent->id}, 0);
			check(battle->interruptQueue.size() == 1, "an evasive unit reacts to an alien");
			bool reached = false;
			for (int t = 0; t < 8 * 12 && !reached; t++)
			{
				state->update(TICKS_PER_SECOND / 8);
				reached = (Vec3<int>)agent->position == spot;
			}
			check(reached, "by running to cover on the other side's turn");
			for (int t = 0; t < 8 * 5; t++)
			{
				state->update(TICKS_PER_SECOND / 8);
			}
			check((Vec3<int>)agent->position == spot && battle->interruptUnits.empty(),
			      "and hands the turn back from there");
			return true;
		}
	}
	printf("    nowhere to react from here\n");
	return true;
}

// Facing the threat (0x668c0): an idle, alert unit turns to where it was hit from, and to an
// enemy its side sees that sees it
bool runFaceThreat(sp<GameState> state, sp<Battle> battle, sp<BattleUnit> agent,
                   sp<BattleUnit> alien)
{
	auto &map = *battle->map;
	auto ai = behaviorAI(*agent);
	if (!ai)
	{
		check(false, "the agent has a behaviour AI");
		return true;
	}
	// Only the ported routine: OpenApoc's default AI turns to a hit on its own
	agent->aiList.aiList.clear();
	agent->aiList.aiList.push_back(ai);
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
					Vec3<int> behind = p - Vec3<int>{d.x * 4, d.y * 4, 0};
					if (!freeTile(*battle, behind))
					{
						continue;
					}
					place(*state, *battle, agent, p, d);
					place(*state, *battle, alien, behind, d);
					if (sees(*state, *agent, alien))
					{
						continue;
					}
					printf("    agent at %d,%d,%d facing %d,%d, alien 4 tiles behind\n", p.x, p.y,
					       p.z, d.x, d.y);
					for (int i = 0; i < 8; i++)
					{
						state->update(TICKS_PER_SECOND / 8);
					}
					check(agent->facing == d, "an agent that knows of no enemy doesn't turn");

					// Hit from behind
					agent->notifyHit(behind);
					bool turned = false;
					for (int i = 0; i < 8 * 3 && !turned; i++)
					{
						state->update(TICKS_PER_SECOND / 8);
						turned = agent->facing == Vec2<int>{-d.x, -d.y};
					}
					check(turned, "hit from behind, it turns to where the shot came from");

					// Seen by an enemy its side sees: that enemy is the threat
					place(*state, *battle, agent, p, d);
					ai->hitSet = false;
					ai->threatSet = false;
					battle->visibleEnemies[agent->owner].insert({state.get(), alien->id});
					alien->visibleUnits.insert({state.get(), agent->id});
					agent->visibleEnemies.clear();
					Vec3<int> placeTo;
					check(ai->threatPlace(*state, *agent, nullptr, placeTo) && placeTo == behind,
					      "an enemy its side sees that sees it is the threat to face");
					auto turn = ai->faceThreat(*state, *agent, nullptr);
					check(turn && turn->type == AIMovement::Type::Turn &&
					          turn->targetLocation == behind,
					      "and an idle unit turns to it");
					// Busy with an order, it doesn't
					agent->aiObeyUntil = state->gameTime.getTicks() + 10;
					check(!ai->faceThreat(*state, *agent, nullptr),
					      "but not while it follows a player's order");
					agent->aiObeyUntil = 0;

					// OpenApoc's own AI: a stance change it decides on is made (it used to be
					// taken as already under way, and never made)
					agent->setMovementMode(MovementMode::Walking);
					agent->setKneelingMode(KneelingMode::None);
					AIMovement prone;
					prone.type = AIMovement::Type::ChangeStance;
					prone.movementMode = MovementMode::Prone;
					prone.kneelingMode = KneelingMode::None;
					agent->executeAIMovement(*state, prone);
					check(agent->movement_mode == MovementMode::Prone,
					      "an AI decision to go prone sets the unit's prone mode");
					AIMovement kneel;
					kneel.type = AIMovement::Type::ChangeStance;
					kneel.movementMode = MovementMode::Walking;
					kneel.kneelingMode = KneelingMode::Kneeling;
					agent->executeAIMovement(*state, kneel);
					check(agent->kneeling_mode == KneelingMode::Kneeling &&
					          agent->movement_mode == MovementMode::Walking,
					      "and one to kneel sets kneeling");
					agent->setKneelingMode(KneelingMode::None);
					return true;
				}
			}
		}
	}
	printf("    no place to test here\n");
	return false;
}

// Fire and gas (0x69420, 0x69580): an idle unit standing in a hazard stronger than 2 runs to a
// clear tile and stays there. Small turns (0x6de40, 0x6df30): a turn of one step out of eight
// isn't made by a prone unit, or towards a target that is prone or large
bool runHazards(sp<GameState> state, sp<Battle> battle, sp<BattleUnit> agent, sp<BattleUnit> alien)
{
	auto &map = *battle->map;
	auto ai = behaviorAI(*agent);
	if (!ai)
	{
		check(false, "the agent has a behaviour AI");
		return true;
	}
	agent->aiList.aiList.clear();
	agent->aiList.aiList.push_back(ai);
	agent->agent->modified_stats.health = 10000;
	agent->agent->current_stats.health = 10000;
	StateRef<DamageType> fire{state.get(), "DAMAGETYPE_INCENDIARY"};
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
					// The alien one step round from where the agent faces
					Vec2<int> side{d.x - d.y, d.y + d.x};
					Vec3<int> at = p + Vec3<int>{side.x * 3, side.y * 3, 0};
					Vec3<int> escape;
					if (!freeTile(*battle, at))
					{
						continue;
					}
					place(*state, *battle, agent, p, d);
					place(*state, *battle, alien, at, d);
					if (!UnitAIBehavior::findEscapeTile(*state, *agent, escape))
					{
						continue;
					}
					printf("    agent at %d,%d,%d facing %d,%d, alien at %d,%d,%d\n", p.x, p.y, p.z,
					       d.x, d.y, at.x, at.y, at.z);

					// Small turns
					check(ai->faceThreat(*state, *agent, alien) != nullptr,
					      "an idle unit turns one step to a standing target");
					alien->current_body_state = BodyState::Prone;
					check(!ai->faceThreat(*state, *agent, alien),
					      "but not to a prone one, which takes up two tiles (0x6deb0)");
					alien->current_body_state = BodyState::Standing;
					agent->current_body_state = BodyState::Prone;
					check(!ai->faceThreat(*state, *agent, alien),
					      "and not while it lies prone itself (0x6de40)");
					agent->current_body_state = BodyState::Standing;
					// The alien out of the way for the rest
					takeOff(alien);

					// Fire under the agent
					auto h = battle->placeHazard(*state, state->getAliens(), {}, fire, p,
					                             fire->hazardType->getLifetime(*state), 1, 1,
					                             false);
					if (!h)
					{
						check(false, "fire is placed under the agent");
						return true;
					}
					check(UnitAIBehavior::hazardLevel(*agent, p) > 2,
					      "fire is a hazard stronger than 2 (0x49e10)");
					ai->runPassNow();
					bool left = false;
					for (int i = 0; i < 8 * 6 && !left; i++)
					{
						state->update(TICKS_PER_SECOND / 8);
						left = (Vec3<int>)agent->position != p && agent->isStatic() &&
						       agent->missions.empty();
					}
					Vec3<int> now = agent->position;
					printf("    agent now at %d,%d,%d\n", now.x, now.y, now.z);
					check(left, "an agent standing in fire runs off it");
					check(UnitAIBehavior::hazardLevel(*agent, now) == 0,
					      "to a tile clear of hazards");
					check(agent->orderedPosition == now,
					      "which becomes where it was sent, so it stays there");
					for (int i = 0; i < 8; i++)
					{
						state->update(TICKS_PER_SECOND / 8);
					}
					check(!ai->escaping, "and the escape is over");
					check((Vec3<int>)agent->position == now, "it doesn't go back into the fire");

					// Falls (TACP.EXE 0x85692): harmless up to a level, then half of the rest
					for (float levels : {1.0f, 3.0f})
					{
						for (auto &e : std::list<sp<AEquipment>>(agent->agent->equipment))
						{
							if (e->type->type == AEquipmentType::Type::Armor)
							{
								agent->agent->removeEquipment(*state, e);
							}
						}
						const int before = agent->agent->modified_stats.health;
						const float rest = agent->position.z;
						agent->setPosition(*state, agent->position + Vec3<float>{0, 0, 0.3f}, true);
						agent->startFalling(*state);
						agent->fallStartZ = rest + levels;
						for (int i = 0; i < 40 && agent->falling; i++)
						{
							state->update(4);
						}
						const int lost = before - agent->agent->modified_stats.health;
						printf("    a fall of %.0f levels costs %d health\n", levels, lost);
						check(!agent->falling, "the agent lands");
						check(levels > 1.0f ? lost > 0 && lost <= 40 : lost == 0,
						      levels > 1.0f ? "a fall of three levels hurts"
						                    : "a fall of one level doesn't");
					}
					return true;
				}
			}
		}
	}
	printf("    no place to test here\n");
	return false;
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
	// The alien is already its target, and it's holding its spot: with no sight line to the
	// alien, the original keeps a target it had while it holds its spot close by (0x67b60)
	ai->currentTarget = alienRef;
	ai->spotPasses = 3;
	// The line from the spot is from the unit's height, so it doesn't step out while it's still
	// changing stance (the stance it's leaving could give a line it won't have)
	auto settled = agent->target_body_state;
	agent->target_body_state = settled == BodyState::Kneeling ? BodyState::Standing
	                                                          : BodyState::Kneeling;
	ai->runPassNow();
	ai->think(*state, *agent, false);
	check(ai->peekState == UnitAIBehavior::PeekState::None,
	      "it doesn't step out while it's changing stance");
	agent->target_body_state = settled;
	ai->runPassNow();
	auto decision = std::get<0>(ai->think(*state, *agent, false));
	check(ai->peekState == UnitAIBehavior::PeekState::Peeking && decision.movement &&
	          decision.movement->targetLocation == peek,
	      "once it has its stance it does");
	ai->peekState = UnitAIBehavior::PeekState::None;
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
	// The alien goes: it runs back to its spot. The player sent it to where the alien was, so
	// once its hold at the spot runs out it would leave the spot
	takeOff(alien);
	agent->orderedPosition = at;
	bool ran = false, back = false;
	for (int i = 0; i < 8 * 6 && !back; i++)
	{
		agent->aiSpotSet = true;
		agent->aiSpot = start;
		state->update(TICKS_PER_SECOND / 8);
		ran = ran || agent->current_movement_state == MovementState::Running;
		back = (Vec3<int>)agent->position == start &&
		       ai->peekState == UnitAIBehavior::PeekState::None && !agent->isMoving();
	}
	check(back, "with nothing to shoot it goes back to its spot");
	check(ran, "running");
	// 0x6cdd0: when its hold runs out it steps back into the tile it stepped out to, and the
	// tile it leaves becomes its spot
	Vec3<int> stepTo = ai->lastPeek;
	bool restepped = false, there = false;
	for (int i = 0; i < 8 * 8 && !there; i++)
	{
		state->update(TICKS_PER_SECOND / 8);
		restepped = restepped || ai->peekState == UnitAIBehavior::PeekState::Restepping;
		there = restepped && (Vec3<int>)agent->position == stepTo;
		if (getenv("AI_DEBUG") && i % 2 == 0)
		{
			Vec3<int> pos = agent->position;
			printf("    r%d: at %d,%d,%d peek %d hold %d spot %d,%d,%d (%d)\n", i, pos.x, pos.y,
			       pos.z, (int)ai->peekState, ai->spotPasses, agent->aiSpot.x, agent->aiSpot.y,
			       agent->aiSpot.z, (int)agent->aiSpotSet);
		}
	}
	printf("    steps back to %d,%d,%d\n", stepTo.x, stepTo.y, stepTo.z);
	check(restepped && there,
	      "once its hold runs out it steps back into the tile it stepped out to");
	check(agent->aiSpotSet && agent->aiSpot == start, "and the tile it left is its spot");
	return true;
}

// Whether the line from the agent's muzzle to a point, walked voxel by voxel as the game's own
// line-of-fire check walks it, meets the target's body before any map part or other unit
bool shotReaches(BattleUnit &agent, sp<BattleUnit> target, Vec3<float> point)
{
	auto from = agent.getMuzzleLocation();
	auto end = point;
	static const std::set<TileObject::Type> all = {
	    TileObject::Type::Ground, TileObject::Type::LeftWall, TileObject::Type::RightWall,
	    TileObject::Type::Feature, TileObject::Type::Unit};
	auto c = agent.tileObject->map.findCollision(from, end, all, agent.tileObject);
	bool hit = c && c.obj.get() == target->tileObject.get();
	if (!hit && getenv("AI_DEBUG"))
	{
		auto u = target->tileObject;
		printf("      from %.2f,%.2f,%.2f: hits %s at %.2f,%.2f,%.2f; unit centre %.2f,%.2f,%.2f "
		       "bounds %.2f,%.2f,%.2f tiles",
		       from.x, from.y, from.z, c ? (int)c.obj->getType() == (int)TileObject::Type::Unit
		                                       ? "another unit"
		                                       : "a map part"
		                                 : "nothing",
		       c.position.x, c.position.y, c.position.z, u->getCenter().x, u->getCenter().y,
		       u->getCenter().z, u->getBounds().x, u->getBounds().y, u->getBounds().z);
		for (auto t : u->getIntersectingTiles())
		{
			printf(" %d,%d,%d", t->position.x, t->position.y, t->position.z);
		}
		printf("\n");
	}
	return hit;
}

// Line of fire to a target whose centre is out of reach while another part of its body isn't:
// a large unit across a door frame or against a wall, a unit with its middle inside a
// staircase (OpenApoc issues #1403, #1448, #1353)
bool runLineOfFire(sp<GameState> state, sp<Battle> battle, sp<BattleUnit> agent,
                   sp<BattleUnit> alien)
{
	auto &map = *battle->map;
	const Vec2<int> dirs[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}};
	bool any = false;
	for (int pass = 0; pass < 2; pass++)
	{
		auto target = alien;
		if (pass == 1)
		{
			// Then a Multiworm, the unit the doorway reports are about, lying stretched out as in
			// the reports. It can't stand: Battle::placeUnit used to crash on that, putting it
			// on the map standing (as Battle::spawnUnit does)
			Vec3<float> at = alien->position;
			takeOff(alien);
			StateRef<AgentType> wormType{state.get(), "AGENTTYPE_MULTIWORM"};
			auto wormAgent =
			    state->agent_generator.createAgent(*state, state->getAliens(), wormType);
			wormAgent->city = state->current_city;
			target = battle->placeUnit(*state, wormAgent, at);
			check(wormType->bodyType->allowed_body_states.count(target->current_body_state) > 0,
			      "a unit that can't stand goes on the map in a state its body has");
			// Lying down, set directly: setBodyState would want its animations, which a UFO
			// battle with no Multiworms doesn't load
			auto body = wormType->bodyType->allowed_body_states.count(BodyState::Prone)
			                ? BodyState::Prone
			                : wormType->bodyType->getFirstAllowedState();
			target->current_body_state = body;
			target->target_body_state = body;
			target->setPosition(*state, at, true);
			target->assignToSquad(*battle);
			target->aiList.aiList.clear();
			target->missions.clear();
		}
		bool large = target->isLarge();
		bool worm = pass == 1;
		auto name = worm ? "multiworm" : "alien";
		int found = 0, reached = 0, attackable = 0, blockedCentres = 0;
		for (int z = 0; z < map.size.z && found < 40; z++)
		{
			for (int y = 1; y < map.size.y && found < 40; y++)
			{
				for (int x = 1; x < map.size.x && found < 40; x++)
				{
					Vec3<int> p{x, y, z};
					auto tile = map.getTile(p);
					if (!tile->getCanStand(large) || tile->getUnitIfPresent())
					{
						continue;
					}
					for (auto f : {Vec2<int>{1, 0}, Vec2<int>{1, 1}})
					{
						// Only facings the body has a shape for
						auto &sizes = target->agent->type->bodyType->size.at(
						    target->current_body_state);
						if (sizes.find(f) == sizes.end())
						{
							continue;
						}
						target->missions.clear();
						target->setPosition(*state, tile->getRestingPosition(large), true);
						target->setFacing(*state, f);
						for (auto d : dirs)
						{
							for (int k : {3, 5})
							{
								Vec3<int> q = p + Vec3<int>{d.x * k, d.y * k, 0};
								if (!freeTile(*battle, q))
								{
									continue;
								}
								place(*state, *battle, agent, q, {-d.x, -d.y});
								Vec3<float> point;
								auto centre = target->tileObject->getVoxelCentrePosition();
								if (!agent->findLineToUnit(target, false, &point))
								{
									continue;
								}
								if (point == centre)
								{
									continue;
								}
								blockedCentres++;
								found++;
								bool hits = shotReaches(*agent, target, point);
								reached += hits ? 1 : 0;
								if (agent->canAttackUnit(*state, target) != WeaponStatus::NotFiring)
								{
									attackable++;
								}
								if (found <= 3 || !hits)
								{
									printf("    %s at %d,%d,%d facing %d,%d, agent at %d,%d,%d: aims "
									       "at %.2f,%.2f,%.2f%s\n",
									       name, p.x, p.y, p.z, f.x, f.y,
									       q.x, q.y, q.z, point.x, point.y, point.z,
									       hits ? "" : " MISSES");
								}
							}
						}
					}
				}
			}
		}
		printf("    %s: %d places with the centre out of reach and another part in reach, %d "
		       "lines there meet it, %d can be attacked\n",
		       name, found, reached, attackable);
		if (worm)
		{
			check(found > 0, "a multiworm with its centre out of reach can still be targeted");
		}
		if (found > 0)
		{
			check(reached == found, worm ? "and the line to the part in reach meets the multiworm"
			                             : "and the line to the part in reach meets the alien");
			check(attackable == found, "and the agent can be ordered to attack it there");
			any = true;
		}
		std::ignore = blockedCentres;
	}
	return any;
}

// The battle's outcome in a base defence (TACP.EXE 0x23150, mission type 2): an alien standing in a
// block that spawns the enemy doesn't count against the player
bool runBaseDefense()
{
	auto state = loadState();
	if (!state || !state->current_base)
	{
		check(false, "loaded the game");
		return true;
	}
	StateRef<Building> building = state->current_base->building;
	printf("building %s\n", building->name.c_str());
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
	// A base's own agents defend it
	playerAgents.clear();
	playerCraft = {};
	const std::map<StateRef<AgentType>, int> attackers = {
	    {{state.get(), "AGENTTYPE_ANTHROPOD"}, 1}};
	Battle::beginBattle(*state, false, state->getAliens(), playerAgents, &attackers, nullptr,
	                    nullptr, playerCraft, building);
	if (!state->current_battle)
	{
		printf("    no battle here\n");
		return false;
	}
	auto battle = state->current_battle;
	Battle::enterBattle(*state);
	sp<BattleUnit> agent, alien;
	for (auto &u : battle->units)
	{
		auto &unit = u.second;
		if (!agent && unit->owner == state->getPlayer() && !unit->isLarge())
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
		return false;
	}
	// One block that spawns the enemy and one that doesn't
	sp<BattleMapSector::LineOfSightBlock> enemyBlock, otherBlock;
	for (auto &b : battle->losBlocks)
	{
		if (b->spawn_type == SpawnType::Enemy && !enemyBlock)
		{
			enemyBlock = b;
		}
		else if (b->spawn_type != SpawnType::Enemy && !otherBlock)
		{
			otherBlock = b;
		}
	}
	if (!enemyBlock || !otherBlock)
	{
		printf("    no blocks of both kinds here\n");
		return false;
	}
	auto middle = [](const sp<BattleMapSector::LineOfSightBlock> &b) {
		return Vec3<float>{(b->start.x + b->end.x) / 2.0f, (b->start.y + b->end.y) / 2.0f,
		                   b->start.z + 0.5f};
	};
	alien->position = middle(enemyBlock);
	check(battle->isOutcomeExempt(*state, *alien),
	      "an alien in a block that spawns the enemy is left out in a base defence");
	check(battle->getOutcome(*state) == 1,
	      "so the player wins with only such an alien up");
	alien->position = middle(otherBlock);
	check(!battle->isOutcomeExempt(*state, *alien), "an alien anywhere else counts");
	check(battle->getOutcome(*state) == 0, "so the battle goes on");
	return true;
}

// A raid on an alien building in the city: the battle is won only with the building's objective
// gone as well (TACP.EXE 0x25590). With `finish` set, the battle is instead ended with the agent
// knocked out: 1 as a defeat, 2 as a victory. Only a victory keeps the agent (0x1577c)
bool runAlienBuilding(const UString &buildingId, int finish)
{
	auto state = loadState();
	if (!state)
	{
		check(false, "loaded the game");
		return true;
	}
	StateRef<Building> building{state.get(), buildingId};
	// finish 4 is finish 0 in the Dimension Gate only, for the collapse of its diagonal pieces
	if (finish == 4 && building->function.id.find("GATE") == UString::npos)
	{
		return false;
	}
	printf("building %s (%s)\n", building->name.c_str(), building->function.id.c_str());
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
	Battle::beginBattle(*state, false, building->owner, playerAgents, nullptr, nullptr, nullptr,
	                    playerCraft, building);
	if (!state->current_battle)
	{
		printf("    no battle here\n");
		return false;
	}
	auto battle = state->current_battle;
	if (!battle->isAlienBuildingObjective())
	{
		printf("    not a raid on an alien building\n");
		return false;
	}
	Battle::enterBattle(*state);
	sp<BattleUnit> agent;
	for (auto &u : battle->units)
	{
		auto &unit = u.second;
		if (!agent && unit->owner == state->getPlayer() && !unit->isLarge())
		{
			agent = unit;
			continue;
		}
		takeOff(unit);
		if (unit->agent->type->missionObjective)
		{
			// Leave the objective to the building's own parts
			unit->agent->modified_stats.health = 0;
		}
	}
	if (!agent)
	{
		printf("    no agent to use\n");
		return false;
	}
	std::vector<sp<BattleMapPart>> objective;
	for (auto &mp : battle->map_parts)
	{
		if (mp->type->missionObjective && !mp->destroyed)
		{
			objective.push_back(mp);
		}
	}
	if (objective.empty())
	{
		printf("    no objective parts in this building\n");
		return false;
	}
	printf("    %d objective parts\n", (int)objective.size());
	auto alien = battle->spawnUnit(*state, building->owner, {state.get(), "AGENTTYPE_ANTHROPOD"},
	                               agent->position, {1, 0});
	const int alienHealth = alien->agent->modified_stats.health;
	auto setObjective = [&](bool destroyed) {
		for (auto &mp : objective)
		{
			mp->destroyed = destroyed;
		}
	};
	auto setAgentDown = [&](bool down) {
		agent->stunDamage = down ? agent->agent->getHealth() + 1 : 0;
	};
	if (finish == 0 || finish == 4)
	{
		check(battle->getOutcome(*state) == 0, "an alien and the objective keep the battle going");
		alien->agent->modified_stats.health = 0;
		check(battle->getOutcome(*state) == 0,
		      "with the aliens gone the objective still keeps the battle going");
		setObjective(true);
		check(battle->getOutcome(*state) == 1, "with the objective gone as well the player wins");
		alien->agent->modified_stats.health = alienHealth;
		check(battle->getOutcome(*state) == 0, "the objective gone doesn't win with an alien up");
		setAgentDown(true);
		check(battle->getOutcome(*state) == 1,
		      "with the objective gone, the player wins even with no agent up");
		setObjective(false);
		check(battle->getOutcome(*state) == -1, "with the objective standing it is a defeat");
		setObjective(true);
		setAgentDown(false);
		alien->agent->modified_stats.health = 0;
		battle->buildingCanBeDisabled = true;
		battle->buildingDisabled = false;
		battle->missionEndTimer = 0;
		battle->checkIfBuildingDisabled(*state);
		check(battle->buildingDisabled && battle->missionEndTimer > 0 && battle->playerWon,
		      "the end comes as soon as the objective is gone, with the aliens dead");

		// The Dimension Gate's corner pieces take their run of diagonal pieces with them
		// (TACP.EXE 0x257c0): the piece next to the corner, in its step, is gone as well
		auto pieceNextTo = [&](const sp<BattleMapPart> &corner) -> sp<BattleMapPart> {
			Vec3<int> pos = {(int)corner->position.x + corner->type->collapseStepX,
			                 (int)corner->position.y + corner->type->collapseStepY,
			                 (int)corner->position.z};
			for (auto &mp : battle->map_parts)
			{
				if (mp->isAlive() && mp->type == corner->type->collapseType &&
				    (int)mp->position.x == pos.x && (int)mp->position.y == pos.y &&
				    (int)mp->position.z == pos.z)
				{
					return mp;
				}
			}
			return nullptr;
		};
		bool collapseTried = false;
		for (auto &mp : objective)
		{
			if (!mp->type->collapseType)
			{
				continue;
			}
			printf("    corner %s at %.1f %.1f %.1f\n", mp->type.id.c_str(), mp->position.x,
			       mp->position.y, mp->position.z);
			auto next = pieceNextTo(mp);
			if (!next)
			{
				continue;
			}
			collapseTried = true;
			mp->destroyed = false;
			mp->die(*state, false, false);
			check(!next->isAlive(), "a gate corner takes the diagonal piece next to it along");
			check(!pieceNextTo(mp), "and nothing of the run is left");
			break;
		}
		if (finish == 4)
		{
			check(collapseTried, "found a gate corner with a diagonal piece next to it");
		}
		return true;
	}
	if (finish == 6)
	{
		// A unit whose side sees the actor, with a clear line to it but outside its view cone,
		// turns to face it when it has more than 4 TU (TACP.EXE 0xbd270, 0xbd3e0)
		battle->mode = Battle::Mode::TurnBased;
		battle->currentActiveOrganisation = state->getPlayer();
		battle->visibleEnemies.clear();
		battle->visibleUnits.clear();
		agent->visibleEnemies.clear();
		agent->visibleUnits.clear();
		alien->visibleEnemies.clear();
		alien->visibleUnits.clear();
		// The alien spawned on the agent's tile: put another a few tiles off, with a clear line
		sp<BattleUnit> reactor;
		for (int d = 2; d <= 4 && !reactor; d++)
		{
			for (auto off : {Vec3<int>{d, 0, 0}, Vec3<int>{-d, 0, 0}, Vec3<int>{0, d, 0},
			                 Vec3<int>{0, -d, 0}})
			{
				Vec3<int> p = (Vec3<int>)agent->position + off;
				if (p.x < 0 || p.y < 0 || p.x >= battle->size.x || p.y >= battle->size.y ||
				    !agent->tileObject->map.getTile(p)->canStand)
				{
					continue;
				}
				auto candidate = battle->spawnUnit(*state, building->owner,
				                                   {state.get(), "AGENTTYPE_ANTHROPOD"},
				                                   Vec3<float>(p.x + 0.5f, p.y + 0.5f, p.z), {1, 0});
				if (candidate && (Vec3<int>)candidate->position != (Vec3<int>)agent->position &&
				    candidate->hasLineToUnit(agent, true))
				{
					reactor = candidate;
					break;
				}
			}
		}
		if (!reactor)
		{
			printf("    no place for an alien next to the agent\n");
			return false;
		}
		alien->agent->modified_stats.health = 0;
		alien = reactor;
		alien->visibleEnemies.clear();
		alien->visibleUnits.clear();
		alien->missions.clear();
		alien->agent->modified_stats.time_units = 50;
		auto toAgent = BattleUnitMission::getFacing(*alien, agent->position);
		alien->facing = alien->goalFacing = {-toAgent.x, -toAgent.y};
		StateRef<BattleUnit> giver(state.get(), agent->id);
		alien->refreshUnitVision(*state);
		check(alien->visibleUnits.find(giver) == alien->visibleUnits.end(),
		      "the agent is outside the alien's view cone");
		// It may have seen the agent as it appeared, and its side remembers for a while
		battle->visibleEnemies[alien->owner].clear();
		battle->visibleUnits[alien->owner].clear();
		battle->giveInterruptChanceToUnits(*state, giver, 0);
		check(alien->missions.empty(), "an alien whose side doesn't see the agent doesn't turn");
		battle->visibleEnemies[alien->owner].insert(giver);
		alien->agent->modified_stats.time_units = 4;
		battle->giveInterruptChanceToUnits(*state, giver, 0);
		check(alien->missions.empty(), "with 4 TU it doesn't turn either");
		alien->agent->modified_stats.time_units = 50;
		battle->giveInterruptChanceToUnits(*state, giver, 0);
		check(!alien->missions.empty() &&
		          alien->missions.front()->type == BattleUnitMission::Type::Turn &&
		          alien->missions.front()->targetFacing == toAgent,
		      "with its side seeing the agent it turns to face it");
		alien->missions.clear();
		battle->giveInterruptChanceToUnits(*state, giver, 100000);
		check(alien->missions.empty(), "an actor with a higher reaction value is left alone");
		return true;
	}
	if (finish == 5)
	{
		// Aborting the mission leaves behind the units that are knocked out, alert, seen or with
		// a sight line to a conscious hostile unit (TACP.EXE 0x127f0, 0x69750)
		auto ai = UnitAIBehavior::of(*agent);
		check(ai != nullptr, "the agent has the behaviour AI");
		agent->visibleUnits.clear();
		agent->visibleEnemies.clear();
		alien->visibleUnits.clear();
		alien->visibleEnemies.clear();
		battle->visibleUnits.clear();
		alien->agent->modified_stats.health = 0;
		check(!battle->isLostOnAbort(*state, *agent), "an agent alone, with no one up, gets away");
		check(!ai->isAlert(*state, *agent), "and is not alert");
		alien->agent->modified_stats.health = alienHealth;
		check(battle->isLostOnAbort(*state, *agent),
		      "an agent with a sight line to a conscious alien is left behind");
		alien->visibleUnits.clear();
		alien->agent->modified_stats.health = 0;
		agent->stunDamage = agent->agent->getHealth() + 1;
		check(battle->isLostOnAbort(*state, *agent), "a knocked-out agent is left behind");
		agent->stunDamage = 0;
		ai->currentTarget = {state.get(), alien->id};
		check(ai->isAlert(*state, *agent) && battle->isLostOnAbort(*state, *agent),
		      "an agent with a target is alert and left behind");
		ai->currentTarget = nullptr;
		check(!battle->isLostOnAbort(*state, *agent), "once it has none it gets away again");
		const int preview = battle->killStrandedUnits(*state, state->getPlayer(), true);
		check(preview == 0, "and nothing is lost with a preview of the abort");
		return true;
	}
	if (finish == 3)
	{
		// A raid is won with an alien still standing: it scores as a kill (0x2345c), once
		setObjective(true);
		battle->playerWon = true;
		const int before = battle->score.combatRating;
		const int liveBefore = battle->score.liveAlienCaptured;
		check(battle->getOutcome(*state) == 0, "the standing alien keeps the battle going");
		alien->agent->modified_stats.health = alienHealth;
		Battle::finishBattle(*state);
		check(battle->score.combatRating - before == alien->agent->getScore(),
		      "a standing alien scores as a kill in the combat rating");
		check(battle->score.liveAlienCaptured == liveBefore,
		      "and not as a live alien captured as well");
		return true;
	}
	alien->agent->modified_stats.health = 0;
	setObjective(true);
	setAgentDown(true);
	battle->playerWon = finish == 2;
	const auto agentId = agent->agent.id;
	Battle::finishBattle(*state);
	const bool lost = state->agentsDeathNote.count(agentId) > 0;
	if (finish == 1)
	{
		check(lost, "a knocked-out agent is lost when the battle isn't won");
	}
	else
	{
		check(!lost, "a knocked-out agent comes home when the battle is won");
	}
	return true;
}

// The same in a building, where a unit can stand under the low end of a staircase with its middle
// inside the stairs (OpenApoc issue #1353): places where the line to the target's middle is
// blocked right at it, and another part of its body is in reach
bool runBuilding(const UString &buildingId)
{
	auto state = loadState();
	if (!state)
	{
		check(false, "loaded the game");
		return true;
	}
	StateRef<Building> building{state.get(), buildingId};
	printf("building %s\n", building->name.c_str());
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
	Battle::beginBattle(*state, false, building->owner, playerAgents, nullptr, nullptr, nullptr,
	                    playerCraft, building);
	if (!state->current_battle)
	{
		printf("    no battle here\n");
		return false;
	}
	auto battle = state->current_battle;
	Battle::enterBattle(*state);
	battle->mode = Battle::Mode::RealTime;
	sp<BattleUnit> agent;
	for (auto &u : battle->units)
	{
		auto &unit = u.second;
		if (!agent && unit->owner == state->getPlayer() && !unit->isLarge())
		{
			agent = unit;
			continue;
		}
		takeOff(unit);
	}
	if (!agent)
	{
		printf("    no agent to use\n");
		return false;
	}
	battle->aiBlock.aiList.clear();
	auto alien = battle->spawnUnit(*state, building->owner, {state.get(), "AGENTTYPE_ANTHROPOD"},
	                               agent->position, {1, 0});
	alien->aiList.aiList.clear();
	auto &map = *battle->map;
	static const std::set<TileObject::Type> parts = {
	    TileObject::Type::Ground, TileObject::Type::LeftWall, TileObject::Type::RightWall,
	    TileObject::Type::Feature};
	const Vec2<int> dirs[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}};
	int found = 0, reached = 0, attackable = 0, tried = 0, blocked = 0, nearMiddle = 0;
	for (int z = 0; z < map.size.z && found < 20; z++)
	{
		for (int y = 0; y < map.size.y && found < 20; y++)
		{
			for (int x = 0; x < map.size.x && found < 20; x++)
			{
				Vec3<int> p{x, y, z};
				auto tile = map.getTile(p);
				if (!tile->getCanStand() || !tile->getPassable() || tile->getUnitIfPresent())
				{
					continue;
				}
				alien->missions.clear();
				alien->setPosition(*state, tile->getRestingPosition(), true);
				for (auto d : dirs)
				{
					for (int k : {2, 4})
					{
						Vec3<int> q = p + Vec3<int>{d.x * k, d.y * k, 0};
						if (!freeTile(*battle, q))
						{
							continue;
						}
						place(*state, *battle, agent, q, {-d.x, -d.y});
						auto centre = alien->tileObject->getVoxelCentrePosition();
						auto c = map.findCollision(agent->getMuzzleLocation(), centre, parts,
						                           agent->tileObject);
						tried++;
						if (c)
						{
							blocked++;
						}
						// Blocked right at its middle: the middle is inside a map part
						if (!c || glm::length(c.position - centre) > 0.5f ||
						    c.obj->getType() == TileObject::Type::LeftWall ||
						    c.obj->getType() == TileObject::Type::RightWall)
						{
							continue;
						}
						nearMiddle++;
						Vec3<float> point;
						if (!agent->findLineToUnit(alien, false, &point))
						{
							if (nearMiddle <= 8)
							{
								auto part = std::static_pointer_cast<TileObjectBattleMapPart>(c.obj)
								                ->getOwner();
								auto pts = alien->tileObject->getAimPoints();
								int clear = 0;
								for (auto &pt : pts)
								{
									auto cc = map.findCollision(agent->getMuzzleLocation(), pt,
									                            parts, agent->tileObject);
									clear += cc ? 0 : 1;
								}
								printf("    no line: alien at %d,%d,%d middle %.2f,%.2f,%.2f in %s "
								       "(hit %.2f,%.2f,%.2f), agent at %d,%d,%d, %d of %d points "
								       "clear\n",
								       p.x, p.y, p.z, centre.x, centre.y, centre.z,
								       part->type.id.c_str(), c.position.x, c.position.y,
								       c.position.z, q.x, q.y, q.z, clear, (int)pts.size());
							}
							continue;
						}
						found++;
						bool hits = shotReaches(*agent, alien, point);
						reached += hits ? 1 : 0;
						if (agent->canAttackUnit(*state, alien) != WeaponStatus::NotFiring)
						{
							attackable++;
						}
						if (found <= 3 || !hits)
						{
							auto part =
							    std::static_pointer_cast<TileObjectBattleMapPart>(c.obj)->getOwner();
							printf("    alien at %d,%d,%d (middle %.2f,%.2f,%.2f inside %s at level %d, height %d, floor %d, stand at %.2f), agent at "
							       "%d,%d,%d: aims at %.2f,%.2f,%.2f%s\n",
							       p.x, p.y, p.z, centre.x, centre.y, centre.z,
							       part->type.id.c_str(), part->tileObject->getOwningTile()->position.z, part->type->height, (int)part->type->floor, tile->getRestingPosition().z, q.x, q.y, q.z, point.x, point.y, point.z,
							       hits ? "" : " MISSES");
						}
					}
				}
			}
		}
	}
	printf("    %d places with the middle inside a map part and another part in reach, %d lines "
	       "there meet it, %d can be attacked\n",
	       found, reached, attackable);
	printf("    (%d lines tried, %d blocked, %d blocked at the middle)\n", tried, blocked,
	       nearMiddle);
	if (found == 0)
	{
		return false;
	}
	check(true, "an alien with its middle inside a map part (under stairs) can be targeted");
	check(reached == found, "and the line to the part in reach meets it");
	check(attackable == found, "and the agent can be ordered to attack it there");
	return true;
}

// What the computer's units attack with (TACP.EXE 0x60e69, 0x614c0): with AIUsesWholeInventory
// off, only what they hold. Counts the aliens in a UFO battle that carry something to attack
// with but hold none of it, and checks the rule on a grenade put in an alien's pack
struct HeldItemCounts
{
	int aliens = 0, armed = 0, armedInHand = 0, packOnly = 0;
};
bool usableAttackItem(GameState &state, AEquipment &e)
{
	if (!e.canBeUsed(state))
	{
		return false;
	}
	switch (e.type->type)
	{
		case AEquipmentType::Type::Weapon:
			return e.canFire(state);
		case AEquipmentType::Type::Grenade:
		case AEquipmentType::Type::MindBender:
			return true;
		default:
			return false;
	}
}
bool runHeldItems(const UString &typeId, HeldItemCounts &counts, bool checkRule)
{
	auto state = loadState();
	if (!state)
	{
		check(false, "loaded the game");
		return false;
	}
	StateRef<VehicleType> type{state.get(), typeId};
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
		return false;
	}
	Battle::enterBattle(*state);
	config().set("OpenApoc.NewFeature.AIUsesWholeInventory", false);
	sp<BattleUnit> someAlien;
	for (auto &u : state->current_battle->units)
	{
		auto &unit = u.second;
		if (unit->owner != state->getAliens())
		{
			continue;
		}
		counts.aliens++;
		bool armed = false, held = false;
		for (auto &e : unit->agent->equipment)
		{
			if (!usableAttackItem(*state, *e))
			{
				continue;
			}
			armed = true;
			held = held || UnitAIVanilla::canPickItem(*e);
			if (!UnitAIVanilla::canPickItem(*e))
			{
				counts.packOnly++;
			}
		}
		counts.armed += armed ? 1 : 0;
		counts.armedInHand += armed && held ? 1 : 0;
		if (armed && !held)
		{
			printf("    %s carries something to attack with but holds none of it\n",
			       unit->agent->type.id.c_str());
		}
		if (!someAlien)
		{
			someAlien = unit;
		}
	}
	if (checkRule && someAlien)
	{
		StateRef<AEquipmentType> grenadeType;
		for (auto &t : state->agent_equipment)
		{
			if (t.second->type == AEquipmentType::Type::Grenade)
			{
				grenadeType = {state.get(), t.first};
				break;
			}
		}
		auto grenade = someAlien->agent->addEquipmentByType(*state, grenadeType,
		                                                    EquipmentSlotType::General, true);
		if (grenade)
		{
			printf("    gave %s a %s in its pack\n", someAlien->agent->type.id.c_str(),
			       grenadeType.id.c_str());
			check(!UnitAIVanilla::canPickItem(*grenade),
			      "with AIUsesWholeInventory off the AI can't pick a grenade from its pack");
			config().set("OpenApoc.NewFeature.AIUsesWholeInventory", true);
			check(UnitAIVanilla::canPickItem(*grenade), "with it on it can");
		}
		else
		{
			check(false, "an alien has room for a grenade in its pack");
		}
	}
	config().set("OpenApoc.NewFeature.AIUsesWholeInventory", true);
	return true;
}

bool runPsi(sp<GameState> state, sp<Battle> battle, sp<BattleUnit> agent, sp<BattleUnit> alien);
// Moves a unit to another side without the events a side change sets off
void setOwner(Battle &battle, sp<BattleUnit> unit, StateRef<Organisation> org)
{
	unit->removeFromSquad(battle);
	unit->owner = org;
	unit->assignToSquad(battle);
}

// The game shows a box for each of these and waits; here they only go to the log
int loggedErrors = 0;

bool runMindControl(sp<GameState> state, sp<Battle> battle, sp<BattleUnit> agent,
                    sp<BattleUnit> alien);

// A Brainsucker leaps at an enemy on a tile next to it (TACP.EXE 0x6b910), over its head (0x81dc0)
// How long a side knows of a unit nobody sees any more. TACP.EXE 0x72210, run in an emulator: a
// sighting of 36 is gone after 72 ticks of 36 a second whatever the speed; in a turn of X-Com's those
// of all others are held, in one of the aliens' those of X-Com's units are
bool runSightings(sp<GameState> state, sp<Battle> battle, sp<BattleUnit> agent,
                  sp<BattleUnit> alien)
{
	auto &map = *battle->map;
	const StateRef<BattleUnit> agentRef{state.get(), agent->id}, alienRef{state.get(), alien->id};
	for (auto &u : battle->units)
	{
		u.second->aiList.aiList.clear();
	}
	auto meet = [&](Vec3<int> p)
	{
		place(*state, *battle, agent, p, {1, 0});
		place(*state, *battle, alien, p + Vec3<int>{2, 0, 0}, {-1, 0});
		agent->refreshUnitVision(*state);
		alien->refreshUnitVision(*state);
		return agent->visibleUnits.count(alienRef) > 0 && alien->visibleUnits.count(agentRef) > 0;
	};
	Vec3<int> place0{-1, -1, -1};
	for (int z = 0; z < map.size.z && place0.x < 0; z++)
	{
		for (int y = 3; y < map.size.y - 3 && place0.x < 0; y++)
		{
			for (int x = 3; x < map.size.x - 5 && place0.x < 0; x++)
			{
				const Vec3<int> p{x, y, z};
				if (freeTile(*battle, p) && freeTile(*battle, p + Vec3<int>{2, 0, 0}) && meet(p))
				{
					// Nobody else of theirs is to see them
					alien->visibleUnits.erase(agentRef);
					agent->visibleUnits.erase(alienRef);
					if (!battle->isSeenBySide(agent->owner, alienRef) &&
					    !battle->isSeenBySide(alien->owner, agentRef))
					{
						place0 = p;
					}
				}
			}
		}
	}
	if (place0.x < 0)
	{
		return false;
	}
	auto known = [&](sp<BattleUnit> by, StateRef<BattleUnit> unit)
	{
		return battle->visibleUnits[by->owner].count(unit) > 0 &&
		       battle->visibleEnemies[by->owner].count(unit) > 0;
	};
	// Lets time pass for the sightings alone; how long until the side forgets the unit, or the limit
	auto wait = [&](sp<BattleUnit> by, StateRef<BattleUnit> unit, unsigned limit)
	{
		unsigned t = 0;
		while (t < limit && known(by, unit))
		{
			state->gameTime.addTicks(1);
			t++;
			battle->updateSightings(*state);
		}
		return t;
	};
	battle->mode = Battle::Mode::RealTime;
	bool kept = true, right = true;
	unsigned least = 100000, most = 0;
	for (int i = 0; i < 40; i++)
	{
		// Lose it at another point of the second each time
		state->gameTime.addTicks(7 * i);
		meet(place0);
		const unsigned expected =
		    agent->getTicksToNextLook(state->gameTime.getTicks()) + TICKS_PER_SECOND;
		agent->setFacing(*state, {-1, 0});
		agent->refreshUnitVision(*state);
		kept = kept && agent->visibleUnits.empty() && known(agent, alienRef);
		const auto t = wait(agent, alienRef, 10 * TICKS_PER_SECOND);
		right = right && t == expected;
		least = std::min(least, t);
		most = std::max(most, t);
	}
	printf("    forgotten after %.2f to %.2f seconds\n", (float)least / TICKS_PER_SECOND,
	       (float)most / TICKS_PER_SECOND);
	check(kept, "the side still knows of an alien the agent turned away from");
	check(right, "for a second longer than the agent's next look, 2 seconds from its last");
	check(least >= TICKS_PER_SECOND && most <= 2 * TICKS_PER_SECOND, "that is 1 to 2 seconds");

	meet(place0);
	agent->setFacing(*state, {-1, 0});
	agent->refreshUnitVision(*state);
	wait(agent, alienRef, TICKS_PER_SECOND / 2);
	agent->setFacing(*state, {1, 0});
	agent->refreshUnitVision(*state);
	check(wait(agent, alienRef, 5 * TICKS_PER_SECOND) == 5 * TICKS_PER_SECOND,
	      "it isn't forgotten when it is seen again in time");

	battle->mode = Battle::Mode::TurnBased;
	for (const bool xcom : {true, false})
	{
		battle->currentActiveOrganisation = xcom ? state->getPlayer() : state->getAliens();
		meet(place0);
		agent->setFacing(*state, {-1, 0});
		alien->setFacing(*state, {1, 0});
		agent->refreshUnitVision(*state);
		alien->refreshUnitVision(*state);
		// Both at once, the one that is to be held first
		const auto held = wait(xcom ? agent : alien, xcom ? alienRef : agentRef, 720);
		const bool other = xcom ? known(alien, agentRef) : known(agent, alienRef);
		check(held == 720 && !other, xcom ? "in X-Com's turn its sightings are held, the aliens' "
		                                    "run out"
		                                  : "in the aliens' turn it is the other way round");
	}
	battle->currentActiveOrganisation = state->getPlayer();
	wait(alien, agentRef, 720);
	battle->mode = Battle::Mode::RealTime;

	// A loaded game has no record of when a unit was lost
	battle->fadingSightings.clear();
	battle->fadingSightingsFound = false;
	battle->visibleUnits[agent->owner].insert(alienRef);
	battle->visibleEnemies[agent->owner].insert(alienRef);
	check(wait(agent, alienRef, 720) <= 2 * TICKS_PER_SECOND, "a loaded game forgets it too");
	{
		// Last, as the battle goes on meanwhile. A kneeling unit off the middle of its tile has to
		// stand up to get there: nobody walks kneeling
		battle->mode = Battle::Mode::RealTime;
		meet(place0);
		const auto middle = agent->position;
		const auto health = agent->agent->current_stats.health;
		agent->agent->current_stats.health = 10000;
		agent->missions.clear();
		agent->setPosition(*state, middle + Vec3<float>{0.3f, 0.0f, 0.0f});
		agent->goalPosition = middle;
		agent->atGoal = false;
		agent->setBodyState(*state, BodyState::Kneeling);
		agent->addMission(*state, BattleUnitMission::Type::ReachGoal);
		for (int i = 0; i < 24; i++)
		{
			state->update(TICKS_PER_SECOND / 8);
		}
		check(glm::length(agent->position - middle) < 0.01f,
		      "a kneeling unit gets back to the middle of its tile");
		agent->agent->current_stats.health = health;
	}
	return true;
}

// Reactions of the Popper and the Brainsucker in turn-based play (0xc1470, 0xc14d0), and the
// Popper's chance to blow up on its own (0x6c910)
bool runOwnReactions(sp<GameState> state, sp<Battle> battle, sp<BattleUnit> agent,
                     sp<BattleUnit> alien)
{
	auto &map = *battle->map;
	auto popper = battle->spawnUnit(*state, state->getAliens(), {state.get(), "AGENTTYPE_POPPER"},
	                                agent->position, {1, 0});
	auto sucker = battle->spawnUnit(*state, state->getAliens(),
	                                {state.get(), "AGENTTYPE_BRAINSUCKER"}, agent->position, {1, 0});
	agent->aiList.aiList.clear();
	const StateRef<BattleUnit> agentRef{state.get(), agent->id};
	auto see = [&]
	{
		battle->visibleUnits[state->getAliens()] = {agentRef};
		battle->visibleEnemies[state->getAliens()] = {agentRef};
	};
	auto put = [&](sp<BattleUnit> u, Vec3<int> at, Vec2<int> facing)
	{
		u->falling = false;
		place(*state, *battle, u, at, facing);
		u->falling = false;
	};
	// Everybody else out of the way of the blast
	for (auto &e : battle->units)
	{
		if (e.second != popper && e.second != sucker && e.second != agent)
		{
			e.second->retreated = true;
		}
	}
	// Four free tiles in a row, where the Popper sees an agent next to it and a Brainsucker can
	// leap at one, and a tile far off
	std::vector<Vec3<int>> tiles;
	for (int i = 0; i < map.size.x * map.size.y * map.size.z; i++)
	{
		const Vec3<int> t{i % map.size.x, i / map.size.x % map.size.y,
		                  i / map.size.x / map.size.y};
		if (freeTile(*battle, t))
		{
			tiles.push_back(t);
		}
	}
	Vec3<int> p{-1, -1, -1}, far = p;
	for (auto &t : tiles)
	{
		if (!freeTile(*battle, t + Vec3<int>{1, 0, 0}) ||
		    !freeTile(*battle, t + Vec3<int>{2, 0, 0}) || !freeTile(*battle, t + Vec3<int>{3, 0, 0}))
		{
			continue;
		}
		for (auto &f : tiles)
		{
			if (std::max(std::abs(f.x - t.x), std::abs(f.y - t.y)) >= 15)
			{
				far = f;
				break;
			}
		}
		if (far.x < 0)
		{
			continue;
		}
		put(popper, far, {1, 0});
		put(sucker, t, {1, 0});
		put(agent, t + Vec3<int>{1, 0, 0}, {-1, 0});
		see();
		const bool leaps = sucker->findBrainsuckerTarget(*state) == agentRef;
		put(sucker, far, {1, 0});
		put(popper, t, {1, 0});
		if (leaps && sees(*state, *popper, agent))
		{
			p = t;
			break;
		}
	}
	if (p.x < 0)
	{
		return false;
	}
	see();
	const int beside = UnitAIVanilla::popperScore(*state, *popper);
	put(agent, p + Vec3<int>{3, 0, 0}, {-1, 0});
	see();
	const int off = UnitAIVanilla::popperScore(*state, *popper);
	put(agent, far, {-1, 0});
	put(sucker, p + Vec3<int>{1, 0, 0}, {1, 0});
	see();
	const int own = UnitAIVanilla::popperScore(*state, *popper);
	printf("    a Popper's blast scores %d next to an agent, %d three tiles off, %d by its own "
	       "side\n",
	       beside, off, own);
	check(beside > off && off > 0 && own < 0,
	      "a Popper's blast is worth more the nearer an enemy is, and not by its own side");
	printf("    its chance within half a second: %.2f, %.2f at a tenth of the score\n",
	       UnitAIVanilla::popperChance(beside, 1, 18), UnitAIVanilla::popperChance(beside / 10, 1, 18));
	check(UnitAIVanilla::popperChance(9000, 1, 2) > 0.43f &&
	          UnitAIVanilla::popperChance(9000, 1, 2) < 0.431f &&
	          UnitAIVanilla::popperChance(0, 1, 1000) == 0.0f,
	      "its chance is (score / (score + 1000)) ^ 8 every 2 ticks");

	battle->mode = Battle::Mode::TurnBased;
	battle->currentActiveOrganisation = state->getPlayer();
	auto reacts = [&](sp<BattleUnit> u, AIAction::Type type)
	{
		u->missions.clear();
		u->focusUnit = agentRef;
		UnitAIDefault ai;
		auto result = ai.think(*state, *u, true);
		auto &decision = std::get<0>(result);
		check(std::get<1>(result) && !decision.movement, "it does nothing else as its reaction");
		return decision.action && decision.action->type == type;
	};
	check(!reacts(popper, AIAction::Type::AttackSuicide),
	      "a Popper by its own side doesn't blow up as its reaction");
	check(!reacts(sucker, AIAction::Type::AttackBrainsucker),
	      "a Brainsucker doesn't leap at an agent far off");
	put(sucker, far, {1, 0});
	// Facing away: they react whichever way they face
	put(popper, p, {-1, 0});
	put(agent, p + Vec3<int>{1, 0, 0}, {-1, 0});
	see();
	check(reacts(popper, AIAction::Type::AttackSuicide), "a Popper next to an agent does");
	put(popper, far, {1, 0});
	put(sucker, p, {1, 0});
	see();
	check(reacts(sucker, AIAction::Type::AttackBrainsucker),
	      "a Brainsucker leaps at an agent next to it");

	// In play
	put(sucker, far, {1, 0});
	put(popper, p, {-1, 0});
	popper->agent->modified_stats.restoreTU();
	popper->visibleEnemies.clear();
	popper->visibleUnits.clear();
	see();
	battle->interruptQueue.clear();
	battle->interruptUnits.clear();
	battle->giveInterruptChanceToUnits(*state, agentRef, 0);
	check(battle->interruptQueue.count({state.get(), popper->id}) == 1,
	      "a Popper facing away reacts to an agent");
	for (int i = 0; i < 8 * 6 && !popper->isDead(); i++)
	{
		state->update(TICKS_PER_SECOND / 8);
	}
	check(popper->isDead(), "and blows up");
	std::ignore = alien;
	return true;
}

bool runBrainsucker(sp<GameState> state, sp<Battle> battle, sp<BattleUnit> agent,
                    sp<BattleUnit> alien)
{
	auto &map = *battle->map;
	auto sucker = battle->spawnUnit(*state, state->getAliens(),
	                                {state.get(), "AGENTTYPE_BRAINSUCKER"}, agent->position, {1, 0});
	if (!sucker || !sucker->agent->isBrainsucker)
	{
		check(false, "there is a Brainsucker");
		return true;
	}
	agent->aiList.aiList.clear();
	sucker->aiList.aiList.clear();
	StateRef<BattleUnit> agentRef{state.get(), agent->id};
	auto tryAt = [&](Vec3<int> p, Vec3<int> gap)
	{
		place(*state, *battle, sucker, p, {1, 0});
		place(*state, *battle, agent, p + gap, {-1, 0});
		// It was spawned in the air
		sucker->falling = agent->falling = false;
		battle->visibleEnemies[state->getAliens()] = {agentRef};
		return sucker->findBrainsuckerTarget(*state) == agentRef;
	};
	for (int z = 0; z < map.size.z; z++)
	{
		for (int y = 3; y < map.size.y - 3; y++)
		{
			for (int x = 3; x < map.size.x - 3; x++)
			{
				// Open floor 5 across, with nothing on the level above either
				const Vec3<int> p{x, y, z};
				bool open = z + 1 < map.size.z;
				for (int dy = -2; dy <= 2 && open; dy++)
				{
					for (int dx = -2; dx <= 2 && open; dx++)
					{
						const Vec3<int> q = p + Vec3<int>{dx, dy, 0};
						open = freeTile(*battle, q) && !map.getTile(q)->hasLift &&
						       map.getTile(q)->ownedObjects.size() <= 1 &&
						       map.getTile(q + Vec3<int>{0, 0, 1})->ownedObjects.empty();
					}
				}
				if (!open)
				{
					continue;
				}
				place(*state, *battle, alien, p + Vec3<int>{-2, -2, 0}, {1, 0});
				int around = 0;
				for (int dy = -1; dy <= 1; dy++)
				{
					for (int dx = -1; dx <= 1; dx++)
					{
						if ((dx || dy) && tryAt(p, {dx, dy, 0}))
						{
							around++;
						}
					}
				}
				check(around == 8, "it can leap at an enemy on any of the 8 tiles around");
				check(!tryAt(p, {2, 0, 0}) && !tryAt(p, {2, 2, 0}), "but not at one 2 tiles off");
				// The curve: 7 voxels over the head at the edge of the target's tile
				check(tryAt(p, {1, 0, 0}), "it can leap at the next tile");
				const auto aim = sucker->getBrainsuckerAim(*agent);
				float across = 0.0f, up = 0.0f;
				check(sucker->calculateLeap(aim, across, up), "there is a curve to its head");
				Vec3<float> at = sucker->position;
				float speed = up * VELOCITY_SCALE_BATTLE.z;
				float over = 0.0f, end = 0.0f;
				for (int i = 0; i < 2000 && at.x < aim.x; i++)
				{
					speed -= FALLING_ACCELERATION_UNIT;
					const bool before = at.x < sucker->position.x + 0.5f;
					at.x += across / (float)TICK_SCALE;
					at.z += speed / (float)TICK_SCALE / VELOCITY_SCALE_BATTLE.z;
					if (before && at.x >= sucker->position.x + 0.5f)
					{
						over = (at.z - aim.z) * 40.0f;
					}
					end = (at.z - aim.z) * 40.0f;
				}
				printf("    %.1f voxels over the head at the tile's edge, %.1f at its middle\n", over,
				       end);
				check(std::abs(over - 7.0f) < 1.5f && std::abs(end) < 2.5f,
				      "it passes 7 voxels over the head and comes down on it");
				agent->brainSucker = {state.get(), sucker->id};
				check(!sucker->findBrainsuckerTarget(*state),
				      "not at one with a Brainsucker on its head");
				agent->brainSucker.clear();
				agent->stunDamage = agent->agent->getHealth() + 1;
				check(!sucker->findBrainsuckerTarget(*state), "nor at one knocked out");
				agent->stunDamage = 0;
				const auto side = agent->owner;
				agent->owner = state->getAliens();
				check(!sucker->findBrainsuckerTarget(*state), "nor at one on its own side");
				agent->owner = side;
				check(tryAt(p, {1, 0, 0}), "and again at the same one afterwards");
				battle->visibleEnemies[state->getAliens()].clear();
				check(!sucker->findBrainsuckerTarget(*state), "nor at one its side doesn't see");
				// And the leap itself, from each side
				int taken = 0;
				for (auto gap : {Vec3<int>{1, 0, 0}, {0, 1, 0}, {-1, 0, 0}, {1, 1, 0}})
				{
					tryAt(p, gap);
					sucker->useBrainsucker(*state);
					for (int i = 0; i < 4 * TICKS_PER_SECOND && !agent->brainSucker; i++)
					{
						sucker->update(*state, 1);
					}
					if (agent->brainSucker && agent->brainSucker.id == sucker->id)
					{
						taken++;
					}
					else
					{
						break;
					}
					sucker->missions.clear();
					sucker->setBodyState(*state, BodyState::Standing);
					sucker->setMovementState(MovementState::None);
					agent->brainSucker.clear();
				}
				check(taken == 4, "it lands on the head from any side");
				// All over the map, up and down, on stairs and round obstacles: a leap it makes lands,
				// and the unit it lands on sees it
				int leaps = 0, landed = 0, seen = 0, high = 0, tries = 0, steady = 0;
				// The game shows a box for each of these and waits; here they only go to the log
				int errors = 0;
				auto oldLog = getLogCallback();
				setLogCallback(
				    [&errors, oldLog](LogLevel level, UString prefix, const UString &text)
				    {
					    errors += level == LogLevel::Error;
					    if (oldLog)
					    {
						    oldLog(level, prefix, text);
					    }
				    });
				const Vec3<int> size = map.size;
				for (int i = 0; i < size.x * size.y * size.z && leaps < 600; i++)
				{
					// A stride that visits every tile
					const int n = (int)((long long)i * 7919 % (size.x * size.y * size.z));
					const Vec3<int> from{n % size.x, n / size.x % size.y, n / (size.x * size.y)};
					const Vec3<int> to = from + Vec3<int>{i % 3 - 1, i / 3 % 3 - 1, i / 9 % 7 - 3};
					if (from.x == to.x && from.y == to.y)
					{
						continue;
					}
					if (!freeTile(*battle, from) || !freeTile(*battle, to) ||
					    map.getTile(from)->hasLift || map.getTile(to)->hasLift)
					{
						continue;
					}
					tries++;
					sucker->launched = false;
					sucker->collisionIgnoredTicks = 0;
					sucker->velocity = {0.0f, 0.0f, 0.0f};
					sucker->setBodyState(*state, BodyState::Standing);
					sucker->setMovementState(MovementState::None);
					if (!tryAt(from, to - from))
					{
						continue;
					}
					leaps++;
					high += to.z - from.z > 2;
					const auto start = sucker->position;
					const auto head = sucker->getBrainsuckerAim(*agent);
					sucker->useBrainsucker(*state);
					std::string path;
					for (int t = 0; t < 4 * TICKS_PER_SECOND && !agent->brainSucker; t++)
					{
						sucker->update(*state, 1);
						if (t % 10 == 0)
						{
							path += format(" {{{0:.2f},{1:.2f},{2:.2f}}}", sucker->position.x,
							               sucker->position.y, sucker->position.z);
						}
					}
					if (!agent->brainSucker)
					{
						printf("    missed: from {%.2f,%.2f,%.2f} at {%.2f,%.2f,%.2f}:%s\n", start.x,
						       start.y, start.z, head.x, head.y, head.z, path.substr(0, 600).c_str());
					}
					landed += (bool)agent->brainSucker;
					seen += agent->visibleUnits.count({state.get(), sucker->id}) > 0;
					bool still = (bool)agent->brainSucker;
					for (int t = 0; t < TICKS_PER_SECOND && still; t++)
					{
						sucker->update(*state, 1);
						still = sucker->current_body_state == BodyState::Jumping &&
						        sucker->target_body_state == BodyState::Jumping && !sucker->falling;
					}
					steady += still;
					sucker->missions.clear();
					agent->brainSucker.clear();
				}
				printf("    %d places: leaps from %d, lands %d, seen on the head %d\n", tries, leaps,
				       landed, seen);
				check(leaps > 50 && landed == leaps, "every leap it makes anywhere lands");
				check(errors == 0, "nothing on the way logs an error, which would stop the game");
				check(steady == landed, "it sits still on the head, whichever way it came");
				setLogCallback(oldLog);
				check(seen == landed, "the unit it is on sees it (0x84a55)");
				check(high == 0, "none goes up more than 2 levels");
				printf("    landed on the head %d of 4 times\n", taken);
				// A throw or a launcher's shot whose arc leaves the map: this used to go on forever
				int edges = 0;
				for (int ey = 0; ey < map.size.y; ey++)
				{
					const Vec3<int> e{0, ey, map.size.z - 1};
					if (!map.getTile(e)->ownedObjects.empty())
					{
						continue;
					}
					edges++;
					check(!map.checkThrowTrajectory(agent->tileObject,
					                                Vec3<float>{0.5f, ey + 0.5f, e.z + 0.5f},
					                                {map.size.x - 1, ey, 0}, {-1.0f, 0.0f, 0.0f},
					                                2.0f, 0.0f),
					      "an arc off the side of the map ends without reaching its target");
					break;
				}
				check(edges == 1, "there is an open tile at the edge to throw from");
				// A hop over a gap on its way somewhere, with an enemy waiting to interrupt when it
				// comes down. It used to hop on around the spot, and the turn never ended
				const auto mode = battle->mode;
				battle->mode = Battle::Mode::TurnBased;
				place(*state, *battle, agent, p + Vec3<int>{-2, 2, 0}, {-1, 0});
				place(*state, *battle, sucker, p, {1, 0});
				sucker->missions.clear();
				sucker->falling = sucker->launched = false;
				sucker->velocity = {0.0f, 0.0f, 0.0f};
				sucker->setBodyState(*state, BodyState::Standing);
				sucker->setMovementState(MovementState::Normal);
				sucker->setBodyState(*state, BodyState::Jumping);
				sucker->missions.emplace_back(BattleUnitMission::acquireTU(*sucker));
				sucker->missions.emplace_back(
				    BattleUnitMission::gotoLocation(*sucker, p + Vec3<int>{2, 0, 0}));
				sucker->goalPosition =
				    map.getTile(p + Vec3<int>{1, 0, 0})->getRestingPosition(false);
				sucker->atGoal = false;
				const auto landing = sucker->goalPosition;
				battle->interruptQueue.emplace(agentRef, 0);
				for (int i = 0; i < 2 * (int)TICKS_PER_SECOND; i++)
				{
					sucker->update(*state, 1);
				}
				battle->ticksWithoutAction = 1;
				for (int i = 0; i < (int)TICKS_PER_SECOND && battle->ticksWithoutAction; i++)
				{
					sucker->update(*state, 1);
				}
				printf("    down at {%.3f, %.3f, %.3f}, meant for {%.3f, %.3f, %.3f}\n",
				       sucker->position.x, sucker->position.y, sucker->position.z, landing.x,
				       landing.y, landing.z);
				check(battle->ticksWithoutAction == 1 && sucker->position == landing,
				      "a hop interrupted as it ends: it waits where it came down");
				battle->interruptQueue.clear();
				battle->mode = mode;
				sucker->missions.clear();
				// Coming to at the edge of the map with a unit on top: it looked past the edge for
				// room, which rounded to its own tile and logged an error
				bool edgeFound = false;
				const int errorsBefore = loggedErrors;
				for (int i = 0; i < size.x * size.z && !edgeFound; i++)
				{
					const Vec3<int> e{i % size.x, 0, i / size.x};
					if (!freeTile(*battle, e))
					{
						continue;
					}
					edgeFound = true;
					place(*state, *battle, agent, e, {0, 1});
					place(*state, *battle, sucker, e, {0, 1});
					agent->setBodyState(*state, BodyState::Downed);
					agent->tryToRiseUp(*state);
				}
				check(edgeFound && loggedErrors == errorsBefore,
				      "a unit coming to at the edge of the map looks for room on the map only");
				return true;
			}
		}
	}
	printf("    no open floor here\n");
	return false;
}

// A side remembers where it last saw or heard an enemy (TACP.EXE 0x72818, 0x9e960, 0x9ec00) and
// sends its squads there
// The map of danger per block, the safest block and the way round danger (TACP.EXE 0x9b140, 0x983b0
// and 0x9d250). test_danger_map checks the rules themselves
bool runDanger(sp<GameState> state, sp<Battle> battle, sp<BattleUnit> agent, sp<BattleUnit> alien)
{
	const StateRef<BattleUnit> agentRef{state.get(), agent->id};
	agent->aiList.aiList.clear();
	alien->aiList.aiList.clear();
	auto blockOf = [&](Vec3<int> p) { return battle->getLosBlockID(p.x, p.y, p.z); };
	auto know = [&](bool known)
	{
		battle->knownEnemies.clear();
		battle->visibleEnemies[alien->owner].clear();
		battle->dangerMaps.clear();
		if (known)
		{
			battle->noteEnemy(*state, alien->owner, *agent, 0, true);
		}
		return battle->getDanger(*state, alien->owner);
	};
	const auto type = alien->getType();
	const int count = (int)battle->losBlocks.size();
	std::vector<int> open;
	for (int i = 0; i < count; i++)
	{
		if (battle->blockAvailable[type][i] && freeTile(*battle, battle->blockCenterPos[type][i]))
		{
			open.push_back(i);
		}
	}
	if (open.size() < 6)
	{
		return false;
	}
	place(*state, *battle, agent, battle->blockCenterPos[type][open[0]], {1, 0});
	const auto quiet = know(false);
	check(std::none_of(quiet.begin(), quiet.end(), [](int d) { return d > 0; }),
	      "with no enemy known no block is dangerous");
	check(std::any_of(quiet.begin(), quiet.end(), [](int d) { return d < 0; }),
	      "and those near its own armed units are the opposite");
	const auto danger = know(true);
	check(danger[open[0]] == quiet[open[0]] + ENEMY_DANGER, "the block of an enemy seen now has it all");
	state->gameTime.addTicks(200 * TICKS_MULTIPLIER);
	const auto later = battle->getDanger(*state, alien->owner);
	check(later[open[0]] <= danger[open[0]] &&
	          std::count_if(later.begin(), later.end(), [](int d) { return d > 0; }) >=
	              std::count_if(danger.begin(), danger.end(), [](int d) { return d > 0; }),
	      "it spreads as the sighting gets older");

	// Ways that lead past an enemy: how much danger they cross, straight and going round
	const BattleUnitTileHelper helper{*battle->map, *alien};
	auto crossed = [&](const std::list<Vec3<int>> &path, const std::vector<int> &map)
	{
		int sum = 0;
		for (auto &p : path)
		{
			sum += std::max(0, map[blockOf(p)]);
		}
		return sum;
	};
	int pairs = 0, round = 0, safer = 0, broken = 0, worse = 0;
	bool walked = false;
	for (size_t i = 0; i < open.size() * 40 && round < 25; i++)
	{
		const int a = pickRandom(state->rng, open), b = pickRandom(state->rng, open);
		const auto from = battle->blockCenterPos[type][a], to = battle->blockCenterPos[type][b];
		if (a == b || !freeTile(*battle, from) || !freeTile(*battle, to))
		{
			continue;
		}
		place(*state, *battle, alien, from, {1, 0});
		auto straight = battle->findShortestPath(from, to, helper, false, false, true, 0, true);
		if (straight.empty() || straight.back() != to || straight.size() < 12)
		{
			continue;
		}
		// The enemy stands half way
		const auto middle = *std::next(straight.begin(), straight.size() / 2);
		if (!freeTile(*battle, middle) || blockOf(middle) == a || blockOf(middle) == b)
		{
			continue;
		}
		place(*state, *battle, agent, middle, {1, 0});
		const auto map = know(true);
		straight = battle->findShortestPath(from, to, helper, false, false, true, 0, true);
		auto safe = battle->findSafePath(*state, *alien, from, to, false, false, true);
		pairs++;
		if (safe.empty() || straight.empty() || straight.back() != to)
		{
			continue;
		}
		round++;
		for (auto p = safe.begin(), q = std::next(p); q != safe.end(); ++p, ++q)
		{
			const auto step = *q - *p;
			broken += std::max({std::abs(step.x), std::abs(step.y), std::abs(step.z)}) != 1;
		}
		broken += safe.front() != from || safe.back() != to;
		const int before = crossed(straight, map), after = crossed(safe, map);
		safer += after < before;
		worse += after > before;
		if (after < before && !walked)
		{
			walked = true;
			auto plan = [&](bool avoid)
			{
				alien->missions.clear();
				std::list<StateRef<BattleUnit>> units = {{state.get(), alien->id}};
				battle->groupMove(*state, units, to, 0, false, false, avoid);
				return alien->missions.empty()
				           ? 0
				           : crossed(alien->missions.front()->currentPlannedPath, map);
			};
			const int straightOn = plan(false), avoiding = plan(true);
			printf("    an order crosses danger %d straight, %d keeping clear\n", straightOn,
			       avoiding);
			check(avoiding < straightOn, "a squad told to keep clear of danger does");
			alien->missions.clear();
		}
	}
	printf("    of %d ways past an enemy %d were planned: %d cross less danger, %d more\n", pairs,
	       round, safer, worse);
	check(broken == 0, "every path that keeps clear is whole");
	check(round == 0 || safer > worse, "they cross less danger");

	// The safest block
	const auto map = know(true);
	int least = INT_MAX, wrong = 0, none = 0;
	for (const int b : open)
	{
		least = std::min(least, std::max(0, map[b]));
	}
	std::set<int> chosen;
	for (int i = 0; i < 40; i++)
	{
		const int b = battle->getSafestBlock(*state, *alien);
		none += b == -1;
		wrong += b != -1 && std::max(0, map[b]) != least;
		chosen.insert(b);
	}
	printf("    safest: %d places, %d times none, %d times a more dangerous one\n",
	       (int)chosen.size(), none, wrong);
	check(wrong == 0 && none < 40, "the safest block is one of the least dangerous");
	return round > 0;
}

bool runKnownEnemies(sp<GameState> state, sp<Battle> battle, sp<BattleUnit> agent,
                     sp<BattleUnit> alien)
{
	auto &map = *battle->map;
	const StateRef<BattleUnit> agentRef{state.get(), agent->id};
	agent->aiList.aiList.clear();
	auto blockOf = [&](Vec3<int> p) { return battle->getLosBlockID(p.x, p.y, p.z); };
	auto forget = [&]
	{
		battle->knownEnemies.clear();
		battle->fadingSightings.clear();
		battle->visibleUnits[alien->owner].clear();
		battle->visibleEnemies[alien->owner].clear();
		alien->visibleUnits.clear();
		alien->visibleEnemies.clear();
	};
	auto known = [&] { return battle->knownEnemies[alien->owner].count(agentRef) > 0; };
	// Two tiles near each other in linked blocks, and one that is near but not linked
	const Vec3<int> none{-1, -1, -1};
	Vec3<int> from = none, linked = none, apart = none;
	std::vector<Vec3<int>> tiles;
	for (int z = 0; z < map.size.z; z++)
	{
		for (int y = 3; y < map.size.y - 3; y++)
		{
			for (int x = 3; x < map.size.x - 3; x++)
			{
				if (freeTile(*battle, {x, y, z}) &&
				    battle->blockAvailable[alien->getType()][blockOf({x, y, z})])
				{
					tiles.push_back({x, y, z});
				}
			}
		}
	}
	auto near = [](Vec3<int> a, Vec3<int> b)
	{
		const auto d = a - b;
		return d.x * d.x + d.y * d.y + d.z * d.z < 100;
	};
	for (size_t i = 0; i < tiles.size() && (linked == none || apart == none); i += 7)
	{
		from = tiles[i];
		linked = apart = none;
		for (auto &t : tiles)
		{
			if (t == from || !near(t, from) || blockOf(t) == blockOf(from))
			{
				continue;
			}
			(battle->isBlockInEarshot(blockOf(from), blockOf(t)) ? linked : apart) = t;
		}
	}
	if (linked == none || apart == none)
	{
		return false;
	}
	auto noise = [&](Vec3<int> listener, int speed)
	{
		place(*state, *battle, agent, from, {1, 0});
		place(*state, *battle, alien, listener, {1, 0});
		forget();
		agent->makeNoise(*state, speed);
		return known();
	};
	check(noise(linked, 0), "aliens hear a shot fired in a linked block");
	check(battle->knownEnemies[alien->owner][agentRef].block == blockOf(from),
	      "and know the block it came from");
	check(!noise(apart, 0), "but not one in a block with no link");

	// Asked to kneel to let somebody pass, without the time units for it
	place(*state, *battle, agent, from, {1, 0});
	const auto mode = battle->mode;
	const auto timeUnits = agent->agent->modified_stats.time_units;
	battle->mode = Battle::Mode::TurnBased;
	agent->agent->modified_stats.time_units = 0;
	agent->missions.clear();
	agent->giveWayRequestData = {{0, 0}};
	agent->updateGiveWay(*state);
	check(agent->missions.empty() && agent->giveWayRequestData.empty(),
	      "a unit that can't afford to kneel for another stays where it is");
	battle->mode = mode;
	agent->agent->modified_stats.time_units = timeUnits;
	// A jump that goes nowhere
	agent->missions.clear();
	agent->resetGoal();
	agent->launched = false;
	unsigned int moveTicks = 100000;
	bool wasUsingLift = false;
	agent->updateMovementJumping(*state, moveTicks, wasUsingLift);
	check(agent->position.x == agent->position.x && (Vec3<int>)agent->position == from,
	      "a jump on the spot doesn't lose the unit's position");
	place(*state, *battle, agent, from, {1, 0});

	// A blast: it's the thrower they learn of, and they take it to be where the blast is
	auto blast = [&](Vec3<int> listener, const char *type, bool timed)
	{
		place(*state, *battle, alien, listener, {1, 0});
		forget();
		battle->addExplosion(*state, from, nullptr, {state.get(), type}, 0, 7, agent->owner,
		                     {state.get(), agent->id}, timed);
		battle->explosions.clear();
		return known();
	};
	place(*state, *battle, agent, apart, {1, 0});
	check(blast(linked, "DAMAGETYPE_EXPLOSIVE", false), "aliens hear a blast in a linked block");
	check(battle->knownEnemies[alien->owner][agentRef].block == blockOf(from),
	      "and look for the thrower where it went off");
	check(blast(linked, "DAMAGETYPE_STUN_GAS", true), "a gas grenade on a timer is heard");
	check(!blast(linked, "DAMAGETYPE_STUN_GAS", false), "but not one that goes off on impact");
	place(*state, *battle, alien, linked, {1, 0});
	// It may have seen the agent as it was put there
	forget();
	agent->makeBlastNoise(*state, from, 56, 7);
	check(known() && state->gameTime.getTicks() -
	                         battle->knownEnemies[alien->owner][agentRef].ticks ==
	                     (uint64_t)blastSightingAge(56, 7) * TICKS_MULTIPLIER,
	      "the thrower may be as far off as the blast reaches");
	place(*state, *battle, agent, from, {1, 0});

	// What the side's tactical AI does with it
	TacticalAIVanilla ai;
	// Pace and behaviour go with the way it takes
	int careful = 0, bold = 0, mixed = 0;
	const bool canRun = alien->agent->isMovementStateAllowed(MovementState::Running);
	noise(linked, 0);
	for (int i = 0; i < 400; i++)
	{
		ai.pursuits.clear();
		auto order = std::get<1>(ai.getPatrolMovement(*state, *alien));
		if (order->targetLocation != battle->blockCenterPos[alien->getType()][blockOf(from)])
		{
			continue;
		}
		const bool runs = order->movementMode == MovementMode::Running;
		const bool charges = alien->behavior_mode == BattleUnit::BehaviorMode::Aggressive;
		careful += order->avoidDanger && !runs && !charges;
		bold += !order->avoidDanger && runs == canRun && charges;
		mixed += order->avoidDanger == charges || (order->avoidDanger && runs);
	}
	printf("    after a noise %d careful and %d bold orders, %d mixed up\n", careful, bold, mixed);
	check(mixed == 0 && careful > 100 && careful < 180 && bold > 190,
	      "careful squads walk and bold ones run at the enemy, 37 to 63");
	// The fire mode follows from the behaviour when the unit next thinks
	auto fireMode = [&](BattleUnit::BehaviorMode behaviour)
	{
		alien->setBehaviorMode(behaviour);
		UnitAIVanilla unitAI;
		unitAI.think(*state, *alien, false);
		return alien->fire_aiming_mode;
	};
	check(fireMode(BattleUnit::BehaviorMode::Aggressive) == WeaponAimingMode::Aimed &&
	          fireMode(BattleUnit::BehaviorMode::Normal) == WeaponAimingMode::Snap,
	      "bold squads fire aimed shots, others snap shots");
	alien->missions.clear();
	auto goes = [&](int block)
	{
		int count = 0;
		for (int i = 0; i < 400; i++)
		{
			ai.pursuits.clear();
			auto movement = std::get<1>(ai.getPatrolMovement(*state, *alien));
			count += movement->targetLocation == battle->blockCenterPos[alien->getType()][block];
		}
		return count;
	};
	noise(linked, 0);
	const int sent = goes(blockOf(from));
	forget();
	const int unsent = goes(blockOf(from));
	printf("    sent there %d of 400 times, %d without having heard it\n", sent, unsent);
	check(sent >= 360 && sent < 400, "an alien squad goes to where it heard it, 95 times in 100");
	check(unsent < 80, "and otherwise anywhere");

	auto remembered = [&](int speed)
	{
		noise(linked, speed);
		unsigned t = 0;
		while (t < 60 * TICKS_PER_SECOND && battle->getKnownEnemyBlock(*state, *alien) != -1)
		{
			state->gameTime.addTicks(TICKS_MULTIPLIER);
			t += TICKS_MULTIPLIER;
		}
		return t / TICKS_MULTIPLIER;
	};
	check(remembered(0) == 834 && remembered(10) == 250,
	      "it's remembered for 23 seconds, or 7 when it ran");
	// Seen, it's the place it was seen last
	noise(linked, 0);
	forget();
	for (auto &t : tiles)
	{
		place(*state, *battle, agent, t, {-1, 0});
		alien->refreshUnitVision(*state);
		if (alien->visibleUnits.count(agentRef) > 0)
		{
			check(known() && battle->knownEnemies[alien->owner][agentRef].block == blockOf(t),
			      "a side knows the block it saw an enemy in");
			break;
		}
	}
	forget();
	return true;
}

// The original's squad formations (TACP.EXE 0x9c600): in single file each goes after the one ahead
bool runFormations(sp<GameState> state, sp<Battle> battle, sp<BattleUnit> agent,
                   std::vector<sp<BattleUnit>> squad)
{
	takeOff(agent);
	const auto type = squad[0]->getType();
	std::vector<Vec3<int>> open;
	for (size_t i = 0; i < battle->losBlocks.size(); i++)
	{
		const auto p = battle->blockCenterPos[type][i];
		if (battle->blockAvailable[type][i] && freeTile(*battle, p))
		{
			open.push_back(p);
		}
	}
	std::list<StateRef<BattleUnit>> units;
	for (auto &u : squad)
	{
		u->aiList.aiList.clear();
		u->setMovementMode(MovementMode::Walking);
		units.emplace_back(state.get(), u->id);
	}
	// A place with room for the squad, and a way of some length to another one
	std::vector<Vec3<int>> starts;
	Vec3<int> goal;
	size_t length = 0;
	const BattleUnitTileHelper helper{*battle->map, *squad[0]};
	int searches = 0;
	for (int tries = 0; tries < 4000 && searches < 30 && !length && open.size() > 1; tries++)
	{
		const auto a = pickRandom(state->rng, open);
		goal = pickRandom(state->rng, open);
		starts.clear();
		// Near enough for a quick search
		const auto apart = glm::abs(goal - a);
		if (std::max(apart.x, apart.y) < 12 || std::max(apart.x, apart.y) > 30 || apart.z > 1)
		{
			continue;
		}
		for (int x = -2; x <= 2; x++)
		{
			for (int y = -2; y <= 2; y++)
			{
				const Vec3<int> p = a + Vec3<int>{x, y, 0};
				if (starts.size() == squad.size() || !freeTile(*battle, p))
				{
					continue;
				}
				const auto way = battle->map->findShortestPath(a, p, 200, helper);
				if (p == a || (!way.empty() && way.back() == p && way.size() < 6))
				{
					starts.push_back(p);
				}
			}
		}
		if (starts.size() < squad.size())
		{
			continue;
		}
		searches++;
		const auto way = battle->map->findShortestPath(a, goal, 5000, helper);
		if (!way.empty() && way.back() == goal && way.size() > 14)
		{
			length = way.size();
		}
	}
	if (!length)
	{
		return false;
	}
	auto line = [&]()
	{
		for (size_t i = 0; i < squad.size(); i++)
		{
			place(*state, *battle, squad[i], starts[i], {1, 0});
		}
	};
	auto walk = [&](int seconds)
	{
		int steps = 0;
		while (steps < seconds * 8 && std::any_of(squad.begin(), squad.end(),
		                                          [](auto &u) { return !u->missions.empty(); }))
		{
			state->update(TICKS_PER_SECOND / 8);
			steps++;
		}
		return steps / 8;
	};
	const auto far = [](Vec3<int> a, Vec3<int> b)
	{ return std::max({std::abs(a.x - b.x), std::abs(a.y - b.y), std::abs(a.z - b.z)}); };

	line();
	battle->squadMove(*state, units, goal, SquadFormation::File, false);
	std::map<UString, sp<BattleUnit>> ahead;
	int leaders = 0;
	for (auto &u : squad)
	{
		const auto &m = u->missions.empty() ? nullptr : u->missions.back().get();
		if (m && m->followed)
		{
			ahead[u->id] = m->followed.getSp();
		}
		leaders += m && !m->followed;
	}
	check(leaders == 1 && ahead.size() + 1 == squad.size(), "one leads and each other one follows");
	const int took = walk(120);
	bool stopped = true, arrived = false, close = true;
	for (auto &u : squad)
	{
		stopped = stopped && u->missions.empty();
		auto it = ahead.find(u->id);
		if (it == ahead.end())
		{
			arrived = (Vec3<int>)u->position == goal;
		}
		else
		{
			close = close && far(u->position, it->second->position) <= 3;
		}
	}
	printf("    %d in single file over %d tiles: %d seconds\n", (int)squad.size(), (int)length, took);
	check(arrived, "the one in front gets there");
	check(stopped, "and the others stop when it has");
	check(close, "each close to the one ahead of it");

	// The one ahead goes down on the way
	if (squad.size() > 2)
	{
		line();
		battle->squadMove(*state, units, goal, SquadFormation::File, false);
		sp<BattleUnit> leader;
		for (auto &u : squad)
		{
			if (!u->missions.empty() && !u->missions.back()->followed)
			{
				leader = u;
			}
		}
		state->update(TICKS_PER_SECOND);
		if (leader)
		{
			takeOff(leader);
			leader->missions.clear();
		}
		walk(120);
		check(std::all_of(squad.begin(), squad.end(), [](auto &u) { return u->missions.empty(); }),
		      "with its leader gone the file doesn't wait for good");
		if (leader)
		{
			squad.erase(std::find(squad.begin(), squad.end(), leader));
			units.remove(StateRef<BattleUnit>(state.get(), leader->id));
		}
	}

	for (const auto formation : {SquadFormation::Surround, SquadFormation::Spread})
	{
		line();
		battle->squadMove(*state, units, goal, formation, false);
		std::set<std::tuple<int, int, int>> targets;
		bool near = true;
		for (auto &u : squad)
		{
			if (!u->missions.empty())
			{
				const auto to = u->missions.back()->targetLocation;
				targets.insert({to.x, to.y, to.z});
				near = near && std::abs(to.x - goal.x) <= 4 && std::abs(to.y - goal.y) <= 4;
			}
		}
		check(targets.size() == squad.size() && near,
		      formation == SquadFormation::Surround ? "surrounding a place each has its own tile"
		                                            : "and spreading out too");
		walk(120);
		check(std::all_of(squad.begin(), squad.end(), [](auto &u) { return u->missions.empty(); }),
		      "and they all finish");
	}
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
	std::vector<sp<BattleUnit>> squad;
	for (auto &u : battle->units)
	{
		auto &unit = u.second;
		if (scenario == 16 && squad.size() < 5 && unit->owner == state->getAliens() &&
		    !unit->isLarge() && !unit->canFly() && unit->canMove() && unit->isConscious() &&
		    (squad.empty() || unit->agent->type == squad[0]->agent->type))
		{
			squad.push_back(unit);
			alien = squad[0];
			continue;
		}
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
	if (scenario == 8)
	{
		return runPsi(state, battle, agent, alien);
	}
	if (scenario == 9)
	{
		return runHazards(state, battle, agent, alien);
	}
	if (scenario == 10)
	{
		return runMindControl(state, battle, agent, alien);
	}
	if (scenario == 11)
	{
		return runBrainsucker(state, battle, agent, alien);
	}
	if (scenario == 12)
	{
		return runSightings(state, battle, agent, alien);
	}
	if (scenario == 14)
	{
		return runOwnReactions(state, battle, agent, alien);
	}
	if (scenario == 15)
	{
		return runDanger(state, battle, agent, alien);
	}
	if (scenario == 16)
	{
		return squad.size() > 2 && runFormations(state, battle, agent, squad);
	}
	if (scenario == 13)
	{
		return runKnownEnemies(state, battle, agent, alien);
	}
	if (scenario == 6)
	{
		return runTurnBased(state, battle, agent, alien);
	}
	if (scenario == 7)
	{
		return runFaceThreat(state, battle, agent, alien);
	}
	if (scenario == 5)
	{
		return runLineOfFire(state, battle, agent, alien);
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
// The computer's psi attacks (TACP.EXE 0x91c90, 0x91ed0): an alien given a Mind Bender picks
// the best of control, stun and panic on an agent its side sees, and keeps it up
bool runPsi(sp<GameState> state, sp<Battle> battle, sp<BattleUnit> agent, sp<BattleUnit> alien)
{
	// The type multipliers, from the original's tables of 50s
	check(UnitAIPsi::typeScore(1000, PsiStatus::Control, 1, 5, 5) == 2222 &&
	          UnitAIPsi::typeScore(1000, PsiStatus::Stun, 1, 5, 5) == 1111 &&
	          UnitAIPsi::typeScore(1000, PsiStatus::Panic, 1, 5, 5) == 222,
	      "one weapon in hand: control x 4T/(T+400), stun x 2S/(S+200), panic x 100/(S+200)");
	check(UnitAIPsi::typeScore(1000, PsiStatus::Control, 0, 5, 5) == 0 &&
	          UnitAIPsi::typeScore(1000, PsiStatus::Stun, 0, 5, 5) == 0 &&
	          UnitAIPsi::typeScore(1000, PsiStatus::Panic, 0, 5, 5) == 500,
	      "an unarmed target is only worth panicking");
	check(UnitAIPsi::typeScore(1000, PsiStatus::Stun, 2, 6, 5) == 1500,
	      "six armour slots (armour kind 2) for a large alien");

	StateRef<AEquipmentType> benderType;
	for (auto &t : state->agent_equipment)
	{
		if (t.second->type == AEquipmentType::Type::MindBender)
		{
			benderType = {state.get(), t.first};
			break;
		}
	}
	if (!benderType)
	{
		check(false, "the game has a Mind Bender");
		return true;
	}

	// Face to face four tiles apart in the open
	auto &map = *battle->map;
	const Vec2<int> dirs[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
	bool placed = false;
	for (int z = 0; z < map.size.z && !placed; z++)
	{
		for (int y = 0; y < map.size.y && !placed; y++)
		{
			for (int x = 0; x < map.size.x && !placed; x++)
			{
				Vec3<int> p{x, y, z};
				for (auto d : dirs)
				{
					Vec3<int> q = p + Vec3<int>{d.x * 4, d.y * 4, 0};
					if (!freeTile(*battle, p) || !freeTile(*battle, q))
					{
						continue;
					}
					place(*state, *battle, agent, p, d);
					place(*state, *battle, alien, q, {-d.x, -d.y});
					if (sees(*state, *alien, agent) && sees(*state, *agent, alien))
					{
						placed = true;
						break;
					}
				}
			}
		}
	}
	if (!placed)
	{
		printf("    no open line here\n");
		return false;
	}

	check(!UnitAIPsi::runsFor(*state, *agent), "it never runs for the player's units");
	check(!UnitAIPsi::heldBender(*alien), "the alien holds no Mind Bender yet");
	if (auto held = alien->agent->getFirstItemInSlot(EquipmentSlotType::RightHand))
	{
		alien->agent->removeEquipment(*state, held);
	}
	auto bender =
	    alien->agent->addEquipmentByType(*state, benderType, EquipmentSlotType::RightHand, true);
	if (!bender)
	{
		check(false, "the alien takes a Mind Bender in its right hand");
		return true;
	}
	alien->agent->modified_stats.psi_attack = 100;
	alien->agent->modified_stats.psi_energy = 100;
	alien->agent->current_stats.psi_energy = 100;
	agent->agent->modified_stats.psi_defence = 10;
	agent->aiList.aiList.clear();

	// Let the sides see each other; the routine runs as time passes
	int weapons = UnitAIPsi::heldWeapons(*agent);
	printf("    the agent holds %d weapon(s); control %d, stun %d, panic %d\n", weapons,
	       UnitAIPsi::score(*state, *alien, *agent, PsiStatus::Control, benderType),
	       UnitAIPsi::score(*state, *alien, *agent, PsiStatus::Stun, benderType),
	       UnitAIPsi::score(*state, *alien, *agent, PsiStatus::Panic, benderType));
	battle->mode = Battle::Mode::TurnBased;
	battle->currentActiveOrganisation = state->getPlayer();
	battle->updateVision(*state);
	for (int i = 0; i < 20; i++)
	{
		state->update(TICKS_MULTIPLIER);
	}
	check(battle->visibleUnits[alien->owner].count({state.get(), agent->id}) > 0,
	      "the aliens see the agent");
	check(alien->agent->modified_stats.psi_energy == 100 &&
	          alien->psiStatus == PsiStatus::NotEngaged,
	      "on the player's turn the alien makes no psi attack");

	StateRef<BattleUnit> target;
	PsiStatus status;
	bool chose = UnitAIPsi::choose(*state, *alien, target, status);
	PsiStatus expected = weapons > 0 ? PsiStatus::Control : PsiStatus::Panic;
	check(chose && target == StateRef<BattleUnit>(state.get(), agent->id) && status == expected,
	      weapons > 0 ? "it chooses to control an armed agent"
	                  : "it chooses to panic an "
	                    "unarmed agent");

	battle->mode = Battle::Mode::RealTime;
	state->update(TICKS_MULTIPLIER);
	int spent = 100 - alien->agent->modified_stats.psi_energy;
	printf("    the alien spent %d psi energy; status %d\n", spent, (int)alien->psiStatus);
	check(spent == (expected == PsiStatus::Control ? 32 : 10),
	      "in real time it makes that attack at once, paying its initiation cost");
	if (alien->psiStatus == expected)
	{
		int energy = alien->agent->modified_stats.psi_energy;
		for (int i = 0; i < 18; i++)
		{
			state->update(TICKS_MULTIPLIER);
		}
		check(alien->psiStatus == expected && alien->psiTarget == target &&
		          alien->agent->modified_stats.psi_energy >= energy - 5,
		      "it keeps up the attack it is making rather than starting another");
		if (expected == PsiStatus::Control)
		{
			check(agent->owner == alien->owner, "the agent is under the aliens' control");
			// 0x922bf: the agent is now of the aliens' side, so stun and panic on it give 0
			check(UnitAIPsi::candidate(*state, *alien, *agent) &&
			          UnitAIPsi::score(*state, *alien, *agent, PsiStatus::Control, benderType) >
			              0 &&
			          UnitAIPsi::score(*state, *alien, *agent, PsiStatus::Stun, benderType) == 0 &&
			          UnitAIPsi::score(*state, *alien, *agent, PsiStatus::Panic, benderType) == 0,
			      "on the unit it controls only keeping up the control scores");
		}
	}
	else
	{
		printf("    the attack failed its roll\n");
	}
	return true;
}

// Taking control of the last enemy ends the battle (#1736). The original's side change
// (TACP.EXE 0x6c2c0) decides the outcome again at once, and once the battle is decided a
// control that runs out isn't given back (0x880a0)
bool runMindControl(sp<GameState> state, sp<Battle> battle, sp<BattleUnit> agent,
                    sp<BattleUnit> alien)
{
	StateRef<AEquipmentType> benderType;
	for (auto &t : state->agent_equipment)
	{
		if (t.second->type == AEquipmentType::Type::MindBender)
		{
			benderType = {state.get(), t.first};
			break;
		}
	}
	if (!benderType)
	{
		check(false, "the game has a Mind Bender");
		return true;
	}
	// Face to face four tiles apart in the open, the agent holding a Mind Bender
	auto &map = *battle->map;
	const Vec2<int> dirs[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
	bool placed = false;
	for (int z = 0; z < map.size.z && !placed; z++)
	{
		for (int y = 0; y < map.size.y && !placed; y++)
		{
			for (int x = 0; x < map.size.x && !placed; x++)
			{
				Vec3<int> p{x, y, z};
				for (auto d : dirs)
				{
					Vec3<int> q = p + Vec3<int>{d.x * 4, d.y * 4, 0};
					if (!freeTile(*battle, p) || !freeTile(*battle, q))
					{
						continue;
					}
					place(*state, *battle, agent, p, d);
					place(*state, *battle, alien, q, {-d.x, -d.y});
					if (sees(*state, *alien, agent) && sees(*state, *agent, alien))
					{
						placed = true;
						break;
					}
				}
			}
		}
	}
	if (!placed)
	{
		printf("    no open line here\n");
		return false;
	}
	if (auto held = agent->agent->getFirstItemInSlot(EquipmentSlotType::RightHand))
	{
		agent->agent->removeEquipment(*state, held);
	}
	if (!agent->agent->addEquipmentByType(*state, benderType, EquipmentSlotType::RightHand, true))
	{
		check(false, "the agent takes a Mind Bender in its right hand");
		return true;
	}

	StateRef<BattleUnit> alienRef{state.get(), alien->id};
	battle->checkMissionEnd(*state, false, true);
	check(battle->missionEndTimer == 0, "with a hostile alien up, the battle goes on");

	agent->agent->modified_stats.psi_attack = 100;
	alien->agent->modified_stats.psi_defence = 1;
	bool controlled = false;
	for (int i = 0; i < 20 && !controlled; i++)
	{
		agent->agent->modified_stats.psi_energy = 100;
		controlled = agent->startAttackPsi(*state, alienRef, PsiStatus::Control, benderType);
	}
	if (!controlled)
	{
		check(false, "the agent takes control of the alien");
		return true;
	}
	check(alien->owner == state->getPlayer(), "the alien is under the player's control");
	check(battle->visibleEnemies[state->getPlayer()].count(alienRef) == 0 &&
	          battle->knownEnemies[state->getPlayer()].count(alienRef) == 0 &&
	          agent->visibleEnemies.count(alienRef) == 0,
	      "its new side no longer has it as an enemy, so it doesn't attack itself");
	check(battle->missionEndTimer > 0 && battle->playerWon,
	      "with the last enemy controlled, the player has won at once");

	// The control runs out after the battle is decided: the alien stays the player's
	agent->stopAttackPsi(*state);
	check(alien->owner == state->getPlayer() && battle->missionEndTimer > 0,
	      "once decided, the alien stays under control and the battle still ends");

	// The countdown (TACP.EXE 0x11cd0): 50 of the original's ticks with no shots or explosions
	agent->aiList.aiList.clear();
	unsigned ticks = 0;
	while (battle->missionEndTimer <= Battle::TICKS_END_MISSION && ticks < 2000)
	{
		state->update(1);
		ticks++;
	}
	printf("    the battle ended after %u ticks\n", ticks);
	check(battle->missionEndTimer > Battle::TICKS_END_MISSION && battle->playerWon &&
	          ticks >= Battle::TICKS_END_MISSION - 1 && ticks <= Battle::TICKS_END_MISSION + 1,
	      "it ends 50 of the original's ticks after it was decided, a victory");

	// If an enemy is up again when the countdown runs out, the battle goes on
	battle->missionEndTimer = 0;
	battle->checkMissionEnd(*state, false, true);
	setOwner(*battle, alien, state->getAliens());
	ticks = 0;
	while (battle->missionEndTimer > 0 && ticks < 2000)
	{
		state->update(1);
		ticks++;
	}
	check(battle->missionEndTimer == 0 && ticks >= Battle::TICKS_END_MISSION - 1 &&
	          ticks <= Battle::TICKS_END_MISSION + 1,
	      "with a hostile up again when the countdown runs out, the battle goes on");
	setOwner(*battle, alien, state->getPlayer());
	check(battle->getOutcome(*state) == 1, "with the alien the player's again, the player wins");
	setOwner(*battle, alien, state->getAliens());
	check(battle->getOutcome(*state) == 0, "with the alien hostile and up, the battle goes on");

	// Before the battle is decided, ending the control gives the alien back and the battle
	// goes on
	battle->missionEndTimer = 0;
	controlled = false;
	// The agent has been ducking behind cover; the original needs a sight line from its eyes
	agent->current_body_state = BodyState::Standing;
	for (int i = 0; i < 20 && !controlled; i++)
	{
		agent->agent->modified_stats.psi_energy = 100;
		controlled = agent->startAttackPsi(*state, alienRef, PsiStatus::Control, benderType);
	}
	battle->missionEndTimer = 0;
	agent->stopAttackPsi(*state);
	check(controlled && alien->owner == state->getAliens() && battle->missionEndTimer == 0,
	      "a control that ends earlier gives the alien back, and the battle goes on");

	// A turn ending in the middle of a throw puts a wait in front of it. Calling both off used to
	// leave the unit in the throwing stance, with an error for each step it then tried
	// Left kneeling by an earlier scenario, it would kneel again once it stood
	agent->setKneelingMode(KneelingMode::None);
	agent->setMovementMode(MovementMode::Walking);
	for (bool moving : {false, true})
	{
		agent->cancelMissions(*state, true);
		agent->missions.clear();
		agent->resetGoal();
		agent->setBodyState(*state, BodyState::Throwing);
		agent->missions.emplace_back(BattleUnitMission::acquireTU(*agent));
		agent->atGoal = !moving;
		const int errorsBefore = loggedErrors;
		agent->cancelMissions(*state);
		for (int i = 0; i < 2 * (int)TICKS_PER_SECOND; i++)
		{
			agent->update(*state, 1);
		}
		check(agent->current_body_state == BodyState::Standing && loggedErrors == errorsBefore,
		      moving ? "a throw called off on the way somewhere: it stands up and goes on"
		             : "a throw called off: the unit stands up again");
	}
	return true;
}

// A whole UFO battle left to the AI, every unit on the map, watched for oddities: units turning
// or changing stance back and forth, stepping back and forth between two tiles, and computer
// turns that never end. Run by hand: SOAK=rt or SOAK=tb, SOAK_SECONDS (game seconds, or turns
// in turn-based play), SOAK_BEHAVIOR=0/1/2 for the agents, SOAK_SEED, UFO_TYPE
struct SoakUnit
{
	UString name;
	bool player = false;
	Vec2<int> facing, prevFacing;
	uint64_t facingAt = 0;
	BodyState body = BodyState::Standing, prevBody = BodyState::Standing;
	uint64_t bodyAt = 0;
	Vec3<int> pos, prevPos;
	uint64_t posAt = 0;
	int idleTurns = 0, idleTurnBacks = 0, rounds = 0;
	AEquipment *held[2] = {nullptr, nullptr};
	int heldAmmo[2] = {0, 0};
	// Steps of the run in which it saw an enemy, and was attacking
	int seeing = 0, attacking = 0;
	int turns = 0, turnBacks = 0, bodyChanges = 0, bodyBacks = 0, steps = 0, stepBacks = 0,
	    shots = 0;
	bool firing = false, died = false;
};

void soakWatch(GameState &state, Battle &battle, std::map<UString, SoakUnit> &watch)
{
	auto now = state.gameTime.getTicks();
	const uint64_t soon = 2 * TICKS_PER_SECOND;
	for (auto &e : battle.units)
	{
		auto &u = *e.second;
		auto it = watch.find(e.first);
		if (it == watch.end())
		{
			continue;
		}
		auto &w = it->second;
		// Rounds fired: the ammunition of a weapon it keeps in a hand going down. Not projectiles,
		// as a brainsucker launcher throws its brainsucker as an item
		int hand = 0;
		for (auto slot : {EquipmentSlotType::RightHand, EquipmentSlotType::LeftHand})
		{
			auto item = u.agent->getFirstItemInSlot(slot);
			if (item && item.get() == w.held[hand] && item->ammo < w.heldAmmo[hand])
			{
				w.rounds += w.heldAmmo[hand] - item->ammo;
			}
			w.held[hand] = item.get();
			w.heldAmmo[hand] = item ? item->ammo : 0;
			hand++;
		}
		if (w.died || u.retreated)
		{
			continue;
		}
		if (!u.isConscious())
		{
			w.died = true;
			continue;
		}
		if (u.facing != w.facing)
		{
			w.turns++;
			bool back = u.facing == w.prevFacing && now - w.facingAt < soon;
			if (back)
			{
				w.turnBacks++;
			}
			if (!u.isMoving() && (Vec3<int>)u.position == w.pos)
			{
				w.idleTurns++;
				w.idleTurnBacks += back ? 1 : 0;
			}
			w.prevFacing = w.facing;
			w.facing = u.facing;
			w.facingAt = now;
		}
		if (u.current_body_state != w.body &&
		    u.current_body_state == u.target_body_state)
		{
			w.bodyChanges++;
			if (u.current_body_state == w.prevBody && now - w.bodyAt < soon)
			{
				w.bodyBacks++;
			}
			w.prevBody = w.body;
			w.body = u.current_body_state;
			w.bodyAt = now;
		}
		Vec3<int> pos = u.position;
		if (pos != w.pos)
		{
			w.steps++;
			if (pos == w.prevPos && now - w.posAt < 2 * soon)
			{
				w.stepBacks++;
			}
			w.prevPos = w.pos;
			w.pos = pos;
			w.posAt = now;
		}
		bool firing = u.isAttacking();
		w.seeing += u.visibleEnemies.empty() ? 0 : 1;
		w.attacking += firing ? 1 : 0;
		if (firing && !w.firing)
		{
			w.shots++;
		}
		w.firing = firing;
		const char *trace = getenv("SOAK_TRACE");
		if (trace && (e.first == trace || u.agent->type->id == trace))
		{
			UnitAIBehavior *ai = nullptr;
			for (auto &a : u.aiList.aiList)
			{
				if (a->type == UnitAI::Type::Behavior)
				{
					ai = (UnitAIBehavior *)a.get();
				}
			}
			printf("    %.1fs at %d,%d,%d facing %d,%d body %s target %s missions %d firing %d "
			       "sees %d cover %d peek %d spot %d,%d,%d set %d hold %d modes %d/%d prone ok "
			       "%d kneel ok %d TU %d\n",
			       (double)now / TICKS_PER_SECOND, pos.x, pos.y, pos.z, u.facing.x, u.facing.y,
			       stanceName(u.current_body_state),
			       ai && ai->currentTarget ? ai->currentTarget.id.c_str() : "-",
			       (int)u.missions.size(), (int)firing, (int)u.visibleEnemies.size(),
			       ai ? (int)ai->coverState : -1, ai ? (int)ai->peekState : -1, u.aiSpot.x,
			       u.aiSpot.y, u.aiSpot.z, (int)u.aiSpotSet, ai ? ai->spotPasses : -1,
			       (int)u.movement_mode, (int)u.kneeling_mode,
			       (int)u.agent->isBodyStateAllowed(BodyState::Prone),
			       (int)u.agent->isBodyStateAllowed(BodyState::Kneeling),
			       u.agent->modified_stats.time_units);
			if (u.targetUnit)
			{
				auto tu = u.targetUnit.getSp();
				auto right = u.agent->getFirstItemInSlot(EquipmentSlotType::RightHand);
				printf("      %s attacking %s: can attack %d, line %d, right %s can fire %d, cover "
				       "%d, move %d, hand %d->%d, ready %d, fire ticks %u, anim %u, may fire "
				       "moving %d\n",
				       e.first.c_str(), u.targetUnit.id.c_str(), (int)u.canAttackUnit(state, tu),
				       (int)u.hasLineToUnit(tu), right ? right->type->id.c_str() : "-",
				       right ? (int)right->canFire(state, tu->position) : -1,
				       UnitAIBehavior::coverHeight(u), (int)u.current_movement_state,
				       (int)u.current_hand_state, (int)u.target_hand_state,
				       right ? (int)right->readyToFire : -1,
				       right ? right->weapon_fire_ticks_remaining : 0,
				       u.firing_animation_ticks_remaining,
				       (int)u.agent->isFireDuringMovementStateAllowed(u.current_movement_state));
			}
		}
	}
}

bool soakSideUp(Battle &battle, StateRef<Organisation> org)
{
	for (auto &e : battle.units)
	{
		if (e.second->owner == org && e.second->isConscious() && !e.second->retreated)
		{
			return true;
		}
	}
	return false;
}

bool runSoak(const UString &typeId, bool turnBased)
{
	auto state = loadState();
	if (!state)
	{
		check(false, "loaded the game");
		return true;
	}
	if (getenv("SOAK_SEED"))
	{
		state->rng.seed(strtoull(getenv("SOAK_SEED"), nullptr, 10));
	}
	StateRef<VehicleType> type{state.get(), typeId};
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
	int civilians = 0, expected = 0;
	if (const char *where = getenv("SOAK_BUILDING"))
	{
		StateRef<Building> building{state.get(), where};
		int units = (int)playerAgents.size();
		if (building->owner == state->getAliens())
		{
			for (auto &a : building->preset_crew)
			{
				units += a.second;
			}
			expected = building->getGreyCount(*state, units) > 0 ? 1 : 0;
		}
		else
		{
			const int crew = 8;
			building->current_crew.clear();
			building->current_crew[{state.get(), "AGENTTYPE_ANTHROPOD"}] = crew;
			units += crew;
			expected = building->getCivilianCount(*state, units);
		}
		// After the aliens in it: against its owner it would be a raid, without civilians
		Battle::beginBattle(*state, false, state->getAliens(), playerAgents, nullptr, nullptr,
		                    nullptr, playerCraft, building);
		printf("building %s (%s)\n", building->name.c_str(), building->function.id.c_str());
	}
	else
	{
		Battle::beginBattle(*state, false, state->getAliens(), playerAgents, nullptr, playerCraft,
		                    ufoRef);
	}
	if (!state->current_battle)
	{
		check(!getenv("SOAK_BUILDING"), "there is a battle in the building");
		return false;
	}
	auto battle = state->current_battle;
	battle->setMode(turnBased ? Battle::Mode::TurnBased : Battle::Mode::RealTime);
	Battle::enterBattle(*state);
	auto behaviour = getenv("SOAK_BEHAVIOR") ? atoi(getenv("SOAK_BEHAVIOR")) : 1;
	std::map<UString, SoakUnit> watch;
	int players = 0, aliens = 0;
	for (auto &e : battle->units)
	{
		auto &u = *e.second;
		SoakUnit w;
		w.name = u.agent->type->id;
		w.player = u.owner == state->getPlayer();
		w.facing = w.prevFacing = u.facing;
		w.body = w.prevBody = u.current_body_state;
		w.pos = w.prevPos = u.position;
		if (getenv("SOAK_KIT") && !w.player)
		{
			printf("    %s %s carries:", e.first.c_str(), w.name.c_str());
			for (auto &item : u.agent->equipment)
			{
				printf(" %s(%d, ammo %d%s)", item->type->id.c_str(), (int)item->equippedSlotType,
				       item->ammo, item->payloadType ? " loaded" : "");
			}
			printf("\n");
		}
		// To compare with OpenApoc's own AI alone
		if (getenv("SOAK_NO_BEHAVIOR"))
		{
			auto &l = u.aiList.aiList;
			l.erase(std::remove_if(l.begin(), l.end(), [](const sp<UnitAI> &a)
			                       { return a->type == UnitAI::Type::Behavior; }),
			        l.end());
		}
		if (w.player)
		{
			u.behavior_mode = (BattleUnit::BehaviorMode)behaviour;
			players++;
		}
		else if (u.owner == state->getAliens())
		{
			aliens++;
		}
		else if (u.owner == state->getCivilian())
		{
			civilians++;
		}
		watch[e.first] = w;
	}
	if (getenv("SOAK_BUILDING"))
	{
		std::map<UString, int> kinds;
		for (auto &e : battle->units)
		{
			if (e.second->owner == state->getCivilian())
			{
				kinds[e.second->agent->type->id]++;
			}
		}
		printf("    %d civilians or Greys, the rule says %d%s:", civilians, expected,
		       expected == 1 ? " or more" : "");
		for (auto &k : kinds)
		{
			printf(" %s %d", k.first.c_str(), k.second);
		}
		printf("\n");
		check((civilians > 0) == (expected > 0), "civilians are there when the rule has some");
	}
	printf("UFO %s, %s: %d agents (behaviour %d), %d aliens\n", typeId.c_str(),
	       turnBased ? "turn-based" : "real time", players, behaviour, aliens);
	int length = getenv("SOAK_SECONDS") ? atoi(getenv("SOAK_SECONDS")) : (turnBased ? 6 : 180);
	auto player = state->getPlayer();
	auto alienOrg = state->getAliens();
	if (!turnBased)
	{
		for (int i = 0; i < length * 8; i++)
		{
			state->update(TICKS_PER_SECOND / 8);
			soakWatch(*state, *battle, watch);
			if (!soakSideUp(*battle, player) || !soakSideUp(*battle, alienOrg))
			{
				printf("    a side is down after %d s\n", i / 8);
				break;
			}
		}
	}
	else
	{
		// Rounds: the player's side does nothing and ends its turn after 2 seconds; the other
		// sides must end theirs within 5 minutes
		int round = 0;
		int skippedParts = 0;
		int partChecks = 0;
		std::map<sp<BattleItem>, uint64_t> fallingSince;
		std::set<sp<BattleItem>> hanging;
		const int turnLimit = getenv("SOAK_TURN_SECONDS") ? atoi(getenv("SOAK_TURN_SECONDS")) : 300;
		uint64_t turnStart = state->gameTime.getTicks();
		auto lastOrg = battle->currentActiveOrganisation;
		while (round < length)
		{
			// The game itself takes steps of 4 while the turn is hidden
			state->update(getenv("SOAK_STEP") ? atoi(getenv("SOAK_STEP")) : TICKS_PER_SECOND / 8);
			soakWatch(*state, *battle, watch);
			// What Battle::update skips really has nothing to do
			if (++partChecks % 32 == 0 && state->current_battle &&
			    battle->activeMapPartsOf == battle->map_parts.size() &&
			    battle->activeMapPartsChange == BattleMapPart::changes)
			{
				size_t active = 0;
				for (auto &mp : battle->map_parts)
				{
					active += mp->needsUpdate();
				}
				skippedParts += active > battle->activeMapParts.size();
			}
			for (auto &i : battle->items)
			{
				// Falling for 5 seconds is hanging in the air
				if (!i->falling)
				{
					fallingSince.erase(i);
				}
				else if (state->gameTime.getTicks() >
				         fallingSince.emplace(i, state->gameTime.getTicks()).first->second +
				             5 * TICKS_PER_SECOND)
				{
					if (hanging.insert(i).second)
					{
						printf("    %s hangs at {%.3f, %.3f, %.3f}, falling by %.1f, bounced %d, "
						       "stands on something %d\n",
						       i->item->type.id.c_str(), i->position.x, i->position.y,
						       i->position.z, i->velocity.z, i->bounced,
						       i->tileObject && i->tileObject->getOwningTile()
						                            ->getItemSupportingObject() != nullptr);
					}
				}
			}
			auto now = state->gameTime.getTicks();
			if (battle->currentActiveOrganisation != lastOrg)
			{
				printf("    turn %d: %s took %llu s\n", battle->currentTurn, lastOrg.id.c_str(),
				       (unsigned long long)((now - turnStart) / TICKS_PER_SECOND));
				if (battle->currentActiveOrganisation == player)
				{
					round++;
				}
				lastOrg = battle->currentActiveOrganisation;
				turnStart = now;
			}
			if (!soakSideUp(*battle, player) || !soakSideUp(*battle, alienOrg))
			{
				printf("    a side is down in round %d\n", round);
				break;
			}
			// Here the game's battle screen ends the battle, as when only a Chrysalis is left
			if (battle->missionEndTimer > Battle::TICKS_END_MISSION)
			{
				printf("    the battle is decided in round %d\n", round);
				break;
			}
			if (battle->currentActiveOrganisation == player)
			{
				if (now - turnStart > 2 * TICKS_PER_SECOND && battle->interruptUnits.empty())
				{
					battle->endTurn(*state);
				}
			}
			else if (now - turnStart > (uint64_t)turnLimit * TICKS_PER_SECOND)
			{
				check(false, "the computer's turn ends within 5 minutes (or SOAK_TURN_SECONDS)");
				printf("    stuck on %s's turn\n", battle->currentActiveOrganisation.id.c_str());
				// What is going on in the last second
				printf("    quiet for %u ticks, %d waiting to interrupt, %d interrupting, %d shots\n",
				       battle->ticksWithoutAction, (int)battle->interruptQueue.size(),
				       (int)battle->interruptUnits.size(), (int)battle->projectiles.size());
				std::map<UString, Vec3<float>> before;
				std::map<UString, int> tus;
				for (auto &u : battle->units)
				{
					before[u.first] = u.second->position;
					tus[u.first] = u.second->agent->modified_stats.time_units;
				}
				state->update(TICKS_PER_SECOND / 9);
				for (auto &u : battle->units)
				{
					auto &b = *u.second;
					if (b.isDead() || b.retreated)
					{
						continue;
					}
					const auto &was = before[u.first];
					printf("    %s %s%s at {%.2f, %.2f, %.2f} from {%.2f, %.2f, %.2f}, TU %d from %d, "
					       "body %d to %d, falling %d, goal %d, attacking %d, conscious %d, %s\n",
					       u.first.c_str(), b.agent->type.id.c_str(),
					       b.position != was ? " MOVES" : "", b.position.x, b.position.y,
					       b.position.z, was.x, was.y, was.z, b.agent->modified_stats.time_units,
					       tus[u.first], (int)b.current_body_state, (int)b.target_body_state,
					       b.falling, b.atGoal, b.isAttacking(), b.isConscious(),
					       b.missions.empty() ? "no mission" : b.missions.front()->getName().c_str());
				}
				break;
			}
		}
		check(hanging.empty(), "no item hangs in the air");
		check(skippedParts == 0, "no map part that is animated or falls is left out");
	}
	int shots[2] = {0, 0}, deaths[2] = {0, 0}, turns[2] = {0, 0}, moved[2] = {0, 0};
	for (auto &e : watch)
	{
		auto &w = e.second;
		int side = w.player ? 0 : 1;
		shots[side] += w.rounds;
		deaths[side] += w.died ? 1 : 0;
		turns[side] += w.turns;
		moved[side] += w.steps > 0 ? 1 : 0;
		if (getenv("SOAK_SIGHT") && w.seeing > 0)
		{
			printf("    %s %s: saw an enemy for %.1f s, attacking for %.1f s, %d rounds fired\n",
			       e.first.c_str(), w.name.c_str(), w.seeing / 8.0, w.attacking / 8.0, w.rounds);
		}
		if (w.idleTurnBacks >= 3 || w.bodyBacks >= 3 || w.stepBacks >= 3)
		{
			printf("    %s %s: %d turns (%d standing still, %d of them back within 2 s), %d "
			       "stance changes (%d back), %d steps (%d back), %d rounds fired\n",
			       e.first.c_str(), w.name.c_str(), w.turns, w.idleTurns, w.idleTurnBacks,
			       w.bodyChanges, w.bodyBacks, w.steps, w.stepBacks, w.rounds);
		}
	}
	printf("    agents: %d rounds, %d down, %d turns, %d moved; others: %d rounds, %d down, %d "
	       "turns, %d moved\n",
	       shots[0], deaths[0], turns[0], moved[0], shots[1], deaths[1], turns[1], moved[1]);
	return true;
}

// #589: the game crashed when an agent was told to turn (a right-click, BattleView::orderTurn)
// during a raid, with other agents moving and the building's guards running about. A real-time
// raid on the first building of the given organisation, with its guards hostile and everyone's
// AI on; every half second one of the player's agents is told to turn to a random tile on its
// level, sometimes while moving, and others are sent somewhere.
bool runRaidOrders(const UString &orgId, int seconds)
{
	auto state = loadState();
	if (!state)
	{
		check(false, "loaded the game");
		return true;
	}
	if (getenv("SOAK_SEED"))
	{
		state->rng.seed(strtoull(getenv("SOAK_SEED"), nullptr, 10));
	}
	StateRef<Organisation> org{state.get(), orgId};
	StateRef<Building> building;
	for (auto &b : state->current_city->buildings)
	{
		if (b->owner == org && b->battle_map)
		{
			building = {state.get(), b};
			break;
		}
	}
	if (!building)
	{
		check(false, ("found a building of " + orgId).c_str());
		return true;
	}
	org->current_relations[state->getPlayer()] = -100.0f;
	state->getPlayer()->current_relations[org] = -100.0f;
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
	Battle::beginBattle(*state, false, org, playerAgents, nullptr, nullptr, nullptr, playerCraft,
	                    building);
	if (!state->current_battle)
	{
		check(false, ("a raid starts at " + building.id).c_str());
		return true;
	}
	auto battle = state->current_battle;
	battle->setMode(Battle::Mode::RealTime);
	Battle::enterBattle(*state);
	std::vector<sp<BattleUnit>> agents;
	int others = 0;
	for (auto &u : battle->units)
	{
		if (u.second->owner == state->getPlayer())
		{
			agents.push_back(u.second);
		}
		else
		{
			others++;
		}
	}
	printf("raid on %s: %d agents, %d others\n", building.id.c_str(), (int)agents.size(), others);
	auto &map = *battle->map;
	int turnOrders = 0, turnsTaken = 0, moveOrders = 0;
	for (int i = 0; i < seconds * 8; i++)
	{
		if (i % 4 == 0)
		{
			std::vector<sp<BattleUnit>> alive;
			for (auto &a : agents)
			{
				if (a->isConscious() && !a->retreated && a->tileObject)
				{
					alive.push_back(a);
				}
			}
			if (alive.empty())
			{
				printf("    no agents left after %d s\n", i / 8);
				break;
			}
			auto turner = alive[randBoundsExclusive(state->rng, 0, (int)alive.size())];
			Vec3<int> target = {randBoundsExclusive(state->rng, 0, map.size.x),
			                    randBoundsExclusive(state->rng, 0, map.size.y),
			                    (int)turner->position.z};
			turnOrders++;
			turnsTaken += turner->setMission(*state, BattleUnitMission::turn(*turner, target)) ? 1 : 0;
			if (i % 12 == 0)
			{
				auto mover = alive[randBoundsExclusive(state->rng, 0, (int)alive.size())];
				Vec3<int> goal = {randBoundsExclusive(state->rng, 0, map.size.x),
				                  randBoundsExclusive(state->rng, 0, map.size.y),
				                  randBoundsExclusive(state->rng, 0, map.size.z)};
				moveOrders++;
				mover->setMission(*state, BattleUnitMission::gotoLocation(*mover, goal));
			}
		}
		state->update(TICKS_PER_SECOND / 8);
	}
	int down = 0;
	for (auto &a : agents)
	{
		down += a->isConscious() ? 0 : 1;
	}
	printf("    %d turn orders (%d taken), %d move orders; %d agents down\n", turnOrders,
	       turnsTaken, moveOrders, down);
	check(turnOrders > 0, "the raid runs with turn orders and no crash");
	return true;
}
// The computer's units reload an emptied gun from their own clips even with the auto-reload
// option off, as the original does (TACP.EXE 0x578e0); the player's follow the option
void runReload()
{
	auto state = loadState();
	if (!state)
	{
		check(false, "loaded the game");
		return;
	}
	StateRef<Organisation> org{state.get(), "ORG_MEGAPOL"};
	StateRef<Building> building;
	for (auto &b : state->current_city->buildings)
	{
		if (b->owner == org && b->battle_map)
		{
			building = {state.get(), b};
			break;
		}
	}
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
	org->current_relations[state->getPlayer()] = -100.0f;
	Battle::beginBattle(*state, false, org, playerAgents, nullptr, nullptr, nullptr, playerCraft,
	                    building);
	if (!state->current_battle)
	{
		check(false, "a raid starts to test reloading in");
		return;
	}
	state->current_battle->setMode(Battle::Mode::RealTime);
	Battle::enterBattle(*state);

	// Empties the unit's right-hand gun, leaves it one clip in the pack and asks it to reload
	auto reloads = [&](sp<BattleUnit> u)
	{
		auto gun = u->agent->getFirstItemInSlot(EquipmentSlotType::RightHand);
		if (!gun || gun->type->ammo_types.empty())
		{
			auto type = StateRef<AEquipmentType>{state.get(),
			                                     "AEQUIPMENTTYPE_MARSEC_M4000_MACHINE_GUN"};
			if (gun)
			{
				u->agent->removeEquipment(*state, gun);
			}
			gun = u->agent->addEquipmentByType(*state, type, EquipmentSlotType::RightHand, true);
		}
		// A clip added while the gun is empty goes straight into it, not into the pack
		if (gun)
		{
			gun->ammo = 1;
		}
		if (!gun ||
		    !u->agent->addEquipmentByType(*state, *gun->type->ammo_types.begin(),
		                                  EquipmentSlotType::General, true))
		{
			check(false, "gave the unit a gun and a clip");
			return false;
		}
		gun->ammo = 0;
		gun->loadAmmo(*state);
		return gun->ammo > 0;
	};
	sp<BattleUnit> mine, theirs;
	for (auto &u : state->current_battle->units)
	{
		(u.second->owner == state->getPlayer() ? mine : theirs) = u.second;
	}
	if (!mine || !theirs)
	{
		check(false, "both sides are in the raid");
		return;
	}
	const bool option = config().getBool("OpenApoc.NewFeature.AutoReload");
	// Any clip that fits will do for the player's agent here
	const bool sameAmmo = config().getBool("OpenApoc.NewFeature.LoadSameAmmo");
	config().set("OpenApoc.NewFeature.LoadSameAmmo", false);
	config().set("OpenApoc.NewFeature.AutoReload", false);
	check(reloads(theirs), "a guard reloads with auto-reload off");
	check(!reloads(mine), "the player's agent doesn't with auto-reload off");
	config().set("OpenApoc.NewFeature.AutoReload", true);
	check(reloads(mine), "the player's agent does with it on");
	config().set("OpenApoc.NewFeature.AutoReload", option);
	config().set("OpenApoc.NewFeature.LoadSameAmmo", sameAmmo);
}
} // namespace

int main(int argc, char **argv)
{
	traceCrashes();
	config().addPositionalArgument("common", "Common gamestate to load");
	config().addPositionalArgument("gamestate", "Gamestate to load");
	if (config().parseOptions(argc, argv))
	{
		return EXIT_FAILURE;
	}
	Framework fw("OpenApoc", false);
	config().set("OpenApoc.NewFeature.SeedRng", false);
	setLogCallback(
	    [oldLog = getLogCallback()](LogLevel level, UString prefix, const UString &text)
	    {
		    loggedErrors += level == LogLevel::Error;
		    if (oldLog)
		    {
			    oldLog(level, prefix, text);
		    }
	    });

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
	if (getenv("RAID_ORDERS"))
	{
		int seconds = getenv("SOAK_SECONDS") ? atoi(getenv("SOAK_SECONDS")) : 120;
		runRaidOrders(getenv("RAID_ORDERS"), seconds);
		check(loggedErrors == 0, "no errors logged, which would each stop the game with a box");
		printf("%d failures\n", failures);
		return failures ? EXIT_FAILURE : EXIT_SUCCESS;
	}
	if (getenv("SOAK"))
	{
		bool tb = std::string(getenv("SOAK")) == "tb";
		if (getenv("SOAK_BUILDING"))
		{
			ufoTypes.resize(1);
		}
		for (auto &t : ufoTypes)
		{
			const char *only = getenv("UFO_TYPE");
			if (only && t != only)
			{
				continue;
			}
			runSoak(t, tb);
		}
		check(loggedErrors == 0, "no errors logged, which would each stop the game with a box");
		printf("%d failures\n", failures);
		return failures ? EXIT_FAILURE : EXIT_SUCCESS;
	}
	const char *names[] = {"normal: duck and pop", "evasive: fall back to a spot",
	                       "aggressive: go after the target", "normal: step out for a shot",
	                       "sight: range and cone", "line of fire: a part of the body in reach",
	                       "turn-based: the computer's units on their turn",
	                       "facing: an idle unit turns to the threat",
	                       "psi: the computer's units attack with a Mind Bender",
	                       "hazards: escaping fire, and small turns not made",
	                       "mind control: controlling the last enemy ends the battle",
	                       "Brainsucker: leaps at the head of an enemy next to it",
	                       "sightings: a side knows of a unit it lost for a while",
	                       "known enemies: aliens go to where they saw or heard one",
	                       "own reactions: Poppers blow up, Brainsuckers leap",
	                       "danger: squads keep clear of it on the way",
	                       "formations: single file, surrounding a place and spreading out"};
	const int scenarios = 17;
	int firstScenario = getenv("SCENARIO") ? atoi(getenv("SCENARIO")) : 0;
	for (int scenario = getenv("SKIP_UFO") ? scenarios : firstScenario; scenario < scenarios;
	     scenario++)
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

	printf("== held items: the AI attacks only with what it holds\n");
	if (!getenv("SKIP_UFO"))
	{
		HeldItemCounts counts;
		bool first = true;
		for (auto &t : ufoTypes)
		{
			printf("UFO %s\n", t.c_str());
			if (runHeldItems(t, counts, first))
			{
				first = false;
			}
		}
		printf("    %d aliens, %d carry something to attack with, %d of them hold it; %d items "
		       "only in a pack\n",
		       counts.aliens, counts.armed, counts.armedInHand, counts.packOnly);
		check(counts.armed > 0, "the UFOs' aliens carry weapons");
		check(counts.armedInHand == counts.armed,
		      "with AIUsesWholeInventory off no alien is left without a weapon in hand");
	}

	printf("== line of fire: a target under stairs\n");
	{
		std::vector<UString> buildings;
		{
			auto state = loadState();
			for (auto &b : state->buildings)
			{
				if (b.second->battle_map && b.second->owner != state->getPlayer() &&
				    !b.second->base)
				{
					buildings.push_back(b.first);
				}
			}
		}
		bool tested = false;
		const char *only = getenv("BUILDING");
		int tries = 0;
		int maxTries = getenv("BUILDING_TRIES") ? atoi(getenv("BUILDING_TRIES")) : 20;
		for (auto &b : buildings)
		{
			if ((only && b != only) || (!only && ++tries > maxTries))
			{
				continue;
			}
			if (runBuilding(b))
			{
				tested = true;
				break;
			}
		}
		check(tested, "found a building to test it in");
	}

	printf("== reloading: the computer's units don't depend on the auto-reload option\n");
	runReload();

	printf("== base defence: aliens where they start don't keep the battle going\n");
	check(runBaseDefense(), "found a base to defend");

	printf("== alien buildings: the objective, and knocked-out agents\n");
	{
		std::vector<UString> buildings;
		{
			auto state = loadState();
			for (auto &b : state->buildings)
			{
				if (b.second->battle_map && b.second->city.id == "CITYMAP_ALIEN")
				{
					buildings.push_back(b.first);
				}
			}
		}
		for (int finish = 0; finish < 7; finish++)
		{
			bool tested = false;
			for (auto &b : buildings)
			{
				if (runAlienBuilding(b, finish))
				{
					tested = true;
					break;
				}
			}
			check(tested, "found an alien building to test it in");
		}
	}

	printf(failures == 0 ? "ALL CHECKS PASSED\n" : "SOME CHECKS FAILED\n");
	return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
