#include "game/state/battle/ai/unitaipsi.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battleunit.h"
#include "game/state/gamestate.h"
#include "game/state/gametime.h"
#include "game/state/rules/aequipmenttype.h"
#include "game/state/rules/agenttype.h"
#include "game/state/shared/aequipment.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include "library/xorshift.h"
#include <algorithm>
#include <array>

namespace OpenApoc
{

namespace
{
// The original's action table (TACP.EXE 0x1c6f20): initiation and upkeep costs
int initiationCost(PsiStatus status)
{
	switch (status)
	{
		case PsiStatus::Control:
			return 32;
		case PsiStatus::Stun:
			return 16;
		case PsiStatus::Panic:
			return 10;
		case PsiStatus::Probe:
			return 8;
		case PsiStatus::NotEngaged:
			break;
	}
	return 0;
}

int upkeepCost(PsiStatus status)
{
	switch (status)
	{
		case PsiStatus::Control:
			return 4;
		case PsiStatus::Stun:
			return 5;
		case PsiStatus::Panic:
		case PsiStatus::Probe:
			return 3;
		case PsiStatus::NotEngaged:
			break;
	}
	return 0;
}

// Every entry of the original's damage tables (0x1cae18, 0x1cf120): they are set to 50 when the
// battle program starts (0x14cc7) and nothing writes to them afterwards
constexpr int TABLE_VALUE = 50;
} // namespace

int UnitAIPsi::armourSlots(const BattleUnit &u)
{
	// 0x9be20: armour kind 0 (worn armour) and 1 (natural armour) have five slots, 2 has six
	return u.agent->type->armorKind == 2 ? 6 : 5;
}

int UnitAIPsi::heldWeapons(const BattleUnit &u)
{
	// 0x9bca0: a weapon in a hand counts by its loaded ammo, or its own payload when it takes no
	// clips; one without either doesn't
	int count = 0;
	for (auto slot : {EquipmentSlotType::RightHand, EquipmentSlotType::LeftHand})
	{
		auto e = u.agent->getFirstItemInSlot(slot);
		if (e && e->type->type == AEquipmentType::Type::Weapon && e->getPayloadType())
		{
			count++;
		}
	}
	return count;
}

int UnitAIPsi::typeScore(int baseScore, PsiStatus status, int weapons, int attackerSlots,
                         int targetSlots)
{
	int attackerSum = TABLE_VALUE * weapons * attackerSlots;
	switch (status)
	{
		case PsiStatus::Control:
		{
			// 0x923d2
			int sum = TABLE_VALUE * weapons * targetSlots + attackerSum;
			return baseScore * 4 * sum / (sum + 400);
		}
		case PsiStatus::Stun:
			// 0x92544
			return baseScore * 2 * attackerSum / (attackerSum + 200);
		case PsiStatus::Panic:
			// 0x925f1
			return baseScore * 100 / (attackerSum + 200);
		case PsiStatus::Probe:
			// 0x9269d: kept as it is; the routine never tries a probe
			return baseScore;
		case PsiStatus::NotEngaged:
			break;
	}
	return 0;
}

sp<AEquipment> UnitAIPsi::heldBender(const BattleUnit &u)
{
	for (auto slot : {EquipmentSlotType::RightHand, EquipmentSlotType::LeftHand})
	{
		auto e = u.agent->getFirstItemInSlot(slot);
		if (e && e->type->type == AEquipmentType::Type::MindBender)
		{
			return e;
		}
	}
	return nullptr;
}

int UnitAIPsi::score(GameState &state, BattleUnit &u, BattleUnit &target, PsiStatus status,
                     StateRef<AEquipmentType> bender)
{
	int energy = u.agent->modified_stats.psi_energy;
	if (energy <= 0)
	{
		return 0;
	}
	int s = 1000;
	bool current = u.psiStatus == status && u.psiTarget && u.psiTarget.id == target.id;
	if (target.owner == u.owner)
	{
		// 0x922bf: a unit of its own side scores only for keeping up the control the unit has
		// on it, when it was taken from another side. Every other action on it gives 0 (the
		// jump table at 0x91ea4 is for actions 1 to 4, which the list never holds)
		if (status != PsiStatus::Control || !current || target.agent->owner == u.owner)
		{
			return 0;
		}
	}
	if (!current)
	{
		s = 1000 * std::max(0, energy - initiationCost(status)) / energy;
		// 0x87c60 with its flag set (0x9222f): no eye-to-eye line (0x68570) between the units,
		// or too little energy, gives 0
		s = s *
		    u.getPsiChanceForEquipment(StateRef<BattleUnit>(&state, target.id), status, bender,
		                               true) /
		    100;
	}
	s = s * std::max(0, energy - upkeepCost(status)) / energy;
	return typeScore(s, status, heldWeapons(target), armourSlots(u), armourSlots(target));
}

bool UnitAIPsi::candidate(GameState &state, BattleUnit &u, BattleUnit &target)
{
	if (&target == &u || target.isDead() || !target.isConscious() || target.retreated)
	{
		return false;
	}
	if (target.owner == u.owner)
	{
		// 0x92159: every other unit of its own side is a target, with no check for sight;
		// score() gives them 0 but for the one it controls
		return true;
	}
	// 0x92169: hostile to the attacker's side (0x21b30) and seen by it (+0x25e)
	if (u.owner->isRelatedTo(target.owner) != Organisation::Relation::Hostile)
	{
		return false;
	}
	auto &seen = state.current_battle->visibleUnits[u.owner];
	return seen.find(StateRef<BattleUnit>(&state, target.id)) != seen.end();
}

bool UnitAIPsi::choose(GameState &state, BattleUnit &u, StateRef<BattleUnit> &target,
                       PsiStatus &status)
{
	target.clear();
	status = PsiStatus::NotEngaged;
	if (u.agent->modified_stats.psi_energy <= 0)
	{
		return false;
	}
	auto bender = heldBender(u);
	if (!bender)
	{
		return false;
	}

	// The actions tried (0x891e4: control, stun, panic), shuffled for each choice (0x920b0)
	std::array<PsiStatus, 3> actions = {PsiStatus::Control, PsiStatus::Stun, PsiStatus::Panic};
	for (int i = 0; i < (int)actions.size() - 1; i++)
	{
		int j = randBoundsExclusive(state.rng, i, (int)actions.size());
		std::swap(actions[i], actions[j]);
	}

	int best = 0;
	for (auto &entry : state.current_battle->units)
	{
		auto &t = *entry.second;
		if (!candidate(state, u, t))
		{
			continue;
		}
		for (auto a : actions)
		{
			int s = score(state, u, t, a, bender->type);
			if (s > best)
			{
				best = s;
				target = {&state, entry.first};
				status = a;
			}
		}
	}
	return best > 0;
}

bool UnitAIPsi::think(GameState &state, BattleUnit &u)
{
	StateRef<BattleUnit> target;
	PsiStatus status;
	if (!choose(state, u, target, status))
	{
		return false;
	}
	if (u.psiStatus == status && u.psiTarget == target)
	{
		return false;
	}
	auto bender = heldBender(u);
	// 0x88410 ends the unit's attacks before the new one is queued (0x87ff0)
	u.stopAttackPsi(state);
	u.startAttackPsi(state, target, status, bender->type);
	return true;
}

bool UnitAIPsi::runsFor(GameState &state, BattleUnit &u)
{
	auto &battle = *state.current_battle;
	// 0x91cba: a unit that is alive, up and in the battle, of the computer's controller (0xe6d64).
	// Its caller (0x1188d) runs it in real time, and in turn-based play only while the acting
	// controller is the computer's
	if (u.isDead() || !u.isConscious() || u.retreated || !u.isAIControlled(state))
	{
		return false;
	}
	if (battle.hotseat && u.owner != state.getCivilian())
	{
		return false;
	}
	return battle.mode == Battle::Mode::RealTime || u.owner == battle.currentActiveOrganisation;
}

void UnitAIPsi::update(GameState &state)
{
	auto &battle = *state.current_battle;
	// The original runs once a frame (0x11875), one of its ticks at the normal speed
	uint64_t now = state.gameTime.getTicks() / TICKS_MULTIPLIER;
	if (lastTick == 0 || lastTick > now)
	{
		lastTick = now > 0 ? now - 1 : 0;
	}
	uint64_t steps = std::min<uint64_t>(now - lastTick, battle.units.size());
	lastTick = now;
	for (uint64_t step = 0; step < steps; step++)
	{
		// The next unit after the last one it ran for, going round once (0x91cba, 0x91d18)
		auto it = battle.units.upper_bound(lastUnit);
		sp<BattleUnit> next;
		for (size_t i = 0; i < battle.units.size(); i++)
		{
			if (it == battle.units.end())
			{
				it = battle.units.begin();
			}
			if (runsFor(state, *it->second))
			{
				next = it->second;
				break;
			}
			++it;
		}
		if (!next)
		{
			return;
		}
		lastUnit = next->id;
		think(state, *next);
	}
}

} // namespace OpenApoc
