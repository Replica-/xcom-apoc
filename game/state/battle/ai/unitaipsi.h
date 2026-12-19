#pragma once
#include "game/state/stateobject.h"
#include "library/sp.h"
#include "library/strings.h"
#include <cstdint>

namespace OpenApoc
{

class AEquipment;
class AEquipmentType;
class BattleUnit;
class GameState;
enum class PsiStatus;

// The computer's psi attacks, ported from the original (TACP.EXE 0x91c90, 0x91ed0).
//
// Once a frame the original takes the next of the computer's units that is up and, when it holds
// a Mind Bender, scores control, stun and panic (in a shuffled order) against every unit its side
// sees and is hostile to, and every other unit of its own side. Of those only one scores: a unit
// it controls, taken from another side, for keeping up the control (0x922bf).
// It starts the best one, unless that is the attack it is already making;
// a new attack ends the unit's old one (0x88410). It runs in real time, and in turn-based play on
// the computer's turn.
//
// The score of an attack (0x91ed0), with E the unit's psi energy:
//   1000 x max(0, E - initiation cost) / E x chance / 100, or 1000 for the attack it's making;
//   then x max(0, E - upkeep cost) / E;
//   then, with k the weapons in the target's hands and p(unit) its armour slots (5, or 6 for an
//   armour kind of 2), as the original's damage tables (0x1cae18, 0x1cf120) hold 50 everywhere:
//   control x 4T / (T + 400), T = 50k (p(target) + p(attacker));
//   stun    x 2S / (S + 200), S = 50k p(attacker);
//   panic   x 100 / (S + 200).
class UnitAIPsi
{
  public:
	// The score of a psi attack on a target, 0 when it can't be made
	static int score(GameState &state, BattleUnit &u, BattleUnit &target, PsiStatus status,
	                 StateRef<AEquipmentType> bender);
	// Armour slots the damage tables are read for (0x9be20): 6 for armour kind 2, else 5
	static int armourSlots(const BattleUnit &u);
	// Weapons in the unit's hands with a known payload (0x9bca0)
	static int heldWeapons(const BattleUnit &u);
	// The type multiplier on a score, as above
	static int typeScore(int baseScore, PsiStatus status, int weapons, int attackerSlots,
	                     int targetSlots);
	// The Mind Bender in the unit's right hand, else its left, else none (0x88830)
	static sp<AEquipment> heldBender(const BattleUnit &u);
	// Whether the unit may be a target at all: up, in the battle, and either hostile to the
	// attacker's side and seen by it, or of its own side (0x92159)
	static bool candidate(GameState &state, BattleUnit &u, BattleUnit &target);
	// The best attack for the unit (0x91ed0). False if none scores above 0
	static bool choose(GameState &state, BattleUnit &u, StateRef<BattleUnit> &target,
	                   PsiStatus &status);
	// Runs the routine for one unit: picks and starts its attack. True if it started one
	static bool think(GameState &state, BattleUnit &u);
	// Whether the routine runs for the unit now: the computer's units that are up, in real time
	// and on their own turn
	static bool runsFor(GameState &state, BattleUnit &u);

	// Runs the routine for the next unit once every one of the original's ticks
	void update(GameState &state);
	// The unit it ran for last, and the last of the original's ticks it ran on. Not saved: after
	// a load it starts again from the first unit
	UString lastUnit;
	uint64_t lastTick = 0;
};

} // namespace OpenApoc
