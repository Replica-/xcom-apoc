#include "game/state/battle/ai/tacticalaivanilla.h"

#include "game/state/battle/ai/aitype.h"
#include "game/state/battle/ai/unitaihelper.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battleunit.h"
#include "game/state/gamestate.h"
#include <glm/glm.hpp>

namespace OpenApoc
{

TacticalAIVanilla::TacticalAIVanilla() { type = Type::Vanilla; }

void TacticalAIVanilla::beginTurnRoutine(GameState &state, StateRef<Organisation> o)
{
	for (auto &u : state.current_battle->units)
	{
		if (u.second->owner != o || !u.second->isConscious())
		{
			continue;
		}
		u.second->cancelMissions(state);
		u.second->aiList.beginTurnRoutine(state, *u.second);
	}
}

std::list<std::pair<std::list<StateRef<BattleUnit>>, AIDecision>>
TacticalAIVanilla::think(GameState &state, StateRef<Organisation> o)
{
	std::list<std::pair<std::list<StateRef<BattleUnit>>, AIDecision>> result = {};
	int countOrdersGiven = 0;

	// If turn based allow turn end when we're finished
	if (state.current_battle->mode == Battle::Mode::TurnBased &&
	    state.current_battle->isActionOver())
	{
		state.current_battle->turnEndAllowed = true;
	}

	int unitsTotal = 0;
	int unitsActive = 0;
	for (auto &u : state.current_battle->units)
	{
		if (u.second->owner != o)
		{
			continue;
		}
		unitsTotal++;
		if (u.second->isConscious())
		{
			unitsActive++;
		}
	}
	LogAssert(unitsTotal > 0);
	// Chance to retreat is [0 to 50]% as number of neutralised allies goes [50 to 100]%
	bool retreat =
	    randBoundsExclusive(state.rng, 0, 100) < (unitsActive - unitsTotal / 2) / unitsTotal;

	// Find an idle unit that needs orders
	for (auto &u : state.current_battle->units)
	{
		// Skip: if wrong owner, unconscious, busy or immobile
		if (u.second->owner != o || !u.second->isConscious() || u.second->isBusy() ||
		    !u.second->canMove())
		{
			continue;
		}

		switch (u.second->getAIType())
		{
			case AIType::None:
				// Do nothing
				continue;
			case AIType::PanicFreeze:
			case AIType::PanicRun:
			case AIType::Berserk:
				// Do nothing
				continue;
			case AIType::Civilian:
			case AIType::Loner:
			case AIType::Group:
				// Go on below
				break;
		}

		// If unit found, try to get orders for him
		auto decisions =
		    retreat ? std::make_tuple(
		                  std::list<StateRef<BattleUnit>>{StateRef<BattleUnit>(&state, u.first)},
		                  UnitAIHelper::getRetreatMovement(state, *u.second, true))
		            : getPatrolMovement(state, *u.second);

		auto units = std::get<0>(decisions);
		if (units.empty())
		{
			continue;
		}
		AIDecision decision = {nullptr, std::get<1>(decisions)};

		// Randomize civ movement kind
		if (u.second->getAIType() == AIType::Civilian && decision.movement)
		{
			if (randBoundsExclusive(state.rng, 0, 100) < 50)
			{
				decision.movement->movementMode = MovementMode::Walking;
			}
			else
			{
				decision.movement->movementMode = MovementMode::Running;
			}
		}

		result.emplace_back(units, decision);
		countOrdersGiven++;

		// For now, stop after giving orders to three group of units
		if (countOrdersGiven >= 3)
		{
			return result;
		}
	}

	return result;
}

// FIXME: Allow for patrol to a point other than block's center
std::tuple<std::list<StateRef<BattleUnit>>, sp<AIMovement>>
TacticalAIVanilla::getPatrolMovement(GameState &state, BattleUnit &u)
{
	static float SQUAD_RANGE = 10.0f;
	// 250 of the original's ticks, what it adds to the time an order should take (0x98171)
	static const uint64_t PURSUIT_INTERVAL = 250 * TICKS_MULTIPLIER;

	auto result = mksp<AIMovement>();
	std::list<StateRef<BattleUnit>> units = {};
	units.emplace_back(&state, u.id);

	// If we have group AI - collect other units within range
	if (u.getAIType() == AIType::Group && u.agent->type->allowsDirectControl && u.squadNumber >= 0)
	{
		// Collect all units within squad range
		auto sft = u.shared_from_this();
		for (auto &unit : state.current_battle->forces[u.owner].squads[u.squadNumber].units)
		{
			if (unit != sft && unit->isConscious() && unit->getAIType() == AIType::Group &&
			    unit->agent->type->allowsDirectControl && unit->canMove() &&
			    unit->visibleEnemies.empty() &&
			    glm::distance(unit->position, u.position) < SQUAD_RANGE)
			{
				// If unit is busy and moving to a point within range - wait for him
				if (unit->isBusy())
				{
					if (!unit->missions.empty())
					{
						auto &m = unit->missions.front();
						if (m->type == BattleUnitMission::Type::GotoLocation &&
						    glm::distance((Vec3<float>)m->targetLocation, u.position) < SQUAD_RANGE)
						{
							units.clear();
							return std::make_tuple(units, result);
						}
					}
				}
				else
				{
					units.emplace_back(&state, unit->id);
				}
			}
		}
	}

	int maxIterations = 50;
	int iterationCount = 0;

	// A squad whose side sees or remembers an enemy goes after it. The original scores eleven
	// tactics with a trained model (TACP.EXE 0x93c70, TACDATA/BRAIN0.DAT); with a known enemy about
	// 95 in 100 of its choices are one of the six that go for it
	int knownBlock = -1;
	int safeBlock = -1;
	// Each tactic has its own pace and behaviour setting (0x9809f, 0x97202, 0x98a93)
	bool run = true;
	bool aggressive = false;
	if (u.getAIType() != AIType::Civilian)
	{
		knownBlock = state.current_battle->getKnownEnemyBlock(state, u);
		const bool enemyKnown = knownBlock != -1;
		if (randBoundsExclusive(state.rng, 0, 100) >= 95)
		{
			knownBlock = -1;
		}
		const auto now = state.gameTime.getTicks();
		auto last = pursuits.find(u.id);
		// Don't send it to the same place over and over, if it can't get there
		if (knownBlock != -1 && last != pursuits.end() && last->second.first == knownBlock &&
		    now < last->second.second + PURSUIT_INTERVAL)
		{
			knownBlock = -1;
		}
		if (knownBlock != -1)
		{
			pursuits[u.id] = {knownBlock, now};
			// Of the six tactics three keep clear of danger on the way (2, 4 and 6), and are taken
			// 37 times in 100; the others go straight there
			result->avoidDanger = randBoundsExclusive(state.rng, 0, 100) < 37;
			run = aggressive = !result->avoidDanger;
			// Tactics 2 and 3 surround the place, 4 and 5 go in single file and 6 and 7 spread out
			// (0x94c5b to 0x94d54). How often each is taken is from the model as well
			const int tactic = randBoundsExclusive(state.rng, 0, 100);
			const int surround = result->avoidDanger ? 60 : 23;
			const int file = result->avoidDanger ? 8 : 26;
			result->formation = tactic < surround          ? SquadFormation::Surround
			                    : tactic < surround + file ? SquadFormation::File
			                                               : SquadFormation::Spread;
		}
		else
		{
			// Going elsewhere they always keep clear of it. The place is one of the safest there
			// are (tactic 8) or one to look at (1); how often each comes from the model too
			result->avoidDanger = true;
			if (randBoundsExclusive(state.rng, 0, 100) < (enemyKnown ? 80 : 24))
			{
				safeBlock = state.current_battle->getSafestBlock(state, u);
			}
			run = safeBlock != -1;
			// 0x98a6e, 0x971e3
			result->formation =
			    safeBlock != -1 ? SquadFormation::Surround : SquadFormation::Spread;
		}
	}

	while (iterationCount++ < maxIterations)
	{
		const bool pursue = iterationCount == 1 && knownBlock != -1;
		auto lbID = pursue ? knownBlock
		            : iterationCount == 1 && safeBlock != -1
		                ? safeBlock
		                : pickRandom(state.rng, state.current_battle->losBlockRandomizer);

		// Make sure every unit can go there
		bool unavailable = false;
		for (auto &unit : units)
		{
			if (!state.current_battle->blockAvailable[unit->getType()][lbID])
			{
				unavailable = true;
				break;
			}
		}
		if (unavailable)
		{
			continue;
		}

		// Go there actually
		// auto &lb = *state.current_battle->losBlocks.at(lbID); // <-- not needed yet?
		result->type = AIMovement::Type::Patrol;
		result->targetLocation = state.current_battle->blockCenterPos[u.getType()][lbID];
		if (iterationCount > 1 && u.getAIType() != AIType::Civilian)
		{
			// Neither the enemy nor the safe block: it's a place to look at now
			run = aggressive = false;
			result->avoidDanger = true;
			result->formation = SquadFormation::Spread;
		}
		bool canRun = run;
		for (auto &unit : units)
		{
			if (!unit->agent->isMovementStateAllowed(MovementState::Running))
			{
				canRun = false;
				break;
			}
		}
		result->movementMode = canRun ? MovementMode::Running : MovementMode::Walking;
		if (u.getAIType() != AIType::Civilian)
		{
			for (auto &unit : units)
			{
				// X-COM's own keep what the player set, for when they are under control again
				if (unit->agent->owner != state.getPlayer())
				{
					unit->setBehaviorMode(aggressive ? BattleUnit::BehaviorMode::Aggressive
					                                 : BattleUnit::BehaviorMode::Normal);
				}
			}
		}
		break;
	}

	return std::make_tuple(units, result);
}
} // namespace OpenApoc
