#pragma once
#include "game/state/battle/ai/unitai.h"
#include "game/state/gametime.h"
#include "game/state/rules/agenttype.h"
#include "library/sp.h"
#include "library/vec.h"

namespace OpenApoc
{

class BattleUnit;
class AIMovement;

// AI that handles unit's behavior (Aggressive, Normal, Cautious)
//
// Ported from the original's per-unit routine (TACP.EXE 0x65d70), run in real time every half
// second for each unit:
// - normal: a unit idling behind cover pops up to fire and ducks back down (0x6a730); it goes
//   to and holds the best spot next to it, and steps out to a tile with a line of fire when it
//   has none (0x69c30);
// - evasive: the unit falls back, running, to the best spot near it to fight from (0x691b0,
//   0x66fd0), found by the original's spot search (0x67110, 0x673a0), and runs whenever it moves
//   in a fight;
// - aggressive: the unit chases the enemy it was ordered to attack until it can shoot at it
//   (0x66e10, 0x6ad60, 0x401c0);
// - any setting: an attack order sends the unit after the target (0x3df95), and a player's order
//   is followed for a while before the behaviour takes over again (+0x28a).
// The target is picked by the original's scores (0x67b60), and a normal unit whose hold at its
// spot runs out steps back into the tile it last stepped out to, when that's next to it (0x6cdd0).
class UnitAIBehavior : public UnitAI
{
  public:
	// Duck-and-pop state, as the original keeps it per unit (+0x2a9)
	enum class CoverState
	{
		// Waiting behind cover for something to shoot
		Idle,
		// Up for a line of fire
		Popped,
		// Just ducked back down (back to Idle on the next think)
		Ducked
	};

	UnitAIBehavior();

	void reset(GameState &state, BattleUnit &u) override;
	std::tuple<AIDecision, bool> think(GameState &state, BattleUnit &u, bool interrupt) override;

	CoverState coverState = CoverState::Idle;
	// Passes left before a unit that lost its enemy stops being alert
	int alertPasses = 0;
	static constexpr int ALERT_PASSES = 3;
	// Passes left in which the unit holds its spot (+0x2a6 set by 0x66fd0: 4 - behaviour)
	int spotPasses = 0;
	// Lets the next think run a pass at once, for the tests
	void runPassNow() { nextPassTicks = 0; }
	// Ticks between passes: 18 of the original's
	static constexpr uint64_t PASS_TICKS = 18 * TICKS_MULTIPLIER;
	// Ticks between spot searches for a unit: the original searches for one unit a tick, every
	// other tick, over its 60 unit slots
	static constexpr uint64_t SPOT_TICKS = 120 * TICKS_MULTIPLIER;

	// The original's rules, public for the tests

	// Height of the cover between the unit and the tile it faces (0x69070): the wall on the
	// shared edge when facing straight along an axis, and the feature in the faced tile. -1 when
	// the faced tile is off the map
	static int coverHeight(const BattleUnit &u);
	// The unit's height kneeling and prone, as the original sets them (0x4d2d0, 0x4d270): 18/32
	// and 6/32 of its full height
	static int kneelHeight(const BattleUnit &u);
	static int proneHeight(const BattleUnit &u);
	// Whether the unit would duck all the way down: it can lie here, and its stance modes are
	// prone or kneeling (0x6a730 checks 0x4d090 and unit +0x224/+0x22a)
	static bool canDuckProne(const BattleUnit &u);
	// Whether ducking hides the unit: the cover is higher than 4/5 of its ducked height
	static bool coverHides(const BattleUnit &u, int cover);
	// The stance to pop up to for a line of fire at the target: kneeling when that is enough,
	// else standing. False when neither has a line
	static bool popStance(const BattleUnit &u, const BattleUnit &target, BodyState &stance);
	// The stance to duck to: prone if the cover is lower than the unit kneeling and it may lie
	// down, else kneeling
	static BodyState duckStance(const BattleUnit &u, int cover);
	// Point the original aims at on a unit: 4/5 of its current height up
	static Vec3<float> aimPoint(const BattleUnit &target);

