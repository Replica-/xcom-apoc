// Checks #1395 in a real battle: with a weapon selected, a right click readies it. The agent
// turns to the spot and raises the weapon without firing, and keeps it raised until it moves.
// Needs the fully extracted game data, so it is run by hand:
//   ./build/bin/test_ready_weapon <common> <gamestate> \
//       --Framework.CD=data/cd.iso --Framework.Data=data
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/battle/ai/aidecision.h"
#include "game/state/battle/ai/unitaidefault.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battleunit.h"
#include "game/state/battle/battleunitmission.h"
#include "game/state/city/building.h"
#include "game/state/city/vehicle.h"
#include "game/state/gamestate.h"
#include "game/state/rules/agenttype.h"
#include "game/state/rules/battle/battlemap.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include "game/state/tilemap/tilemap.h"
#include <cstdio>
#include <iostream>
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
		return EXIT_FAILURE;
	}

	Framework fw("OpenApoc", false);
	auto state = mksp<GameState>();
	if (!state->loadGame(common_name) || !state->loadGame(gamestate_name))
	{
		LogError("Failed to load gamestate");
		return EXIT_FAILURE;
	}
	config().set("OpenApoc.NewFeature.SeedRng", false);
	state->rng.seed(424242ULL);
	state->startGame();
	state->initState();
	state->fillPlayerStartingProperty();
	state->fillOrgStartingProperty();

	StateRef<Building> targetBuilding;
	for (auto &p : state->buildings)
	{
		if (!p.second->base && p.second->battle_map && p.second->owner != state->getPlayer())
		{
			targetBuilding = {state.get(), p.first};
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
	if (!targetBuilding || playerAgents.empty() || !playerCraft)
	{
		LogError("Missing a building, agents or a craft for the battle");
		return EXIT_FAILURE;
	}
	Battle::beginBattle(*state, false, targetBuilding->owner, playerAgents, nullptr, nullptr,
	                    nullptr, playerCraft, targetBuilding);
	if (!state->current_battle)
	{
		LogError("Battle::beginBattle failed");
		return EXIT_FAILURE;
	}
	auto battle = state->current_battle;
	Battle::enterBattle(*state);

	// Take the other side out of the picture so nothing fires on its own
	for (auto &u : battle->units)
	{
		if (u.second->owner != state->getPlayer())
		{
			u.second->retreated = true;
		}
	}

	sp<BattleUnit> armed;
	sp<BattleUnit> control;
	for (auto &u : battle->units)
	{
		if (u.second->owner != state->getPlayer() || u.second->retreated)
		{
			continue;
		}
		if (u.second->hasFirableWeaponInHand(*state))
		{
			if (!armed)
			{
				armed = u.second;
			}
			else if (!control)
			{
				control = u.second;
			}
		}
	}
	if (!armed || !control)
	{
		LogError("Need two X-COM units with a loaded weapon in hand");
		return EXIT_FAILURE;
	}

	std::cout << "Case: a right click in fire mode readies the weapon (#1395)\n";
	Vec3<int> spot = (Vec3<int>)armed->position + Vec3<int>{3, 0, 0};
	check(armed->readyWeapon(*state, spot), "an armed unit readies its weapon");
	for (int i = 0; i < 12; i++)
	{
		battle->update(*state, TICKS_PER_SECOND / 4);
		printf("    %.2fs: hand %d target %d body %d move %d holding %d anim %u/%u/%u\n",
		       (i + 1) / 4.0f, (int)armed->current_hand_state, (int)armed->target_hand_state,
		       (int)armed->current_body_state, (int)armed->current_movement_state,
		       (int)armed->holdingAim, armed->hand_animation_ticks_remaining,
		       armed->body_animation_ticks_remaining, armed->firing_animation_ticks_remaining);
	}
	check(armed->current_hand_state == HandState::Aiming, "the weapon is raised");
	check(!armed->isAttacking(), "it doesn't fire");
	check(armed->facing.x > 0, "it faces the spot");
	check(control->current_hand_state == HandState::AtEase,
	      "a unit that wasn't told keeps its weapon down");
	for (int i = 0; i < 5; i++)
	{
		battle->update(*state, TICKS_PER_SECOND);
	}
	check(armed->current_hand_state == HandState::Aiming && armed->holdingAim,
	      "the weapon stays raised while the unit stands");

	// Walking lowers it
	Vec3<int> walkTo = (Vec3<int>)armed->position + Vec3<int>{0, 2, 0};
	armed->setMission(*state, BattleUnitMission::gotoLocation(*armed, walkTo));
	bool cleared = false;
	for (int i = 0; i < 6 * 4; i++)
	{
		battle->update(*state, TICKS_PER_SECOND / 4);
		cleared = cleared || !armed->holdingAim;
	}
	check(cleared, "moving lets the weapon down");

	// Reactions by behaviour setting (TACP.EXE 0xbd3e0): during the other side's turn in
	// turn-based play, an armed unit that sees an enemy fires at it unless it is evasive
	std::cout << "Case: reacting in turn-based play depends on the behaviour setting\n";
	sp<BattleUnit> alien;
	for (auto &u : battle->units)
	{
		if (u.second->owner != state->getPlayer() && u.second->tileObject &&
		    u.second->agent->modified_stats.health > 0)
		{
			alien = u.second;
			break;
		}
	}
	if (!alien)
	{
		check(false, "an enemy unit to react to");
	}
	else
	{
		// Stand the enemy near the armed unit, in plain sight
		armed->setMission(*state, BattleUnitMission::gotoLocation(*armed, armed->position));
		for (int i = 0; i < 4 * 4; i++)
		{
			battle->update(*state, TICKS_PER_SECOND / 4);
		}
		alien->retreated = false;
		// Which way is open depends on the map, so take the nearest spot with a clear line
		bool inSight = false;
		for (int reach = 2; reach <= 6 && !inSight; reach++)
		{
			for (int y = -reach; y <= reach && !inSight; y++)
			{
				for (int x = -reach; x <= reach && !inSight; x++)
				{
					const Vec3<int> spot = (Vec3<int>)armed->position + Vec3<int>{x, y, 0};
					if (std::max(std::abs(x), std::abs(y)) != reach ||
					    !battle->map->tileIsValid(spot) ||
					    !battle->map->getTile(spot)->getCanStand())
					{
						continue;
					}
					alien->setPosition(*state, battle->map->getTile(spot)->getRestingPosition(),
					                   true);
					alien->resetGoal();
					inSight = armed->hasLineToUnit(alien);
				}
			}
		}
		check(inSight, "a spot in plain sight for the enemy");
		battle->mode = Battle::Mode::TurnBased;
		battle->currentActiveOrganisation = alien->owner;
		battle->visibleEnemies[armed->owner].insert({state.get(), alien->id});
		armed->visibleUnits.insert({state.get(), alien->id});
		armed->fire_permission_mode = BattleUnit::FirePermissionMode::AtWill;
		printf("    line to the enemy: %d, weapon status %d\n", (int)armed->hasLineToUnit(alien),
		       (int)armed->canAttackUnit(*state, alien));

		auto reacts = [&](BattleUnit::BehaviorMode mode)
		{
			armed->behavior_mode = mode;
			UnitAIDefault ai;
			ai.reset(*state, *armed);
			auto decision = std::get<0>(ai.think(*state, *armed, true));
			return decision.action && decision.action->type == AIAction::Type::AttackWeaponUnit;
		};
		check(reacts(BattleUnit::BehaviorMode::Aggressive), "an aggressive unit fires");
		check(reacts(BattleUnit::BehaviorMode::Normal), "a normal unit fires");
		check(!reacts(BattleUnit::BehaviorMode::Evasive), "an evasive unit holds its fire");
		// On its own side's turn, or in real time, evasive units still fire as before
		battle->currentActiveOrganisation = armed->owner;
		battle->mode = Battle::Mode::RealTime;
		check(reacts(BattleUnit::BehaviorMode::Evasive),
		      "in real time an evasive unit still fires on its own");
		armed->behavior_mode = BattleUnit::BehaviorMode::Normal;
	}

	printf(failures == 0 ? "ALL CHECKS PASSED\n" : "SOME CHECKS FAILED\n");
	return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
