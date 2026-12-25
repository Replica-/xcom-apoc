#include "game/state/battle/ai/unitaibehavior.h"
#include "game/state/battle/ai/aidecision.h"
#include "game/state/battle/ai/aitype.h"
#include "game/state/battle/ai/unitaihelper.h"
#include "game/state/battle/ai/unitaivanilla.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battlehazard.h"
#include "game/state/battle/battlemappart.h"
#include "game/state/battle/battleunit.h"
#include "game/state/battle/battleunitmission.h"
#include "game/state/gamestate.h"
#include "game/state/rules/battle/battlemapparttype.h"
#include "game/state/rules/aequipmenttype.h"
#include "game/state/rules/battle/damage.h"
#include "game/state/shared/aequipment.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include "game/state/tilemap/tilemap.h"
#include "game/state/tilemap/tileobject_battlehazard.h"
#include "game/state/tilemap/tileobject_battlemappart.h"
#include <set>
#include "game/state/tilemap/tileobject_battleunit.h"
#include <cfloat>
#include <climits>
#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>

namespace OpenApoc
{

namespace
{
static const std::tuple<AIDecision, bool> NULLTUPLE2 = std::make_tuple(AIDecision(), false);

// Height of the live map part of the given kind in the tile, 0 if there is none
int partHeight(TileMap &map, Vec3<int> pos, TileObject::Type type)
{
	if (!map.isTileInBounds(pos))
	{
		return 0;
	}
	int height = 0;
	for (auto &o : map.getTile(pos)->ownedObjects)
	{
		if (o->getType() != type)
		{
			continue;
		}
		auto part = std::static_pointer_cast<TileObjectBattleMapPart>(o)->getOwner();
		if (part && part->isAlive())
		{
			height = std::max(height, part->type->height);
		}
	}
	return height;
}

// Height of the walls a step from one tile to a neighbour on the same level goes through. "Left"
// walls are on a tile's west edge and "right" walls on its north edge. A diagonal step goes round
// whichever corner is lower
int edgeHeight(TileMap &map, Vec3<int> a, Vec3<int> b)
{
	auto xEdge = [&](Vec3<int> p, Vec3<int> q) {
		return partHeight(map, {std::max(p.x, q.x), p.y, p.z}, TileObject::Type::LeftWall);
	};
	auto yEdge = [&](Vec3<int> p, Vec3<int> q) {
		return partHeight(map, {p.x, std::max(p.y, q.y), p.z}, TileObject::Type::RightWall);
	};
	if (a.x != b.x && a.y == b.y)
	{
		return xEdge(a, b);
	}
	if (a.y != b.y && a.x == b.x)
	{
		return yEdge(a, b);
	}
	if (a.x == b.x && a.y == b.y)
	{
		return 0;
	}
	Vec3<int> viaX = {b.x, a.y, a.z}, viaY = {a.x, b.y, a.z};
	int routeX = std::max(xEdge(a, viaX), yEdge(viaX, b));
	int routeY = std::max(yEdge(a, viaY), xEdge(viaY, b));
	return std::min(routeX, routeY);
}

// A loaded weapon in either hand the unit is allowed to fire (0x614c0 on both hands, and the
// unit's fire setting at +0x226)
bool canShoot(GameState &state, const BattleUnit &u)
{
	if (u.fire_permission_mode == BattleUnit::FirePermissionMode::CeaseFire)
	{
		return false;
	}
	auto e1 = u.agent->getFirstItemInSlot(EquipmentSlotType::RightHand);
	auto e2 = u.agent->getFirstItemInSlot(EquipmentSlotType::LeftHand);
	return (e1 && e1->canFire(state)) || (e2 && e2->canFire(state));
}

bool harmful(const StateRef<BattleUnit> &e)
{
	return e && e->isConscious() && !e->retreated && !e->destroyed &&
	       e->getAIType() != AIType::None && e->getAIType() != AIType::Civilian;
}

// Whether two facings are one of the eight compass points apart
bool oneStepTurn(Vec2<int> from, Vec2<int> to)
{
	auto point = [](Vec2<int> f)
	{ return static_cast<int>(std::lround(std::atan2(f.x, -f.y) / (M_PI / 4))) & 7; };
	int d = std::abs(point(from) - point(to));
	return d == 1 || d == 7;
}

// Whether the enemy faces the place: the direction to it is within 3 of the 16 compass points of
// the enemy's facing (0x63100)
bool facesTowards(const BattleUnit &e, Vec3<int> place)
{
	Vec3<int> from = e.position;
	int dx = place.x - from.x, dy = place.y - from.y;
	if (dx == 0 && dy == 0)
	{
		return true;
	}
	const float sector = (float)M_PI / 8.0f;
	auto index = [&](float angle) { return ((int)std::lround(angle / sector) % 16 + 16) % 16; };
	int to = index(std::atan2((float)dy, (float)dx));
	int facing = index(std::atan2((float)e.facing.y, (float)e.facing.x));
	int diff = std::abs(to - facing);
	if (diff > 8)
	{
		diff = 16 - diff;
	}
	return diff < 4;
}

bool hasGotoMission(const BattleUnit &u, Vec3<int> *target = nullptr)
{
	for (auto &m : u.missions)
	{
		if (m->type == BattleUnitMission::Type::GotoLocation)
		{
			if (target)
			{
				*target = m->targetLocation;
			}
			return true;
		}
	}
	return false;
}

sp<AIMovement> moveTo(BattleUnit &u, AIMovement::Type type, Vec3<int> where)
{
	auto m = mksp<AIMovement>();
	m->type = type;
	m->targetLocation = where;
	// Keep the player's modes: the AI's own speed is BattleUnit::aiRunning
	m->movementMode = u.movement_mode;
	m->kneelingMode = u.kneeling_mode;
	return m;
}
} // namespace

UnitAIBehavior::UnitAIBehavior() { type = Type::Behavior; }

sp<UnitAIBehavior> UnitAIBehavior::of(BattleUnit &u)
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

bool UnitAIBehavior::isAlert(GameState &state, const BattleUnit &u) const
{
	// TACP.EXE 0x69750: a conscious unit in the unit's own seen list
	for (auto &seen : u.visibleUnits)
	{
		if (seen->isConscious())
		{
			return true;
		}
	}
	// a target (+0x258)
	if (currentTarget)
	{
		return true;
	}
	// 0x66c40: a conscious unit hostile to this one, either way round, that this unit's side sees
	// and that has this unit in its own seen list
	auto &battle = *state.current_battle;
	StateRef<BattleUnit> self(&state, u.id);
	auto sideSees = battle.visibleUnits.find(u.owner);
	if (sideSees != battle.visibleUnits.end())
	{
		for (auto &other : sideSees->second)
		{
			if (!other->isConscious() || other->visibleUnits.find(self) == other->visibleUnits.end())
			{
				continue;
			}
			if (u.owner->isRelatedTo(other->owner) == Organisation::Relation::Hostile ||
			    other->owner->isRelatedTo(u.owner) == Organisation::Relation::Hostile)
			{
				return true;
			}
		}
	}
	// a hit not faced yet (+0x286), a held spot (+0x2a6), a step out (+0x2a8)
	return hitSet || spotPasses > 0 || peekState != PeekState::None;
}

int UnitAIBehavior::targetScore(int distance, bool targetsUnit, bool current, bool ordered,
                                bool hitUnit, bool threat)
{
	int score = (2000 - distance) * (2000 - distance) / 1000;
	if (targetsUnit)
	{
		score = score * 120 / 100;
	}
	// The last unit to hit this one (+0x288, 0x67eb4), then the remembered threat (+0x289,
	// 0x67edd)
	if (hitUnit)
	{
		score = score * 130 / 100;
	}
	if (threat)
	{
		score = score * 120 / 100;
	}
	if (current)
	{
		score = score * 130 / 100;
	}
	if (ordered)
	{
		score = score * 175 / 100;
	}
	return score;
}

const UString UnitAIBehavior::ENTROPY_LAUNCHER = "AEQUIPMENTTYPE_ENTROPY_LAUNCHER";

bool UnitAIBehavior::entropyTarget(const BattleUnit &e)
{
	// 0x6bee0 takes battle unit types (+0x0) 0, 14-20, 22-24 and 27, unless +0x96 is 2. The battle
	// type is the city agent type's last word (UFO2P.EXE table 0xf3ed0 +0x68, copied into
	// scenario/unit.dat at 0xad70e). +0x96 is the agent's +0xb3, 0 or 1 for the gender and 2 for
	// an android (set at 0x793b5 for the Android type, kept by the androids X-COM hires; the
	// hourly training skips them, 0x6c07b). So: X-COM's agents but not its androids, X-COM's
	// scientists, police and their chief, cultists and their leader, politicians, corporate
	// hoods, gangsters and their leader, and building security. Battle type 18 has no city type;
	// 21 (the corporate boss), 25 (androids), 26 (Greys), civilians and aliens are left alone.
	static const std::set<UString> types = {
	    "AGENTTYPE_X-COM_AGENT_HUMAN", "AGENTTYPE_X-COM_AGENT_HYBRID",
	    "AGENTTYPE_X-COM_BIOCHEMIST",  "AGENTTYPE_X-COM_MECHANIC",
	    "AGENTTYPE_X-COM_QUANTUM_PHYSICIST",
	    "AGENTTYPE_POLICE",            "AGENTTYPE_CHIEF_OF_POLICE",
	    "AGENTTYPE_CULTIST",           "AGENTTYPE_CULT_LEADER",
	    "AGENTTYPE_POLITICIAN",        "AGENTTYPE_CORPORATE_HOOD",
	    "AGENTTYPE_GANGSTER",          "AGENTTYPE_GANG_LEADER",
	    "AGENTTYPE_BUILDING_SECURITY"};
	return e.agent && e.agent->type && types.count(e.agent->type.id) > 0;
}

int UnitAIBehavior::targetDistance(const BattleUnit &u, const BattleUnit &e)
{
	// 0x67b60: from 4/5 of each unit's current height up, the longest of the three axes
	auto d = glm::abs(aimPoint(e) - aimPoint(u));
	return std::max({(int)(d.x * 24.0f), (int)(d.y * 24.0f), (int)(d.z * 40.0f)});
}

StateRef<BattleUnit> UnitAIBehavior::pickTarget(GameState &state, BattleUnit &u)
{
	auto &sideSees = state.current_battle->visibleEnemies[u.owner];
	Vec3<int> pos = u.position;
	StateRef<BattleUnit> best;
	int bestScore = 0;
	// The weapon in the right hand if it can be used, else the left (0x67bb3, 0x614c0). If it
	// fires something that explodes (the weapon table's word at 0x2b1f18), an enemy its blast
	// would make unsafe to fire at scores a twentieth (0x67f57 calls 0x613d0)
	StateRef<AEquipmentType> blast;
	bool entropy = false;
	{
		auto weapon = u.agent->getFirstItemInSlot(EquipmentSlotType::RightHand);
		if (!weapon || !weapon->canFire(state))
		{
			weapon = u.agent->getFirstItemInSlot(EquipmentSlotType::LeftHand);
		}
		if (weapon && weapon->canFire(state))
		{
			auto payload = weapon->getPayloadType();
			if (payload && payload->damage_type && payload->damage_type->explosive)
			{
				blast = payload;
				// The Entropy launcher, item type 45 (0x67d24)
				entropy = weapon->type.id == ENTROPY_LAUNCHER;
			}
		}
	}
	bool alien = u.owner == state.getAliens();
	for (auto &e : sideSees)
	{
		// An enemy that is up, that the unit's side sees, within 150 half tiles (0x1f100)
		if (!harmful(e) || distance2D(pos, e->position) >= 150)
		{
			continue;
		}
		// An alien doesn't pick a unit that has a Brainsucker on its head (0x67d06: unit +0x2e,
		// set when one latches on)
		if (alien && e->brainSucker)
		{
			continue;
		}
		// With the Entropy launcher only an alien picks a target, and only a unit the enzyme is
		// for (0x67d2a, 0x6bee0)
		if (entropy && (!alien || !entropyTarget(*e)))
		{
			continue;
		}
		int score = targetScore(targetDistance(u, *e), e->focusUnit && e->focusUnit->id == u.id,
		                        currentTarget == e, u.focusUnit == e, hitBy == e,
		                        threatUnit == e);
		if (blast && UnitAIVanilla::blastUnsafe(state, u, *blast, e->position))
		{
			score = score * 5 / 100;
		}
		if (best && score <= bestScore)
		{
			continue;
		}
		// The unit sees it (0x66bf0), or has a sight line to it (0x68570)
		if (u.visibleEnemies.find(e) == u.visibleEnemies.end() &&
		    !u.hasEyeLineToUnit(*e))
		{
			continue;
		}
		best = e;
		bestScore = score;
	}
	// With nothing found, the current target is kept while the unit is stepping out, up or
	// ducked, or holding its spot with the target close and in sight of its side
	if (!best && harmful(currentTarget))
	{
		bool busy = peekState != PeekState::None || coverState != CoverState::Idle;
		bool holding = spotPasses > 0 && u.aiSpotSet && pos == u.aiSpot &&
		               sideSees.find(currentTarget) != sideSees.end() &&
		               distance2D(pos, currentTarget->position) < 25;
		if ((busy && canShoot(state, u)) || holding)
		{
			best = currentTarget;
		}
	}
	currentTarget = best;
	return best;
}

sp<AIMovement> UnitAIBehavior::restep(BattleUnit &u)
{
	Vec3<int> pos = u.position;
	auto d = glm::abs(lastPeek - pos);
	if (!lastPeekSet || lastPeek == pos || d.x > 1 || d.y > 1 || d.z > 1)
	{
		return nullptr;
	}
	auto &map = u.tileObject->map;
	BattleUnitTileHelper helper{map, u};
	if (!map.isTileInBounds(lastPeek) ||
	    !helper.canEnterTile(map.getTile(pos), map.getTile(lastPeek)))
	{
		return nullptr;
	}
	peekState = PeekState::Restepping;
	u.aiSpotSet = true;
	u.aiSpot = pos;
	u.aiDisplaced = true;
	return moveTo(u, AIMovement::Type::GetInRange, lastPeek);
}

void UnitAIBehavior::reset(GameState &, BattleUnit &) {}

int UnitAIBehavior::coverHeight(const BattleUnit &u)
{
	auto &map = u.tileObject->map;
	Vec3<int> pos = u.position;
	Vec3<int> front = pos + Vec3<int>{u.facing.x, u.facing.y, 0};
	if (front.x < 0 || front.y < 0 || front.x >= map.size.x || front.y >= map.size.y)
	{
		return -1;
	}
	int height = 0;
	// Facing straight north/south: the wall on the edge the two tiles share (a "right" wall is
	// on a tile's north edge); east/west likewise with "left" walls on the west edge
	if (u.facing.x == 0 && u.facing.y != 0)
	{
		height = partHeight(map, u.facing.y < 0 ? pos : front, TileObject::Type::RightWall);
	}
	else if (u.facing.y == 0 && u.facing.x != 0)
	{
		height = partHeight(map, u.facing.x < 0 ? pos : front, TileObject::Type::LeftWall);
	}
	return std::max(height, partHeight(map, front, TileObject::Type::Feature));
}

int UnitAIBehavior::kneelHeight(const BattleUnit &u)
{
	return u.agent->type->bodyType->maxHeight * 18 / 32;
}

int UnitAIBehavior::proneHeight(const BattleUnit &u)
{
	return u.agent->type->bodyType->maxHeight * 6 / 32;
}

bool UnitAIBehavior::canDuckProne(const BattleUnit &u)
{
	return u.agent->isBodyStateAllowed(BodyState::Prone) && u.canProne(u.position, u.facing) &&
	       (u.movement_mode == MovementMode::Prone || u.kneeling_mode == KneelingMode::Kneeling);
}

bool UnitAIBehavior::coverHides(const BattleUnit &u, int cover)
{
	int ducked = canDuckProne(u) ? proneHeight(u) : kneelHeight(u);
	return cover > ducked * 4 / 5;
}

Vec3<float> UnitAIBehavior::aimPoint(const BattleUnit &target)
{
	int height = target.agent->type->bodyType->muzzleZPosition.at(target.current_body_state);
	return target.position + Vec3<float>{0.0f, 0.0f, (float)(height * 4 / 5) / 40.0f};
}

bool UnitAIBehavior::popStance(const BattleUnit &u, const BattleUnit &target, BodyState &stance)
{
	auto to = aimPoint(target);
	// The original tries standing, then kneeling, and keeps kneeling if that has a line
	bool standing = u.agent->isBodyStateAllowed(BodyState::Standing) &&
	                u.hasLineFromPosition(u.getMuzzleLocation(BodyState::Standing), to);
	bool kneeling = u.agent->isBodyStateAllowed(BodyState::Kneeling) &&
	                u.hasLineFromPosition(u.getMuzzleLocation(BodyState::Kneeling), to);
	if (kneeling)
	{
		stance = BodyState::Kneeling;
		return true;
	}
	if (standing)
	{
		stance = BodyState::Standing;
		return true;
	}
	return false;
}

BodyState UnitAIBehavior::duckStance(const BattleUnit &u, int cover)
{
	return cover < kneelHeight(u) && canDuckProne(u) ? BodyState::Prone : BodyState::Kneeling;
}

int UnitAIBehavior::distance2D(Vec3<int> a, Vec3<int> b)
{
	int dx = std::abs(a.x - b.x), dy = std::abs(a.y - b.y);
	return 2 * std::max(dx, dy) + std::min(dx, dy);
}

int UnitAIBehavior::distance3D(Vec3<int> a, Vec3<int> b)
{
	int flat = distance2D(a, b);
	int up = 2 * std::abs(a.z - b.z);
	return (4 * std::max(flat, up) + 2 * std::min(flat, up)) / 4;
}

int UnitAIBehavior::spotSearchSize(GameState &state, BattleUnit &u, const sp<BattleUnit> &target)
{
	Vec3<int> pos = u.position;
	int d = 20;
	if (target && target->isConscious())
	{
		d = distance3D(target->position, pos) / 2;
	}
	if (d > 19)
	{
		for (auto &e : state.current_battle->visibleEnemies[u.owner])
		{
			if (e->isConscious())
			{
				d = std::min(d, distance3D(e->position, pos) / 2);
			}
		}
	}
	// In turn-based play every unit searches the widest square (0x6719a); a normal unit in real
	// time only looks at the tiles round it
	if (state.current_battle->mode == Battle::Mode::TurnBased)
	{
		return 9;
	}
	if (u.originalBehaviour() == 1)
	{
		return 3;
	}
	return d > 14 ? 9 : d > 9 ? 7 : d > 5 ? 5 : 3;
}

int UnitAIBehavior::coverFrom(BattleUnit &u, Vec3<int> from, Vec3<int> tile)
{
	auto &map = u.tileObject->map;
	Vec3<int> delta = tile - from;
	int steps = std::max({std::abs(delta.x), std::abs(delta.y), std::abs(delta.z)});
	int cover = 0;
	bool found = false;
	Vec3<int> prev = from;
	for (int i = 1; i <= steps; i++)
	{
		Vec3<int> cur = {from.x + (int)std::lround((float)delta.x * i / steps),
		                 from.y + (int)std::lround((float)delta.y * i / steps),
		                 from.z + (int)std::lround((float)delta.z * i / steps)};
		// On the tile's level: the walls stepped through, else a feature taller than 7. On
		// another level, a floor blocks the line
		int obstacle = 0;
		if (cur.z == prev.z)
		{
			obstacle = edgeHeight(map, prev, cur);
		}
		else if (partHeight(map, cur.z > prev.z ? cur : prev, TileObject::Type::Ground) > 0)
		{
			obstacle = 39;
		}
		if (obstacle == 0)
		{
			int feature = partHeight(map, cur, TileObject::Type::Feature);
			if (feature > 7)
			{
				obstacle = feature;
			}
		}
		if (obstacle != 0)
		{
			cover = obstacle;
			found = true;
		}
		if (cur == tile)
		{
			return cover;
		}
		bool next = std::abs(cur.x - tile.x) < 2 && std::abs(cur.y - tile.y) < 2 &&
		            std::abs(cur.z - tile.z) < 2;
		if (next)
		{
			if (found)
			{
				return cover;
			}
		}
		else
		{
			if (cover > 38)
			{
				return -1;
			}
			cover = 0;
			found = false;
		}
		prev = cur;
	}
	return cover;
}

bool UnitAIBehavior::nextToCover(BattleUnit &u, Vec3<int> c)
{
	// A wall on one of its edges, or a feature taller than 5 next to it (0x67930)
	auto &map = u.tileObject->map;
	if (partHeight(map, c, TileObject::Type::LeftWall) > 0 ||
	    partHeight(map, c, TileObject::Type::RightWall) > 0 ||
	    partHeight(map, c + Vec3<int>{1, 0, 0}, TileObject::Type::LeftWall) > 0 ||
	    partHeight(map, c + Vec3<int>{0, 1, 0}, TileObject::Type::RightWall) > 0)
	{
		return true;
	}
	for (int dx = -1; dx <= 1; dx++)
	{
		for (int dy = -1; dy <= 1; dy++)
		{
			if ((dx || dy) &&
			    partHeight(map, c + Vec3<int>{dx, dy, 0}, TileObject::Type::Feature) > 5)
			{
				return true;
			}
		}
	}
	return false;
}

bool UnitAIBehavior::lineFrom(const BattleUnit &u, Vec3<int> tile, const BattleUnit &target)
{
	auto &map = u.tileObject->map;
	if (!map.isTileInBounds(tile))
	{
		return false;
	}
	auto from =
	    map.getTile(tile)->getRestingPosition(u.isLarge()) +
	    Vec3<float>{0.0f, 0.0f,
	                (float)u.agent->type->bodyType->muzzleZPosition.at(u.current_body_state) /
	                    40.0f};
	return u.hasLineFromPosition(from, aimPoint(target));
}

bool UnitAIBehavior::findPeekTile(GameState &state, BattleUnit &u, const BattleUnit &target,
                                  Vec3<int> &tile)
{
	auto &map = u.tileObject->map;
	// The target must be in range of a weapon in hand, measured from where the unit is
	bool inRange = false;
	for (auto slot : {EquipmentSlotType::RightHand, EquipmentSlotType::LeftHand})
	{
		auto e = u.agent->getFirstItemInSlot(slot);
		if (e && e->canFire(state, aimPoint(target)))
		{
			inRange = true;
		}
	}
	if (!inRange)
	{
		return false;
	}
	// The original's compass from north clockwise, tried straight ones first: 0, 2, 4, 6, 1, 3,
	// 5, 7 (0x1b2468)
	static const Vec2<int> compass[8] = {{0, -1}, {1, -1}, {1, 0},  {1, 1},
	                                     {0, 1},  {-1, 1}, {-1, 0}, {-1, -1}};
	static const int order[8] = {0, 2, 4, 6, 1, 3, 5, 7};
	BattleUnitTileHelper helper{map, u};
	Vec3<int> pos = u.position;
	for (int i : order)
	{
		Vec3<int> t = pos + Vec3<int>{compass[i].x, compass[i].y, 0};
		if (!map.isTileInBounds(t) ||
		    !helper.canEnterTile(map.getTile(pos), map.getTile(t)) ||
		    !lineFrom(u, t, target))
		{
			continue;
		}
		tile = t;
		return true;
	}
	return false;
}

bool UnitAIBehavior::spotCandidate(GameState &state, BattleUnit &u, Vec3<int> c)
{
	auto &map = u.tileObject->map;
	if (!map.isTileInBounds(c))
	{
		return false;
	}
	auto tile = map.getTile(c);
	// Free to stand in
	if (!tile->getCanStand(false) ||
	    !tile->getPassable(false, u.agent->type->bodyType->maxHeight) ||
	    tile->getUnitIfPresent(true, false, false, u.tileObject))
	{
		return false;
	}
	// No fire or smoke (0x49e10)
	for (auto &o : tile->ownedObjects)
	{
		if (o->getType() == TileObject::Type::Hazard)
		{
			return false;
		}
	}
	if (!nextToCover(u, c))
	{
		return false;
	}
	// Not another unit's spot or destination (0x67ab0)
	for (auto &o : state.current_battle->units)
	{
		auto &other = o.second;
		if (other.get() == &u || !other->isConscious() || other->retreated)
		{
			continue;
		}
		Vec3<int> goal;
		if ((other->aiSpotSet && other->aiSpot == c) || (hasGotoMission(*other, &goal) && goal == c))
		{
			return false;
		}
	}
	return reachableStraight(u, c);
}

bool UnitAIBehavior::reachableStraight(BattleUnit &u, Vec3<int> c)
{
	// Reachable by heading straight for it, a tile at a time (0x217e0)
	auto &map = u.tileObject->map;
	BattleUnitTileHelper helper{map, u};
	Vec3<int> p = u.position;
	int best = distance3D(p, c);
	for (int steps = 0; p != c && steps < 20; steps++)
	{
		bool moved = false;
		Vec3<int> next = p;
		for (int dx = -1; dx <= 1; dx++)
		{
			for (int dy = -1; dy <= 1; dy++)
			{
				Vec3<int> q = p + Vec3<int>{dx, dy, 0};
				if ((!dx && !dy) || !map.isTileInBounds(q))
				{
					continue;
				}
				int d = distance3D(q, c);
				if (d < best && helper.canEnterTile(map.getTile(p), map.getTile(q), true))
				{
					best = d;
					next = q;
					moved = true;
				}
			}
		}
		if (!moved)
		{
			return false;
		}
		p = next;
	}
	return p == c;
}

int UnitAIBehavior::spotScore(GameState &state, BattleUnit &u, Vec3<int> c, bool holding)
{
	auto &battle = *state.current_battle;
	Vec3<int> pos = u.position;
	int minCover = 39;
	bool seen = false;
	int far = 15;
	for (auto &o : battle.units)
	{
		auto &e = o.second;
		if (e.get() == &u || !e->isConscious() || e->retreated || e->destroyed ||
		    u.owner->isRelatedTo(e->owner) != Organisation::Relation::Hostile)
		{
			continue;
		}
		// An enemy the unit's side sees, or its target (0x21b30, 0x67760), facing the unit
		// (0x63100) and within 44 half tiles
		StateRef<BattleUnit> ref = {&state, o.first};
		if (battle.visibleEnemies[u.owner].find(ref) == battle.visibleEnemies[u.owner].end() &&
		    u.focusUnit != ref)
		{
			continue;
		}
		if (!facesTowards(*e, pos))
		{
			continue;
		}
		int d = distance2D(e->position, pos);
		if (d > 44)
		{
			continue;
		}
		seen = true;
		far = d / 3;
		int cover = coverFrom(u, e->position, c);
		if (cover == -1)
		{
			continue;
		}
		minCover = std::min(minCover, cover);
		if (minCover == 0)
		{
			break;
		}
	}
	if (minCover == 0 || !seen)
	{
		return 0;
	}
	// Cover taller than the unit counts as full
	int height = u.agent->type->bodyType->muzzleZPosition.at(u.current_body_state);
	int coverScore = minCover > height ? 39 : minCover;
	Vec3<int> ordered = u.orderedPosition.x < 0 ? pos : u.orderedPosition;
	int score = 2 * coverScore + 5 * (20 - distance2D(c, pos)) + 2 * far +
	            2 * (30 - 2 * distance2D(c, ordered));
	// The spot the unit holds is worth 30% more
	if (holding && u.aiSpotSet && c == u.aiSpot)
	{
		score = score * 130 / 100;
	}
	return score;
}

void UnitAIBehavior::findSpot(GameState &state, BattleUnit &u, const sp<BattleUnit> &target,
                              bool holding)
{
	int n = spotSearchSize(state, u, target);
	Vec3<int> pos = u.position;
	int best = 0;
	Vec3<int> bestTile = pos;
	for (int x = pos.x - n / 2; x < pos.x - n / 2 + n; x++)
	{
		for (int y = pos.y - n / 2; y < pos.y - n / 2 + n; y++)
		{
			Vec3<int> c = {x, y, pos.z};
			if (!spotCandidate(state, u, c))
			{
				continue;
			}
			int score = spotScore(state, u, c, holding);
			if (score > best)
			{
				best = score;
				bestTile = c;
			}
		}
	}
	u.aiSpotSet = best > 0;
	u.aiSpot = bestTile;
}

sp<AIMovement> UnitAIBehavior::reactionCover(GameState &state, BattleUnit &u,
                                             const sp<BattleUnit> &target, WeaponStatus status)
{
	// Brainsuckers and Poppers have reactions of their own there (0xc14d0, 0xc1470)
	if (u.originalBehaviour() == 2 || !u.canMove() || !u.tileObject || u.agent->isBrainsucker ||
	    u.agent->type.id == "AGENTTYPE_POPPER")
	{
		return nullptr;
	}
	findSpot(state, u, target, false);
	const Vec3<int> pos = u.position;
	if (!u.aiSpotSet || u.aiSpot == pos)
	{
		return nullptr;
	}
	float cost = 0.0f;
	auto &map = u.tileObject->map;
	auto path = state.current_battle->findShortestPath(pos, u.aiSpot, BattleUnitTileHelper{map, u},
	                                                   false, false, true, 0, true, false, &cost);
	if (path.empty() || path.back() != u.aiSpot)
	{
		return nullptr;
	}
	// As the steps are charged
	if (u.movement_mode == MovementMode::Running && u.agent->canRun())
	{
		cost /= 2;
	}
	else if (u.movement_mode == MovementMode::Prone)
	{
		cost = cost * 3 / 2;
	}
	const int run = (int)std::ceil(cost);
	const int timeUnits = u.agent->modified_stats.time_units;
	if (run <= 0 || run > timeUnits)
	{
		return nullptr;
	}
	if (u.originalBehaviour() == 1 && status != WeaponStatus::NotFiring)
	{
		auto weapon = u.agent->getFirstItemInSlot(status == WeaponStatus::FiringLeftHand
		                                              ? EquipmentSlotType::LeftHand
		                                              : EquipmentSlotType::RightHand);
		if (weapon && u.getAttackCost(state, *weapon, target->position) + run <= timeUnits)
		{
			return nullptr;
		}
	}
	u.aiRunning = true;
	return moveTo(u, AIMovement::Type::TakeCover, u.aiSpot);
}

bool UnitAIBehavior::shouldFallBack(GameState &state, BattleUnit &u, const sp<BattleUnit> &target)
{
	if (!u.aiSpotSet || state.gameTime.getTicks() < u.aiObeyUntil)
	{
		return false;
	}
	// Not while lying down, or about to
	if (u.current_body_state == BodyState::Prone ||
	    (u.aiStanceSet && u.aiStance == BodyState::Prone))
	{
		return false;
	}
	if (target && target->isConscious())
	{
		Vec3<int> pos = u.position;
		int toTarget = distance3D(pos, target->position);
		int toSpot = distance3D(pos, u.aiSpot);
		if (toTarget - 2 * toSpot - 2 * u.originalBehaviour() < 10)
		{
			return false;
		}
	}
	return true;
}

sp<AIMovement> UnitAIBehavior::chase(GameState &state, BattleUnit &u, bool closeIn)
{
	// Only after a target the unit's side can see (0x401c0)
	auto focus = u.focusUnit;
	auto &seen = state.current_battle->visibleEnemies[u.owner];
	if (!harmful(focus) || seen.find(focus) == seen.end())
	{
		return nullptr;
	}
	Vec3<int> pos = u.position, goal = focus->position;
	if (pos == goal)
	{
		return nullptr;
	}
	// Close enough to a target that is standing still
	if (closeIn && !focus->isMoving() && distance3D(pos, goal) < 6)
	{
		return nullptr;
	}
	// The target's own tile is taken: head for the free tile next to it nearest the unit
	auto &map = u.tileObject->map;
	Vec3<int> best = goal;
	int bestDistance = INT_MAX;
	for (int dx = -1; dx <= 1; dx++)
	{
		for (int dy = -1; dy <= 1; dy++)
		{
			Vec3<int> t = goal + Vec3<int>{dx, dy, 0};
			if ((!dx && !dy) || !map.isTileInBounds(t))
			{
				continue;
			}
			auto tile = map.getTile(t);
			if (!tile->getCanStand(u.isLarge()) ||
			    tile->getUnitIfPresent(true, false, false, u.tileObject))
			{
				continue;
			}
			int d = distance3D(pos, t);
			if (d < bestDistance)
			{
				bestDistance = d;
				best = t;
			}
		}
	}
	if (best == pos)
	{
		return nullptr;
	}
	Vec3<int> heading;
	if (hasGotoMission(u, &heading) && heading == best)
	{
		return nullptr;
	}
	return moveTo(u, AIMovement::Type::Pursue, best);
}

sp<AIMovement> UnitAIBehavior::thinkEvasive(GameState &state, BattleUnit &u,
                                            const sp<BattleUnit> &target, bool armed)
{
	auto now = state.gameTime.getTicks();
	if (now >= nextSpotTicks)
	{
		findSpot(state, u, target, spotPasses > 0);
		nextSpotTicks = now + SPOT_TICKS;
	}
	if (spotPasses > 0)
	{
		spotPasses--;
	}
	bool obeying = now < u.aiObeyUntil;
	bool moving = hasGotoMission(u);
	if (!u.aiSpotSet)
	{
		// No spot: it runs wherever it goes
		if (moving)
		{
			u.aiRunning = true;
		}
		return nullptr;
	}
	Vec3<int> pos = u.position;
	bool atSpot = pos == u.aiSpot;
	auto goToSpot = [&]() -> sp<AIMovement> {
		// 0x66fd0: hold the spot for 4 passes, running there if it isn't on it
		if (obeying)
		{
			return nullptr;
		}
		spotPasses = 4 - u.originalBehaviour();
		Vec3<int> heading;
		if (atSpot || (hasGotoMission(u, &heading) && heading == u.aiSpot))
		{
			return nullptr;
		}
		u.aiRunning = true;
		return moveTo(u, AIMovement::Type::TakeCover, u.aiSpot);
	};
	if (shouldFallBack(state, u, target))
	{
		return goToSpot();
	}
	if (!armed)
	{
		if (!moving && !atSpot)
		{
			return goToSpot();
		}
		if (moving)
		{
			u.aiRunning = true;
		}
		return nullptr;
	}
	if (moving && !target)
	{
		u.aiRunning = true;
	}
	return nullptr;
}

sp<AIMovement> UnitAIBehavior::thinkAggressive(GameState &state, BattleUnit &u, bool armed)
{
	// The target picked at the start of this pass
	auto target = currentTarget;
	if (hasGotoMission(u))
	{
		// On the move it runs only with nothing to shoot with or at; otherwise it keeps the
		// player's pace (0x65d70, 0x6638f)
		u.aiRunning = !armed || !target;
		return nullptr;
	}
	if (!harmful(u.focusUnit))
	{
		return nullptr;
	}
	// Stays where it can shoot the target (0x6ad60), else goes after it (0x66e10)
	auto &seen = state.current_battle->visibleEnemies[u.owner];
	if (armed && seen.find(u.focusUnit) != seen.end() &&
	    u.canAttackUnit(state, u.focusUnit) != WeaponStatus::NotFiring)
	{
		return nullptr;
	}
	return chase(state, u, true);
}

void UnitAIBehavior::thinkCover(GameState &state, BattleUnit &u, const sp<BattleUnit> &target,
                                bool armed)
{
	// Only for units that can kneel and stand, while idle at their spot, and not halfway
	// through a stance change
	if (!u.agent->isBodyStateAllowed(BodyState::Kneeling) ||
	    !u.agent->isBodyStateAllowed(BodyState::Standing) || !u.missions.empty() ||
	    u.isMoving() || u.current_body_state != u.target_body_state)
	{
		return;
	}
	// Following the player's order: back to the modes' stance (0x6a730's end). A unit whose
	// setting changed while it was up or ducked gets the same (0x65d70 sets +0x28a for it)
	bool normal = u.behavior_mode == BattleUnit::BehaviorMode::Normal;
	if (state.gameTime.getTicks() < u.aiObeyUntil || !normal)
	{
		coverState = CoverState::Idle;
		u.clearAIStance();
		return;
	}

	if (coverState == CoverState::Ducked)
	{
		coverState = CoverState::Idle;
	}
	if (coverState == CoverState::Idle)
	{
		// Pop up from cover that hides the unit when ducked, kneeling if that gives a line of
		// fire, else standing
		int cover = coverHeight(u);
		BodyState stance;
		if (target && normal && armed && cover >= 0 && coverHides(u, cover) &&
		    popStance(u, *target, stance))
		{
			u.setAIStance(stance);
			coverState = CoverState::Popped;
		}
	}
	else if (coverState == CoverState::Popped)
	{
		// Duck when there is nothing left to shoot from here (but not in the middle of a shot
		// at a target still there)
		bool duck = !target || !normal || !armed ||
		            (!u.isAttacking() &&
		             !u.hasLineFromPosition(u.getMuzzleLocation(), aimPoint(*target)));
		if (duck)
		{
			u.setAIStance(duckStance(u, coverHeight(u)));
			coverState = CoverState::Ducked;
		}
	}
}

sp<AIMovement> UnitAIBehavior::thinkNormal(GameState &state, BattleUnit &u,
                                           sp<BattleUnit> target, bool armed)
{
	auto now = state.gameTime.getTicks();
	bool obeying = now < u.aiObeyUntil;
	bool moving = hasGotoMission(u);
	// Kneeling, standing up or lying down: the unit's height isn't settled yet
	bool changingStance = u.current_body_state != u.target_body_state;
	Vec3<int> pos = u.position;
	auto lineHere = [&]() {
		return target && u.hasLineFromPosition(u.getMuzzleLocation(), aimPoint(*target));
	};

	// The sidestep under way (0x69c30, +0x2a8 = 1 and 2)
	if (peekState == PeekState::Peeking)
	{
		if (moving)
		{
			// Stop as soon as there's a line, once off the spot: standing up to walk can give
			// it a line from the spot that it loses when it kneels there again
			if (!obeying && pos != peekFrom && lineHere())
			{
				return moveTo(u, AIMovement::Type::Stop, pos);
			}
			return nullptr;
		}
		// No line at the target from here: try picking a target again first (0x67b60)
		if (!lineHere())
		{
			target = pickTarget(state, u);
		}
		// Back to the spot, at a run, when there's nothing to shoot from here. The line is from
		// the unit's height (0x69f48 takes +0xce), so wait until it has its stance
		if (changingStance)
		{
			return nullptr;
		}
		// It also goes back when it's been hit (+0x286) or is escaping a hazard (+0x28b)
		if (!target || !armed || obeying || !lineHere() || hitSet || escaping)
		{
			peekState = PeekState::Returning;
			if (pos != peekFrom)
			{
				u.aiRunning = true;
				return moveTo(u, AIMovement::Type::TakeCover, peekFrom);
			}
		}
		return nullptr;
	}
	if (peekState == PeekState::Returning)
	{
		if (!moving)
		{
			peekState = PeekState::None;
		}
		return nullptr;
	}
	// The step back into the peek tile (0x6cdd0, +0x2a8 = 3) waits until the unit gets there
	if (peekState == PeekState::Restepping)
	{
		if (moving)
		{
			return nullptr;
		}
		peekState = PeekState::None;
	}
	// Up or ducked keeps the hold countdown topped up (0x65d70 sets +0x2a6 while +0x2a9 is)
	if (coverState != CoverState::Idle)
	{
		spotPasses = 4 - u.originalBehaviour();
	}
	if (obeying || moving)
	{
		return nullptr;
	}

	if (now >= nextSpotTicks)
	{
		findSpot(state, u, target, spotPasses > 0);
		nextSpotTicks = now + SPOT_TICKS;
	}
	bool atSpot = u.aiSpotSet && pos == u.aiSpot;
	if (atSpot)
	{
		// Hold the spot while there's an enemy or the unit is up or ducked; a few passes after
		// that it goes back where the player sent it (0x66d30, 0x65d70)
		if (target || coverState != CoverState::Idle)
		{
			spotPasses = 4 - u.originalBehaviour();
		}
		else if (spotPasses > 0)
		{
			spotPasses--;
			// The hold has run out away from where the player sent the unit: 0x66d30 sends it
			// back there, but 0x6cdd0 steps it into the tile it last stepped out to instead, if
			// that's next to it, and the tile it leaves becomes its spot
			if (spotPasses == 0 && pos != u.orderedPosition)
			{
				if (auto m = restep(u))
				{
					return m;
				}
			}
		}
		// No line from the spot: step out to a tile next to it that has one (0x69c30, in real
		// time only: 0x66251 skips it in turn-based play). Both lines are from the unit's height
		// (0x6a5fb), so not while it's still changing stance
		Vec3<int> peek;
		if (state.current_battle->mode == Battle::Mode::RealTime && !changingStance && !escaping &&
		    coverState == CoverState::Idle && target && armed && nextToCover(u, pos) &&
		    !lineHere() && findPeekTile(state, u, *target, peek))
		{
			peekState = PeekState::Peeking;
			peekFrom = pos;
			lastPeekSet = true;
			lastPeek = peek;
			u.aiRunning = false;
			u.aiDisplaced = true;
			return moveTo(u, AIMovement::Type::GetInRange, peek);
		}
		return nullptr;
	}
	// Only once the countdown has run out
	if (spotPasses > 0)
	{
		// Away from its spot with the hold running, 0x65d70 sends the unit back where the player
		// sent it (0x66e10, which ends the hold), and 0x6cdd0 steps it into the tile it last
		// stepped out to instead, if that's next to it
		if (pos != u.orderedPosition)
		{
			if (auto m = restep(u))
			{
				spotPasses = 0;
				return m;
			}
		}
		spotPasses--;
		return nullptr;
	}
	// Go to the spot, at a run, by the same test as an evasive unit (0x691b0, 0x66fd0)
	if (u.aiSpotSet && shouldFallBack(state, u, target))
	{
		spotPasses = 4 - u.originalBehaviour();
		u.aiRunning = true;
		u.aiDisplaced = true;
		return moveTo(u, AIMovement::Type::TakeCover, u.aiSpot);
	}
	return nullptr;
}

namespace
{
// Whether a kind of hazard harms the unit (0x49ec0): its body takes damage from it, and so does
// a piece of the armour it wears, if it wears any
bool hazardHarms(const BattleUnit &u, const DamageType &type)
{
	auto takes = [&](const StateRef<DamageModifier> &m)
	{
		auto it = type.modifiers.find(m);
		return it == type.modifiers.end() || it->second > 0;
	};
	if (!takes(u.agent->type->damage_modifier))
	{
		return false;
	}
	bool worn = false;
	for (auto part : {BodyPart::Body, BodyPart::Legs, BodyPart::Helmet, BodyPart::LeftArm,
	                  BodyPart::RightArm})
	{
		auto a = u.agent->getArmor(part);
		if (!a)
		{
			continue;
		}
		worn = true;
		if (takes(a->type->damage_modifier))
		{
			return true;
		}
	}
	return !worn;
}
} // namespace

int UnitAIBehavior::hazardLevel(const BattleUnit &u, Vec3<int> c)
{
	auto &map = u.tileObject->map;
	if (!map.isTileInBounds(c))
	{
		return 0;
	}
	int level = 0;
	for (auto &o : map.getTile(c)->ownedObjects)
	{
		if (o->getType() != TileObject::Type::Hazard)
		{
			continue;
		}
		auto h = std::static_pointer_cast<TileObjectBattleHazard>(o)->getHazard();
		if (!h || !h->damageType || !hazardHarms(u, *h->damageType))
		{
			continue;
		}
		// 0x49e10: smoke counts its density / 12, alien and stun gas density / 3, and fire half
		// its strength from the curve at 0x293050. OpenApoc's fire doesn't follow that curve,
		// which is 6 or more for all but the first and last moments of a fire, so it's taken at
		// its peak
		int l;
		switch (h->damageType->effectType)
		{
			case DamageType::EffectType::Fire:
				l = BattleUnit::BURNING_FROM_FIRE / 2;
				break;
			case DamageType::EffectType::Smoke:
				l = std::max(h->power, 0) / 12;
				break;
			default:
				l = std::max(h->power, 0) / 3;
				break;
		}
		level = std::max(level, l);
	}
	return level;
}

bool UnitAIBehavior::findEscapeTile(GameState &state, BattleUnit &u, Vec3<int> &tile)
{
	// The original picks one of the route nodes linked to the unit's own, starting at a random
	// one, whose place is clear of every hazard that harms the unit (0x69580). OpenApoc keeps no
	// route nodes, so the nearest ring of tiles round the unit on its level with a free, clear
	// tile it can walk straight to stands in for them, and one of those is picked at random
	auto &map = u.tileObject->map;
	Vec3<int> pos = u.position;
	for (int r = 1; r <= ESCAPE_RANGE; r++)
	{
		std::vector<Vec3<int>> found;
		for (int dx = -r; dx <= r; dx++)
		{
			for (int dy = -r; dy <= r; dy++)
			{
				if (std::max(std::abs(dx), std::abs(dy)) != r)
				{
					continue;
				}
				Vec3<int> c = pos + Vec3<int>{dx, dy, 0};
				if (!map.isTileInBounds(c))
				{
					continue;
				}
				auto t = map.getTile(c);
				if (!t->getCanStand(u.isLarge()) ||
				    !t->getPassable(u.isLarge(), u.agent->type->bodyType->maxHeight) ||
				    t->getUnitIfPresent(true, false, false, u.tileObject) ||
				    hazardLevel(u, c) > 0 || !reachableStraight(u, c))
				{
					continue;
				}
				found.push_back(c);
			}
		}
		if (!found.empty())
		{
			tile = found[randBoundsExclusive(state.rng, 0, (int)found.size())];
			return true;
		}
	}
	return false;
}

sp<AIMovement> UnitAIBehavior::escapeHazard(GameState &state, BattleUnit &u)
{
	Vec3<int> pos = u.position;
	sp<AIMovement> movement;
	// Standing still in a hazard stronger than 2 that harms it, the unit makes for a clear place
	// (0x69420, 0x69580). That becomes where it was sent (+0xd2), so it stays there, and +0x28b
	// is set while it goes
	auto start = [&]()
	{
		Vec3<int> to;
		if (!findEscapeTile(state, u, to))
		{
			return;
		}
		u.orderedPosition = to;
		u.aiDisplaced = false;
		escaping = true;
		// A unit stepping out only changes where it's going: the sidestep takes it back first
		if (peekState != PeekState::None)
		{
			return;
		}
		u.aiRunning = true;
		// The hold, the sidestep and the duck end (0x69715)
		if (spotPasses > 0)
		{
			spotPasses = 0;
			coverState = CoverState::Idle;
		}
		movement = moveTo(u, AIMovement::Type::TakeCover, to);
	};
	if (!hasGotoMission(u) && u.isStatic() && hazardLevel(u, pos) > 2)
	{
		start();
	}
	// On the way (0x69492): the escape is over once where the unit is going is clear. If it's
	// standing where it was sent and that is in a hazard, it makes for another place
	if (escaping && !movement)
	{
		Vec3<int> goal = pos;
		hasGotoMission(u, &goal);
		if (hazardLevel(u, goal) == 0)
		{
			escaping = false;
		}
		else if (pos == u.orderedPosition && hazardLevel(u, pos) > 2)
		{
			start();
		}
	}
	return movement;
}

void UnitAIBehavior::notifyHit(Vec3<int> position)
{
	hitSet = true;
	hitFrom = position;
	// The time is taken when the routine next runs: the hit has no clock here
	hitTicks = 0;
}

bool UnitAIBehavior::threatPlace(GameState &state, BattleUnit &u, const sp<BattleUnit> &target,
                                 Vec3<int> &place)
{
	auto &battle = *state.current_battle;
	auto now = state.gameTime.getTicks();
	// A hit is faced for up to 40 ticks; then, if there's no target and no other threat yet,
	// where it came from becomes the threat (the original's 40-tick reset of +0x286)
	if (hitSet && hitTicks == 0)
	{
		hitTicks = now;
	}
	if (hitSet && now >= hitTicks + HIT_TICKS)
	{
		hitSet = false;
		// 0x65103 copies the attacker (+0x288) into +0x289 when the unit has no target and no
		// threat yet. A hit with no firer leaves its place instead
		if (!target && !threatSet && !harmful(threatUnit))
		{
			if (harmful(hitBy))
			{
				threatUnit = hitBy;
			}
			else
			{
				threatSet = true;
				threatFrom = hitFrom;
			}
		}
	}
	auto sideSees = [&](const StateRef<BattleUnit> &e)
	{
		auto it = battle.visibleEnemies.find(u.owner);
		return it != battle.visibleEnemies.end() && it->second.count(e) > 0;
	};
	// The enemy it was ordered to attack, if it sees it, or its side does and it has a line from
	// its eyes to the enemy's (0x68570)
	if (harmful(u.focusUnit) &&
	    (u.visibleEnemies.count(u.focusUnit) > 0 ||
	     (sideSees(u.focusUnit) && u.hasEyeLineToUnit(*u.focusUnit))))
	{
		place = u.focusUnit->position;
		return true;
	}
	// Its target
	if (target)
	{
		place = target->position;
		return true;
	}
	// Where it was just hit from
	if (hitSet)
	{
		place = hitFrom;
		return true;
	}
	// The enemy it sees, the nearest standing in for the freshest of its sightings (0x66ba0)
	Vec3<int> pos = u.position;
	int best = INT_MAX;
	for (auto &e : u.visibleEnemies)
	{
		if (!harmful(e))
		{
			continue;
		}
		int d = distance3D(pos, e->position);
		if (d < best)
		{
			best = d;
			place = e->position;
		}
	}
	if (best < INT_MAX)
	{
		return true;
	}
	// An enemy its side sees that sees it (0x66c40)
	auto it = battle.visibleEnemies.find(u.owner);
	if (it != battle.visibleEnemies.end())
	{
		for (auto &e : it->second)
		{
			if (!harmful(e) || e->visibleUnits.count({&state, u.id}) == 0)
			{
				continue;
			}
			int d = distance3D(pos, e->position);
			if (d < best)
			{
				best = d;
				place = e->position;
			}
		}
	}
	if (best < INT_MAX)
	{
		return true;
	}
	// The remembered threat (+0x289), if it's up, else where an old hit came from
	if (harmful(threatUnit))
	{
		place = threatUnit->position;
		return true;
	}
	if (threatSet)
	{
		place = threatFrom;
		return true;
	}
	return false;
}

sp<AIMovement> UnitAIBehavior::faceThreat(GameState &state, BattleUnit &u,
                                          const sp<BattleUnit> &target)
{
	// Only when the unit is doing nothing and isn't following a player's order (0x65ea3: no
	// move, no action, +0x28a clear)
	Vec3<int> place;
	if (!threatPlace(state, u, target, place))
	{
		return nullptr;
	}
	if (!u.missions.empty() || u.isAttacking() || !u.isStatic() ||
	    state.gameTime.getTicks() < u.aiObeyUntil)
	{
		return nullptr;
	}
	Vec3<int> pos = u.position;
	if (place.x == pos.x && place.y == pos.y)
	{
		return nullptr;
	}
	auto facings = u.agent->getAllowedFacings();
	if (facings && facings->size() < 2)
	{
		return nullptr;
	}
	auto wanted = BattleUnitMission::getFacing(u, place);
	if (wanted == u.facing)
	{
		return nullptr;
	}
	// A turn of one step out of eight, started from standing still, is called off (0x65eaf,
	// 0x6df30: the goal facing +0xf2 is put back to the facing +0xee, and in turn-based play the
	// TU it took is given back) when the unit lies prone (0x6de40: +0x21c = 2), or when its target
	// takes up two tiles on an axis (0x6deb0: +0xc0 or +0xc2 = 2, a large or prone unit), unless
	// it was ordered to attack another enemy that is up and that its side sees
	if (u.goalFacing == u.facing && oneStepTurn(u.facing, wanted))
	{
		if (u.current_body_state == BodyState::Prone)
		{
			return nullptr;
		}
		auto &battle = *state.current_battle;
		auto sides = battle.visibleEnemies.find(u.owner);
		bool ordered = u.focusUnit && u.focusUnit->isConscious() && !u.focusUnit->destroyed &&
		               u.focusUnit != target && sides != battle.visibleEnemies.end() &&
		               sides->second.count(u.focusUnit) > 0;
		if (!ordered && target && target->isConscious() &&
		    (target->isLarge() || target->current_body_state == BodyState::Prone))
		{
			return nullptr;
		}
	}
	return UnitAIHelper::getTurnMovement(state, u, place);
}

std::tuple<AIDecision, bool> UnitAIBehavior::think(GameState &state, BattleUnit &u, bool interrupt)
{
	std::ignore = interrupt;
	// The routine runs for units that are up: in real time for every unit, and in turn-based
	// play only for the computer's units on their own turn (0x64f9e: the unit's organisation
	// +0x20 and controller +0x24 must be the acting ones, 0x27a0ec and 0x27a0eb, and the acting
	// controller must be the computer's, 0xe6d64), so the player's units never run it there
	auto &battle = *state.current_battle;
	active = u.isConscious() &&
	         (battle.mode == Battle::Mode::RealTime ||
	          (u.owner == battle.currentActiveOrganisation && u.owner != battle.currentPlayer));
	if (!active)
	{
		coverState = CoverState::Idle;
		return NULLTUPLE2;
	}

	// The original runs a unit's routine once every 18 of its ticks, half a second (0x64feb:
	// unit index mod 18 against the tick count)
	auto now = state.gameTime.getTicks();
	if (now < nextPassTicks)
	{
		return NULLTUPLE2;
	}
	nextPassTicks = now + PASS_TICKS;

	Vec3<int> pos = u.position;
	// The remembered threat (+0x289) is cleared every 720 ticks (0x6518c), and set to an enemy
	// that sees the unit and that its side sees (0x72a6d). The original sets it as each sighting
	// is made; here the nearest such enemy is taken once a pass
	if (now >= threatClearTicks)
	{
		threatUnit.clear();
		threatClearTicks = now + THREAT_TICKS;
	}
	{
		auto sides = battle.visibleEnemies.find(u.owner);
		int best = INT_MAX;
		if (sides != battle.visibleEnemies.end())
		{
			for (auto &e : sides->second)
			{
				if (!harmful(e) || e->visibleUnits.count({&state, u.id}) == 0)
				{
					continue;
				}
				int d = distance3D(pos, e->position);
				if (d < best)
				{
					best = d;
					threatUnit = e;
				}
			}
		}
	}
	// Where the unit starts counts as where it was sent until the player sends it somewhere
	if (u.orderedPosition.x < 0)
	{
		u.orderedPosition = pos;
	}
	// A move order's own destination (a group move gives each unit its own tile)
	if (u.aiMoveOrdered)
	{
		Vec3<int> goal;
		if (hasGotoMission(u, &goal))
		{
			u.orderedPosition = goal;
		}
		u.aiMoveOrdered = false;
		escaping = false;
	}
	// First, a unit standing in fire or gas makes for a clear place (0x65d8a calls 0x69420)
	if (auto m = escapeHazard(state, u))
	{
		lastPosition = pos;
		return std::make_tuple(AIDecision(nullptr, m), false);
	}
	// Moving off starts the cover routine over (0x66e10 clears the duck state)
	if (pos != lastPosition)
	{
		coverState = CoverState::Idle;
		lastPosition = pos;
	}

	auto target = pickTarget(state, u);
	// The unit stays alert for a few passes after it loses its enemy (the original's countdown
	// at unit +0x2a6, 4 - behaviour, refreshed while it is up out of cover), then goes back to
	// the stance and pace its modes give, as the original resets its wanted body state when the
	// unit isn't alert (0x65d70, 0x69750). A target it was ordered to attack keeps it alert, and
	// so does a hit it hasn't turned to yet
	if (target || coverState == CoverState::Popped || harmful(u.focusUnit) || hitSet)
	{
		alertPasses = ALERT_PASSES;
	}
	else if (alertPasses > 0)
	{
		alertPasses--;
	}
	// Holding a spot or stepping out keeps the unit alert too (+0x2a6, +0x2a8)
	if (!target && alertPasses == 0 && !u.aiAttackOrdered && spotPasses == 0 &&
	    peekState == PeekState::None)
	{
		coverState = CoverState::Idle;
		u.clearAIStance();
		u.aiRunning = false;
		threatSet = false;
		// Back to where the player sent it, if the AI took it away (0x65d70 resumes the move
		// to the unit's goal when it isn't alert, 0x66e10)
		if (u.aiDisplaced && u.missions.empty() && pos != u.orderedPosition)
		{
			u.aiDisplaced = false;
			return std::make_tuple(
			    AIDecision(nullptr, moveTo(u, AIMovement::Type::Patrol, u.orderedPosition)),
			    false);
		}
		return NULLTUPLE2;
	}

	bool armed = canShoot(state, u);
	sp<AIMovement> movement;
	// An attack order sends the unit after the target (0x3df95, 0x401c0) when it can't shoot it
	// from where it is
	if (u.aiAttackOrdered)
	{
		u.aiAttackOrdered = false;
		if (harmful(u.focusUnit) && !hasGotoMission(u) &&
		    (!armed || u.canAttackUnit(state, u.focusUnit) == WeaponStatus::NotFiring))
		{
			movement = chase(state, u, false);
		}
	}
	if (!movement)
	{
		switch (u.behavior_mode)
		{
			case BattleUnit::BehaviorMode::Evasive:
				movement = thinkEvasive(state, u, target, armed);
				break;
			case BattleUnit::BehaviorMode::Aggressive:
				movement = thinkAggressive(state, u, armed);
				break;
			case BattleUnit::BehaviorMode::Normal:
				// While following an attack order a normal unit keeps after the target
				// (0x65d70 goes to 0x66e10 while +0x28a is set)
				if (now < u.aiObeyUntil && harmful(u.focusUnit) && !hasGotoMission(u) &&
				    (!armed || u.canAttackUnit(state, u.focusUnit) == WeaponStatus::NotFiring))
				{
					movement = chase(state, u, true);
				}
				else
				{
					// The duck and pop (0x6a730) first, then the spot and the sidestep. It runs
					// only when the unit isn't stepping out (+0x2a8), and is already up or
					// ducked (+0x2a9) or at its spot with the hold running (0x661ba; at the
					// spot 0x66d30 tops the hold up first whenever there's a target)
					bool atSpot = u.aiSpotSet && pos == u.aiSpot;
					if (peekState == PeekState::None &&
					    (coverState != CoverState::Idle ||
					     (atSpot && (spotPasses > 0 || target))))
					{
						thinkCover(state, u, target, armed);
					}
					movement = thinkNormal(state, u, target, armed);
				}
				break;
		}
	}
	// Drop the duck and pop, or a sidestep, when the setting changes
	if (u.behavior_mode != BattleUnit::BehaviorMode::Normal)
	{
		if (coverState != CoverState::Idle)
		{
			thinkCover(state, u, target, armed);
		}
		peekState = PeekState::None;
	}
	// With nothing else to do, the unit turns to face the threat (0x668c0, called at 0x65ea3)
	if (!movement)
	{
		movement = faceThreat(state, u, target);
	}
	if (movement)
	{
		return std::make_tuple(AIDecision(nullptr, movement), false);
	}
	return NULLTUPLE2;
}
} // namespace OpenApoc