	// The original's distances, in half tiles: 2 x the longer of dx, dy plus the shorter
	// (0x1f100), and with height counted too (0x1f1f0)
	static int distance2D(Vec3<int> a, Vec3<int> b);
	static int distance3D(Vec3<int> a, Vec3<int> b);
	// Width of the square searched for a spot: 3, 5, 7 or 9 tiles, wider the further the
	// nearest enemy is (0x67110, 0x677e0)
	static int spotSearchSize(GameState &state, BattleUnit &u, const sp<BattleUnit> &target);
	// Height of the cover next to a tile, seen from a place along a straight line (0x214e0): the
	// first obstacle the line meets at or next to the tile. -1 if a full-height obstacle hides
	// the tile before that
	static int coverFrom(BattleUnit &u, Vec3<int> from, Vec3<int> tile);
	// Score of a tile as a spot to fight from (0x673a0); 0 or less if it's no good
	static int spotScore(GameState &state, BattleUnit &u, Vec3<int> tile, bool holding);
	// Whether the tile can be a spot at all (0x67110): free, reachable, next to cover, not
	// someone else's spot or destination, no fire or smoke
	static bool spotCandidate(GameState &state, BattleUnit &u, Vec3<int> tile);
	// Searches for the unit's spot and stores it on the unit
	static void findSpot(GameState &state, BattleUnit &u, const sp<BattleUnit> &target,
	                     bool holding);
	// The run for cover a unit makes when it reacts in turn-based play (0xbd3e0, 0xbd540), or
	// nothing: an evasive unit when it can afford the way to its spot, a normal one when it also
	// can't fire (status says which hands could) or can't afford both, an aggressive one never
	static sp<AIMovement> reactionCover(GameState &state, BattleUnit &u,
	                                    const sp<BattleUnit> &target, WeaponStatus status);
	// Whether an evasive (or normal) unit should fall back to its spot (0x691b0): the target
	// is far enough compared with the spot, or there is none
	static bool shouldFallBack(GameState &state, BattleUnit &u, const sp<BattleUnit> &target);

	// The original's target choice (0x67b60). The score of an enemy at a distance d (the longest
	// axis between the two units' eyes, 24 a tile across and 40 a level up): (2000 - d)^2 / 1000,
	// then x 1.2 if it targets this unit, x 1.3 if it's the current target and x 1.75 if the
	// unit was ordered to attack it, in that order
	// x 1.3 for the last unit to hit this one and x 1.2 for its remembered threat come after the
	// first and before the current target, as in the original (0x67eb4, 0x67edd)
	static int targetScore(int distance, bool targetsUnit, bool current, bool ordered,
	                       bool hitUnit = false, bool threat = false);
	// The distance targetScore takes
	static int targetDistance(const BattleUnit &u, const BattleUnit &e);
	// The Entropy launcher's item id, and whether a unit is one an alien picks with it (TACP.EXE
	// 0x6bee0, by agent type)
	static const UString ENTROPY_LAUNCHER;
	static bool entropyTarget(const BattleUnit &e);
	// Picks the unit's target and keeps it as the current one: the best-scoring enemy its side
	// sees within 150 half tiles, which the unit sees or has a sight line to. With none, the
	// current target is kept while the unit is stepping out, up or ducked, or holding its spot
	// with the target in sight of its side within 25 half tiles
	StateRef<BattleUnit> pickTarget(GameState &state, BattleUnit &u);
	// The current target (the original's +0x258)
	StateRef<BattleUnit> currentTarget;
	// Whether the unit is alert (TACP.EXE 0x69750): it sees a conscious unit, has a target, is
	// seen by a hostile unit its side sees (0x66c40), or has a hit, a held spot or a step out
	// pending (+0x286, +0x2a6, +0x2a8)
	bool isAlert(GameState &state, const BattleUnit &u) const;
	// The behaviour AI of a unit, if it has one
	static sp<UnitAIBehavior> of(BattleUnit &u);

	// Being hit: where from and when (the original's hit count +0x286 and attacker +0x288). Kept
	// even while the routine isn't running for the unit, as the original counts every hit
	void notifyHit(Vec3<int> position) override;
	bool hitSet = false;
	Vec3<int> hitFrom = {0, 0, 0};
	uint64_t hitTicks = 0;
	// How long a hit is faced: the original clears the count every 40 ticks
	static constexpr uint64_t HIT_TICKS = 40 * TICKS_MULTIPLIER;
	// The last unit to hit this one with a shot (+0x288, set at 0x5db55 from the projectile's
	// firer; nothing clears it)
	StateRef<BattleUnit> hitBy;
	// The remembered threat (+0x289): the last unit to hit this one, copied there when the hit
	// count is reset and the unit has no target and no threat yet (0x65103), or an enemy that
	// sees it and that its side sees (0x72a6d, which the sight routine runs on each sighting;
	// here once a pass). Cleared every 720 ticks (0x6518c)
	StateRef<BattleUnit> threatUnit;
	uint64_t threatClearTicks = 0;
	static constexpr uint64_t THREAT_TICKS = 720 * TICKS_MULTIPLIER;
	// Where a hit came from, when no unit fired it: the threat's place in that case
	bool threatSet = false;
	Vec3<int> threatFrom = {0, 0, 0};
	// The place an idle, alert unit turns to face (0x668c0), in the original's order: the enemy
	// it was ordered to attack when it sees it or has a line to it, its target, where it was just
	// hit from, the nearest enemy it sees, the nearest enemy its side sees that sees it, and an
	// old hit. False if there's none
	bool threatPlace(GameState &state, BattleUnit &u, const sp<BattleUnit> &target,
	                 Vec3<int> &place);
	// The turn to face that place, if the unit is idle and doesn't face it yet
	sp<AIMovement> faceThreat(GameState &state, BattleUnit &u, const sp<BattleUnit> &target);

  private:
	sp<AIMovement> thinkEvasive(GameState &state, BattleUnit &u, const sp<BattleUnit> &target,
	                            bool armed);
	sp<AIMovement> thinkAggressive(GameState &state, BattleUnit &u, bool armed);
	sp<AIMovement> chase(GameState &state, BattleUnit &u, bool closeIn);
	void thinkCover(GameState &state, BattleUnit &u, const sp<BattleUnit> &target, bool armed);
	sp<AIMovement> thinkNormal(GameState &state, BattleUnit &u, sp<BattleUnit> target,
	                           bool armed);

	// Where the unit was when it last thought; moving off starts the cover routine over
	Vec3<int> lastPosition = {-1, -1, -1};
	uint64_t nextPassTicks = 0;
	uint64_t nextSpotTicks = 0;

  public:
	// The sidestep (0x69c30), the original's +0x2a8
	enum class PeekState
	{
		None,
		// Stepping out to, or standing on, a tile with a line of fire
		Peeking,
		// Going back to the spot
		Returning,
		// Stepping back into the last peek tile once the hold at the spot has run out (0x6cdd0)
		Restepping
	};
	PeekState peekState = PeekState::None;
	// Where the unit stepped out from
	Vec3<int> peekFrom = {0, 0, 0};
	// The tile it last stepped out to (+0x2aa)
	bool lastPeekSet = false;
	Vec3<int> lastPeek = {0, 0, 0};
	// The step back into the last peek tile (0x6cdd0): when it's within a tile of the unit and
	// the unit can step into it, the unit's tile becomes its spot and it walks there
	sp<AIMovement> restep(BattleUnit &u);
	// The tile next to the unit, tried straight ones first, from which it has a line of fire at
	// the target and the target is in range (0x69c30). False if there's none
	static bool findPeekTile(GameState &state, BattleUnit &u, const BattleUnit &target,
	                         Vec3<int> &tile);
	// Whether the unit would have a line of fire at the target from a tile
	static bool lineFrom(const BattleUnit &u, Vec3<int> tile, const BattleUnit &target);
	// A wall on the tile's edges or a feature taller than 5 next to it (0x67930)
	static bool nextToCover(BattleUnit &u, Vec3<int> tile);
	// Whether the unit gets to the tile by always stepping to the neighbour nearest it (0x217e0)
	static bool reachableStraight(BattleUnit &u, Vec3<int> tile);

	// Escaping fire and gas (0x69420, 0x69580)
	// The strongest hazard in a tile that harms the unit, on the original's scale (0x49e10):
	// smoke density / 12, alien or stun gas density / 3, fire half its strength
	static int hazardLevel(const BattleUnit &u, Vec3<int> tile);
	// A clear tile to run to: OpenApoc's stand-in for the original's linked route nodes
	static bool findEscapeTile(GameState &state, BattleUnit &u, Vec3<int> &tile);
	// Furthest ring of tiles searched for one
	static constexpr int ESCAPE_RANGE = 6;
	// Starts or follows an escape; the move, if one starts
	sp<AIMovement> escapeHazard(GameState &state, BattleUnit &u);
	// The unit is escaping (+0x28b): it doesn't step out, and goes back if it has stepped out
	bool escaping = false;
};
} // namespace OpenApoc
