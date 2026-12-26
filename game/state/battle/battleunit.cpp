#ifndef _USE_MATH_DEFINES
#define _USE_MATH_DEFINES
#endif
#include "game/state/battle/battleunit.h"
#include "game/state/hitside.h"
#include "game/state/battle/shotline.h"
#include "game/state/battle/gunfire.h"
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/sound.h"
#include "game/state/battle/ai/aitype.h"
#include "game/state/battle/ai/unitaibehavior.h"
#include "game/state/battle/ai/unitaihelper.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battlehazard.h"
#include "game/state/battle/battleitem.h"
#include "game/state/gameevent.h"
#include "game/state/gamestate.h"
#include "game/state/rules/battle/battlecommonsamplelist.h"
#include "game/state/rules/battle/battleunitanimationpack.h"
#include "game/state/rules/battle/damage.h"
#include "game/state/shared/aequipment.h"
#include "game/state/shared/projectile.h"
#include "game/state/tilemap/collision.h"
#include "game/state/tilemap/tileobject_battlehazard.h"
#include "game/state/tilemap/tileobject_battleunit.h"
#include "game/state/tilemap/tileobject_shadow.h"
#include "library/strings_format.h"
#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include <glm/gtx/vector_angle.hpp>

namespace OpenApoc
{

static int getPsiCost(PsiStatus status, bool isAttack)
{
	switch (status)
	{
		case PsiStatus::NotEngaged:
			LogError("Invalid value NotEngaged for psiStatus in getPsiCost()");
			return 0;
		case PsiStatus::Control:
			return isAttack ? 32 : 4;
		case PsiStatus::Panic:
			return isAttack ? 10 : 3;
		case PsiStatus::Stun:
			return isAttack ? 16 : 5;
		case PsiStatus::Probe:
			return isAttack ? 8 : 3;
	}
	LogError("Unexpected Psi Status in getPsiCost()");
	return 0;
}

static int getPsiAttackChance(int psiAttack, int psiDefense, PsiStatus status, bool isAttack)
{
	// Psi chance as per Wong's Guide, confirmed by Mell
	/*
	                     100*attack*(100-defense)
	success rate = --------------------------------------
	                 attack*(100-defense) + 100*defense

	           psiattack rating * 40
	attack = ---------------------------
	          initiation cost of action

	Note: As tested by Mell, Probe is min 20%
	*/
	int cost = getPsiCost(status, isAttack);
	int attack = psiAttack * 40 / cost;
	int defense = psiDefense;
	int chance = 0;
	if (attack != 0 || defense != 0)
	{
		chance = (100 * attack * (100 - defense)) / (attack * (100 - defense) + 100 * defense);
	}
	if (status == PsiStatus::Probe && attack != 0)
	{
		chance = std::max(20, chance);
	}
	return chance;
}

namespace
{
static const std::set<TileObject::Type> mapPartSet = {
    TileObject::Type::Ground, TileObject::Type::LeftWall, TileObject::Type::RightWall,
    TileObject::Type::Feature};
static const std::set<TileObject::Type> unitSet = {TileObject::Type::Unit};
} // namespace

namespace
{
static const std::map<Vec2<int>, int> facing_dir_map = {{{0, -1}, 0}, {{1, -1}, 1}, {{1, 0}, 2},
                                                        {{1, 1}, 3},  {{0, 1}, 4},  {{-1, 1}, 5},
                                                        {{-1, 0}, 6}, {{-1, -1}, 7}};
static const std::map<int, Vec2<int>> dir_facing_map = {{0, {0, -1}}, {1, {1, -1}}, {2, {1, 0}},
                                                        {3, {1, 1}},  {4, {0, 1}},  {5, {-1, 1}},
                                                        {6, {-1, 0}}, {7, {-1, -1}}};
} // namespace

template <> sp<BattleUnit> StateObject<BattleUnit>::get(const GameState &state, const UString &id)
{
	auto it = state.current_battle->units.find(id);
	if (it == state.current_battle->units.end())
	{
		LogError("No agent_type matching ID \"{0}\"", id);
		return nullptr;
	}
	return it->second;
}

template <> const UString &StateObject<BattleUnit>::getPrefix()
{
	static UString prefix = "BATTLEUNIT_";
	return prefix;
}
template <> const UString &StateObject<BattleUnit>::getTypeName()
{
	static UString name = "BattleUnit";
	return name;
}
template <>
const UString &StateObject<BattleUnit>::getId(const GameState &state, const sp<BattleUnit> ptr)
{
	static const UString emptyString = "";
	for (auto &a : state.current_battle->units)
	{
		if (a.second == ptr)
			return a.first;
	}
	LogError("No battleUnit matching pointer {0:p}", static_cast<void *>(ptr.get()));
	return emptyString;
}

void BattleUnit::init(GameState &state)
{
	owner = agent->owner;
	agent->unit = {&state, id};
	aiList.init(state, *this);
}

void BattleUnit::destroy()
{
	targetUnit.clear();
	focusUnit.clear();
	focusedByUnits.clear();
	psiTarget.clear();
	brainSucker.clear();

	if (agent)
	{
		agent->unit.clear();
	}
	visibleUnits.clear();
	visibleEnemies.clear();
	aiList.aiList.clear();

	for (auto &m : missions)
	{
		m->targetUnit.clear();
	}
}

void BattleUnit::removeFromSquad(Battle &battle)
{
	if (squadNumber != -1)
	{
		battle.forces[owner].removeAt(squadNumber, squadPosition);
	}
}

bool BattleUnit::assignToSquad(Battle &battle, int squadNumber, int squadPosition)
{
	if (squadNumber == -1)
	{
		for (int i = 0; i < (int)battle.forces[owner].squads.size(); i++)
		{
			auto &squad = battle.forces[owner].squads[i];
			if (squad.getNumUnits() < 6)
			{
				if (squadPosition == -1)
				{
					return battle.forces[owner].insert(i, shared_from_this());
				}
				else
				{
					return battle.forces[owner].insertAt(i, squadPosition, shared_from_this());
				}
			}
		}
		return false;
	}
	else
	{
		if (squadPosition == -1)
		{
			return battle.forces[owner].insert(squadNumber, shared_from_this());
		}
		else
		{
			return battle.forces[owner].insertAt(squadNumber, squadPosition, shared_from_this());
		}
	}
}

bool BattleUnit::isFatallyWounded()
{
	for (auto &e : fatalWounds)
	{
		if (e.second > 0)
		{
			return true;
		}
	}
	return false;
}

void BattleUnit::reloadWeapons(GameState &state)
{
	// FIXME: Only reload player agents?
	if (agent->owner == state.getPlayer())
	{
		auto weaponRight = agent->getFirstItemInSlot(EquipmentSlotType::RightHand);
		auto weaponLeft = agent->getFirstItemInSlot(EquipmentSlotType::LeftHand);
		if (weaponRight)
		{

			if (weaponRight->needsReload())
			{
				weaponRight->loadAmmo(state);
			}
			else
			{
				weaponRight->lastLoadedAmmoType = weaponRight->payloadType;
			}
		}
		if (weaponLeft)
		{
			if (weaponLeft->needsReload())
			{
				weaponLeft->loadAmmo(state);
			}
			else
			{
				weaponLeft->lastLoadedAmmoType = weaponLeft->payloadType;
			}
		}
	}
}

void BattleUnit::setPosition(GameState &state, const Vec3<float> &pos, bool goal)
{
	auto oldPosition = position;
	position = pos;
	if (!tileObject)
	{
		LogError("setPosition called on unit with no tile object");
		return;
	}

	tileObject->setPosition(pos);
	if (shadowObject)
	{
		shadowObject->setPosition(tileObject->getCenter());
	}

	if (oldPosition != position)
	{
		// Notify battle that there's action going on at this position
		state.current_battle->notifyAction(position, {&state, id});
		if ((Vec3<int>)oldPosition != (Vec3<int>)position)
		{
			// Notify motion scanners
			state.current_battle->notifyScanners(position);
			tilesMoved++;
			// Spread hazards if this agent does so
			// (this overrides enzyme hazards)
			if (agent->type->spreadHazardDamageType)
			{
				state.current_battle->placeHazard(
				    state, owner, {&state, id}, agent->type->spreadHazardDamageType, oldPosition,
				    agent->type->spreadHazardDamageType->hazardType->getLifetime(state),
				    randBoundsInclusive(state.rng, agent->type->spreadHazardMinPower,
				                        agent->type->spreadHazardMaxPower),
				    agent->type->spreadHazardTTLDivizor, false);
			}
			// Spawn enzyme hazards
			else if (enzymeDebuffIntensity > 0)
			{
				spawnEnzymeSmoke(state);
			}
		}
	}

	if (goal)
	{
		onReachGoal(state);
	}
}

Vec3<float> BattleUnit::getVelocity() const
{
	Vec3<float> targetVelocity = velocity;
	// If moving instead use movement speed
	if (!atGoal && isMoving())
	{
		// Normalized Vector towards target position
		targetVelocity = goalPosition - position;
		if (targetVelocity.x != 0.0f || targetVelocity.y != 0.0f || targetVelocity.z != 0.0f)
		{
			targetVelocity = glm::normalize(targetVelocity);
			// Account for unit speed and movement state
			float speedMult = agent->modified_stats.getMovementSpeed();
			if (current_movement_state == MovementState::Running)
			{
				speedMult *= 2.0f;
			}
			else if (current_body_state == BodyState::Prone)
			{
				speedMult *= 0.666f;
			}
			targetVelocity *= speedMult;
			targetVelocity *= (float)TICK_SCALE / (float)TICKS_PER_UNIT_TRAVELLED_BATTLEUNIT;
		}
	}
	return targetVelocity;
}

void BattleUnit::refreshUnitVisibility(GameState &state)
{
	for (auto &entry : state.current_battle->units)
	{
		auto unit = entry.second;
		if (!unit->isConscious())
		{
			continue;
		}
		unit->refreshUnitVision(state, !unit->isWithinVision(position), {&state, id});
	}
}

int BattleUnit::originalDistance(Vec3<float> from, Vec3<float> to)
{
	int a = (int)std::abs((to.x - from.x) * 24.0f);
	int b = (int)std::abs((to.y - from.y) * 24.0f);
	int c = (int)std::abs((to.z - from.z) * 40.0f);
	int d = 2 * std::max(a, b) + std::min(a, b);
	int m = std::max(d, 2 * c);
	int n = std::min(d, 2 * c);
	return (4 * m + 2 * n) / 4;
}

int BattleUnit::compassPoint16(float dx, float dy)
{
	// TACP.EXE 0x4ae20 splits each eighth of the compass at slopes of 1/4, 2/3, 3/2 and 4
	float a = std::abs(dx), b = std::abs(dy);
	int s;
	if (4.0f * b < a)
	{
		s = 0;
	}
	else if (3.0f * b < 2.0f * a)
	{
		s = 1;
	}
	else if (2.0f * b < 3.0f * a)
	{
		s = 2;
	}
	else if (b < 4.0f * a)
	{
		s = 3;
	}
	else
	{
		s = 4;
	}
	if (dx >= 0.0f && dy >= 0.0f)
	{
		return s;
	}
	if (dx < 0.0f && dy >= 0.0f)
	{
		return 8 - s;
	}
	if (dx < 0.0f)
	{
		return 8 + s;
	}
	return (16 - s) % 16;
}

int BattleUnit::sightRange() const
{
	// TACP.EXE 0x739e0: the unit kind 11 (the Psimorph) sees to 1800
	if (agent && agent->type.id == "AGENTTYPE_PSIMORPH")
	{
		return SIGHT_RANGE * 3 / 2;
	}
	return SIGHT_RANGE;
}

Vec3<float> BattleUnit::getSightTarget() const
{
	// TACP.EXE 0x72605: the line aims at the target's eyes, four fifths of its height up
	return {position.x, position.y, getEyeLocation().z};
}

bool BattleUnit::isWithinVision(Vec3<int> pos)
{
	// TACP.EXE 0x741a7: a block of the map is looked at in the middle of a tile, 15 of 40 up
	return isWithinVision(Vec3<float>{pos.x + 0.5f, pos.y + 0.5f, pos.z + 15.0f / 40.0f},
	                      sightRange());
}

bool BattleUnit::isWithinVision(Vec3<float> point, int range)
{
	auto eyes = getEyeLocation();
	if (originalDistance(eyes, point) >= range)
	{
		return false;
	}
	// Static units have 360 vision (kept from OpenApoc)
	if (agent->type->bodyType->allowed_movement_states.size() == 1)
	{
		return true;
	}
	// TACP.EXE 0x63100: the direction to the point, on a compass of 16, must be within 3 points
	// of the way the unit faces. That's about 76 degrees to either side.
	float dx = point.x - position.x, dy = point.y - position.y;
	if (std::abs(dx) < 1.0f / 24.0f && std::abs(dy) < 1.0f / 24.0f)
	{
		return true;
	}
	int toPoint = compassPoint16(dx, dy);
	int faced = compassPoint16((float)facing.x, (float)facing.y);
	int diff = std::abs(toPoint - faced);
	if (diff > 8)
	{
		diff = 16 - diff;
	}
	return diff < 4;
}

void BattleUnit::calculateVisionToTerrain(GameState &state)
{
	// TACP.EXE 0x74050: every block of the map the side hasn't seen is looked at from the unit's
	// eyes, in a tile near its middle (the tile in the map data, 24 across, 15 of 40 up), with
	// the sight range (1200) and the view cone, and then with the sight line (0x75460, the same
	// walk as 0x73780). The original looks at the blocks of the levels next to the unit's, and
	// the others in turn on later passes. A refresh here is made when the unit moves or turns
	// rather than all the time, so all levels are looked at.
	auto &battle = *state.current_battle;
	auto &map = *battle.map;
	auto &visibleBlocks = battle.visibleBlocks.at(owner);
	std::set<int> discoveredBlocks;

	// The unit's own block is seen
	const int ownBlock = battle.getLosBlockID(position.x, position.y, position.z);
	if (!visibleBlocks.at(ownBlock))
	{
		visibleBlocks.at(ownBlock) = true;
		discoveredBlocks.insert(ownBlock);
	}

	const auto eyes = getEyeLocation();
	for (int idx = 0; idx < (int)visibleBlocks.size(); idx++)
	{
		if (visibleBlocks.at(idx) || discoveredBlocks.count(idx))
		{
			continue;
		}
		auto &l = *battle.losBlocks.at(idx);
		auto centre = l.centre;
		if (!l.contains(centre))
		{
			// Data without the original's centre
			centre = (l.start + l.end - Vec3<int>{1, 1, 1}) / 2;
		}
		const Vec3<float> aim = {centre.x + 0.5f, centre.y + 0.5f, centre.z + 15.0f / 40.0f};
		if (!isWithinVision(aim, SIGHT_RANGE))
		{
			continue;
		}
		auto r = map.findSightLine(eyes, aim, SIGHT_RANGE, 0, mapPartSet, tileObject, true);
		// Each tile the line enters that is in another block shows that block (0x75c19). A line
		// stopped by a wall or the ground doesn't show the tile it hit; one stopped by a feature
		// shows the tile it was in before
		auto tiles = r.tiles;
		if (r.blocked && r.hitNewTile)
		{
			tiles.pop_back();
			if (r.hitSlot == 3)
			{
				tiles.push_back(r.hitTile);
			}
		}
		for (auto &t : tiles)
		{
			if (!map.isTileInBounds(t))
			{
				continue;
			}
			int b = battle.getLosBlockID(t.x, t.y, t.z);
			if (b >= 0 && b != ownBlock && !visibleBlocks.at(b))
			{
				discoveredBlocks.insert(b);
			}
		}
	}

	// Reveal all discovered blocks
	for (auto &idx : discoveredBlocks)
	{
		visibleBlocks.at(idx) = true;
		auto l = battle.losBlocks.at(idx);
		for (int x = l->start.x; x < l->end.x; x++)
		{
			for (int y = l->start.y; y < l->end.y; y++)
			{
				for (int z = l->start.z; z < l->end.z; z++)
				{
					battle.setVisible(owner, x, y, z);
				}
			}
		}
	}
}

void BattleUnit::calculateVisionToBodies(GameState &state)
{
	// TACP.EXE 0x72ae0, run for each unit after the sight pass (0x6543b): every unit of another
	// side with no health left (+0x64 is 0; the sight pass 0x72530 takes the ones with health)
	// that the side hasn't spotted yet is looked at from the eyes. It has to be within 1200 and
	// the view cone, and the AI's eye-to-eye line (0x68570) has to reach it. Smoke and a cloaking
	// field don't count here. Once spotted, the body's block of the map is shown.
	auto &battle = *state.current_battle;
	auto &visibleBlocks = battle.visibleBlocks.at(owner);
	const auto eyes = getEyeLocation();
	for (auto &entry : battle.units)
	{
		auto &u = *entry.second;
		if (!u.isDead() || u.owner == owner)
		{
			continue;
		}
		const int block = battle.getLosBlockID(u.position.x, u.position.y, u.position.z);
		if (block < 0 || visibleBlocks.at(block))
		{
			continue;
		}
		// The body's eyes: four fifths of its height up, which is 1 of 40 for most bodies
		const auto &muzzle = u.agent->type->bodyType->muzzleZPosition;
		auto height = muzzle.find(u.current_body_state);
		if (height == muzzle.end())
		{
			height = muzzle.find(BodyState::Downed);
		}
		const Vec3<float> aim = {u.position.x, u.position.y,
		                         (int)u.position.z +
		                             (height == muzzle.end() ? 0.0f : (float)height->second / 40.0f)};
		if (!isWithinVision(aim, SIGHT_RANGE) || !tileObject->map.hasTileLine(eyes, aim))
		{
			continue;
		}
		visibleBlocks.at(block) = true;
		auto l = battle.losBlocks.at(block);
		for (int x = l->start.x; x < l->end.x; x++)
		{
			for (int y = l->start.y; y < l->end.y; y++)
			{
				for (int z = l->start.z; z < l->end.z; z++)
				{
					battle.setVisible(owner, x, y, z);
				}
			}
		}
	}
}

bool BattleUnit::hasSightLineToUnit(const BattleUnit &u) const
{
	// TACP.EXE 0x73780 (read by 0x72743 for sight and 0x87eb5 for psi): from the eyes to the
	// target's eyes, costing 2 a step, with smoke and gas on the way. It fails when the cost
	// reaches the sight range, which a cloaking field starts at half way (0x75fa0)
	auto eyesPos = getEyeLocation();
	auto target = u.getSightTarget();
	if (u.isLarge())
	{
		// Offset search for large units as they can get caught up in ground
		// that is supposed to allow units to go through it but blocks LOS
		target = u.tileObject->getCenter();
		auto targetvVectorDelta = glm::normalize(target - eyesPos) * 0.75f;
		target -= targetvVectorDelta;
	}
	return tileObject->map
	    .findSightLine(eyesPos, target, sightRange(), u.isCloaked() ? SIGHT_RANGE / 2 : 0,
	                   mapPartSet, tileObject)
	    .reached;
}

bool BattleUnit::hasEyeLineToUnit(const BattleUnit &u) const
{
	return tileObject->map.hasTileLine(getEyeLocation(), u.getSightTarget());
}

bool BattleUnit::calculateVisionToUnit(GameState &, BattleUnit &u)
{
	// Unit unconscious or we own this unit, skip
	if (!u.isConscious() || u.owner == owner)
	{
		return false;
	}
	// A Brainsucker on its head: the original has the victim spot it as it latches on (TACP.EXE
	// 0x84a55 calls the spotting routine 0x727a0)
	if (brainSucker && brainSucker.id == u.id)
	{
		return true;
	}
	// TACP.EXE 0x72530: the target's eyes have to be within the sight range (the cost of a line
	// to a cloaked target, 0x75fa0, starts at half of it) and in the view cone
	if (!isWithinVision(u.getSightTarget(), sightRange()))
	{
		return false;
	}
	// 0x726c3: the unit kind 8 (the Spitter) sees units within 32 tile steps (16 tiles straight
	// ahead) without needing a clear line
	if (agent && agent->type.id == "AGENTTYPE_SPITTER")
	{
		// 0x1f1f0 again, on whole tiles
		auto d = glm::abs((Vec3<int>)u.position - (Vec3<int>)position);
		int across = 2 * std::max(d.x, d.y) + std::min(d.x, d.y);
		int m = std::max(across, 2 * d.z), n = std::min(across, 2 * d.z);
		if ((4 * m + 2 * n) / 4 <= 32)
		{
			return true;
		}
	}
	return hasSightLineToUnit(u);
}

void BattleUnit::calculateVisionToUnits(GameState &state)
{
	for (auto &entry : state.current_battle->units)
	{
		if (calculateVisionToUnit(state, *entry.second))
		{
			visibleUnits.emplace(&state, entry.first);
		}
	}
}

void BattleUnit::refreshUnitVision(GameState &state, bool forceBlind,
                                   StateRef<BattleUnit> targetUnit)
{
	auto &battle = *state.current_battle;
	auto lastVisibleUnits = visibleUnits;
	auto ticks = state.gameTime.getTicks();
	visibleUnits.clear();
	visibleEnemies.clear();

	// Vision is actually updated only if conscious, otherwise we clear visible units and that's it
	if (isConscious())
	{
		if (!targetUnit)
		{
			if (!forceBlind)
			{
				calculateVisionToTerrain(state);
				calculateVisionToBodies(state);
				calculateVisionToUnits(state);
			}
		}
		else
		{
			visibleUnits = lastVisibleUnits;
			if (!forceBlind && calculateVisionToUnit(state, *targetUnit))
			{
				if (visibleUnits.find(targetUnit) == visibleUnits.end())
				{
					visibleUnits.insert(targetUnit);
				}
			}
			else
			{
				if (visibleUnits.find(targetUnit) != visibleUnits.end())
				{
					visibleUnits.erase(targetUnit);
				}
			}
		}
	}

	// Add newly visible units to owner's list and enemy list
	for (auto &vu : visibleUnits)
	{
		// owner's visible units list
		if (lastVisibleUnits.find(vu) == lastVisibleUnits.end() &&
		    battle.visibleUnits[owner].find(vu) == battle.visibleUnits[owner].end())
		{
			battle.visibleUnits[owner].insert(vu);
			if (owner == state.current_battle->currentPlayer &&
			    owner->isRelatedTo(vu->owner) == Organisation::Relation::Hostile &&
			    vu->owner != state.getCivilian() &&
			    (battle.lastVisibleTime[owner].find(vu) == battle.lastVisibleTime[owner].end() ||
			     battle.lastVisibleTime[owner][vu] + TICKS_SUPPRESS_SPOTTED_MESSAGES <= ticks))
			{
				vu->sendAgentEvent(state, GameEventType::HostileSpotted);
				state.current_battle->notifyAction(vu->position, vu);
			}
		}
		// battle and units's visible enemies list (Do not count civilians as enemy)
		if (owner->isRelatedTo(vu->owner) == Organisation::Relation::Hostile &&
		    vu->owner != state.getCivilian())
		{
			visibleEnemies.insert(vu);
			battle.visibleEnemies[owner].insert(vu);
			battle.noteEnemy(state, owner, *vu, vu->getVanillaSpeed(), true);
		}
	}

	// How long the side still knows of a unit it lost. In the original a sighting lasts 36 counts,
	// one for each 2 of the 36 ticks a second (+0x25e, 0x72210), from the last look, and each unit
	// looks once a second, in the tick of its number (0x65208): a second longer than its next look
	for (auto &lvu : lastVisibleUnits)
	{
		if (visibleUnits.find(lvu) == visibleUnits.end() && !battle.isSeenBySide(owner, lvu))
		{
			battle.fadingSightings[owner][lvu] =
			    ticks + getTicksToNextLook(ticks) + TICKS_PER_SECOND;
		}
	}
}

unsigned BattleUnit::getTicksToNextLook(uint64_t now) const
{
	const auto digits = id.find_last_of('_');
	const unsigned number =
	    digits == UString::npos ? 0 : (unsigned)std::strtoul(id.c_str() + digits + 1, nullptr, 10);
	const unsigned slot = number % VANILLA_TICKS_PER_SECOND * TICKS_MULTIPLIER;
	return (slot + TICKS_PER_SECOND - (unsigned)(now % TICKS_PER_SECOND)) % TICKS_PER_SECOND;
}

void BattleUnit::refreshUnitVisibilityAndVision(GameState &state)
{
	refreshUnitVision(state);
	refreshUnitVisibility(state);
}

void BattleUnit::resetGoal()
{
	goalPosition = position;
	goalFacing = facing;
	atGoal = true;
}

void BattleUnit::onReachGoal(GameState &state)
{
	// Remember who seen us before (for interrupt)
	std::set<StateRef<BattleUnit>> enemiesThatSeenUsBefore;
	if (state.current_battle->mode == Battle::Mode::TurnBased)
	{
		auto srthis = StateRef<BattleUnit>(&state, id);
		for (auto &u : state.current_battle->units)
		{
			if (u.second->visibleEnemies.find(srthis) != u.second->visibleEnemies.end())
			{
				enemiesThatSeenUsBefore.insert(srthis);
			}
		}
	}
	refreshUnitVisibilityAndVision(state);
	// Interrupt
	if (state.current_battle->mode == Battle::Mode::TurnBased)
	{
		auto srthis = StateRef<BattleUnit>(&state, id);
		for (auto &u : state.current_battle->units)
		{
			if (u.second->visibleEnemies.find(srthis) != u.second->visibleEnemies.end())
			{
				// Mutual surprise rule: unit can interrupt us only if either is true:
				// - he has seen us before
				// - we don't see him now
				if (enemiesThatSeenUsBefore.find({&state, u.first}) !=
				        enemiesThatSeenUsBefore.end() ||
				    visibleEnemies.find({&state, u.first}) == visibleEnemies.end())
				{
					state.current_battle->giveInterruptChanceToUnit(
					    state, {&state, id}, {&state, u.first}, agent->getReactionValue());
				}
			}
		}
	}
}

int BattleUnit::getAttackCost(GameState &state, AEquipment &item, Vec3<int> tile)
{
	std::ignore = state;
	int totalCost = 0;

	// Step 1: Turning cost
	auto targetFacing = BattleUnitMission::getFacing(*this, tile);
	bool turning = goalFacing != targetFacing;
	if (turning)
	{
		int curFacing = facing_dir_map.at(goalFacing);
		int tarFacing = facing_dir_map.at(targetFacing);
		if (tarFacing > 7)
			tarFacing -= 8;

		int clockwiseDistance = tarFacing - curFacing;
		if (clockwiseDistance < 0)
		{
			clockwiseDistance += 8;
		}
		int counterClockwiseDistance = curFacing - tarFacing;
		if (counterClockwiseDistance < 0)
		{
			counterClockwiseDistance += 8;
		}
		totalCost = std::min(clockwiseDistance, counterClockwiseDistance) * getTurnCost();
	}

	// Step 2: Body state change cost
	if (turning)
	{
		if (target_body_state == BodyState::Prone)
		{
			totalCost += getBodyStateChangeCost(BodyState::Prone, BodyState::Kneeling);
		}
		if (movement_mode == MovementMode::Prone && kneeling_mode == KneelingMode::None)
		{
			totalCost += getBodyStateChangeCost(BodyState::Kneeling, BodyState::Prone);
		}
	}

	// Step 3: Actual cost to fire the weapon
	totalCost += item.getFireCost(fire_aiming_mode, initialTU);

	return totalCost;
}

void BattleUnit::setFocus(GameState &state, StateRef<BattleUnit> unit)
{
	StateRef<BattleUnit> sru = {&state, id};
	if (focusUnit)
	{
		auto it =
		    std::find(focusUnit->focusedByUnits.begin(), focusUnit->focusedByUnits.end(), sru);
		if (it != focusUnit->focusedByUnits.end())
		{
			focusUnit->focusedByUnits.erase(it);
		}
		else
		{
			LogError("Inconsistent focusUnit/focusBy!");
		}
	}
	focusUnit = unit;
	focusUnit->focusedByUnits.push_back(sru);
}

bool BattleUnit::hasFirableWeaponInHand(GameState &state) const
{
	for (auto slot : {EquipmentSlotType::RightHand, EquipmentSlotType::LeftHand})
	{
		auto item = agent->getFirstItemInSlot(slot);
		if (item && item->canFire(state))
		{
			return true;
		}
	}
	return false;
}

bool BattleUnit::readyWeapon(GameState &state, Vec3<int> target)
{
	if (!hasFirableWeaponInHand(state))
	{
		return false;
	}
	if ((Vec3<int>)position != target)
	{
		setMission(state, BattleUnitMission::turn(*this, target));
	}
	holdingAim = true;
	return true;
}

bool BattleUnit::startAttacking(GameState &state, WeaponStatus status)
{
	switch (state.current_battle->mode)
	{
		case Battle::Mode::TurnBased:
		{
			if (moraleState == MoraleState::Normal)
			{
				// In Turn based we cannot fire both hands (unless zerking)
				if (status == WeaponStatus::FiringBothHands)
				{
					// Right hand has priority
					auto rhItem = agent->getFirstItemInSlot(EquipmentSlotType::RightHand);
					if (rhItem && rhItem->canFire(state))
					{
						status = WeaponStatus::FiringRightHand;
					}
					else
					{
						// We don't care what's in the left hand,
						// we will just cancel firing in update() if there's nothing to fire
						status = WeaponStatus::FiringLeftHand;
					}
				}
				// Check TU
				auto weapon = (status == WeaponStatus::FiringRightHand)
				                  ? agent->getFirstItemInSlot(EquipmentSlotType::RightHand)
				                  : agent->getFirstItemInSlot(EquipmentSlotType::LeftHand);
				if (!weapon || !weapon->canFire(state, targetTile) ||
				    !canAfford(state, getAttackCost(state, *weapon, targetTile), true, true))
				{
					return false;
				}
			}
			break;
		}
		case Battle::Mode::RealTime:
		{
			// Start firing both hands if added one hand to another
			if ((weaponStatus == WeaponStatus::FiringLeftHand &&
			     status == WeaponStatus::FiringRightHand) ||
			    (weaponStatus == WeaponStatus::FiringRightHand &&
			     status == WeaponStatus::FiringLeftHand))
			{
				status = WeaponStatus::FiringBothHands;
			}

			// Do not start an attack if unit's weapon(s) can't fire
			auto const leftHandWeapon = agent->getFirstItemInSlot(EquipmentSlotType::LeftHand);
			auto const rightHandWeapon = agent->getFirstItemInSlot(EquipmentSlotType::RightHand);
			if (status == WeaponStatus::FiringLeftHand &&
			    (!leftHandWeapon || !leftHandWeapon->canFire(state, targetTile)))
			{
				return false;
			}

			if (status == WeaponStatus::FiringRightHand &&
			    (!rightHandWeapon || !rightHandWeapon->canFire(state, targetTile)))
			{
				return false;
			}

			if (status == WeaponStatus::FiringBothHands &&
			    (!leftHandWeapon || !leftHandWeapon->canFire(state, targetTile)) &&
			    (!rightHandWeapon || !rightHandWeapon->canFire(state, targetTile)))
			{
				return false;
			}

			break;
		}
	}

	weaponStatus = status;
	ticksUntillNextTargetCheck = 0;
	timesTargetMIA = 0;
	return true;
}

bool BattleUnit::startAttacking(GameState &state, StateRef<BattleUnit> unit, WeaponStatus status)
{
	// Attack on a unit that is downed is replaced with an attack on the occupied tile's ground
	if (!unit->isConscious())
	{
		return startAttacking(state, unit->tileObject->getVoxelCentrePosition(), status, true);
	}
	// Attack on a friendly unit is replaced with an attack on the occupied tile's center
	if (unit->owner == owner)
	{
		return startAttacking(state, unit->tileObject->getVoxelCentrePosition(), status);
	}
	targetTile = unit->position;
	if (!startAttacking(state, status))
	{
		return false;
	}
	targetUnit = unit;
	targetingMode = TargetingMode::Unit;
	return true;
}

bool BattleUnit::startAttacking(GameState &state, Vec3<int> tile, WeaponStatus status,
                                bool atGround)
{
	targetTile = tile;
	if (!startAttacking(state, status))
	{
		return false;
	}
	targetingMode = atGround ? TargetingMode::TileGround : TargetingMode::TileCenter;
	return true;
}

void BattleUnit::stopAttacking()
{
	weaponStatus = WeaponStatus::NotFiring;
	targetingMode = TargetingMode::NoTarget;
	targetUnit.clear();
	ticksUntillNextTargetCheck = 0;
}

WeaponStatus BattleUnit::canAttackUnit(GameState &state, sp<BattleUnit> unit)
{
	return canAttackUnit(state, unit, agent->getFirstItemInSlot(EquipmentSlotType::RightHand),
	                     agent->getFirstItemInSlot(EquipmentSlotType::LeftHand));
}

WeaponStatus BattleUnit::canAttackUnit(GameState &state, sp<BattleUnit> unit,
                                       sp<AEquipment> rightHand, sp<AEquipment> leftHand)
{
	bool realTime = state.current_battle->mode == Battle::Mode::RealTime;
	Vec3<float> targetPosition;
	if (findLineToUnit(unit, false, &targetPosition))
	{
		// One of held weapons is in range
		bool rightCanFire =
		    rightHand && rightHand->canFire(state, targetPosition) &&
		    (realTime ||
		     canAfford(state, getAttackCost(state, *rightHand, unit->position), true, true));
		bool leftCanFire =
		    leftHand && leftHand->canFire(state, targetPosition) &&
		    (realTime ||
		     canAfford(state, getAttackCost(state, *leftHand, unit->position), true, true));
		if (rightCanFire && leftCanFire)
		{
			return WeaponStatus::FiringBothHands;
		}
		else if (rightCanFire)
		{
			return WeaponStatus::FiringRightHand;
		}
		else if (leftCanFire)
		{
			return WeaponStatus::FiringLeftHand;
		}
	}
	return WeaponStatus::NotFiring;
}

bool BattleUnit::hasLineToUnit(const sp<BattleUnit> unit, bool useLOS) const
{
	return findLineToUnit(unit, useLOS, nullptr);
}

bool BattleUnit::findLineToUnit(const sp<BattleUnit> unit, bool useLOS, Vec3<float> *point) const
{
	auto muzzleLocation = getMuzzleLocation();
	auto centre = unit->tileObject->getVoxelCentrePosition();
	auto targetPosition = centre;
	if (unit->isLarge())
	{
		// Offset search for large units as they can get caught up in ground
		// that is supposed to allow units to go through it but blocks LOS
		auto targetvVectorDelta = glm::normalize(targetPosition - muzzleLocation) * 0.75f;
		targetPosition -= targetvVectorDelta;
	}
	if (hasLineToPosition(targetPosition, useLOS))
	{
		if (point)
		{
			*point = centre;
		}
		return true;
	}
	// The centre can be out of reach while other parts of the body aren't: a large unit
	// straddling a door frame or a wall has its centre on the wall, and a unit under the low
	// end of a staircase has its middle inside the stairs (OpenApoc issues #1403, #1448, #1353)
	for (auto &p : unit->tileObject->getAimPoints())
	{
		if (hasLineToPosition(p, useLOS))
		{
			if (point)
			{
				*point = p;
			}
			return true;
		}
	}
	return false;
}

bool BattleUnit::hasUnitLineToUnit(GameState &state, const sp<BattleUnit> unit,
                                   Vec3<float> aim) const
{
	// A berserk unit doesn't care, and a brainsucker on a friend has to be shot off
	if (moraleState == MoraleState::Berserk || unit->brainSucker)
	{
		return true;
	}
	// TACP.EXE 0x635e0 judges who else the shot would catch and the behaviour setting says
	// whether to fire anyway (0x60f0e). Its positions are 24 a tile across and 40 a level up
	auto original = [](Vec3<float> p)
	{
		return Vec3<int>{static_cast<int>(p.x * 24), static_cast<int>(p.y * 24),
		                 static_cast<int>(p.z * 40)};
	};
	auto eyes = [](const BattleUnit &u)
	{
		return u.position +
		       Vec3<float>{0.0f, 0.0f, (float)(u.getCurrentHeight() * 4 / 5) / 40.0f};
	};
	auto weapon = agent->getFirstItemInSlot(EquipmentSlotType::RightHand);
	if (!weapon || weapon->type->type != AEquipmentType::Type::Weapon)
	{
		weapon = agent->getFirstItemInSlot(EquipmentSlotType::LeftHand);
	}
	int dispersion = 0;
	if (weapon && weapon->type->type == AEquipmentType::Type::Weapon)
	{
		dispersion = 100 - weapon->getAccuracy(current_body_state, current_movement_state,
		                                       fire_aiming_mode);
	}
	const auto muzzle = original(getMuzzleLocation());
	const auto aimPoint = original({aim.x, aim.y, eyes(*unit).z});
	const Vec3<int> tile = position;
	const int reach = 2 * shotTileDistance(Vec3<int>{unit->position} - tile);
	const auto &seen = state.current_battle->visibleUnits[owner];
	ShotTally tally;
	for (auto &entry : state.current_battle->units)
	{
		auto &u = *entry.second;
		if (&u == this || u.isDead() || u.retreated || !u.tileObject || u.brainSucker ||
		    (u.owner != owner && !seen.count({&state, entry.first})) ||
		    shotTileDistance(Vec3<int>{u.position} - tile) >= reach)
		{
			continue;
		}
		if (shotLineCrosses(muzzle, aimPoint, dispersion, original(u.position),
		                    u.getCurrentHeight(), u.isLarge() ? 2 : 1) &&
		    tileObject->map.hasTileLine(getMuzzleLocation(), eyes(u)))
		{
			tally.add(static_cast<int>(owner->getRelationTo(u.owner)));
		}
	}
	return tally.allows(originalBehaviour());
}

bool BattleUnit::hasLineFromPosition(Vec3<float> from, Vec3<float> targetPosition) const
{
	if (tileObject->map.findCollision(from, targetPosition, mapPartSet, tileObject))
	{
		return false;
	}
	auto cUnitObj = tileObject->map.findCollision(from, targetPosition, unitSet, tileObject);
	auto cUnit = cUnitObj ? std::static_pointer_cast<TileObjectBattleUnit>(cUnitObj.obj)->getUnit()
	                      : nullptr;
	return !cUnit || owner->isRelatedTo(cUnit->owner) == Organisation::Relation::Hostile ||
	       cUnit->brainSucker;
}

bool BattleUnit::hasLineToPosition(Vec3<float> targetPosition, bool useLOS) const
{
	auto muzzleLocation = getMuzzleLocation();
	// Map part that prevents Line to target
	auto cMap = tileObject->map.findCollision(muzzleLocation, targetPosition, mapPartSet,
	                                          tileObject, useLOS);
	// Unit that prevents Line to target
	auto cUnitObj =
	    useLOS ? Collision()
	           : tileObject->map.findCollision(muzzleLocation, targetPosition, unitSet, tileObject);
	auto cUnit = cUnitObj ? std::static_pointer_cast<TileObjectBattleUnit>(cUnitObj.obj)->getUnit()
	                      : nullptr;
	// Condition:
	// No map part blocks Line
	return !cMap
	       // No unit blocks Line
	       && (!cUnit ||
	           owner->isRelatedTo(cUnit->owner) == Organisation::Relation::Hostile
	           // If our head blocks brainsucker on it - no problem, hit will go versus brainsucker
	           // anyway
	           || cUnit->brainSucker);
}

int BattleUnit::getPsiChanceForEquipment(StateRef<BattleUnit> target, PsiStatus status,
                                         StateRef<AEquipmentType> item, bool eyeLine)
{
	if (status == PsiStatus::NotEngaged)
	{
		LogError("Invalid value NotEngaged for psiStatus in getPsiChance()");
		return 0;
	}
	auto e1 = agent->getFirstItemInSlot(EquipmentSlotType::RightHand);
	auto e2 = agent->getFirstItemInSlot(EquipmentSlotType::LeftHand);
	if (e1 && e1->type != item)
	{
		e1 = nullptr;
	}
	if (e2 && e2->type != item)
	{
		e2 = nullptr;
	}
	auto bender = e1 ? e1 : e2;

	auto cost = getPsiCost(status);
	if (!bender || agent->modified_stats.psi_energy < cost)
	{
		return 0;
	}
	// TACP.EXE 0x87c60: a unit it already sees is in reach. Otherwise the target's eyes must be
	// in range and in the view cone, and the sight line (0x73780) must reach them. With the flag
	// (0x9222f, the computer's choice) only the eye-to-eye line (0x68570) is asked, which is
	// 4/5 of each unit's height up and has no range or cone
	if (eyeLine)
	{
		if (!hasEyeLineToUnit(*target))
		{
			return 0;
		}
	}
	else if (!visibleUnits.count(target) &&
	         !(isWithinVision(target->getSightTarget(), sightRange()) &&
	           hasSightLineToUnit(*target)))
	{
		return 0;
	}

	return getPsiAttackChance(agent->modified_stats.psi_attack,
	                          target->agent->modified_stats.psi_defence, status);
}

bool BattleUnit::startAttackPsi(GameState &state, StateRef<BattleUnit> target, PsiStatus status,
                                StateRef<AEquipmentType> item)
{
	bool realTime = state.current_battle->mode == Battle::Mode::RealTime;
	if (agent->modified_stats.psi_energy < getPsiCost(status))
	{
		return false;
	}
	bool success = startAttackPsiInternal(state, target, status, item);
	agent->modified_stats.psi_energy -= getPsiCost(status);
	if (success)
	{
		fw().soundBackend->playSample(pickRandom(state.rng, *psiSuccessSounds), position);
		if (!realTime)
		{
			psiTarget->applyPsiAttack(state, *this, psiStatus, psiItem, false);
			if (psiStatus != PsiStatus::Control)
			{
				stopAttackPsi(state);
			}
		}
		return true;
	}
	else
	{
		fw().soundBackend->playSample(pickRandom(state.rng, *psiFailSounds), position);
		return false;
	}
}

bool BattleUnit::startAttackPsiInternal(GameState &state, StateRef<BattleUnit> target,
                                        PsiStatus status, StateRef<AEquipmentType> item)
{
	if (agent->getAnimationPack()->useFiringAnimationForPsi)
	{
		setHandState(HandState::Firing);
	}
	int chance = getPsiChanceForEquipment(target, status, item);
	int roll = randBoundsExclusive(state.rng, 0, 100);
	LogWarning("Psi Attack #{0} Roll {1} Chance {2} {3} Attacker {4} Target {5}", (int)status, roll,
	           chance, roll < chance ? (UString) "SUCCESS" : (UString) "FAILURE", id, target->id);
	if (roll >= chance)
	{
		return false;
	}

	// Attack hit, apply effects

	if (psiTarget)
	{
		stopAttackPsi(state);
	}
	psiTarget = target;
	psiStatus = status;
	psiItem = item;
	target->psiAttackers[id] = status;
	ticksAccumulatedToNextPsiCheck = 0;
	target->applyPsiAttack(state, *this, status, item, true);

	return true;
}

void BattleUnit::applyPsiAttack(GameState &state, BattleUnit &attacker, PsiStatus status,
                                StateRef<AEquipmentType> item, bool impact)
{
	std::ignore = item;
	bool realTime = state.current_battle->mode == Battle::Mode::RealTime;
	if (impact)
	{
		sendAgentEvent(state,
		               status == PsiStatus::Control ? GameEventType::AgentPsiControlled
		                                            : GameEventType::AgentPsiAttacked,
		               true);
	}
	bool finished = false;
	do
	{
		// In turn based, you attack over an over until you're done, and each attack costs extra
		if (!realTime && !impact && status != PsiStatus::Probe)
		{
			int cost = getPsiCost(status, true);
			if (attacker.agent->modified_stats.psi_energy < cost)
			{
				finished = true;
				continue;
			}
			attacker.agent->modified_stats.psi_energy -= cost;
		}
		// Actually apply attack
		switch (status)
		{
			case PsiStatus::Panic:
				if (!impact)
				{
					agent->modified_stats.loseMorale(realTime ? 8 : 4);
					if (agent->modified_stats.morale == 0)
					{
						std::set<UString> panickers;
						for (auto attacker : psiAttackers)
						{
							if (attacker.second == PsiStatus::Panic)
							{
								panickers.emplace(attacker.first);
							}
						}
						for (auto s : panickers)
						{
							StateRef<BattleUnit>(&state, s)->stopAttackPsi(state);
						}
					}
				}
			case PsiStatus::Stun:
				if (!impact)
				{
					applyDamageDirect(state, realTime ? 7 : 4, false, BodyPart::Body, 9001);
				}
				break;
			case PsiStatus::Control:
				if (impact)
				{
					changeOwner(state, attacker.owner);
					agent->modified_stats.loseMorale(100);
				}
				break;
			case PsiStatus::Probe:
				if (impact)
				{
					if (attacker.owner == state.current_battle->currentPlayer &&
					    attacker.agent->type->allowsDirectControl)
					{
						sendAgentEvent(state, GameEventType::AgentPsiProbed);
					}
				}
				break;
			case PsiStatus::NotEngaged:
				LogError("Invalid value NotEngaged for psiStatus in applyPsiAttack()");
				return;
		}
	} while (!finished && !realTime && !impact && status != PsiStatus::Probe);
}

void BattleUnit::stopAttackPsi(GameState &state)
{
	switch (psiStatus)
	{
		case PsiStatus::Control:
			if (psiTarget->owner == psiTarget->agent->owner)
			{
				break;
			}
			// Once the battle is decided, the original keeps the unit under control
			// (TACP.EXE 0x880a0), so it ends the battle on the controller's side
			if (state.current_battle->missionEndTimer > 0)
			{
				break;
			}
			psiTarget->changeOwner(state, psiTarget->agent->owner);
			psiTarget->sendAgentEvent(state, GameEventType::AgentPsiOver, true);
			break;
		case PsiStatus::Probe:
		case PsiStatus::Panic:
		case PsiStatus::Stun:
			// Nothing immediate to be done
			break;
		case PsiStatus::NotEngaged:
			return;
	}
	psiTarget->psiAttackers.erase(id);
	psiStatus = PsiStatus::NotEngaged;
	psiTarget.clear();
	psiItem.clear();
	ticksAccumulatedToNextPsiCheck = 0;
}

void BattleUnit::changeOwner(GameState &state, StateRef<Organisation> newOwner)
{
	if (owner == newOwner)
	{
		return;
	}
	refreshUnitVision(state, true);
	stopAttacking();
	stopAttackPsi(state);
	cancelMissions(state);
	removeFromSquad(*state.current_battle);
	owner = newOwner;
	// Its new side, and whoever isn't at war with that side, no longer has it as an enemy. Left in
	// the list, the unit found itself there and went on attacking itself
	StateRef<BattleUnit> srThis = {&state, id};
	auto &battle = *state.current_battle;
	auto isEnemyOf = [&](const StateRef<Organisation> &side)
	{ return side != owner && side->isRelatedTo(owner) == Organisation::Relation::Hostile; };
	for (auto &side : battle.visibleEnemies)
	{
		if (!isEnemyOf(side.first))
		{
			side.second.erase(srThis);
		}
	}
	for (auto &side : battle.knownEnemies)
	{
		if (!isEnemyOf(side.first))
		{
			side.second.erase(srThis);
		}
	}
	assignToSquad(*state.current_battle);
	refreshUnitVisibilityAndVision(state);
	// The original's side change (TACP.EXE 0x6c2c0, for mind control, its end and a
	// Brainsucker's takeover) decides the battle's outcome again at once (#1736)
	state.current_battle->checkMissionEnd(state, false, true);
}

void BattleUnit::setReserveShotMode(GameState &state, ReserveShotMode mode)
{
	reserve_shot_mode = mode;
	refreshReserveCost(state);
}

void BattleUnit::setReserveKneelMode(KneelingMode mode)
{
	if (!agent->isBodyStateAllowed(BodyState::Kneeling))
	{
		mode = KneelingMode::None;
	}
	reserve_kneel_mode = mode;
}

void BattleUnit::refreshReserveCost(GameState &state)
{
	reserveShotCost = 0;
	if (reserve_shot_mode == ReserveShotMode::None)
	{
		return;
	}
	auto e1 = agent->getFirstItemInSlot(EquipmentSlotType::RightHand);
	auto e2 = agent->getFirstItemInSlot(EquipmentSlotType::LeftHand);
	auto weapon = e1 && e1->canFire(state) ? e1 : (e2 && e2->canFire(state) ? e2 : nullptr);
	if (weapon)
	{
		reserveShotCost = weapon->getFireCost((WeaponAimingMode)reserve_shot_mode, initialTU);
	}
}

bool BattleUnit::canAfford(GameState &state, int cost, bool ignoreKneelReserve,
                           bool ignoreShootReserve) const
{
	if (state.current_battle->mode == Battle::Mode::RealTime || !isConscious())
	{
		return true;
	}
	// When not our turn we ignore reserve setting anyway
	ignoreKneelReserve =
	    ignoreKneelReserve || state.current_battle->currentActiveOrganisation != owner;
	ignoreShootReserve =
	    ignoreShootReserve || state.current_battle->currentActiveOrganisation != owner;
	if (!ignoreKneelReserve && reserve_kneel_mode != KneelingMode::None)
	{
		cost += getBodyStateChangeCost(BodyState::Standing, BodyState::Kneeling);
	}
	if (!ignoreShootReserve && reserve_shot_mode != ReserveShotMode::None)
	{
		cost += reserveShotCost;
	}
	return agent->modified_stats.time_units >= cost;
}

bool BattleUnit::spendTU(GameState &state, int cost, bool ignoreKneelReserve,
                         bool ignoreShootReserve, bool allowInterrupt)
{
	if (state.current_battle->mode == Battle::Mode::RealTime || !isConscious() || cost == 0)
	{
		return true;
	}
	if (!canAfford(state, cost, ignoreKneelReserve, ignoreShootReserve))
	{
		return false;
	}
	agent->modified_stats.time_units -= cost;
	applyGasDoses(state, cost);
	if (!isConscious())
	{
		// The original (0xbae90) fails the action if the doses took the unit down
		return false;
	}
	state.current_battle->notifyAction(position, {&state, id});
	// If doing any action other than moving that triggers reaction, we give interrupt chance here
	// If moving we do not give it here, and instead give interrupt chance when changing tiles
	if (allowInterrupt)
	{
		state.current_battle->giveInterruptChanceToUnits(state, {&state, id},
		                                                 agent->getReactionValue());
	}
	return true;
}

void BattleUnit::applyGasDoses(GameState &state, int timeUnits)
{
	// As in the original game (TACP.EXE 0xbae4e, 0xb960a): in turn-based play a unit takes its gas
	// and burning doses as it spends time units, (TU * 400 / max TU) / 16 of them for the TU an
	// action costs, and the same for the TU left unused at the end of its side's turn. A whole
	// turn's TU is 25 doses, as many as 25 seconds of real time. Each dose is a burning step and
	// a dose of the gas on the unit's tile (0x7b090); they stop once the unit is down.
	if (state.current_battle->mode != Battle::Mode::TurnBased || timeUnits <= 0)
	{
		return;
	}
	const int maxTU = agent->current_stats.time_units;
	if (maxTU <= 0)
	{
		return;
	}
	const int doses = timeUnits * 400 / maxTU / 16;
	if (doses <= 0)
	{
		return;
	}
	sp<BattleHazard> gas;
	auto tile = tileObject ? tileObject->getOwningTile() : nullptr;
	if (tile)
	{
		for (auto &obj : tile->ownedObjects)
		{
			if (obj->getType() == TileObject::Type::Hazard)
			{
				auto hazard = std::static_pointer_cast<TileObjectBattleHazard>(obj)->getHazard();
				if (hazard && hazard->densityGas)
				{
					gas = hazard;
				}
				break;
			}
		}
	}
	for (int dose = 0; dose < doses && isConscious(); dose++)
	{
		if (burningStrength > 0)
		{
			// On a random part (TACP.EXE 0x7afce)
			auto part = BodyPart::Body;
			const bool sixth = pickBlastSlot(state, part);
			applyDamage(state, (burningStrength + 19) / 20, {&state, "DAMAGETYPE_INCENDIARY"}, part,
			            DamageSource::Gas, nullptr, sixth);
			burningStrength = std::max(0, burningStrength - BURNING_LOSS_PER_SECOND);
		}
		if (gas && isConscious())
		{
			gas->applyGasToUnit(state, {&state, id}, 1);
		}
	}
}

void BattleUnit::spendRemainingTU(GameState &state, bool allowInterrupt)
{
	applyGasDoses(state, agent->modified_stats.time_units);
	agent->modified_stats.time_units = 0;
	if (allowInterrupt)
	{
		state.current_battle->giveInterruptChanceToUnits(state, {&state, id},
		                                                 agent->getReactionValue());
	}
}

int BattleUnit::getPickupCost() const { return initialTU * 10 / 100; }

int BattleUnit::getThrowCost() const { return initialTU * 18 / 100; }

int BattleUnit::getMedikitCost() const { return initialTU * 375 / 1000; }

int BattleUnit::getMotionScannerCost() const { return initialTU * 10 / 100; }

int BattleUnit::getTeleporterCost() const { return initialTU * 55 / 100; }

int BattleUnit::getTurnCost() const { return 1; }

int BattleUnit::getBodyStateChangeCost(BodyState from, BodyState to) const
{
	// If not within these conditions, it costs nothing!
	switch (to)
	{
		case BodyState::Flying:
		case BodyState::Standing:
			switch (from)
			{
				case BodyState::Kneeling:
					return 8;
				case BodyState::Prone:
					return 16;
				default:
					return 0;
			}
			break;
		case BodyState::Kneeling:
			switch (from)
			{
				case BodyState::Prone:
				case BodyState::Standing:
				case BodyState::Flying:
					return 8;
				default:
					return 0;
			}
			break;
		case BodyState::Prone:
			switch (from)
			{
				case BodyState::Kneeling:
				case BodyState::Standing:
				case BodyState::Flying:
					return 8;
				default:
					return 0;
			}
			break;
		case BodyState::Throwing:
			return getThrowCost();
		default:
			return 0;
	}
}

void BattleUnit::beginTurn(GameState &state)
{
	std::ignore = state;
	tilesMoved = 0;
	agent->modified_stats.restoreTU();
	// As in the original game (TACP.EXE 0xb9920): units with limbs lose 10 TU a turn while their
	// legs are fatally wounded, and nobody gets fewer than 10
	if (agent->type->armorKind < 2 && fatalWounds[BodyPart::Legs] > 0)
	{
		agent->modified_stats.time_units -= 10;
	}
	agent->modified_stats.time_units = std::max(agent->modified_stats.time_units, 10);
	initialTU = agent->modified_stats.time_units;
	if (!missions.empty() && missions.front()->type == BattleUnitMission::Type::AcquireTU)
	{
		missions.front()->allowContinue = true;
	}
}

bool BattleUnit::isDead() const { return agent->isDead() || destroyed; }

bool BattleUnit::isUnconscious() const { return !isDead() && stunDamage >= agent->getHealth(); }

bool BattleUnit::isConscious() const
{
	return !isDead() && !retreated && stunDamage < agent->getHealth() &&
	       (current_body_state != BodyState::Downed || target_body_state != BodyState::Downed) &&
	       target_body_state != BodyState::Dead;
}

bool BattleUnit::isStatic() const
{
	return !falling && current_movement_state == MovementState::None;
}

bool BattleUnit::isBusy() const
{
	return !missions.empty() || isAttacking() ||
	       (getAIType() != AIType::Civilian && getAIType() != AIType::None &&
	        !visibleEnemies.empty());
}

bool BattleUnit::isAttacking() const { return weaponStatus != WeaponStatus::NotFiring; }

bool BattleUnit::isThrowing() const { return isDoing(BattleUnitMission::Type::ThrowItem); }

bool BattleUnit::isMoving() const
{
	return isDoing(BattleUnitMission::Type::GotoLocation) ||
	       isDoing(BattleUnitMission::Type::ReachGoal);
}

bool BattleUnit::isDoing(BattleUnitMission::Type missionType) const
{
	bool found = false;
	for (auto &m : missions)
	{
		if (m->type == missionType)
		{
			found = true;
			break;
		}
	}
	return found;
}

BattleUnitType BattleUnit::getType() const
{
	if (isLarge())
	{
		if (canFly())
		{
			return BattleUnitType::LargeFlyer;
		}
		else
		{
			return BattleUnitType::LargeWalker;
		}
	}
	else
	{
		if (canFly())
		{
			return BattleUnitType::SmallFlyer;
		}
		else
		{
			return BattleUnitType::SmallWalker;
		}
	}
}

bool BattleUnit::isAIControlled(GameState &state) const
{
	return owner != state.current_battle->currentPlayer;
}

bool BattleUnit::isCloaked() const { return cloakTicksAccumulated >= CLOAK_TICKS_REQUIRED_UNIT; }

AIType BattleUnit::getAIType() const
{
	switch (moraleState)
	{
		case MoraleState::Normal:
			return agent->type->aiType;
		case MoraleState::PanicFreeze:
			return AIType::PanicFreeze;
		case MoraleState::PanicRun:
			return AIType::PanicRun;
		case MoraleState::Berserk:
			return AIType::Berserk;
	}
	LogError("Unhandled morale state in getAIType()");
	return AIType::None;
}

bool BattleUnit::canFly() const
{
	return isConscious() && agent->isBodyStateAllowed(BodyState::Flying);
}

bool BattleUnit::canMove() const
{
	if (!isConscious() || agent->overEncumbred)
	{
		return false;
	}
	if (agent->isMovementStateAllowed(MovementState::Normal) ||
	    agent->isMovementStateAllowed(MovementState::Running))
	{
		return true;
	}
	return false;
}

bool BattleUnit::canProne(Vec3<int> pos, Vec2<int> fac) const
{
	if (isLarge())
	{
		LogError("Large unit attempting to go prone? WTF? Should large units ever acces this?");
		return false;
	}
	// Check if agent can go prone and stand in its current tile
	if (!agent->isBodyStateAllowed(BodyState::Prone) || !tileObject->getOwningTile()->getCanStand())
		return false;
	// Check if agent can put legs in the tile behind. Conditions
	// 1) Target tile provides standing ability
	// 2) Target tile height is not too big compared to current tile
	// 3) Target tile is passable
	// 4) Target tile has no unit occupying it (other than us)
	Vec3<int> legsPos = pos - Vec3<int>{fac.x, fac.y, 0};
	if ((legsPos.x >= 0) && (legsPos.x < tileObject->map.size.x) && (legsPos.y >= 0) &&
	    (legsPos.y < tileObject->map.size.y) && (legsPos.z >= 0) &&
	    (legsPos.z < tileObject->map.size.z))
	{
		auto bodyTile = tileObject->map.getTile(pos);
		auto legsTile = tileObject->map.getTile(legsPos);
		if (legsTile->canStand && bodyTile->canStand &&
		    std::abs(legsTile->height - bodyTile->height) <= 0.25f &&
		    legsTile->getPassable(false, agent->type->bodyType->height.at(BodyState::Prone)) &&
		    (legsPos == (Vec3<int>)position || !legsTile->getUnitIfPresent(true, true)))
		{
			return true;
		}
	}
	return false;
}

bool BattleUnit::canKneel() const
{
	if (!agent->isBodyStateAllowed(BodyState::Kneeling) ||
	    !tileObject->getOwningTile()->getCanStand(isLarge()))
		return false;
	return true;
}

void BattleUnit::addFatalWound(BodyPart fatalWoundPart) { fatalWounds[fatalWoundPart]++; }

void BattleUnit::applyDamageDirect(GameState &state, int damage, bool generateFatalWounds,
                                   BodyPart fatalWoundPart, int stunPower,
                                   StateRef<BattleUnit> attacker, bool violent, int woundDamage)
{
	// The damage the fatal wound roll uses, if it's not the damage dealt
	if (woundDamage < 0)
	{
		woundDamage = damage;
	}

	// Just a blank value for checks (if equal to this means no event)
	static auto NO_EVENT = GameEventType::AgentArrived;

	if (isDead())
	{
		return;
	}
	if (generateFatalWounds && agent->type->immuneToFatalWounds)
	{
		generateFatalWounds = false;
	}

	bool wasConscious = isConscious();
	bool fatal = false;

	auto eventType = NO_EVENT;
	// Deal stun damage
	if (stunPower > 0)
	{
		stunDamage += clamp(damage, 0, std::max(0, stunPower + agent->getMaxHealth() - stunDamage));
	}
	// Deal health damage
	else
	{
		bool lessThanOneThird = agent->modified_stats.health * 3 / agent->current_stats.health == 0;
		if (agent->owner == state.getPlayer())
		{
			agent->recordHealthLost(std::min(damage, std::max(0, agent->modified_stats.health)));
		}
		agent->modified_stats.health -= damage;
		// Morale lost to wounds, as in the original game (TACP.EXE 0xb1f83, bravery in tens)
		if (agent->modified_stats.bravery / 10 > 0)
		{
			agent->modified_stats.loseMorale(damage * 50 / agent->current_stats.health *
			                                 (15 - agent->modified_stats.bravery / 10) / 10);
		}
		eventType = (agent->modified_stats.health * 3 / agent->current_stats.health == 0) &&
		                    !lessThanOneThird
		                ? GameEventType::AgentBadlyInjured
		                : GameEventType::AgentInjured;
	}

	// Generate fatal wounds, as in the original game (TACP.EXE 0x5f5a8): when the hit is over an
	// eighth of the unit's health, with a chance of rand(0..100) < 100 x damage / health
	if (generateFatalWounds && woundDamage > agent->current_stats.health / 8 &&
	    randBoundsInclusive(state.rng, 0, 100) < 100 * woundDamage / agent->current_stats.health)
	{
		addFatalWound(fatalWoundPart);
		eventType = GameEventType::AgentCriticallyWounded;
		fatal = true;
	}

	// Die or go unconscious
	if (isDead())
	{
		eventType = NO_EVENT; // cancel event on death
		die(state, attacker, violent);
		return;
	}
	else if (!isConscious() && wasConscious)
	{
		eventType = NO_EVENT; // cancel event on falling down
		fallUnconscious(state);
	}

	if (eventType != NO_EVENT)
	{
		sendAgentEvent(state, eventType, true);
	}

	if (wasConscious)
	{
		// Emit sound fatal wound
		if (fatal)
		{
			if (agent->type->fatalWoundSfx.find(agent->gender) !=
			        agent->type->fatalWoundSfx.end() &&
			    !agent->type->fatalWoundSfx.at(agent->gender).empty())
			{
				fw().soundBackend->playSample(
				    pickRandom(state.rng, agent->type->fatalWoundSfx.at(agent->gender)), position);
			}
		}
		// Emit sound wound
		else if (stunPower == 0)
		{
			if (agent->type->damageSfx.find(agent->gender) != agent->type->damageSfx.end() &&
			    !agent->type->damageSfx.at(agent->gender).empty())
			{
				fw().soundBackend->playSample(
				    pickRandom(state.rng, agent->type->damageSfx.at(agent->gender)), position);
			}
		}
	}

	return;
}

void BattleUnit::applyStunHit(GameState &state, int damage, StateRef<DamageType> damageType,
                              BodyPart bodyPart, bool sixthSlot)
{
	sixthSlot = sixthSlot && agent->type->armorKind == 2;
	// As in the original game (TACP.EXE 0x5fea0): shields and armour only reduce the hit and don't
	// wear down; worn armour counts at its full value; the unit's own modifier scales what's left
	// (natural armour's units twice), and stun builds up to at most 255
	if (isDead())
	{
		return;
	}
	if (!damageType->ignore_shield)
	{
		if (auto shield = agent->getFirstShield(state))
		{
			damage = damageType->dealDamage(damage, shield->type->damage_modifier);
			damage = damage < shield->ammo ? 0 : damage - shield->ammo;
		}
	}
	auto armor = sixthSlot ? nullptr : agent->getArmor(bodyPart);
	if (armor)
	{
		damage = damageType->dealDamage(damage, armor->type->damage_modifier);
		damage = damage > armor->type->armor ? damage - armor->type->armor : 0;
	}
	else
	{
		const int naturalArmor =
		    sixthSlot
		        ? std::max(0, agent->type->armorSixth - sixthArmorWear)
		        : std::max(0, agent->type->armor.at(bodyPart) - naturalArmorWear[bodyPart]);
		if (naturalArmor > 0)
		{
			damage = damageType->dealDamage(damage, agent->type->damage_modifier);
			damage = damage > naturalArmor ? damage - naturalArmor : 0;
		}
	}
	damage = damageType->dealDamage(damage, agent->type->damage_modifier);
	if (damage <= 0)
	{
		return;
	}
	const bool wasConscious = isConscious();
	stunDamage = std::min(stunDamage + damage, 255);
	if (wasConscious && !isConscious())
	{
		fallUnconscious(state);
	}
}

bool BattleUnit::pickBlastSlot(GameState &state, BodyPart &part) const
{
	const int slot = randBoundsInclusive(state.rng, 0, agent->type->armorKind == 2 ? 5 : 4);
	part = slot == 5 ? BodyPart::Body : (BodyPart)slot;
	return slot == 5;
}

bool BattleUnit::applyDamage(GameState &state, int power, StateRef<DamageType> damageType,
                             BodyPart bodyPart, DamageSource source, StateRef<BattleUnit> attacker,
                             bool sixthSlot)
{
	// Only a unit without limbs has a sixth slot (TACP.EXE 0x9be20); its wounds are kept with the
	// body's here
	sixthSlot = sixthSlot && agent->type->armorKind == 2;
	if (sixthSlot)
	{
		bodyPart = BodyPart::Body;
	}

	// A gas dose every second is not a hit, so it makes no hit sound
	if (damageType->doesImpactDamage() && source != DamageSource::Gas)
	{
		fw().soundBackend->playSample(pickRandom(state.rng, *genericHitSounds), position);
	}

	// Calculate damage
	int damage = 0;
	// As in the original game (TACP.EXE 0x7d4e1-0x7d684): a blast deals its strength where the
	// unit stands, with no roll
	if (source == DamageSource::Gas || source == DamageSource::Blast)
	{
		damage = power;
	}
	else if (damageType->effectType == DamageType::EffectType::Smoke) // smoke deals 1-3 stun damage
	{
		power = 2;
		damage = randDamage050150(state.rng, power);
	}
	else if (damageType->effectType == DamageType::EffectType::Fire)
	{
		switch (source)
		{
			case DamageSource::Impact:
				// As in the original game (TACP.EXE 0x7d0f4, 0x7afb0): an incendiary blast burns
				// for (its strength + 19) / 20 at once
				damage = (std::min(power, 255) + 19) / 20;
				break;
			case DamageSource::Hazard:
				damage = randBoundsInclusive(state.rng, 1, 12);
				break;
			case DamageSource::Debuff:
				damage = randBoundsInclusive(state.rng, 5, 10);
				break;
			case DamageSource::Gas:
			case DamageSource::Blast:
				break;
		}
	}
	else if (damageType->explosive) // explosive deals 50-150% damage
	{
		damage = randDamage050150(state.rng, power);
	}
	else if (config().getBool("OpenApoc.NewFeature.UFODamageModel"))
	{
		damage = randDamage000200(state.rng, power);
	}
	else
	{
		damage = randDamage050150(state.rng, power);
	}

	if (damageType->effectType == DamageType::EffectType::Stun)
	{
		applyStunHit(state, damage, damageType, bodyPart, sixthSlot);
		return false;
	}

	// Hit shield if present
	if (!damageType->ignore_shield)
	{
		auto shield = agent->getFirstShield(state);
		if (shield)
		{
			// As in the original game (TACP.EXE 0x5f2a9): the shield's modifier scales the hit. A
			// shield with more points than that absorbs it; otherwise the shield is destroyed and
			// the whole scaled hit goes on to the armour and the unit.
			damage = damageType->dealDamage(damage, shield->type->damage_modifier);
			state.current_battle->placeDoodad(shield->type->shield_graphic,
			                                  tileObject->getCenter());
			if (shield->ammo > damage)
			{
				shield->ammo -= damage;
				return true;
			}
			agent->removeEquipment(state, shield);
		}
	}

	// Apply enzyme if penetrated shields: as in the original game (TACP.EXE 0x5da3c), a hit adds
	// the weapon's power to the enzyme's intensity, up to 255. The enzyme's own hits on the body
	// (a Debuff) don't add more.
	if (damageType->effectType == DamageType::EffectType::Enzyme && source != DamageSource::Debuff)
	{
		enzymeDebuffIntensity = std::min(255, enzymeDebuffIntensity + power);
		enzymeAttacker = attacker;
	}

	// Find out armor type
	auto armor = sixthSlot ? nullptr : agent->getArmor(bodyPart);
	int armorValue = 0;
	StateRef<DamageModifier> damageModifier;
	if (sixthSlot)
	{
		armorValue = std::max(0, agent->type->armorSixth - sixthArmorWear);
		damageModifier = agent->type->damage_modifier;
	}
	else if (armor)
	{
		armorValue = armor->armor;
		damageModifier = armor->type->damage_modifier;
	}
	else
	{
		armorValue = std::max(0, agent->type->armor.at(bodyPart) - naturalArmorWear[bodyPart]);
		damageModifier = agent->type->damage_modifier;
	}

	if (damageType->effectType == DamageType::EffectType::Psionic)
	{
		applyMoraleDamage(damage, power, state);
		// Deal only damage to morale
		damage = 0;
	}

	// Catch on fire
	if (damageType->effectType == DamageType::EffectType::Fire)
	{
		switch (source)
		{
			case DamageSource::Impact:
				// As in the original game (TACP.EXE 0x7d0c5-0x7d0ee): a blast stronger than 24
				// sets the unit burning at the blast's strength
				if (power > BURNING_MIN_BLAST)
				{
					burningStrength = std::min(power, 255);
					fireDebuffTicksAccumulated = 0;
				}
				break;
			case DamageSource::Hazard:
				// OpenApoc's own chance; the original lights a unit its fire has hurt at the
				// fire's strength, if that is more than the unit is burning (0x7b206)
				if (randBoundsExclusive(state.rng, 0, 100) <
				    damageType->dealDamage(40, damageModifier))
				{
					burningStrength = std::max(burningStrength, (int)BURNING_FROM_FIRE);
				}
				break;
			case DamageSource::Debuff:
			case DamageSource::Gas:
			case DamageSource::Blast:
				break;
		}
	}
	// Armour, as in the original game (TACP.EXE 0x5f3b1): the hit is scaled by the armour's
	// damage modifier, wears the armour down by 3 x damage / armour value (destroying it once that
	// reaches the value), and the armour value is taken off what goes through. Worn armour then
	// lets the unit's own modifier scale what's left. Natural armour wears down the same way.
	// Smoke ignores armor value but does not ignore damage modifier
	damage = damageType->dealDamage(damage, damageModifier);
	if (!damageType->ignoresArmorValue() && armorValue > 0)
	{
		// Smoke, fire and stun damage does not damage armor
		if (damageType->dealsArmorDamage())
		{
			const int wear = 3 * damage / armorValue;
			if (armor)
			{
				if (wear >= armor->armor)
				{
					agent->removeEquipment(state, armor);
				}
				else
				{
					armor->armor -= wear;
				}
			}
			else if (sixthSlot)
			{
				sixthArmorWear += std::min(wear, armorValue);
			}
			else
			{
				naturalArmorWear[bodyPart] += std::min(wear, armorValue);
			}
		}
		damage = armorValue >= damage ? 0 : damage - armorValue;
	}
	if (armor)
	{
		damage = damageType->dealDamage(damage, agent->type->damage_modifier);
	}

	if (this->owner == state.getPlayer())
	{
		damage = (double)damage * config().getFloat("OpenApoc.Cheat.DamageReceivedMultiplier");
	}
	if (attacker && attacker->owner == state.getPlayer())
	{
		damage = (double)damage * config().getFloat("OpenApoc.Cheat.DamageInflictedMultiplier");
	}

	// No damage
	if (damage <= 0)
	{
		return false;
	}

	// As in the original game (TACP.EXE 0x5f5f7): a hit to a leg or an arm (the original's body
	// parts 0, 2 and 3) takes at most a third of the unit's health, for units that have limbs. The
	// fatal wound roll still uses the full damage.
	const int woundDamage = damage;
	if (agent->type->armorKind < 2 &&
	    (bodyPart == BodyPart::Legs || bodyPart == BodyPart::LeftArm ||
	     bodyPart == BodyPart::RightArm))
	{
		damage = std::min(damage, agent->current_stats.health / 3);
	}

	// Explosions also stun, as a separate hit (BattleExplosion, as in TACP.EXE 0x7d656)
	applyDamageDirect(state, damage, damageType->dealsFatalWounds(), bodyPart,
	                  // A gas dose given as damage is damage (TACP.EXE 0x5f240 has no stun case)
	                  damageType->dealsStunDamage() && source != DamageSource::Gas ? power : 0,
	                  attacker, !damageType->non_violent, woundDamage);

	return false;
}

void BattleUnit::applyMoraleDamage(int moraleDamage, int psiAttackPower, GameState &state)
{
	LogWarning("Psionic damageType");
	const int random = randBoundsExclusive(state.rng, 0, 100);
	const int chance =
	    getPsiAttackChance(psiAttackPower, agent->modified_stats.psi_defence, PsiStatus::Panic);

	LogWarning("Chance: {0}  Random: {1}", chance, random);

	if (random < chance)
	{
		LogWarning("Psionic damage passed the defence of {0}", agent->name);
		agent->modified_stats.loseMorale(moraleDamage);
		LogWarning("morale: {0}", agent->modified_stats.bravery);
	}
}

int BattleUnit::partHit(int side, int z, int height, int armorKind, int stance)
{
	if (armorKind >= 2)
	{
		return z >= height ? 4 : (z <= 0 ? 5 : side);
	}
	static const int bySide[] = {1, 3, 1, 2};
	if (stance >= 2)
	{
		// Lying down it is the end that's hit: the legs from behind, the head or an arm from the
		// front
		return side == 2 ? 0 : (side == 0 ? -1 : 1);
	}
	if (z < (stance == 0 ? height / 2 : height * 2 / 5))
	{
		return 0;
	}
	if (z > (stance == 0 ? height * 4 / 5 : height * 3 / 4))
	{
		return 4;
	}
	return bySide[side];
}

BodyPart BattleUnit::determineBodyPartHit(GameState &state, Vec3<float> cposition,
                                          bool &sixthSlot) const
{
	// As in the original game (TACP.EXE 0x631e0): the height and the side of the unit the hit is
	// on decide, not the way the shot was going
	sixthSlot = false;
	const Vec3<float> offset = cposition - position;
	static const Vec2<int> facings[] = {{0, -1}, {1, -1}, {1, 0},  {1, 1},
	                                    {0, 1},  {-1, 1}, {-1, 0}, {-1, -1}};
	int turned = 0;
	for (int i = 0; i < 8; i++)
	{
		if (facings[i] == facing)
		{
			turned = i;
		}
	}
	// In voxels, as the original counts: 24 across a tile and 40 up a level
	const int east = (int)floorf(offset.x * 24.0f + 0.01f);
	const int north = -(int)floorf(offset.y * 24.0f + 0.01f);
	int z = (int)floorf(offset.z * 40.0f + 0.01f);
	const int kind = agent->type->armorKind;
	const int height = getCurrentHeight();
	if (kind >= 2)
	{
		// The original's shapes have a layer more at the top, and ours are two of its voxels each.
		// At the rim an end counts as the side.
		const bool bottom = z < 2, top = z >= height - 2;
		if (bottom || top)
		{
			z = tileObject && tileObject->isHitInsideRim(cposition) ? (bottom ? 0 : height) : 1;
		}
	}
	int stance = 0;
	if (current_body_state == BodyState::Kneeling)
	{
		stance = 1;
	}
	else if (current_body_state == BodyState::Prone || current_body_state == BodyState::Downed)
	{
		stance = 2;
	}
	int part = partHit(hitSide(east, north, turned), z, height, kind, stance);
	if (part < 0)
	{
		part = randBoundsInclusive(state.rng, 0, 2) == 2 ? 4 : (randBool(state.rng) ? 2 : 3);
	}
	switch (part)
	{
		case 0:
			return BodyPart::Legs;
		case 2:
			return BodyPart::LeftArm;
		case 3:
			return BodyPart::RightArm;
		case 4:
			return BodyPart::Helmet;
		case 5:
			sixthSlot = kind == 2;
			return BodyPart::Body;
		default:
			return BodyPart::Body;
	}
}

bool BattleUnit::handleCollision(GameState &state, Collision &c)
{
	std::ignore = state;

	// Corpses do not handle collision
	if (isDead())
		return false;

	if (!this->tileObject)
	{
		LogError("It's possible multiple projectiles hit the same tile in the same tick (?)");
		return false;
	}

	auto projectile = c.projectile.get();
	if (projectile)
	{
		bool sixthSlot = false;
		auto partHit = determineBodyPartHit(state, c.position, sixthSlot);
		// If hit in helmet with brainsucker attached -> hit brainsucker instead
		if (brainSucker && partHit == BodyPart::Helmet)
		{
			brainSucker->handleCollision(state, c);
			return false;
		}
		else
		{
			state.current_battle->giveInterruptChanceToUnit(
			    state, {&state, id}, {&state, id},
			    projectile->firerUnit->agent->getReactionValue());
			notifyHit(position - glm::normalize(projectile->velocity) * 1.41f);
			// The original keeps the firer as the last unit to hit this one (TACP.EXE 0x5db55,
			// unit +0x288), none if the shot had no firer
			for (auto &ai : aiList.aiList)
			{
				if (ai->type == UnitAI::Type::Behavior)
				{
					std::static_pointer_cast<UnitAIBehavior>(ai)->hitBy = projectile->firerUnit;
				}
			}
			if (projectile->firerUnit)
			{
				if (projectile->firerUnit->experience.accuracyHits < 40)
				{
					projectile->firerUnit->experience.accuracyHits++;
				}
				if (state.current_battle->mode == Battle::Mode::TurnBased &&
				    state.current_battle->interruptUnits.find(projectile->firerUnit) !=
				        state.current_battle->interruptUnits.end())
				{
					projectile->firerUnit->experience.reactionHits++;
				}
			}
			return applyDamage(state, projectile->damage, projectile->damageType, partHit,
			                   DamageSource::Impact, projectile->firerUnit, sixthSlot);
		}
	}
	return false;
}

void BattleUnit::update(GameState &state, unsigned int ticks)
{
	bool realTime = state.current_battle->mode == Battle::Mode::RealTime;

	// Animate
	body_animation_ticks_static += ticks;

	// Destroyed or retreated units do not exist in the battlescape
	if (destroyed || retreated)
	{
		return;
	}

	// Update Items
	bool updatedShield = false;
	auto equipmentCopy = agent->equipment;
	for (auto &item : equipmentCopy)
	{
		if (item->type->type == AEquipmentType::Type::DisruptorShield &&
		    item->ammo < item->getPayloadType()->max_ammo)
		{
			if (updatedShield)
			{
				continue;
			}
			updatedShield = true;
		}
		item->update(state, ticks);
	}

	// Update Missions
	if (!this->missions.empty())
		this->missions.front()->update(state, *this, ticks);

	// [Update the Unit itself]

	if (realTime)
	{
		// Miscellaneous state updates, as well as unit's stats
		updateStateAndStats(state, ticks);
		// Unit regeneration
		updateRegen(state, ticks);
	}
	// Unit cloak - even in TB unit returns to cloaked after firing based on time
	updateCloak(state, ticks);
	// Unit events - was under fire, was requested to give way etc.
	updateEvents(state);
	// Idling: Auto-movement, auto-body change when idling
	updateIdling(state);
	// Crying: Enemies emit sounds periodically
	updateCrying(state);
	// Main bulk - update movement, body, hands and turning
	{
		bool wasUsingLift = usingLift;
		usingLift = false;

		// If not running we will consume these twice as fast, if prone thrice as
		unsigned int moveTicksRemaining =
		    ticks * agent->modified_stats.getMovementSpeed() * BASE_MOVETICKS_CONSUMPTION_RATE;
		unsigned int bodyTicksRemaining = ticks;
		unsigned int handsTicksRemaining = ticks;
		unsigned int turnTicksRemaining = ticks;

		// Unconscious units cannot move their hands or turn, they can only animate body or fall
		if (!isConscious())
		{
			handsTicksRemaining = 0;
			turnTicksRemaining = 0;
		}

		unsigned int lastMoveTicksRemaining = 0;
		unsigned int lastBodyTicksRemaining = 0;
		unsigned int lastHandsTicksRemaining = 0;
		unsigned int lastTurnTicksRemaining = 0;

		while (lastMoveTicksRemaining != moveTicksRemaining ||
		       lastBodyTicksRemaining != bodyTicksRemaining ||
		       lastHandsTicksRemaining != handsTicksRemaining ||
		       lastTurnTicksRemaining != turnTicksRemaining)
		{
			lastMoveTicksRemaining = moveTicksRemaining;
			lastBodyTicksRemaining = bodyTicksRemaining;
			lastHandsTicksRemaining = handsTicksRemaining;
			lastTurnTicksRemaining = turnTicksRemaining;

			// A unit can also die before this loop is ever entered (e.g. bleeding
			// out from a fatal wound in updateStateAndStats(), called earlier in
			// update()). Bail before touching movement/body/hands state, which
			// assume a live tileObject with a non-null owningTile.
			if (destroyed || retreated)
			{
				break;
			}

			updateCheckBeginFalling(state);
			updateBody(state, bodyTicksRemaining);
			updateHands(state, handsTicksRemaining);
			updateMovement(state, moveTicksRemaining, wasUsingLift);
			updateTurning(state, turnTicksRemaining, handsTicksRemaining);
			updateDisplayedItem(state);

			if (destroyed || retreated)
			{
				break;
			}
		}
	}
	if (destroyed || retreated)
	{
		return;
	}
	// Unit's attacking state
	updateAttacking(state, ticks);
	// Unit's psi attack state
	updatePsi(state, ticks);
	// AI
	updateAI(state, ticks);
	// Who else? :)
	triggerBrainsuckers(state);
}

void BattleUnit::updateTB(GameState &state)
{
	// Destroyed or retreated units do not exist in the battlescape
	if (destroyed || retreated)
	{
		return;
	}

	// Update Items
	bool updatedShield = false;
	for (auto &item : agent->equipment)
	{
		if (item->type->type == AEquipmentType::Type::DisruptorShield &&
		    item->ammo < item->getPayloadType()->max_ammo)
		{
			if (updatedShield)
			{
				continue;
			}
			updatedShield = true;
		}
		item->updateTB(state);
	}

	// Miscellaneous state updates, as well as unit's stats
	updateCloak(state, TICKS_PER_TURN);
	updateStateAndStats(state, TICKS_PER_TURN);
	updateRegen(state, TICKS_REGEN_PER_TURN);
}

void BattleUnit::updateCloak(GameState &state [[maybe_unused]], unsigned int ticks)
{
	if (isConscious())
	{
		auto e1 = agent->getFirstItemInSlot(EquipmentSlotType::LeftHand);
		auto e2 = agent->getFirstItemInSlot(EquipmentSlotType::RightHand);

		if (cloakTicksAccumulated < CLOAK_TICKS_REQUIRED_UNIT)
		{
			cloakTicksAccumulated += ticks;
		}
		if ((!e1 || e1->type->type != AEquipmentType::Type::CloakingField) &&
		    (!e2 || e2->type->type != AEquipmentType::Type::CloakingField))
		{
			cloakTicksAccumulated = 0;
		}
	}
}

void BattleUnit::updateStateAndStats(GameState &state, unsigned int ticks)
{
	bool realTime = state.current_battle->mode == Battle::Mode::RealTime;

	if (isDead())
	{
		return;
	}

	// Morale (units under mind control cannot have low morale event)
	if ((realTime || owner == state.current_battle->currentActiveOrganisation) && isConscious() &&
	    owner == agent->owner)
	{
		updateMorale(state, ticks);
	}

	// Fatal wounds / healing
	if (isFatallyWounded() && !isDead())
	{
		updateWoundsAndHealing(state, ticks);
	}

	// Process enzyme. In turn-based play this runs once a turn, standing for the original's 400
	// ticks a round (TACP.EXE 0xb7001 runs it every 6 of them).
	if (enzymeDebuffIntensity > 0)
	{
		enzymeDebuffTicksAccumulated += state.current_battle->mode == Battle::Mode::TurnBased
		                                    ? TICKS_OF_WOUNDS_PER_TURN
		                                    : ticks;
		while (enzymeDebuffTicksAccumulated >= TICKS_PER_ENZYME_EFFECT &&
		       enzymeDebuffIntensity > 0 && !isDead())
		{
			enzymeDebuffTicksAccumulated -= TICKS_PER_ENZYME_EFFECT;

			applyEnzymeEffect(state);
		}
	}

	// Process fire
	if (fireDebuffTicksRemaining > 0 && burningStrength == 0)
	{
		// A save from before burning followed the original: 4 strength per second left
		burningStrength = std::min(255, (int)(fireDebuffTicksRemaining / TICKS_PER_FIRE_EFFECT) *
		                                    BURNING_LOSS_PER_SECOND);
	}
	fireDebuffTicksRemaining = 0;
	if (burningStrength > 0 && realTime)
	{
		// As in the original game (TACP.EXE 0x7b0e7): once a second a burning unit takes
		// (strength + 19) / 20 damage, and the strength drops by 4. In turn-based play that is
		// part of the doses for TU spent (applyGasDoses).
		fireDebuffTicksAccumulated += ticks;
		while (fireDebuffTicksAccumulated >= TICKS_PER_FIRE_EFFECT && burningStrength > 0 &&
		       !isDead())
		{
			fireDebuffTicksAccumulated -= TICKS_PER_FIRE_EFFECT;
			applyDamage(state, (burningStrength + 19) / 20, {&state, "DAMAGETYPE_INCENDIARY"},
			            BodyPart::Body, DamageSource::Gas);
			burningStrength = std::max(0, burningStrength - BURNING_LOSS_PER_SECOND);
		}
	}
}

void BattleUnit::updateMorale(GameState &state, unsigned int ticks)
{
	auto e1 = agent->getFirstItemInSlot(EquipmentSlotType::LeftHand);
	auto e2 = agent->getFirstItemInSlot(EquipmentSlotType::RightHand);

	// As in the original game (TACP.EXE 0xb1460), checked once a turn, and every 100 ticks in real
	// time (0x65609). A panicking unit gains 5 morale a check and recovers once over 30,
	// gaining 20 more (0xb1c70). A calm unit with morale of 30 or less panics if rand(0..30) >=
	// morale; rand(0..9) - morale then picks the state: 6 or more freezes, 3 to 5 goes berserk
	// (frozen instead without a weapon in hand), less runs.
	if (state.current_battle->mode == Battle::Mode::TurnBased)
	{
		ticks = LOWMORALE_CHECK_INTERVAL;
	}
	if (moraleState != MoraleState::Normal)
	{
		moraleTicksAccumulated += ticks;
		while (moraleTicksAccumulated >= LOWMORALE_CHECK_INTERVAL &&
		       moraleState != MoraleState::Normal)
		{
			moraleTicksAccumulated -= LOWMORALE_CHECK_INTERVAL;
			if (agent->modified_stats.morale <= 30)
			{
				agent->modified_stats.gainMorale(5);
			}
			if (agent->modified_stats.morale > 30)
			{
				agent->modified_stats.gainMorale(20);
				moraleStateTicksRemaining = 0;
				moraleState = MoraleState::Normal;
				sendAgentEvent(state, GameEventType::AgentPanicOver, true);
				stopAttacking();
				cancelMissions(state, true);
				aiList.reset(state, *this);
			}
		}
	}
	else
	{
		moraleTicksAccumulated += ticks;
		while (moraleTicksAccumulated >= LOWMORALE_CHECK_INTERVAL &&
		       moraleState == MoraleState::Normal)
		{
			moraleTicksAccumulated -= LOWMORALE_CHECK_INTERVAL;

			const int morale = agent->modified_stats.morale;
			if (morale <= 30 && randBoundsInclusive(state.rng, 0, 30) >= morale)
			{
				const int roll = randBoundsInclusive(state.rng, 0, 9) - morale;
				auto isWeapon = [](const sp<AEquipment> &e)
				{ return e && e->type->type == AEquipmentType::Type::Weapon; };
				if (roll >= 6)
				{
					moraleState = MoraleState::PanicFreeze;
				}
				else if (roll >= 3)
				{
					moraleState = isWeapon(e1) || isWeapon(e2) ? MoraleState::Berserk
					                                           : MoraleState::PanicFreeze;
				}
				else if (agent->type->freezesInsteadOfPanicking())
				{
					moraleState = MoraleState::PanicFreeze;
				}
				else
				{
					moraleState = MoraleState::PanicRun;
				}
				moraleStateTicksRemaining = TICKS_PER_LOWMORALE_STATE;
				stopAttacking();
				cancelMissions(state);
				aiList.reset(state, *this);
				// Notify
				switch (moraleState)
				{
					case MoraleState::PanicFreeze:
						sendAgentEvent(state, GameEventType::AgentFrozen, true);
						break;
					case MoraleState::PanicRun:
						sendAgentEvent(state, GameEventType::AgentPanicked, true);
						break;
					case MoraleState::Berserk:
						sendAgentEvent(state, GameEventType::AgentBerserk, true);
						break;
					default:
						break;
				}
				// Have a chance to drop items in hand
				// Units without an inventory (base turrets) have built-in weapons and never drop
				if (moraleState != MoraleState::Berserk && agent->type->inventory)
				{
					if (randBool(state.rng))
					{
						if (e1)
						{
							addMission(state, BattleUnitMission::dropItem(*this, e1));
						}
						if (e2)
						{
							addMission(state, BattleUnitMission::dropItem(*this, e2));
						}
					}
				}
			}
		}
	}
}

void BattleUnit::updateWoundsAndHealing(GameState &state, unsigned int ticks)
{
	// Ensure still have item if healing: one medikit for each body part being treated
	int medikitsInHand = countMedikitsInHand();
	if (medikitsInHand < 2)
	{
		isSecondHealing = false;
	}
	if (medikitsInHand < 1)
	{
		isHealing = false;
	}

	bool unconscious = isUnconscious();
	// In turn-based play this runs once a turn, standing for the original's 400 ticks a round
	if (state.current_battle->mode == Battle::Mode::TurnBased)
	{
		ticks = TICKS_OF_WOUNDS_PER_TURN;
	}
	woundTicksAccumulated += ticks;
	while (woundTicksAccumulated >= TICKS_PER_WOUND_EFFECT)
	{
		woundTicksAccumulated -= TICKS_PER_WOUND_EFFECT;
		for (auto &w : fatalWounds)
		{
			if (w.second > 0)
			{
				if (agent->owner == state.getPlayer())
				{
					agent->recordHealthLost(
					    std::min(w.second, std::max(0, agent->modified_stats.health)));
				}
				agent->modified_stats.health -= w.second;
			}
		}
	}
	// A medikit in hand closes one wound of the treated body part every 150 ticks and heals 5 HP,
	// up to the unit's maximum (TACP.EXE 0xa3828)
	if (isHealing && state.current_battle->mode == Battle::Mode::RealTime)
	{
		healingTicksAccumulated += ticks;
		while (healingTicksAccumulated >= TICKS_PER_MEDIKIT_HEAL &&
		       fatalWounds[healingBodyPart] > 0)
		{
			healingTicksAccumulated -= TICKS_PER_MEDIKIT_HEAL;
			fatalWounds[healingBodyPart]--;
			agent->modified_stats.health =
			    std::min(agent->modified_stats.health + 5, agent->current_stats.health);
		}
	}
	else
	{
		healingTicksAccumulated = 0;
	}
	if (isSecondHealing && state.current_battle->mode == Battle::Mode::RealTime)
	{
		secondHealingTicksAccumulated += ticks;
		while (secondHealingTicksAccumulated >= TICKS_PER_MEDIKIT_HEAL &&
		       fatalWounds[secondHealingBodyPart] > 0)
		{
			secondHealingTicksAccumulated -= TICKS_PER_MEDIKIT_HEAL;
			fatalWounds[secondHealingBodyPart]--;
			agent->modified_stats.health =
			    std::min(agent->modified_stats.health + 5, agent->current_stats.health);
		}
	}
	else
	{
		secondHealingTicksAccumulated = 0;
	}
	// If fully healed the body part
	if (isHealing && fatalWounds[healingBodyPart] == 0)
	{
		isHealing = false;
	}
	if (isSecondHealing && fatalWounds[secondHealingBodyPart] == 0)
	{
		isSecondHealing = false;
	}
	// The second medikit carries on alone
	if (!isHealing && isSecondHealing)
	{
		isHealing = true;
		healingBodyPart = secondHealingBodyPart;
		healingTicksAccumulated = secondHealingTicksAccumulated;
		isSecondHealing = false;
		secondHealingTicksAccumulated = 0;
	}
	// If died or went unconscious due to wounds
	if (isDead())
	{
		// FIXME: Should units dying to fatal wounds go out violently or non-violently?
		die(state);
	}
	if (!unconscious && isUnconscious())
	{
		fallUnconscious(state);
	}
}

void BattleUnit::updateRegen(GameState &state, unsigned int ticks)
{
	bool realTime = state.current_battle->mode == Battle::Mode::RealTime;

	regenTicksAccumulated += ticks;
	while (regenTicksAccumulated >= TICKS_PER_SECOND)
	{
		regenTicksAccumulated -= TICKS_PER_SECOND;
		// Stun removal
		if (stunDamage > 0)
		{
			stunDamage--;
		}
		if (!isConscious() && !isUnconscious() && !isDead())
		{
			tryToRiseUp(state);
		}
		// Psi regen
		if (agent->modified_stats.psi_energy < agent->current_stats.psi_energy)
		{
			agent->modified_stats.psi_energy++;
		}
		// A mind shield's bonus wears off by 1 a second once it's out of hand (TACP.EXE 0x65b35)
		if (agent->modified_stats.psi_defence > agent->current_stats.psi_defence)
		{
			agent->modified_stats.psi_defence--;
		}
		agent->updatePsiDefence();
		// Sta regen or expenditure RT
		if (realTime)
		{
			switch (current_movement_state)
			{
				// Regen if not moving
				case MovementState::None:
				{
					int staRegen = agent->current_stats.stamina >= 1920
					                   ? 30
					                   : (agent->current_stats.stamina >= 1280 ? 20 : 10);
					agent->modified_stats.stamina = std::min(
					    agent->modified_stats.stamina + staRegen, agent->current_stats.stamina);
				}
				break;
				// No expenditure for special movements
				case MovementState::Strafing:
				case MovementState::Brainsuck:
					break;
				// If Prone 1/sec
				case MovementState::Reverse:
				case MovementState::Normal:
					if (current_body_state != BodyState::Prone)
					{
						break;
					}
					if (agent->modified_stats.stamina > 10)
					{
						agent->modified_stats.stamina -= 10;
						experience.staminaSpent += 10;
					}
					else
					{
						agent->modified_stats.stamina = 0;
					}
					break;
				// If Running 3/sec
				case MovementState::Running:
					if (agent->modified_stats.stamina > 30)
					{
						agent->modified_stats.stamina -= 30;
						experience.staminaSpent += 30;
					}
					else
					{
						agent->modified_stats.stamina = 0;
					}
					break;
			}
			// As in the original game (TACP.EXE 0x65323), firing while moving costs 1 more
			if (firedSinceRegen && current_movement_state != MovementState::None &&
			    agent->modified_stats.stamina > 0)
			{
				const int cost = std::min(10, agent->modified_stats.stamina);
				agent->modified_stats.stamina -= cost;
				experience.staminaSpent += cost;
			}
		}
		firedSinceRegen = false;
	}
	// Sta regen TB, as in the original game (TACP.EXE 0xb71af): when the unit's turn begins, it
	// recovers max(1, max stamina / 64) points for every 36 of (TU left * 400 / max TU), so up to
	// 11 steps if it spent no time units. The original's stamina points are 10 of ours, the same
	// scale as the real-time rates above.
	if (!realTime && initialTU > 0)
	{
		const int maxStamina = agent->current_stats.stamina / 10;
		const int steps = agent->modified_stats.time_units * 400 / initialTU / 36;
		const int staRegen = std::max(1, maxStamina / 64) * steps * 10;
		agent->modified_stats.stamina =
		    std::min(agent->modified_stats.stamina + staRegen, agent->current_stats.stamina);
	}
}

void BattleUnit::updateEvents(GameState &state)
{
	updateGiveWay(state);

	// Process spotting an enemy
	if (!visibleEnemies.empty())
	{
		// our target has a priority over others if enemy
		auto lastSeenEnemyPosition =
		    (targetUnit && state.current_battle->visibleEnemies[owner].find(targetUnit) !=
		                       state.current_battle->visibleEnemies[owner].end())
		        ? targetUnit->position
		        : (*visibleEnemies.begin())->position;

		aiList.notifyEnemySpotted(lastSeenEnemyPosition);
	}
}

void BattleUnit::updateGiveWay(GameState &state)
{
	// Try giving way if asked to
	// FIXME: Ensure we're not in a firefight before giving way!
	if (giveWayRequestData.size() > 0)
	{
		if (!missions.empty() || !isConscious())
		{
			giveWayRequestData.clear();
		}
		else
		{
			// If we're given a giveWay request 0, 0 it means we're asked to kneel temporarily
			if (giveWayRequestData.size() == 1 && giveWayRequestData.front().x == 0 &&
			    giveWayRequestData.front().y == 0 &&
			    canAfford(state, getBodyStateChangeCost(target_body_state, BodyState::Kneeling)))
			{
				// Give way
				setMission(state, BattleUnitMission::changeStance(*this, BodyState::Kneeling));
				// Give time for that unit to pass
				addMission(state, BattleUnitMission::snooze(*this, TICKS_PER_SECOND), true);
			}
			else
			{
				auto from = tileObject->getOwningTile();
				auto helper = BattleUnitTileHelper{tileObject->map, *this};
				for (auto &newHeading : giveWayRequestData)
				{
					// Asked to kneel, but can't afford it: that's not a direction to go
					if (newHeading.x == 0 && newHeading.y == 0)
					{
						continue;
					}
					for (int z = -1; z <= 1; z++)
					{
						if (z < 0 || z >= tileObject->map.size.z)
						{
							continue;
						}
						// Try the new heading
						Vec3<int> pos = {position.x + newHeading.x, position.y + newHeading.y,
						                 position.z + z};

						if (!tileObject->map.isTileInBounds(pos))
							continue;

						auto to = tileObject->map.getTile(pos);
						// Check if heading on our level is acceptable
						bool acceptable =
						    helper.canEnterTile(from, to) && helper.canEnterTile(to, from);
						// If not, check if we can go down one tile
						if (!acceptable && pos.z - 1 >= 0)
						{
							pos -= Vec3<int>{0, 0, 1};
							to = tileObject->map.getTile(pos);
							acceptable =
							    helper.canEnterTile(from, to) && helper.canEnterTile(to, from);
						}
						// If not, check if we can go up one tile
						if (!acceptable && pos.z + 2 < tileObject->map.size.z)
						{
							pos += Vec3<int>{0, 0, 2};
							to = tileObject->map.getTile(pos);
							acceptable =
							    helper.canEnterTile(from, to) && helper.canEnterTile(to, from);
						}
						if (acceptable)
						{
							// 01: Give way (move 1 tile away)
							setMission(state, BattleUnitMission::gotoLocation(*this, pos, 0));
							// 02: Turn to previous facing
							addMission(state, BattleUnitMission::turn(*this, facing), true);
							// 03: Give time for that unit to pass
							addMission(state, BattleUnitMission::snooze(*this, 60), true);
							// 04: Return to our position after we're done
							addMission(state, BattleUnitMission::gotoLocation(*this, position, 0),
							           true);
							// 05: Turn to previous facing
							addMission(state, BattleUnitMission::turn(*this, facing), true);
						}
						if (!missions.empty())
						{
							break;
						}
					}
					if (!missions.empty())
					{
						break;
					}
				}
			}
			giveWayRequestData.clear();
		}
	}
}

void BattleUnit::updateIdling(GameState &state)
{
	bool realTime = state.current_battle->mode == Battle::Mode::RealTime;

	if (missions.empty() && isConscious())
	{
		// Sanity checks
		// A cancelled mission (e.g. a brainsucker jump whose target fell unconscious, or a move
		// with no path after a failed shot) can leave a turn or body change orphaned. Repair it
		// instead of raising an error every tick (#746, #1707)
		if (goalFacing != facing)
		{
			LogWarning("Unit {0} ({1}) turning without a mission, cancelling the turn", id,
			           agent->type->id);
			goalFacing = facing;
			turning_animation_ticks_remaining = 0;
		}
		if (target_body_state != current_body_state)
		{
			LogWarning("Unit {0} ({1}) changing body state without a mission, finishing it", id,
			           agent->type->id);
			setBodyState(state, agent->isBodyStateAllowed(target_body_state) ? target_body_state
			                                                                 : current_body_state);
		}

		// Reach goal before everything else
		if (!atGoal)
		{
			// The only way unit can suddenly become not at goal when idling is if either
			// map part died under him, or dirt fell from above on him
			// Either way, moving to goal is not the correct way to solve this
			startFalling(state);
		}
		else if (realTime || (state.current_battle->interruptQueue.empty() &&
		                      (owner == state.current_battle->currentActiveOrganisation ||
		                       state.current_battle->interruptUnits.find({&state, id}) !=
		                           state.current_battle->interruptUnits.end())))
		{
			// The behaviour AI's stance (popping up from cover or ducking behind it) wins over
			// the one the stance modes give
			if (aiStanceSet && realTime)
			{
				if (current_body_state != aiStance && agent->isBodyStateAllowed(aiStance) &&
				    (aiStance != BodyState::Kneeling || canKneel()) &&
				    (aiStance != BodyState::Prone || canProne(position, facing)) &&
				    canAfford(state, getBodyStateChangeCost(target_body_state, aiStance), true))
				{
					setMission(state, BattleUnitMission::changeStance(*this, aiStance));
				}
			}
			// Kneel if not kneeling and should kneel
			else if (kneeling_mode == KneelingMode::Kneeling &&
			    current_body_state != BodyState::Kneeling && canKneel() &&
			    canAfford(state, getBodyStateChangeCost(target_body_state, BodyState::Kneeling),
			              true))
			{
				setMission(state, BattleUnitMission::changeStance(*this, BodyState::Kneeling));
			}
			// Go prone if not prone and should stay prone
			else if (movement_mode == MovementMode::Prone &&
			         current_body_state != BodyState::Prone &&
			         kneeling_mode != KneelingMode::Kneeling && canProne(position, facing) &&
			         canAfford(state, getBodyStateChangeCost(target_body_state, BodyState::Prone)))
			{
				setMission(state, BattleUnitMission::changeStance(*this, BodyState::Prone));
			}
			// Stand up if not standing up and should stand up
			else if ((movement_mode == MovementMode::Walking ||
			          movement_mode == MovementMode::Running) &&
			         kneeling_mode != KneelingMode::Kneeling &&
			         current_body_state != BodyState::Standing &&
			         current_body_state != BodyState::Flying)
			{
				if (agent->isBodyStateAllowed(BodyState::Standing))
				{
					if (canAfford(state,
					              getBodyStateChangeCost(target_body_state, BodyState::Standing)))
					{
						setMission(state,
						           BattleUnitMission::changeStance(*this, BodyState::Standing));
					}
				}
				else if (agent->isBodyStateAllowed(BodyState::Flying))
				{
					if (canAfford(state,
					              getBodyStateChangeCost(target_body_state, BodyState::Flying)))
					{
						setMission(state,
						           BattleUnitMission::changeStance(*this, BodyState::Flying));
					}
				}
				else
				{
					LogError("Hmm? Agent ordered to move walking without a standing/flying valid "
					         "body state?");
				}
			}
			// Stop flying if we can stand
			else if (current_body_state == BodyState::Flying &&
			         tileObject->getOwningTile()->getCanStand(isLarge()) &&
			         agent->isBodyStateAllowed(BodyState::Standing) &&
			         canAfford(state,
			                   getBodyStateChangeCost(target_body_state, BodyState::Standing)))
			{
				setMission(state, BattleUnitMission::changeStance(*this, BodyState::Standing));
			}
			// Stop being prone if legs are no longer supported and we haven't taken a mission yet
			if (current_body_state == BodyState::Prone && missions.empty() &&
			    agent->isBodyStateAllowed(BodyState::Kneeling))
			{
				bool hasSupport = true;
				for (auto &t : tileObject->occupiedTiles)
				{
					auto *supportTile =
					    tileObject->map.isTileInBounds(t) ? tileObject->map.getTile(t) : nullptr;
					if (!supportTile || !supportTile->getCanStand())
					{
						hasSupport = false;
						break;
					}
				}
				if (!hasSupport && canAfford(state, getBodyStateChangeCost(target_body_state,
				                                                           BodyState::Kneeling)))
				{
					setMission(state, BattleUnitMission::changeStance(*this, BodyState::Kneeling));
				}
			}
		}
	}
}

void BattleUnit::updateCrying(GameState &state)
{
	// FIXME: Implement proper crying
	if (!isConscious())
	{
		return;
	}
	// Our own units don't cry
	if (owner == state.current_battle->currentPlayer)
	{
		return;
	}
	// Agent doesn't know how to cry
	if (agent->type->crySfx.empty())
	{
		return;
	}
	// Crying timer works on real world time, not game time, so always decrement by 1
	ticksUntillNextCry -= 1;
	if (ticksUntillNextCry == 0)
	{
		resetCryTimer(state);
		// Cry chance in TB when it's not enemy's turn is 1/8 th
		if (state.current_battle->mode == Battle::Mode::TurnBased &&
		    owner != state.current_battle->currentActiveOrganisation &&
		    randBoundsInclusive(state.rng, 1, 8) == 1)
		{
			return;
		}
		// Actually cry
		fw().soundBackend->playSample(pickRandom(state.rng, agent->type->crySfx), getPosition());
	}
}

void BattleUnit::updateCheckBeginFalling(GameState &state)
{
	if (destroyed || retreated)
	{
		return;
	}
	if (current_movement_state == MovementState::Brainsuck)
	{
		return;
	}
	if (!falling)
	{
		// Check if should fall or start flying
		if (!canFly() || current_body_state != BodyState::Flying)
		{
			bool hasSupport = false;
			bool fullySupported = true;
			if (tileObject->getOwningTile()->getCanStand(isLarge()))
			{
				hasSupport = true;
			}
			else
			{
				fullySupported = false;
			}
			if (!atGoal)
			{
				if (tileObject->map.getTile(goalPosition)->getCanStand(isLarge()))
				{
					hasSupport = true;
				}
				else
				{
					fullySupported = false;
				}
			}
			// If not flying and has no support - fall!
			if (!hasSupport && !canFly())
			{
				startFalling(state);
			}
			// If flying and not supported both on current and goal locations - start flying
			// Note: Throwing units can "hover" in standing body state
			if (!fullySupported && canFly() &&
			    (missions.empty() || missions.front()->type != BattleUnitMission::Type::ThrowItem))
			{
				if (current_body_state == target_body_state)
				{
					setBodyState(state, BodyState::Flying);
					if (!missions.empty())
					{
						missions.front()->targetBodyState = current_body_state;
					}
				}
			}
		}
	}
}

void BattleUnit::updateBody(GameState &state, unsigned int &bodyTicksRemaining)
{
	if (retreated)
	{
		return;
	}
	if (bodyTicksRemaining > 0)
	{
		if (body_animation_ticks_remaining > bodyTicksRemaining)
		{
			body_animation_ticks_remaining -= bodyTicksRemaining;
			bodyTicksRemaining = 0;
		}
		else
		{
			if (body_animation_ticks_remaining > 0)
			{
				bodyTicksRemaining -= body_animation_ticks_remaining;
				setBodyState(state, target_body_state);
			}
			// Pop finished missions if present
			popFinishedMissions(state);
			if (retreated)
			{
				return;
			}
			// Try to get new body state change
			// If hand state is changing, we can only interrupt "begin aiming"
			// Also, we cannot interrupt firing animation
			if (firing_animation_ticks_remaining == 0 &&
			    (hand_animation_ticks_remaining == 0 || target_hand_state == HandState::Aiming))
			{
				BodyState nextState = BodyState::Downed;
				if (getNextBodyState(state, nextState))
				{
					beginBodyStateChange(state, nextState);
				}
			}
		}
	}
}

void BattleUnit::updateMovementFalling(GameState &state, unsigned int &moveTicksRemaining, bool &)
{
	// Falling consumes remaining move ticks
	auto fallTicksRemaining = moveTicksRemaining / (agent->modified_stats.getMovementSpeed() *
	                                                BASE_MOVETICKS_CONSUMPTION_RATE);
	moveTicksRemaining = 0;

	if (collisionIgnoredTicks > 0)
	{
		if (collisionIgnoredTicks > fallTicksRemaining)
		{
			collisionIgnoredTicks -= fallTicksRemaining;
		}
		else
		{
			collisionIgnoredTicks = 0;
		}
	}

	auto previousPosition = position;
	auto newPosition = position;

	while (fallTicksRemaining-- > 0)
	{
		velocity.z -= FALLING_ACCELERATION_UNIT;
		newPosition += this->velocity / (float)TICK_SCALE / VELOCITY_SCALE_BATTLE;
	}

	// Check if new position is valid
	auto c = (collisionIgnoredTicks > 0 || isConscious())
	             ? Collision()
	             : tileObject->map.findCollision(previousPosition, newPosition, {}, tileObject);
	if (c)
	{
		// If colliding with anything but ground, bounce back once
		switch (c.obj->getType())
		{
			case TileObject::Type::Unit:
			case TileObject::Type::LeftWall:
			case TileObject::Type::RightWall:
			case TileObject::Type::Feature:
				if (!bounced)
				{
					if (velocity.x != 0.0f || velocity.y != 0.0f)
					{
						// If bounced do not try to find support this time
						bounced = true;
						newPosition = previousPosition;
						velocity.x = -velocity.x / 4;
						velocity.y = -velocity.y / 4;
						velocity.z = std::abs(velocity.z / 4);
					}
					else
					{
						bounced = true;
					}
					break;
				}
			// Intentional fall-through
			case TileObject::Type::Ground:
				// Let item fall so that it can collide with scenery or ground if falling on top of
				// it
				newPosition = {previousPosition.x, previousPosition.y,
				               std::min(newPosition.z, previousPosition.z)};
				break;
			default:
				LogError("What the hell is this unit colliding with? Type is {0}",
				         (int)c.obj->getType());
				break;
		}
	}

	auto &map = tileObject->map;
	bool descending = newPosition.z < previousPosition.z;
	bool landedOnFloor = false;
	bool inGoalColumn = launched && descending && (int)newPosition.x == (int)launchGoal.x &&
	                    (int)newPosition.y == (int)launchGoal.y;
	if (descending && (collisionIgnoredTicks == 0 || inGoalColumn) && newPosition.x >= 0.0f &&
	    newPosition.x < map.size.x && newPosition.y >= 0.0f && newPosition.y < map.size.y)
	{
		int topZ = std::min((int)previousPosition.z, map.size.z - 1);
		int bottomZ = std::max((int)std::floor(newPosition.z), 0);
		for (int z = topZ; z >= bottomZ && !landedOnFloor; z--)
		{
			auto *t = map.getTile((int)newPosition.x, (int)newPosition.y, z);
			if (!t->getCanStand(isLarge()))
			{
				continue;
			}
			float surfaceZ = t->getRestingPosition(isLarge()).z;
			if (surfaceZ <= previousPosition.z && surfaceZ > newPosition.z)
			{
				newPosition.z = surfaceZ;
				landedOnFloor = true;
			}
		}
	}

	// Fell into a unit
	if (isConscious())
	{
		// It may be off the map until its bounds are looked at below
		if (map.tileIsValid(newPosition))
		{
			auto *newTile = map.getTile(newPosition);
			auto presentUnit = newTile->getUnitIfPresent(true, true, false, tileObject);
			// The head of a unit on stairs or raised ground is on the level above its tile
			if (!presentUnit && agent->isBrainsucker && newPosition.z >= 1.0f)
			{
				presentUnit = map.getTile(newPosition - Vec3<float>{0.0f, 0.0f, 1.0f})
				                  ->getUnitIfPresent(true, true, false, tileObject);
			}
			if (presentUnit)
			{
				updateFallingIntoUnit(state, *presentUnit->getUnit());
			}
		}
	}

	// If moved but did not find support - check if within level bounds and set position
	if (newPosition != previousPosition)
	{
		auto mapSize = this->tileObject->map.size;

		// Collision with ceiling
		if (newPosition.z >= mapSize.z)
		{
			newPosition.z = mapSize.z - 0.01f;
			// The top of a Brainsucker's leap may brush it
			if (!agent->isBrainsucker || !launched)
			{
				velocity = {0.0f, 0.0f, 0.0f};
			}
		}
		// Collision with map edge
		if (newPosition.x < 0 || newPosition.x >= mapSize.x || newPosition.y < 0 ||
		    newPosition.y >= mapSize.y)
		{
			velocity.x = -velocity.x / 4;
			velocity.y = -velocity.y / 4;
			velocity.z = 0;
			newPosition.x = glm::clamp(newPosition.x, 0.0f, mapSize.x - 0.01f);
			newPosition.y = glm::clamp(newPosition.y, 0.0f, mapSize.y - 0.01f);
			newPosition.z = glm::clamp(newPosition.z, 0.0f, mapSize.z - 0.01f);
		}
		if (isLarge())
		{
			newPosition.x = glm::clamp(newPosition.x, 1.0f, mapSize.x - 0.01f);
			newPosition.y = glm::clamp(newPosition.y, 1.0f, mapSize.y - 0.01f);
			newPosition.z = glm::clamp(newPosition.z, 0.0f, mapSize.z - 1.01f);
		}
		// Fell below 0???
		if (newPosition.z < 0 && !tileObject->map.getTile(newPosition))
		{
			LogError("Unit at {0} {1} fell off the end of the world!?", newPosition.x,
			         newPosition.y);
			die(state, nullptr, false);
			destroyed = true;
			return;
		}
		// Jump goal reached
		if (launched)
		{
			auto newGoalDist = newPosition - launchGoal;
			auto prevGoalDist = previousPosition - launchGoal;
			newGoalDist.z = 0.0f;
			prevGoalDist.z = 0.0f;
			if (glm::length(newGoalDist) > glm::length(prevGoalDist))
			{
				float extraVelocity = sqrt(velocity.x * velocity.x + velocity.y * velocity.y);
				velocity.x = 0.0f;
				velocity.y = 0.0f;
				velocity.z -= extraVelocity / 2.0f / (float)VELOCITY_SCALE_BATTLE.x *
				              (float)VELOCITY_SCALE_BATTLE.z;
				launched = false;
			}
		}
		bool movedTiles = (Vec3<int>)position != (Vec3<int>)newPosition;
		setPosition(state, newPosition, movedTiles);
		triggerProximity(state);
	}

	// Falling units can always turn
	goalPosition = position;
	atGoal = true;

	// Check if reached ground
	if (collisionIgnoredTicks == 0 || landedOnFloor || inGoalColumn)
	{
		auto restingPosition = tileObject->getOwningTile()->getRestingPosition(isLarge());
		// The top of a Brainsucker's leap may brush the ceiling over its target
		const bool brushing =
		    agent->isBrainsucker && launched && !landedOnFloor && position.z > launchGoal.z;
		if (landedOnFloor || (position.z < restingPosition.z && !brushing))
		{
			// Stopped falling
			falling = false;
			bounced = false;
			launched = false;
			collisionIgnoredTicks = 0;
			if (!isConscious())
			{
				// Bodies drop to the exact spot they fell upon
				setPosition(state, {position.x, position.y, restingPosition.z}, true);
			}
			else
			{
				// Conscious units drop to resting position
				setPosition(state, restingPosition, true);
			}
			resetGoal();
			// FIXME: Play falling sound
			velocity = {0.0f, 0.0f, 0.0f};
			// As in the original game (TACP.EXE 0x85692): a level (40) down does no harm, and a
			// unit takes half of what it fell beyond that, as an exact hit on the body.
			// Brainsuckers land unharmed (0x85656)
			const int fallen =
			    fallStartZ < 0.0f ? 0 : (int)((fallStartZ - restingPosition.z) * 40.0f + 0.5f);
			fallStartZ = -1.0f;
			if (fallen > 41 && !agent->isBrainsucker && !isDead())
			{
				applyDamage(state, std::max(1, (fallen - 40) / 2),
				            {&state, "DAMAGETYPE_FALLING_OBJECT"}, BodyPart::Body,
				            DamageSource::Blast);
			}
		}
	}
}

void BattleUnit::updateFallingIntoUnit(GameState &state, BattleUnit &unit)
{
	if (agent->isBrainsucker)
	{
		// As in the original game (TACP.EXE 0x83f00, 0x84890, 0x631e0): a leaping Brainsucker
		// meets a unit when it reaches the unit's body, from any direction. It latches on if it
		// meets a standing unit's head (the top fifth) or a kneeling or prone unit anywhere but
		// the legs. Otherwise it drops past that unit and lands, unharmed.
		if (brainsuckerMissedUnit == unit.id)
		{
			return;
		}
		const float height = (float)unit.getCurrentHeight() / 40.0f;
		const float zRel = position.z - unit.position.z;
		if (zRel > height)
		{
			// Not yet down to the unit
			return;
		}
		bool onTarget;
		switch (unit.current_body_state)
		{
			case BodyState::Kneeling:
				onTarget = zRel >= height * 2.0f / 5.0f;
				break;
			case BodyState::Prone:
				onTarget = true;
				break;
			default:
				onTarget = zRel >= height * 4.0f / 5.0f;
				break;
		}
		StateRef<DamageType> brainsucker = {&state, "DAMAGETYPE_BRAINSUCKER"};
		if (!onTarget || unit.brainSucker ||
		    brainsucker->dealDamage(100, unit.agent->type->damage_modifier) == 0)
		{
			brainsuckerMissedUnit = unit.id;
			velocity.x = 0.0f;
			velocity.y = 0.0f;
			return;
		}
		// Can suck this head, attach!
		int facingDelta = BattleUnitMission::getFacingDelta(facing, unit.facing);
		cancelMissions(state, true);
		spendRemainingTU(state, true);
		setMission(state, BattleUnitMission::brainsuck(*this, {&state, unit.id}, facingDelta));
	}
	else
	{
		// Get stunned
		applyDamageDirect(state, 9001, false, BodyPart::Body, agent->current_stats.health * 3 / 2);
	}
}

void BattleUnit::updateMovementNormal(GameState &state, unsigned int &moveTicksRemaining,
                                      bool &wasUsingLift)
{
	// We are not moving and not falling
	if (current_movement_state == MovementState::None)
	{
		// Check if we should adjust our current position
		if (goalPosition == getPosition())
		{
			goalPosition = tileObject->getOwningTile()->getRestingPosition(isLarge());
		}
		atGoal = goalPosition == getPosition();
		if (atGoal)
		{
			getNewGoal(state);
			if (retreated)
			{
				return;
			}
		}
	}
	// We are moving and not falling
	else
	{
		unsigned int speedModifier = 100;
		if (current_body_state == BodyState::Flying)
		{
			speedModifier = std::max((unsigned)1, flyingSpeedModifier);
		}
		Vec3<float> vectorToGoal = goalPosition - getPosition();
		unsigned int distanceToGoal = (unsigned)ceilf(glm::length(
		    vectorToGoal * VELOCITY_SCALE_BATTLE * (float)TICKS_PER_UNIT_TRAVELLED_BATTLEUNIT));
		unsigned int moveTicksConsumeRate = BASE_MOVETICKS_CONSUMPTION_RATE;
		// Bring all jumpers to constant speed so that we can align leg animation with the edge
		if (target_body_state == BodyState::Jumping)
		{
			moveTicksConsumeRate =
			    agent->modified_stats.getMovementSpeed() * BASE_MOVETICKS_CONSUMPTION_RATE / 15;
		}
		// Running is twice as fast
		else if (current_movement_state == MovementState::Running)
		{
			moveTicksConsumeRate = BASE_MOVETICKS_CONSUMPTION_RATE / 2;
		}
		// Crawling is at 66% speed
		else if (current_body_state == BodyState::Prone)
		{
			moveTicksConsumeRate = BASE_MOVETICKS_CONSUMPTION_RATE * 3 / 2;
		}

		// Quick check, if moving strictly vertical without falling or flying
		// then we must be using a lift.
		if (distanceToGoal > 0 && current_body_state != BodyState::Flying &&
		    current_movement_state != MovementState::Brainsuck && vectorToGoal.x == 0 &&
		    vectorToGoal.y == 0 && tileObject->getOwningTile()->hasLift)
		{
			// FIXME: Actually read set option
			if (config().getBool("OpenApoc.NewFeature.GravliftSounds") && !wasUsingLift)
			{
				playDistantSound(state, agent->type->gravLiftSfx, 0.25f);
			}
			usingLift = true;
			movement_ticks_passed = 0;
		}
		unsigned int movementTicksAccumulated = 0;
		// Cannot reach in one go
		if (distanceToGoal * moveTicksConsumeRate * 100 / speedModifier > moveTicksRemaining)
		{
			if (flyingSpeedModifier != 100)
			{
				flyingSpeedModifier = std::min(
				    (unsigned)100, flyingSpeedModifier + moveTicksRemaining / moveTicksConsumeRate /
				                                             FLYING_ACCELERATION_DIVISOR);
			}
			movementTicksAccumulated = moveTicksRemaining / moveTicksConsumeRate;
			auto dir = glm::normalize(vectorToGoal);
			Vec3<float> newPosition = (float)(moveTicksRemaining / moveTicksConsumeRate) *
			                          (float)(speedModifier / 100) * dir;
			newPosition /= VELOCITY_SCALE_BATTLE;
			newPosition /= (float)TICKS_PER_UNIT_TRAVELLED_BATTLEUNIT;
			newPosition += getPosition();
			setPosition(state, newPosition);
			triggerProximity(state);
			moveTicksRemaining = moveTicksRemaining % moveTicksConsumeRate;
			atGoal = false;
		}
		// Can reach in one go
		else
		{
			if (distanceToGoal > 0)
			{
				movementTicksAccumulated = distanceToGoal;
				if (flyingSpeedModifier != 100)
				{
					flyingSpeedModifier =
					    std::min((unsigned)100, flyingSpeedModifier +
					                                distanceToGoal / FLYING_ACCELERATION_DIVISOR);
				}
				moveTicksRemaining -= distanceToGoal * moveTicksConsumeRate;
				setPosition(state, goalPosition, true);
				triggerProximity(state);
				goalPosition = position;
			}
			getNewGoal(state);
			if (retreated)
			{
				return;
			}
		}

		// Scale ticks so that animations look proper on isometric screen
		// facing down or up on screen
		if (facing.x == facing.y)
		{
			movement_ticks_passed += movementTicksAccumulated * 100 / 150;
		}
		// facing left or right on screen
		else if (facing.x == -facing.y)
		{
			movement_ticks_passed += movementTicksAccumulated * 141 / 150;
		}
		else
		{
			movement_ticks_passed += movementTicksAccumulated;
		}
		// Footsteps sound
		if (shouldPlaySoundNow() && current_body_state != BodyState::Flying &&
		    current_movement_state != MovementState::Brainsuck)
		{
			playWalkSound(state);
			makeNoise(state, getVanillaSpeed());
		}
	}
}

void BattleUnit::updateMovementBrainsucker(GameState &state, unsigned int &moveTicksRemaining,
                                           bool &wasUsingLift)
{
	std::ignore = wasUsingLift;
	if (!missions.empty() && missions.front()->type == BattleUnitMission::Type::Brainsuck &&
	    getNextDestination(state, goalPosition))
	{
		// Just increment ticks passed to play animation
		movement_ticks_passed += moveTicksRemaining / BASE_MOVETICKS_CONSUMPTION_RATE;
		moveTicksRemaining = 0;
		bool movedTiles = (Vec3<int>)position != (Vec3<int>)goalPosition;
		setPosition(state, goalPosition, movedTiles);
		atGoal = true;
	}
	else
	{
		resetGoal();
		startFalling(state);
	}
}

void BattleUnit::updateMovementJumping(GameState &state, unsigned int &moveTicksRemaining,
                                       bool &wasUsingLift)
{
	std::ignore = wasUsingLift;
	// Check if jump is complete
	if (launched)
	{
		// Jump complete, await body state change
		if (position.z <= goalPosition.z && velocity.z < 0.0f)
		{
			getNewGoal(state);
			return;
		}
	}
	// Down with nowhere to go yet: interrupted, or out of time units. Wait there. This used to
	// launch the unit at the same spot over and over, so a turn went on for good
	else if (atGoal)
	{
		setMovementState(MovementState::None);
		setPosition(state, goalPosition, true);
		return;
	}
	// Launch us in the air
	else
	{
		launched = true;
		Vec3<float> targetVector = goalPosition - position;
		Vec3<float> targetVectorXY = {targetVector.x, targetVector.y, 0.0f};
		float distance = glm::length(targetVectorXY);
		// Straight up or down has no direction to jump in, and would lose the unit's position
		if (distance == 0.0f)
		{
			LogWarning("Unit {0} told to jump on the spot at {1}", id, position);
			setPosition(state, goalPosition, true);
			getNewGoal(state);
			return;
		}
		float velocityXY;
		float velocityZ;
		calculateVelocityForJump(distance, position.z - goalPosition.z, velocityXY, velocityZ,
		                         distance > 1.0f);
		velocity =
		    (glm::normalize(targetVectorXY) * velocityXY + Vec3<float>{0.0f, 0.0f, velocityZ}) *
		    VELOCITY_SCALE_BATTLE;
	}

	auto jumpTicksRemaining = moveTicksRemaining / (agent->modified_stats.getMovementSpeed() *
	                                                BASE_MOVETICKS_CONSUMPTION_RATE);
	moveTicksRemaining = 0;
	auto newPosition = position;
	while (jumpTicksRemaining-- > 0)
	{
		velocity.z -= FALLING_ACCELERATION_UNIT;
		newPosition += this->velocity / (float)TICK_SCALE / VELOCITY_SCALE_BATTLE;
	}
	setPosition(state, newPosition);
}

void BattleUnit::updateMovement(GameState &state, unsigned int &moveTicksRemaining,
                                bool &wasUsingLift)
{
	if (retreated)
	{
		return;
	}
	if (moveTicksRemaining > 0)
	{
		// Turn off Jetpacks
		if (current_body_state != BodyState::Flying)
		{
			flyingSpeedModifier = 0;
		}

		// If falling then process falling
		if (falling)
		{
			return updateMovementFalling(state, moveTicksRemaining, wasUsingLift);
		}
		// If brainsucking simply stay on head
		else if (current_movement_state == MovementState::Brainsuck)
		{
			return updateMovementBrainsucker(state, moveTicksRemaining, wasUsingLift);
		}
		else if (current_movement_state != MovementState::None &&
		         (current_body_state == BodyState::Jumping &&
		          target_body_state == BodyState::Jumping))
		{
			return updateMovementJumping(state, moveTicksRemaining, wasUsingLift);
		}
		else
		{
			return updateMovementNormal(state, moveTicksRemaining, wasUsingLift);
		}
	}
}

void BattleUnit::updateHands(GameState &, unsigned int &handsTicksRemaining)
{
	if (retreated)
	{
		return;
	}
	if (handsTicksRemaining > 0)
	{
		if (firing_animation_ticks_remaining > 0)
		{
			if (firing_animation_ticks_remaining > handsTicksRemaining)
			{
				firing_animation_ticks_remaining -= handsTicksRemaining;
				handsTicksRemaining = 0;
			}
			else
			{
				handsTicksRemaining -= firing_animation_ticks_remaining;
				firing_animation_ticks_remaining = 0;
				if (canHandStateChange(HandState::Aiming))
				{
					setHandState(HandState::Aiming);
				}
				else
				{
					setHandState(HandState::AtEase);
				}
			}
		}
		else
		{
			if (hand_animation_ticks_remaining > handsTicksRemaining)
			{
				hand_animation_ticks_remaining -= handsTicksRemaining;
				handsTicksRemaining = 0;
			}
			else
			{
				if (hand_animation_ticks_remaining > 0)
				{
					handsTicksRemaining -= hand_animation_ticks_remaining;
					hand_animation_ticks_remaining = 0;
					setHandState(target_hand_state);
				}
			}
		}
	}
}

void BattleUnit::updateTurning(GameState &state, unsigned int &turnTicksRemaining,
                               unsigned int const handsTicksRemaining)
{
	if (retreated)
	{
		return;
	}
	if (turnTicksRemaining > 0)
	{
		// If firing then consume turning ticks since we can't turn while firing
		if (firing_animation_ticks_remaining > 0)
		{
			// If firing animation will be finished this time, then subtract
			// the amount of ticks required to finish it
			// Otherwise subtract all ticks
			turnTicksRemaining -= handsTicksRemaining >= firing_animation_ticks_remaining
			                          ? firing_animation_ticks_remaining
			                          : turnTicksRemaining;
		}
		if (turning_animation_ticks_remaining > turnTicksRemaining)
		{
			turning_animation_ticks_remaining -= turnTicksRemaining;
			turnTicksRemaining = 0;
		}
		else
		{
			if (turning_animation_ticks_remaining > 0)
			{
				turnTicksRemaining -= turning_animation_ticks_remaining;
				setFacing(state, goalFacing);
			}
			// Pop finished missions if present
			popFinishedMissions(state);
			if (retreated)
			{
				return;
			}
			// Try to get new facing change
			Vec2<int> nextFacing;
			if (getNextFacing(state, nextFacing))
			{
				if (current_movement_state == MovementState::Brainsuck)
				{
					setFacing(state, nextFacing);
				}
				else
				{
					beginTurning(state, nextFacing);
				}
			}
		}
	}
}

void BattleUnit::updateDisplayedItem(GameState &state)
{
	if (!agent->type->inventory)
	{
		return;
	}
	auto lastDisplayedItem = displayedItem;
	bool foundThrownItem = false;
	if (missions.size() > 0)
	{
		for (auto &m : missions)
		{
			if (m->type != BattleUnitMission::Type::ThrowItem || !m->item)
			{
				continue;
			}
			displayedItem = m->item->type;
			foundThrownItem = true;
			break;
		}
	}
	if (!foundThrownItem)
	{
		// If we're firing - try to keep last displayed item same, even if not dominant
		displayedItem = agent->getDominantItemInHands(
		    state, firing_animation_ticks_remaining > 0 ? lastDisplayedItem : nullptr);
	}
	// If displayed item changed or we are throwing - bring hands into "AtEase" state immediately
	if (foundThrownItem || displayedItem != lastDisplayedItem)
	{
		if (hand_animation_ticks_remaining > 0 || current_hand_state != HandState::AtEase)
		{
			setHandState(HandState::AtEase);
		}
	}
	if (displayedItem != lastDisplayedItem)
	{
		refreshReserveCost(state);
	}
}

bool BattleUnit::updateAttackingRunCanFireChecks(GameState &state, unsigned int ticks,
                                                 sp<AEquipment> &weaponRight,
                                                 sp<AEquipment> &weaponLeft,
                                                 Vec3<float> &targetPosition)
{
	// Decrement target check timer if we aim at a unit
	if (targetingMode == TargetingMode::Unit)
	{
		if (ticksUntillNextTargetCheck > ticks)
		{
			ticksUntillNextTargetCheck -= ticks;
		}
		else
		{
			ticksUntillNextTargetCheck = 0;
		}
	}

	// We cannot fire if we have no weapon capable of firing
	if (!weaponLeft && !weaponRight)
	{
		return false;
	}

	// We cannot fire if it's time to check target unit and it fell unconscious or died
	// or is unavailable (not in sight or no LOF) for a long time
	// Also, at this point we will turn to target tile if targeting tile
	// and track (turn to) target unit if it's visible

	// Note:
	// - If target is a unit, this check is done regularly
	// - If target is a tile, this check will only be done once after start,
	//   and again once each time this unit stops moving
	if (ticksUntillNextTargetCheck == 0)
	{
		ticksUntillNextTargetCheck = LOS_CHECK_INTERVAL_TRACKING;
		// If targeting unit check if up and track it if we see it
		if (targetingMode == TargetingMode::Unit)
		{
			// Stop firing if target went unconscious
			if (!targetUnit->isConscious()
			    // Stop firing if target became friendly and we're not berserk
			    || (moraleState != MoraleState::Berserk &&
			        owner->isRelatedTo(targetUnit->owner) != Organisation::Relation::Hostile))
			{
				return false;
			}
			// "timesTargetMIA" is set to 1 when ready to fire but target is not in sight or no LOF
			// If it was then here we will check if target is still MIA
			// Target is MIA if it's either not in sight or has no LOF to it
			// If target is MIA for too long we will cancel the attack
			bool targetMIA = timesTargetMIA > 0;
			if (state.current_battle->visibleEnemies[owner].find(targetUnit) !=
			    state.current_battle->visibleEnemies[owner].end())
			{
				targetTile = targetUnit->position;
				targetMIA =
				    targetMIA && !hasUnitLineToUnit(state, targetUnit,
				                                    targetUnit->tileObject->getVoxelCentrePosition());
			}
			if (targetMIA)
			{
				timesTargetMIA++;
				if (timesTargetMIA > TIMES_TO_WAIT_FOR_MIA_TARGET)
				{
					return false;
				}
			}
			else
			{
				timesTargetMIA = 0;
			}
		}
		// Check if we are in range
		if (weaponRight && !weaponRight->canFire(state, targetPosition))
		{
			weaponRight = nullptr;
		}
		if (weaponLeft && !weaponLeft->canFire(state, targetPosition))
		{
			weaponLeft = nullptr;
		}
		// We cannot fire if both weapons are out of range
		if (!weaponLeft && !weaponRight)
		{
			return false;
		}
		// Check if we should turn to target tile (only do this if we're stationary)
		if (current_movement_state == MovementState::None)
		{
			if (BattleUnitMission::getFacing(*this, targetTile) != facing)
			{
				addMission(state, BattleUnitMission::turn(*this, targetTile));
			}
		}
	}
	// Even if it's not time we must check if ready weapons can fire
	else
	{
		if (weaponRight && weaponRight->readyToFire && !weaponRight->canFire(state, targetPosition))
		{
			// Introduce small delay so we're not re-checking every frame
			weaponRight->weapon_fire_ticks_remaining += WEAPON_MISFIRE_DELAY_TICKS;
			weaponRight = nullptr;
		}
		if (weaponLeft && weaponLeft->readyToFire && !weaponLeft->canFire(state, targetPosition))
		{
			weaponLeft->weapon_fire_ticks_remaining += WEAPON_MISFIRE_DELAY_TICKS;
			weaponLeft = nullptr;
		}
	}
	return true;
}

void BattleUnit::updateAttacking(GameState &state, unsigned int ticks)
{
	if (isAttacking())
	{
		// Cancel acquire TU mission if attempting to attack
		if (!missions.empty() && missions.front()->type == BattleUnitMission::Type::AcquireTU)
		{
			cancelMissions(state);
		}
		// Prepare all needed positions
		static const Vec3<float> offsetTile = {0.5f, 0.5f, 0.0f};
		static const Vec3<float> offsetTileGround = {0.5f, 0.5f, 10.0f / 40.0f};
		Vec3<float> muzzleLocation = getMuzzleLocation();
		Vec3<float> targetPosition;
		switch (targetingMode)
		{
			case TargetingMode::Unit:
			{
				// Aim at the part of the target a line reaches, found again with each target
				// check (the centre when that's reachable, or nothing is)
				auto centre = targetUnit->tileObject->getVoxelCentrePosition();
				if (ticksUntillNextTargetCheck <= ticks)
				{
					Vec3<float> point;
					targetAimOffset = findLineToUnit(targetUnit, false, &point)
					                      ? point - centre
					                      : Vec3<float>{0.0f, 0.0f, 0.0f};
				}
				targetPosition = centre + targetAimOffset;
				break;
			}
			case TargetingMode::TileCenter:
			{
				// Shoot parallel to the ground
				float unitZ = muzzleLocation.z;
				unitZ -= (int)unitZ;
				targetPosition =
				    (Vec3<float>)targetTile + offsetTile + Vec3<float>{0.0f, 0.0f, unitZ};
				break;
			}
			case TargetingMode::TileGround:
				targetPosition = (Vec3<float>)targetTile + offsetTileGround;
				break;
			case TargetingMode::NoTarget:
				LogError("Invalid targeting mode NoTarget while targeting");
				break;
		}

		// Prepare weapons we can use
		// We can use a weapon if we're set to fire this hand, and it's a weapon that can be fired
		auto weaponRight = agent->getFirstItemInSlot(EquipmentSlotType::RightHand);
		auto weaponLeft = agent->getFirstItemInSlot(EquipmentSlotType::LeftHand);
		switch (weaponStatus)
		{
			case WeaponStatus::FiringBothHands:
				if (weaponRight && weaponRight->needsReload())
				{
					weaponRight->loadAmmo(state);
				}
				if (weaponRight && !weaponRight->canFire(state))
				{
					weaponRight = nullptr;
				}
				if (weaponLeft && weaponLeft->needsReload())
				{
					weaponLeft->loadAmmo(state);
				}
				if (weaponLeft && !weaponLeft->canFire(state))
				{
					weaponLeft = nullptr;
				}
				break;
			case WeaponStatus::FiringRightHand:
				if (weaponRight && weaponRight->needsReload())
				{
					weaponRight->loadAmmo(state);
				}
				if (weaponRight && !weaponRight->canFire(state))
				{
					weaponRight = nullptr;
				}
				weaponLeft = nullptr;
				break;
			case WeaponStatus::FiringLeftHand:
				if (weaponLeft && weaponLeft->needsReload())
				{
					weaponLeft->loadAmmo(state);
				}
				if (weaponLeft && !weaponLeft->canFire(state))
				{
					weaponLeft = nullptr;
				}
				weaponRight = nullptr;
				break;
			case WeaponStatus::NotFiring:
				LogError("Invalid targeting mode NoTarget while targeting");
				break;
		}

		// Firing - Make checks if we should stop firing, confirm target, turn to it etc.
		if (!updateAttackingRunCanFireChecks(state, ticks, weaponRight, weaponLeft, targetPosition))
		{
			stopAttacking();
		}
		else
		{
			updateFiring(state, weaponLeft, weaponRight, targetPosition);
		}
	}

	// Not attacking:
	// - was not firing
	// - was firing but fire checks just failed
	// - just fired and stopped firing
	if (!isAttacking())
	{
		// A readied weapon stays up until the unit moves or has nothing to fire (#1395)
		if (holdingAim && (current_movement_state != MovementState::None ||
		                   !hasFirableWeaponInHand(state) || !isConscious()))
		{
			holdingAim = false;
		}
		if (holdingAim)
		{
			if (canHandStateChange(HandState::Aiming))
			{
				beginHandStateChange(HandState::Aiming);
			}
		}
		// Decrement timer for residual aiming
		else if (residual_aiming_ticks_remaining > 0)
		{
			residual_aiming_ticks_remaining -= ticks;
		}
		else if (canHandStateChange(HandState::AtEase))
		{
			beginHandStateChange(HandState::AtEase);
		}
	}
}

void BattleUnit::updateFiring(GameState &state, sp<AEquipment> &weaponLeft,
                              sp<AEquipment> &weaponRight, Vec3<float> &targetPosition)
{
	bool realTime = state.current_battle->mode == Battle::Mode::RealTime;
	Vec3<float> muzzleLocation = getMuzzleLocation();

	// Should we start aiming?
	if (canHandStateChange(HandState::Aiming))
	{
		beginHandStateChange(HandState::Aiming);
	}

	// Should we begin fire delay countdown?
	if (target_hand_state == HandState::Aiming)
	{
		if (weaponRight && !weaponRight->isFiring())
		{
			weaponRight->startFiring(fire_aiming_mode, !realTime);
		}
		if (weaponLeft && !weaponLeft->isFiring())
		{
			weaponLeft->startFiring(fire_aiming_mode, !realTime);
		}
	}

	// Is a gun ready to fire now?
	bool weaponFired = false;
	if (firing_animation_ticks_remaining == 0 && target_hand_state == HandState::Aiming)
	{
		sp<AEquipment> firingWeapon = nullptr;
		if (weaponRight && weaponRight->readyToFire)
		{
			firingWeapon = weaponRight;
			weaponRight = nullptr;
		}
		else if (weaponLeft && weaponLeft->readyToFire)
		{
			firingWeapon = weaponLeft;
			weaponLeft = nullptr;
		}
		// Weapon ready to fire: check if facing the right way
		if (firingWeapon)
		{
			auto targetPosAdjusted = targetPosition;
			// Lead the target
			if (targetUnit)
			{
				auto projectileVelocity =
				    firingWeapon->getPayloadType()->speed * PROJECTILE_VELOCITY_MULTIPLIER;
				// Target's velocity (if falling/jumping)
				Vec3<float> targetVelocity = targetUnit->getVelocity();
				auto distanceVoxels =
				    glm::length((targetPosition - muzzleLocation) * VELOCITY_SCALE_BATTLE);
				float timeToImpact = distanceVoxels * (float)TICK_SCALE / projectileVelocity;
				targetPosAdjusted += Collision::getLeadingOffset(targetPosition - muzzleLocation,
				                                                 projectileVelocity * timeToImpact,
				                                                 targetVelocity * timeToImpact);
			}

			auto targetVector = targetPosAdjusted - muzzleLocation;
			targetVector = {targetVector.x, targetVector.y, 0.0f};
			// If we meddled with target position see that we didn't break stuff
			if (targetPosAdjusted != targetPosition)
			{
				// Target must be within frontal arc, must have LOF to target
				if (glm::angle(glm::normalize(targetVector),
				               glm::normalize(Vec3<float>{facing.x, facing.y, 0})) >= M_PI / 2 ||
				    !hasLineToPosition(targetPosAdjusted))
				{
					// Try firing at unit itself if we can't fire at the leading point
					targetPosAdjusted = targetPosition;
					targetVector = targetPosAdjusted - muzzleLocation;
					targetVector = {targetVector.x, targetVector.y, 0.0f};
				}
			}

			// Target must be within frontal arc, must have LOF to if unit
			if (glm::angle(glm::normalize(targetVector),
			               glm::normalize(Vec3<float>{facing.x, facing.y, 0})) < M_PI / 2)
			{
				// As in the original game (TACP.EXE 0xbd3e0 only checks TU and, for explosives,
				// the blast on its own side): a unit fires at a target it can see even if map
				// parts are in the way, and the shot hits them (#357). Friends in the line are
				// weighed by hasUnitLineToUnit.
				if (targetingMode == TargetingMode::Unit &&
				    (state.current_battle->visibleEnemies[owner].find(targetUnit) ==
				         state.current_battle->visibleEnemies[owner].end() ||
				     !hasUnitLineToUnit(state, targetUnit, targetPosAdjusted)))
				{
					// No LOF to target unit
					// Raise targetMIA flag, so that we start tracking how long is it MIA
					if (timesTargetMIA == 0)
					{
						timesTargetMIA = 1;
					}
				}
				else if (realTime || spendTU(state, getAttackCost(state, *firingWeapon, targetTile),
				                             true, true, true))
				{
					// Can fire and can afford firing, FIRE!
					firingWeapon->fire(state, targetPosAdjusted,
					                   targetingMode == TargetingMode::Unit ? targetUnit : nullptr);
					cloakTicksAccumulated = 0;
					firedSinceRegen = true;
					if (agent->type->inventory)
					{
						displayedItem = firingWeapon->type;
					}
					setHandState(HandState::Firing);
					weaponFired = true;
					// As in the original game (TACP.EXE 0xbcff5–0xbd017), a reaction in
					// turn-based play is a single action: a reacting unit fires once, then hands
					// the turn back
					if (!realTime)
					{
						auto &interruptUnits = state.current_battle->interruptUnits;
						auto it = interruptUnits.find({&state, id});
						if (it != interruptUnits.end() &&
						    owner != state.current_battle->currentActiveOrganisation)
						{
							interruptUnits.erase(it);
							focusUnit.clear();
							stopAttacking();
						}
					}
				}
				else
				{
					// Can't afford firing
					stopAttacking();
				}
			}
			else
			{
				// Target not in frontal arc
				// If this is a unit, start tracking how long is it so
				if (targetingMode == TargetingMode::Unit)
				{
					// Raise targetMIA flag, so that we start tracking how long is it MIA
					if (timesTargetMIA == 0)
					{
						timesTargetMIA = 1;
					}
				}
			}
		}
	}

	if (weaponFired)
	{
		alertToGunfire(state);
		makeNoise(state, 0);
	}

	// Cancel firing (unless zerking):
	// - If turn based
	// - If fired weapon at ground - stop firing that hand
	if (weaponFired && moraleState != MoraleState::Berserk &&
	    (!realTime || targetingMode != TargetingMode::Unit))
	{
		switch (weaponStatus)
		{
			case WeaponStatus::FiringBothHands:
				if (!weaponRight)
				{
					if (!weaponLeft)
					{
						stopAttacking();
					}
					else
					{
						weaponStatus = WeaponStatus::FiringLeftHand;
					}
				}
				else if (!weaponLeft)
				{
					weaponStatus = WeaponStatus::FiringRightHand;
				}
				break;
			case WeaponStatus::FiringLeftHand:
				if (!weaponLeft)
				{
					stopAttacking();
				}
				break;
			case WeaponStatus::FiringRightHand:
				if (!weaponRight)
				{
					stopAttacking();
				}
				break;
			case WeaponStatus::NotFiring:
				// A reaction's one shot has ended the attack already
				break;
		}
	}
}
void BattleUnit::updatePsi(GameState &state, unsigned int ticks)
{
	bool realTime = state.current_battle->mode == Battle::Mode::RealTime;
	if (psiStatus != PsiStatus::NotEngaged)
	{
		auto e1 = agent->getFirstItemInSlot(EquipmentSlotType::RightHand);
		auto e2 = agent->getFirstItemInSlot(EquipmentSlotType::LeftHand);
		if (e1 && e1->type != psiItem)
		{
			e1 = nullptr;
		}
		if (e2 && e2->type != psiItem)
		{
			e2 = nullptr;
		}
		auto bender = e1 ? e1 : e2;
		if (!bender)
		{
			stopAttackPsi(state);
		}
		else if (realTime)
		{
			ticksAccumulatedToNextPsiCheck += ticks;
			while (ticksAccumulatedToNextPsiCheck >= TICKS_PER_PSI_CHECK)
			{
				ticksAccumulatedToNextPsiCheck -= TICKS_PER_PSI_CHECK;
				auto cost = getPsiCost(psiStatus, false);
				if (cost > agent->modified_stats.psi_energy)
				{
					stopAttackPsi(state);
				}
				else
				{
					agent->modified_stats.psi_energy -= cost;
					psiTarget->applyPsiAttack(state, *this, psiStatus, psiItem, false);
				}
			}
		}
	}
}

void BattleUnit::updateAI(GameState &state, unsigned int)
{
	if (!isConscious())
	{
		return;
	}

	// Decide
	auto decision = aiList.think(state, *this);
	if (!decision.isEmpty())
	{
		LogWarning("AI {0} for unit {1} decided to {2}", decision.ai, id, decision.getName());
		executeAIDecision(state, decision);
	}
}

void BattleUnit::triggerProximity(GameState &state)
{
	auto it = state.current_battle->items.begin();
	while (it != state.current_battle->items.end())
	{
		auto i = *it++;
		if (!i->item->primed || i->item->triggerDelay > 0)
		{
			continue;
		}
		// Proximity explosion trigger
		if ((i->item->triggerType == TriggerType::Proximity ||
		     i->item->triggerType == TriggerType::Boomeroid) &&
		    BattleUnitTileHelper::getDistanceStatic(position, i->position) <=
		        i->item->triggerRange &&
		    i->item->getPayloadType()->damage_type->effectType !=
		        DamageType::EffectType::Brainsucker)
		{
			i->die(state);
		}
		// Boomeroid hopping trigger
		else if (i->item->triggerType == TriggerType::Boomeroid &&
		         BattleUnitTileHelper::getDistanceStatic(position, i->position) <= BOOMEROID_RANGE)
		{
			i->hopTo(state, position);
		}
	}
}

void BattleUnit::triggerBrainsuckers(GameState &state)
{
	// Androids do not trigger brainsuckers
	if (this->agent->type->immuneToBrainsuckers)
	{
		return;
	}

	StateRef<DamageType> brainsucker = {&state, "DAMAGETYPE_BRAINSUCKER"};
	if (brainsucker->dealDamage(100, agent->type->damage_modifier) == 0)
		return;

	auto it = state.current_battle->items.begin();
	while (it != state.current_battle->items.end())
	{
		auto i = *it++;
		if (!i->item->primed || i->item->triggerDelay > 0)
		{
			continue;
		}
		if (i->item->triggerType == TriggerType::Proximity &&
		    i->item->getPayloadType()->damage_type->effectType ==
		        DamageType::EffectType::Brainsucker &&
		    BattleUnitTileHelper::getDistanceStatic(position, i->position) <= i->item->triggerRange)
		{
			auto aliens = state.getAliens();
			if (aliens->isRelatedTo(owner) == Organisation::Relation::Hostile)
			{
				// Sound for hatching
				if (state.battle_common_sample_list->brainsuckerHatch)
				{
					fw().soundBackend->playSample(state.battle_common_sample_list->brainsuckerHatch,
					                              position);
				}
				state.current_battle->spawnUnit(state, aliens, {&state, "AGENTTYPE_BRAINSUCKER"},
				                                i->position, {0, 1}, BodyState::Throwing);
				i->die(state, false);
				state.current_battle->checkMissionEnd(state, false, true);
			}
		}
	}
}

void BattleUnit::startFalling(GameState &state)
{
	if (target_body_state == BodyState::Jumping)
	{
		setBodyState(state, BodyState::Standing);
	}
	setMovementState(MovementState::None);
	if (!falling)
	{
		fallStartZ = position.z;
	}
	falling = true;
	launched = false;
}

bool BattleUnit::calculateVelocityForLaunch(float distanceXY, float diffZ, float &velocityXY,
                                            float &velocityZ, float initialXY)
{
	static float dZ = 0.1f;

	// Initial setup
	velocityXY = initialXY;

	float a = -FALLING_ACCELERATION_UNIT / VELOCITY_SCALE_BATTLE.z / 2.0f / TICK_SCALE;
	float c = diffZ;
	float t = 0.0f;

	// We will continue reducing velocityXY  until we find such a trajectory
	// that makes the agent fall on top of the tile
	while (velocityXY > 0.0f)
	{
		t = distanceXY * TICK_SCALE / (velocityXY);
		velocityZ = TICK_SCALE * ((-c - a * t * t) / t - a);
		if (velocityZ - (FALLING_ACCELERATION_UNIT / VELOCITY_SCALE_BATTLE.z) * t < -0.125f)
		{
			return true;
		}
		else
		{
			velocityXY -= dZ;
		}
	}
	return false;
}

void BattleUnit::calculateVelocityForJump(float distanceXY, float diffZ, float &velocityXY,
                                          float &velocityZ, bool diagonAlley)
{
	velocityXY = diagonAlley ? 0.75f : 0.5f;

	float a = -FALLING_ACCELERATION_UNIT / VELOCITY_SCALE_BATTLE.z / 2.0f / TICK_SCALE;
	float c = diffZ;
	float t = 0.0f;

	t = distanceXY * TICK_SCALE / (velocityXY);
	velocityZ = TICK_SCALE * ((-c - a * t * t) / t - a);
	return;
}

bool BattleUnit::calculateLeap(Vec3<float> targetPosition, float &velocityXY, float &velocityZ)
{
	// TACP.EXE 0x81dc0: the lowest curve that meets nothing on the way and comes down on the
	// target's head, passing 7 voxels over it at the edge of its tile (a little sooner when leaping
	// across a corner). The height at a share s of the way is that of the straight line plus
	// bend * s * (1 - s)
	if (!tileObject)
	{
		return false;
	}
	const Vec3<float> way = targetPosition - position;
	const float distance = glm::length(Vec2<float>{way.x, way.y});
	if (distance <= 0.0f)
	{
		return false;
	}
	const bool corner = (int)position.x != (int)targetPosition.x &&
	                    (int)position.y != (int)targetPosition.y;
	const float edge = corner ? 0.45f : 0.5f;
	const float voxel = 1.0f / 40.0f;
	const float lowest = 4.0f * voxel;
	float bend = std::max(lowest, (way.z * (1.0f - edge) + 7.0f * voxel) / (edge * (1.0f - edge)));

	static const std::set<TileObject::Type> obstacles = {
	    TileObject::Type::Ground, TileObject::Type::LeftWall, TileObject::Type::RightWall,
	    TileObject::Type::Feature, TileObject::Type::Unit};
	const int parts = 12;
	auto clear = [&]()
	{
		auto at = [&](int i)
		{
			const float share = (float)i / (float)parts;
			// The original only looks at the height at the edges of the tiles, so the top of the
			// curve inside a tile may brush a ceiling
			const float top =
			    std::max({0.0f, way.z, way.z * edge + bend * edge * (1.0f - edge)});
			const float up = std::min(top, way.z * share + bend * share * (1.0f - share));
			// A little up at the start, off the floor it stands on
			return position + Vec3<float>{way.x * share, way.y * share,
			                              up + 2.0f * voxel * (1.0f - share)};
		};
		for (int part = 0; part < parts; part++)
		{
			const auto from = at(part), to = at(part + 1);
			if (!tileObject->map.tileIsValid(to))
			{
				return false;
			}
			// A floor would catch it on the way down, its own included, and on the way up there is
			// no going through one either
			const bool down = to.z < from.z;
			const float high = std::max(from.z, to.z);
			const float low =
			    down ? to.z - 2.0f * voxel * (1.0f - (float)(part + 1) / (float)parts) : from.z;
			{
				// In the column it comes from as well, up to the edge
				const int bottom = std::max(0, (int)low);
				const int levels = (int)high - bottom + 1;
				for (int i = 0; i < 2 * levels; i++)
				{
					const auto &column = i < levels ? from : to;
					auto t = tileObject->map.getTile((int)column.x, (int)column.y,
					                                 bottom + i % levels);
					if (!t->getCanStand())
					{
						continue;
					}
					const float surface = t->getRestingPosition().z;
					if (surface <= high && surface > low)
					{
						return false;
					}
				}
			}
			auto c = tileObject->map.findCollision(from, to, obstacles, tileObject);
			if (!c)
			{
				continue;
			}
			// Meeting the target is what it is for
			return c.obj->getType() == TileObject::Type::Unit &&
			       (int)c.position.x == (int)targetPosition.x &&
			       (int)c.position.y == (int)targetPosition.y;
		}
		return true;
	};
	// Higher and higher, up to three levels' worth
	const float highest = bend + 12.0f;
	while (!clear())
	{
		bend += 16.0f * voxel;
		// Written so that an aim that isn't a number ends it too
		if (!(bend <= highest))
		{
			return false;
		}
	}
	// The curve falls away from the straight line by half the fall each tick squared
	const float fall = FALLING_ACCELERATION_UNIT / VELOCITY_SCALE_BATTLE.z / (float)TICK_SCALE;
	const float ticks = sqrtf(2.0f * bend / fall);
	velocityXY = distance * (float)TICK_SCALE / ticks;
	velocityZ = (float)TICK_SCALE * (way.z / ticks + fall / 2.0f * ticks + fall / 2.0f);
	return true;
}

bool BattleUnit::canLaunch(Vec3<float> targetPosition)
{
	Vec3<float> targetVectorXY;
	float velocityXY;
	float velocityZ;
	return canLaunch(targetPosition, targetVectorXY, velocityXY, velocityZ);
}

bool BattleUnit::canLaunch(Vec3<float> targetPosition, Vec3<float> &targetVectorXY,
                           float &velocityXY, float &velocityZ)
{
	// Flying units cannot jump
	if (canFly())
	{
		return false;
	}
	Vec3<float> targetVector = targetPosition - position;
	// Cannot jump to the same XY
	if (targetVector.x == 0.0f && targetVector.y == 0.0f)
	{
		return false;
	}
	targetVectorXY = {targetVector.x, targetVector.y, 0.0f};
	if (agent->isBrainsucker)
	{
		return calculateLeap(targetPosition, velocityXY, velocityZ);
	}
	// Cannot jump if target too far away
	Vec3<int> posDiff = (Vec3<int>)position - (Vec3<int>)targetPosition;
	if (std::abs(posDiff.x) > 1 || std::abs(posDiff.y) > 1 || std::abs(posDiff.z) > 1)
	{
		return false;
	}
	// Calculate starting velocity
	float distance = glm::length(targetVectorXY);
	float initialXY = 0.5f;
	if (!calculateVelocityForLaunch(distance, position.z - targetPosition.z, velocityXY, velocityZ,
	                                initialXY))
	{
		return false;
	}
	return true;
}

void BattleUnit::launch(GameState &state, Vec3<float> targetPosition, BodyState bodyState)
{
	Vec3<float> targetVectorXY;
	float velocityXY;
	float velocityZ;
	if (!canLaunch(targetPosition, targetVectorXY, velocityXY, velocityZ))
	{
		return;
	}
	startFalling(state);
	launchGoal = targetPosition;
	launched = true;
	brainsuckerMissedUnit.clear();
	velocity = (glm::normalize(targetVectorXY) * velocityXY + Vec3<float>{0.0f, 0.0f, velocityZ}) *
	           VELOCITY_SCALE_BATTLE;
	collisionIgnoredTicks = (int)ceilf(36.0f / glm::length(velocity / VELOCITY_SCALE_BATTLE)) + 1;
	beginBodyStateChange(state, bodyState);
}

bool BattleUnit::canJumpDown(Vec3<int> target, Vec3<float> &landing)
{
	if (!tileObject || isLarge() || canFly() || !isConscious())
	{
		return false;
	}
	auto &map = tileObject->map;
	auto *ownTile = tileObject->getOwningTile();
	Vec3<int> from = ownTile->position;
	if (target.x == from.x && target.y == from.y)
	{
		return false;
	}
	if (std::abs(target.x - from.x) > 1 || std::abs(target.y - from.y) > 1)
	{
		return false;
	}
	if (target.z > from.z || target.z < 0 || !map.tileIsValid({target.x, target.y, from.z}))
	{
		return false;
	}
	float ownSurface = ownTile->getRestingPosition(false).z;
	auto *edgeTile = map.getTile(target.x, target.y, from.z);
	Tile *landingTile = nullptr;
	for (int z = from.z; z >= 0; z--)
	{
		auto *t = map.getTile(target.x, target.y, z);
		if (!t->getCanStand(false))
		{
			continue;
		}
		if (t->getRestingPosition(false).z >= ownSurface)
		{
			return false;
		}
		landingTile = t;
		break;
	}
	if (!landingTile || target.z < landingTile->position.z)
	{
		return false;
	}
	BattleUnitTileHelper helper(map, *this);
	if (!helper.canEnterTile(nullptr, landingTile) ||
	    landingTile->getUnitIfPresent(true, true, false, tileObject))
	{
		return false;
	}
	BattleUnitTileHelper edgeHelper(map, false, false, true, agent->type->bodyType->maxHeight,
	                                tileObject);
	bool jumped = false;
	bool doorInTheWay = false;
	float cost = 0.0f;
	if (!edgeHelper.canEnterTile(ownTile, edgeTile, landingTile != edgeTile, jumped, cost,
	                             doorInTheWay, true, true, true) ||
	    doorInTheWay)
	{
		return false;
	}
	landing = landingTile->getRestingPosition(false);
	return true;
}

void BattleUnit::jumpDown(GameState &state, Vec3<float> landing, BodyState bodyState)
{
	Vec3<float> targetVectorXY = {landing.x - position.x, landing.y - position.y, 0.0f};
	if (glm::length(targetVectorXY) == 0.0f)
	{
		return;
	}
	startFalling(state);
	launchGoal = landing;
	launched = true;
	velocity = glm::normalize(targetVectorXY) * 0.5f * VELOCITY_SCALE_BATTLE;
	collisionIgnoredTicks = (int)ceilf(36.0f / glm::length(velocity / VELOCITY_SCALE_BATTLE)) + 1;
	beginBodyStateChange(state, bodyState);
}

void BattleUnit::startMoving(GameState &state)
{
	auto targetMovementMode = missions.empty()
	                              ? MovementState::None
	                              : missions.front()->getNextMovementState(state, *this);
	if (targetMovementMode == MovementState::None)
	{
		// Only standing (or flying) units can run: there are no running frames while kneeling
		// or prone (#1320). The behaviour AI may have the unit run whatever its mode
		if ((movement_mode == MovementMode::Running ||
		     (aiRunning && agent->isMovementStateAllowed(MovementState::Running))) &&
		    (current_body_state == BodyState::Standing || current_body_state == BodyState::Flying))
		{
			targetMovementMode = MovementState::Running;
		}
		else
		{
			targetMovementMode = MovementState::Normal;
		}
	}
	setMovementState(targetMovementMode);
}

void BattleUnit::requestGiveWay(const BattleUnit &requestor,
                                const std::list<Vec3<int>> &plannedPath, Vec3<int> pos)
{
	// If asked already or busy - cannot give way
	if (!giveWayRequestData.empty() || isBusy())
	{
		return;
	}
	// If unit is prone and we're trying to go into it's legs
	if (current_body_state == BodyState::Prone && tileObject->getOwningTile()->position != pos)
	{
		// Just ask unit to kneel for a moment
		giveWayRequestData.emplace_back(0, 0);
	}
	// If unit is not prone or we're trying to go into it's body
	else
	{
		// Start with unit's facing, and go to the sides, adding facings
		// if they're not in our path and not our current position.
		// Next facings: [0] is clockwise, [1] is counter-clockwise from current
		std::vector<int> nextFacings = {facing_dir_map.at(facing), facing_dir_map.at(facing)};
		for (int i = 0; i <= 4; i++)
		{
			int limit = i == 0 || i == 4 ? 0 : 1;
			for (int j = 0; j <= limit; j++)
			{
				auto nextFacing = dir_facing_map.at(nextFacings[j]);
				Vec3<int> nextPos = {position.x + nextFacing.x, position.y + nextFacing.y,
				                     position.z};
				if (nextPos == (Vec3<int>)requestor.position ||
				    std::find(plannedPath.begin(), plannedPath.end(), nextPos) != plannedPath.end())
				{
					continue;
				}
				bool inLargePath = false;
				if (requestor.isLarge())
				{
					for (int x = 0; x <= 1; x++)
					{
						for (int y = 0; y <= 1; y++)
						{
							for (int z = 0; z <= 1; z++)
							{
								if (x == 0 && y == 0 && z == 0)
								{
									continue;
								}
								if (std::find(plannedPath.begin(), plannedPath.end(),
								              nextPos - Vec3<int>{x, y, z}) != plannedPath.end())
								{
									inLargePath = true;
									break;
								}
							}
							if (inLargePath)
							{
								break;
							}
						}
						if (inLargePath)
						{
							break;
						}
					}
				}
				if (inLargePath)
				{
					continue;
				}
				giveWayRequestData.push_back(nextFacing);
			}
			nextFacings[0] = nextFacings[0] == 7 ? 0 : nextFacings[0] + 1;
			nextFacings[1] = nextFacings[1] == 0 ? 7 : nextFacings[1] - 1;
		}
	}
}

void BattleUnit::applyEnzymeEffect(GameState &state)
{
	// As in the original game (TACP.EXE 0x222a0): the enzyme does damage equal to its intensity,
	// first to the unit's armour, then whatever armour didn't stop to its carried items, and only
	// if it carries none to every body part. Then the intensity falls by 1.
	spawnEnzymeSmoke(state);

	auto destroyItem = [&](sp<AEquipment> item)
	{
		if (item->type->type == AEquipmentType::Type::Grenade)
		{
			item->explode(state);
		}
		else
		{
			agent->removeEquipment(state, item);
		}
	};
	static const std::vector<BodyPart> partOrder = {
	    BodyPart::Legs, BodyPart::Body, BodyPart::LeftArm, BodyPart::RightArm, BodyPart::Helmet};
	int damage = enzymeDebuffIntensity;

	// Armour
	if (agent->type->armorKind == 0)
	{
		// One random piece of worn armour takes it all; only what a destroyed piece couldn't
		// absorb goes on
		std::vector<sp<AEquipment>> pieces;
		for (auto part : partOrder)
		{
			auto piece = agent->getArmor(part);
			if (piece && std::find(pieces.begin(), pieces.end(), piece) == pieces.end())
			{
				pieces.push_back(piece);
			}
		}
		if (!pieces.empty())
		{
			auto piece = pickRandom(state.rng, pieces);
			piece->armor -= damage;
			damage = 0;
			if (piece->armor <= 0)
			{
				damage = -piece->armor;
				destroyItem(piece);
			}
		}
	}
	else
	{
		// Natural armour: each body part in turn loses max(1, damage / parts not yet done), so the
		// last takes it all; whatever goes below 0 goes on
		std::vector<BodyPart> parts;
		for (auto part : partOrder)
		{
			if (agent->type->armor.find(part) != agent->type->armor.end())
			{
				parts.push_back(part);
			}
		}
		if (!parts.empty())
		{
			int overflow = 0;
			int left = (int)parts.size();
			for (auto part : parts)
			{
				const int share = std::max(1, damage / left--);
				const int remaining = agent->type->armor.at(part) - naturalArmorWear[part] - share;
				naturalArmorWear[part] += share;
				if (remaining < 0)
				{
					overflow -= remaining;
					naturalArmorWear[part] = agent->type->armor.at(part);
				}
			}
			damage = overflow;
		}
	}

	// Carried items, apart from the aliens' own built-in weapons: each loses armour in proportion
	// to its size
	if (damage > 0)
	{
		StateRef<Organisation> aliens = {&state, "ORG_ALIEN"};
		std::vector<sp<AEquipment>> items;
		int totalSize = 0;
		for (auto &item : agent->equipment)
		{
			if (item->type->manufacturer == aliens)
			{
				continue;
			}
			bool worn = false;
			for (auto part : partOrder)
			{
				worn = worn || agent->getArmor(part) == item;
			}
			if (worn)
			{
				continue;
			}
			items.push_back(item);
			totalSize += item->type->equipscreen_size.x * item->type->equipscreen_size.y;
		}
		if (totalSize > 0)
		{
			const int perSquare = std::max(1, damage / totalSize);
			for (auto &item : items)
			{
				item->armor -=
				    item->type->equipscreen_size.x * item->type->equipscreen_size.y * perSquare;
				if (item->armor <= 0)
				{
					item->armor = 0;
					destroyItem(item);
				}
			}
			damage = 0;
		}
	}

	// The body: every body part takes an Entropy Pod's hit (TACP.EXE 0x22578), and the sixth slot
	// of a unit without limbs too
	if (damage > 0)
	{
		StateRef<AEquipmentType> pod = {&state, "AEQUIPMENTTYPE_ENTROPY_POD"};
		for (auto part : partOrder)
		{
			if (isDead())
			{
				break;
			}
			applyDamage(state, pod->damage, pod->damage_type, part, DamageSource::Debuff,
			            enzymeAttacker);
		}
		if (agent->type->armorKind == 2 && !isDead())
		{
			applyDamage(state, pod->damage, pod->damage_type, BodyPart::Body,
			            DamageSource::Debuff, enzymeAttacker, true);
		}
	}

	enzymeDebuffIntensity--;
}

void BattleUnit::spawnEnzymeSmoke(GameState &state)
{
	// FIXME: Ensure this is proper, for now just emulating vanilla crudely
	// This makes smoke spawned by enzyme grow smaller when debuff runs out
	int divisor = std::max(1, 36 / enzymeDebuffIntensity);
	StateRef<DamageType> smokeDamageType = {&state, "DAMAGETYPE_SMOKE"};
	// Power of 0 means no spread
	state.current_battle->placeHazard(state, owner, {&state, id}, smokeDamageType, position,
	                                  smokeDamageType->hazardType->getLifetime(state), 0, divisor,
	                                  false);
}

void BattleUnit::sendAgentEvent(GameState &state, GameEventType type, bool checkOwnership,
                                bool checkVisibility) const
{
	if ((!checkOwnership ||
	     (owner == state.current_battle->currentPlayer && agent->type->allowsDirectControl)) &&
	    (!checkVisibility || owner == state.current_battle->currentPlayer ||
	     state.current_battle->visibleUnits[state.current_battle->currentPlayer].find(
	         {&state, id}) !=
	         state.current_battle->visibleUnits[state.current_battle->currentPlayer].end()))
	{
		fw().pushEvent(new GameAgentEvent(type, {&state, agent.id}));
	}
}

void BattleUnit::processExperience(GameState &state)
{
	if (!agent->type->canTrain)
	{
		return;
	}
	if (agent->current_stats.accuracy < 96 && experience.accuracyHits > 0)
	{
		int gain = (int)std::ceil((96 - agent->current_stats.accuracy) / 100.0 *
		                          (experience.accuracyHits / 4));
		agent->current_stats.accuracy = std::min(96, agent->current_stats.accuracy + gain);
	}
	if (agent->current_stats.reactions < 100 && experience.reactionHits > 0 &&
	    agent->current_stats.reactions > 0)
	{
		int gain = std::min(experience.reactionHits / agent->current_stats.reactions, 5);
		agent->current_stats.reactions = std::min(100, agent->current_stats.reactions + gain);
	}
	int displayStamina = agent->current_stats.getDisplayStaminaValue();
	int staminaXP = experience.staminaSpent / 20;
	if (staminaXP > 0 && displayStamina > 0)
	{
		int rawGain = staminaXP / displayStamina;
		if (rawGain > 0)
		{
			// The original game (TACP.EXE 0xb25ee) adds half of this, at most 5, to the unit's
			// current time units instead of its base, and only the base is saved back to the
			// agent (0x156a0), so a battle never improves speed. Nothing is added here.
			if (agent->current_stats.stamina < 2000)
			{
				agent->current_stats.stamina =
				    std::min(2000, agent->current_stats.stamina + rawGain * 10);
			}
		}
	}
	if (experience.killScore > 0)
	{
		if (agent->current_stats.health < 100)
		{
			int healthGain = experience.killScore >= 30 ? 2 : (experience.killScore >= 15 ? 1 : 0);
			healthGain = std::min(healthGain, 100 - agent->current_stats.health);
			agent->current_stats.health += healthGain;
			agent->modified_stats.health += healthGain;
		}
		// As in the original game (TACP.EXE 0xb2690), bravery counts in tens and rises by one if
		// the kill score divided by it is over 5; a unit with no bravery never gains any
		if (agent->current_stats.bravery < 100)
		{
			const int braveryTens = agent->current_stats.bravery / 10;
			bool gain = braveryTens > 0 && experience.killScore / braveryTens > 5;
			if (gain)
			{
				agent->current_stats.bravery = std::min(100, agent->current_stats.bravery + 10);
			}
		}
	}
	agent->updateModifiedStats();
}

void BattleUnit::executeGroupAIDecision(GameState &state, AIDecision &decision,
                                        std::list<StateRef<BattleUnit>> &units)
{
	if (units.size() == 1)
	{
		units.front()->executeAIDecision(state, decision);
		return;
	}
	if (decision.action)
	{
		for (auto &u : units)
		{
			u->executeAIAction(state, *decision.action);
		}
	}
	if (decision.movement)
	{
		switch (decision.movement->type)
		{
			case AIMovement::Type::Patrol:
				// Stance change
				for (auto &u : units)
				{
					u->setKneelingMode(decision.movement->kneelingMode);
					u->setMovementMode(decision.movement->movementMode);
				}
				if (decision.movement->formation != SquadFormation::Default)
				{
					state.current_battle->squadMove(state, units, decision.movement->targetLocation,
					                                decision.movement->formation,
					                                decision.movement->avoidDanger);
					break;
				}
				state.current_battle->groupMove(state, units, decision.movement->targetLocation, 0,
				                                false, false, decision.movement->avoidDanger);
				break;
			default:
				for (auto &u : units)
				{
					u->executeAIMovement(state, *decision.movement);
				}
				break;
		}
	}
}

void BattleUnit::executeAIDecision(GameState &state, AIDecision &decision)
{
	if (decision.action)
	{
		executeAIAction(state, *decision.action);
	}
	if (decision.movement)
	{
		executeAIMovement(state, *decision.movement);
	}
}

void BattleUnit::executeAIAction(GameState &state, AIAction &action)
{
	if (action.inProgress(*this))
	{
		return;
	}

	// Equip item we're going to use
	if (action.item)
	{
		UnitAIHelper::ensureItemInSlot(state, action.item, EquipmentSlotType::RightHand);
		if (action.type == AIAction::Type::AttackWeaponUnit ||
		    action.type == AIAction::Type::AttackWeaponTile)
		{
			action.item = nullptr;
			action.weaponStatus = WeaponStatus::FiringRightHand;
		}
	}

	// Do it
	switch (action.type)
	{
		case AIAction::Type::AttackWeaponTile:
			startAttacking(state, action.targetLocation, action.weaponStatus);
			break;
		case AIAction::Type::AttackWeaponUnit:
			startAttacking(state, action.targetUnit, action.weaponStatus);
			break;
		case AIAction::Type::AttackGrenade:
			if (action.item->getCanThrow(*this, action.targetUnit->position))
			{
				if (setMission(state, BattleUnitMission::throwItem(*this, action.item,
				                                                   action.targetUnit->position)))
				{
					action.item->prime(action.item->getPayloadType()->trigger_type !=
					                       TriggerType::Boomeroid,
					                   0, 12.0f);
				}
			}
			break;
		case AIAction::Type::AttackPsiMC:
			startAttackPsi(state, action.targetUnit, PsiStatus::Control, action.item->type);
			break;
		case AIAction::Type::AttackPsiStun:
			startAttackPsi(state, action.targetUnit, PsiStatus::Stun, action.item->type);
			break;
		case AIAction::Type::AttackPsiPanic:
			startAttackPsi(state, action.targetUnit, PsiStatus::Panic, action.item->type);
			break;
		case AIAction::Type::AttackBrainsucker:
			useBrainsucker(state);
			break;
		case AIAction::Type::AttackSuicide:
			die(state);
			break;
	}
}

void BattleUnit::executeAIMovement(GameState &state, AIMovement &movement)
{
	if (movement.inProgress(*this))
	{
		return;
	}

	// FIXME: USE teleporter to move?
	// Or maybe this is done in AI?

	// Stance change
	switch (movement.type)
	{
		case AIMovement::Type::Stop:
		case AIMovement::Type::Turn:
			break;
		default:
			setKneelingMode(movement.kneelingMode);
			if (movement_mode != movement.movementMode)
			{
				setMovementMode(movement.movementMode);
			}
			break;
	}

	// Do movement
	switch (movement.type)
	{
		case AIMovement::Type::Stop:
			for (auto &m : missions)
			{
				if (m->type == BattleUnitMission::Type::GotoLocation)
				{
					// Soft cancel
					m->followed.clear();
					m->targetLocation = goalPosition;
					m->currentPlannedPath.clear();
				}
			}
			aiList.reportExecuted(movement);
			break;
		case AIMovement::Type::Advance:
		case AIMovement::Type::GetInRange:
		case AIMovement::Type::TakeCover:
		case AIMovement::Type::Patrol:
		case AIMovement::Type::Pursue:
		{
			auto mission = BattleUnitMission::gotoLocation(*this, movement.targetLocation);
			mission->avoidDanger = movement.avoidDanger;
			if (setMission(state, mission))
			{
				aiList.reportExecuted(movement);
			}
			break;
		}
		case AIMovement::Type::Retreat:
			if (setMission(state, BattleUnitMission::gotoLocation(*this, movement.targetLocation, 0,
			                                                      true, true, 1, true)))
			{
				aiList.reportExecuted(movement);
			}
			break;
		case AIMovement::Type::Turn:
			if (setMission(state, BattleUnitMission::turn(*this, movement.targetLocation)))
			{
				aiList.reportExecuted(movement);
			}
			break;
		case AIMovement::Type::ChangeStance:
			// Nothing, already applied above
			aiList.reportExecuted(movement);
			break;
	}
}

void BattleUnit::notifyUnderFire(GameState &state, Vec3<int> position, bool visible)
{
	if (!visible)
	{
		// Alert unit under fire if attacker is unseen
		sendAgentEvent(state, GameEventType::AgentUnderFire, true);
	}
	aiList.notifyUnderFire(position);
}

void BattleUnit::alertToGunfire(GameState &state)
{
	if (!tileObject)
	{
		return;
	}
	// The line runs from half the shooter's height to the listener's eyes
	turnToNoise(state, position,
	            {position.x, position.y, position.z + getCurrentHeight() / 2 / 40.0f});
}

void BattleUnit::turnToNoise(GameState &state, Vec3<int> shooterTile, Vec3<float> from)
{
	const StateRef<BattleUnit> shooter = {&state, id};
	for (auto &pair : state.current_battle->units)
	{
		auto &u = *pair.second;
		if (&u == this || !u.tileObject || !u.agent)
		{
			continue;
		}
		GunfireListener listener;
		listener.conscious = u.isConscious();
		listener.otherSide = u.owner != owner;
		listener.knowsShooter =
		    state.current_battle->visibleUnits[u.owner].find(shooter) !=
		    state.current_battle->visibleUnits[u.owner].end();
		listener.tile = u.position;
		listener.playerUnit = u.owner == state.getPlayer();
		listener.atRest = u.missions.empty() && !u.isMoving() && !u.isAttacking();
		listener.spitter = u.agent->type.id == "AGENTTYPE_SPITTER";
		if (!turnsToGunfire(listener, shooterTile) ||
		    (listener.tile.x == shooterTile.x && listener.tile.y == shooterTile.y) ||
		    !u.tileObject->map.hasTileLine(from, u.getSightTarget()))
		{
			continue;
		}
		static const Vec2<int> directions[8] = {{0, -1}, {1, -1}, {1, 0},  {1, 1},
		                                        {0, 1},  {-1, 1}, {-1, 0}, {-1, -1}};
		const auto direction = directions[facingTowards({listener.tile.x, listener.tile.y},
		                                                {shooterTile.x, shooterTile.y})];
		if (direction != u.goalFacing)
		{
			u.addMission(state, BattleUnitMission::turn(u, direction, true));
		}
	}
}

int BattleUnit::getVanillaSpeed() const
{
	switch (current_movement_state)
	{
		case MovementState::None:
			return 0;
		case MovementState::Running:
			return agent->modified_stats.getMovementSpeed();
		default:
			return agent->modified_stats.getMovementSpeed() / 2;
	}
}

void BattleUnit::makeNoise(GameState &state, int speed)
{
	if (tileObject)
	{
		noteNoise(state, position, speed, 0);
	}
}

void BattleUnit::makeBlastNoise(GameState &state, Vec3<int> tile, int power, int depletionRate)
{
	if (!tileObject || isDead() || retreated || !tileObject->map.isTileInBounds(tile))
	{
		return;
	}
	noteNoise(state, tile, 0, blastSightingAge(power, depletionRate));
	turnToNoise(state, tile, Vec3<float>(tile) + Vec3<float>{0.5f, 0.5f, 0.5f});
}

void BattleUnit::noteNoise(GameState &state, Vec3<int> tile, int speed, int age)
{
	auto &battle = *state.current_battle;
	const StateRef<BattleUnit> self = {&state, id};
	const int block = battle.getLosBlockID(tile.x, tile.y, tile.z);
	std::set<StateRef<Organisation>> told;
	for (auto &pair : battle.units)
	{
		auto &u = *pair.second;
		if (u.owner == owner || !u.tileObject || told.count(u.owner))
		{
			continue;
		}
		GunfireListener listener;
		listener.conscious = u.isConscious();
		listener.knowsShooter = battle.visibleUnits[u.owner].count(self) > 0;
		listener.tile = u.position;
		listener.spitter = u.agent->type.id == "AGENTTYPE_SPITTER";
		if (canHear(listener, tile) &&
		    battle.isBlockInEarshot(
		        block, battle.getLosBlockID(listener.tile.x, listener.tile.y, listener.tile.z)))
		{
			battle.noteEnemyAt(state, u.owner, *this, tile, speed, false, age);
			told.insert(u.owner);
		}
	}
}

void BattleUnit::notifyHit(Vec3<int> position) { aiList.notifyHit(position); }

void BattleUnit::tryToRiseUp(GameState &state)
{
	// Do not rise up if unit is standing on us
	if (tileObject->getOwningTile()->getUnitIfPresent(true, true, false, tileObject))
	{
		if (isLarge())
		{
			return;
		}
		auto from = tileObject->getOwningTile();
		auto helper = BattleUnitTileHelper{tileObject->map, *this};
		Tile *freeTile = nullptr;
		for (int dir = 0; dir <= 7 && !freeTile; dir++)
		{
			auto heading = dir_facing_map.at(dir);
			for (int dz : {0, -1, 1})
			{
				// From the whole tile: past the edge, -0.5 would round to the unit's own tile
				const Vec3<int> pos = from->position + Vec3<int>{heading.x, heading.y, dz};
				if (!tileObject->map.isTileInBounds(pos))
				{
					continue;
				}
				auto to = tileObject->map.getTile(pos);
				if (helper.canEnterTile(from, to))
				{
					freeTile = to;
					break;
				}
			}
		}
		if (!freeTile)
		{
			return;
		}
		setPosition(state, freeTile->getRestingPosition(isLarge()), true);
		resetGoal();
	}

	// Find state we can rise into (with animation)
	auto targetState = BodyState::Standing;
	while (agent->getAnimationPack()->getFrameCountBody(displayedItem, current_body_state,
	                                                    targetState, current_hand_state,
	                                                    current_movement_state, facing) == 0)
	{
		switch (targetState)
		{
			case BodyState::Standing:
				if (agent->isBodyStateAllowed(BodyState::Flying))
				{
					targetState = BodyState::Flying;
					continue;
				}
			// Intentional fall-through
			case BodyState::Flying:
				if (agent->isBodyStateAllowed(BodyState::Kneeling))
				{
					targetState = BodyState::Kneeling;
					continue;
				}
			// Intentional fall-through
			case BodyState::Kneeling:
				if (canProne(position, facing))
				{
					targetState = BodyState::Prone;
					continue;
				}
			// Intentional fall-through
			case BodyState::Prone:
				// If we arrived here then we have no animation for standing up
				targetState = BodyState::Downed;
				break;
			case BodyState::Downed:
			case BodyState::Dead:
			case BodyState::Jumping:
			case BodyState::Throwing:
				LogError("Not possible to reach this?");
				break;
		}
		break;
	}
	// Find state we can rise into (with no animation)
	if (targetState == BodyState::Downed)
	{
		if (agent->isBodyStateAllowed(BodyState::Standing))
		{
			targetState = BodyState::Standing;
		}
		else if (agent->isBodyStateAllowed(BodyState::Flying))
		{
			targetState = BodyState::Flying;
		}
		else if (agent->isBodyStateAllowed(BodyState::Kneeling))
		{
			targetState = BodyState::Kneeling;
		}
		else
		{
			// Prone only unit ignores whether prone is allowed
			targetState = BodyState::Prone;
		}
	}

	missions.clear();
	aiList.reset(state, *this);
	addMission(state, BattleUnitMission::changeStance(*this, targetState));
	state.current_battle->checkMissionEnd(state, false, true);
}

void BattleUnit::dropDown(GameState &state)
{
	state.current_battle->checkMissionEnd(state, false, true);
	state.current_battle->checkIfBuildingDisabled(state);
	// Reset states, cancel actions
	cloakTicksAccumulated = 0;
	stopAttacking();
	stopAttackPsi(state);
	// Iterate over copy as stopAttackPsi will modify the map.
	auto psiAttackersCopy = psiAttackers;
	for (auto &a : psiAttackersCopy)
	{
		auto attacker = StateRef<BattleUnit>(&state, a.first);
		if (attacker->psiStatus != PsiStatus::Stun)
		{
			attacker->stopAttackPsi(state);
		}
	}

	aiList.reset(state, *this);
	resetGoal();
	setHandState(HandState::AtEase);
	setBodyState(state, target_body_state);
	startFalling(state);
	brainSucker.clear();
	fireDebuffTicksRemaining = 0;
	burningStrength = 0;
	enzymeDebuffIntensity = 0;
	moraleState = MoraleState::Normal;
	BodyState targetState = isDead() ? BodyState::Dead : BodyState::Downed;
	// Check if we can drop from current state
	// Adjust current state so that we can then drop down
	BodyState proposedBodyState = current_body_state;
	while (agent->getAnimationPack()->getFrameCountBody(displayedItem, proposedBodyState,
	                                                    targetState, current_hand_state,
	                                                    current_movement_state, facing) == 0)
	{
		switch (proposedBodyState)
		{
			case BodyState::Jumping:
			case BodyState::Throwing:
			case BodyState::Flying:
				if (agent->isBodyStateAllowed(BodyState::Standing))
				{
					proposedBodyState = BodyState::Standing;
					continue;
				}
			// Intentional fall-through
			case BodyState::Standing:
				if (agent->isBodyStateAllowed(BodyState::Kneeling))
				{
					proposedBodyState = BodyState::Kneeling;
					continue;
				}
			// Intentional fall-through
			case BodyState::Kneeling:
				proposedBodyState = BodyState::Prone;
				continue;
			// Unit has no downed animation, abort
			case BodyState::Prone:
			case BodyState::Downed:
				proposedBodyState = BodyState::Downed;
				break;
			case BodyState::Dead:
				LogError("Impossible");
				break;
		}
		break;
	}
	setBodyState(state, proposedBodyState);
	cancelMissions(state, true);
	// Drop all gear
	if (agent->type->inventory)
	{
		auto it = agent->equipment.begin();
		while (it != agent->equipment.end())
		{
			auto e = *it++;
			if (e->type->type != AEquipmentType::Type::Armor)
			{
				addMission(state, BattleUnitMission::dropItem(*this, e));
			}
		}
	}
	// Drop down
	addMission(state, BattleUnitMission::changeStance(*this, targetState));
	// Drop all armor after going down
	if (agent->type->inventory)
	{
		for (auto e : agent->equipment)
		{
			if (e->type->type == AEquipmentType::Type::Armor)
			{
				addMission(state, BattleUnitMission::dropItem(*this, e), true);
			}
		}
	}

	this->markUnVisible(state);
}

void BattleUnit::markUnVisible(GameState &state)
{ // Remove from list of visible units
	StateRef<BattleUnit> srThis = {&state, id};
	for (auto &units : state.current_battle->fadingSightings)
	{
		units.second.erase(srThis);
	}
	for (auto &units : state.current_battle->knownEnemies)
	{
		units.second.erase(srThis);
	}
	for (auto &units : state.current_battle->visibleUnits)
	{
		if (units.first != owner)
		{
			units.second.erase(srThis);
		}
	}
	for (auto &units : state.current_battle->visibleEnemies)
	{
		if (units.first != owner)
		{
			units.second.erase(srThis);
		}
	}
	for (auto &unit : state.current_battle->units)
	{
		if (unit.second->owner != owner)
		{
			unit.second->visibleUnits.erase(srThis);
			unit.second->visibleEnemies.erase(srThis);
		}
	}
}

void BattleUnit::retreat(GameState &state)
{
	this->markUnVisible(state);
	if (shadowObject)
	{
		shadowObject->removeFromMap();
	}
	tileObject->removeFromMap();
	stopAttackPsi(state);
	retreated = true;
	removeFromSquad(*state.current_battle);
	state.current_battle->refreshLeadershipBonus(agent->owner);
	sendAgentEvent(state, GameEventType::AgentLeftCombat, true);
	state.current_battle->checkMissionEnd(state, true, true);
}

bool BattleUnit::useSpawner(GameState &state, const AEquipmentType &item)
{
	std::list<Vec3<int>> posToCheck;
	Vec3<int> curPos = position;
	posToCheck.push_back(curPos + Vec3<int>{1, 0, 0});
	posToCheck.push_back(curPos + Vec3<int>{0, 1, 0});
	posToCheck.push_back(curPos + Vec3<int>{-1, 0, 0});
	posToCheck.push_back(curPos + Vec3<int>{0, -1, 0});
	posToCheck.push_back(curPos + Vec3<int>{1, 1, 0});
	posToCheck.push_back(curPos + Vec3<int>{1, -1, 0});
	posToCheck.push_back(curPos + Vec3<int>{-1, 1, 0});
	posToCheck.push_back(curPos + Vec3<int>{-1, -1, 0});
	posToCheck.push_back(curPos + Vec3<int>{2, 0, 0});
	posToCheck.push_back(curPos + Vec3<int>{0, 2, 0});
	posToCheck.push_back(curPos + Vec3<int>{-2, 0, 0});
	posToCheck.push_back(curPos + Vec3<int>{0, -2, 0});
	std::list<Vec3<int>> posToSpawn;
	posToSpawn.push_back(curPos);
	int numToSpawn = -1;
	for (const auto &entry : item.spawnList)
	{
		numToSpawn += entry.second;
	}
	auto &map = tileObject->map;
	auto helper = BattleUnitTileHelper(map, *this);
	while (numToSpawn > 0 && !posToCheck.empty())
	{
		auto pos = posToCheck.front();
		posToCheck.pop_front();
		if (!map.tileIsValid(pos))
		{
			continue;
		}
		if (state.current_battle->findShortestPath(curPos, pos, helper, false, false, true, 0, true)
		        .back() == pos)
		{
			numToSpawn--;
			posToSpawn.push_back(pos);
		}
	}
	auto aliens = state.getAliens();
	for (const auto &entry : item.spawnList)
	{
		for (int i = 0; i < entry.second; i++)
		{
			if (posToSpawn.empty())
			{
				break;
			}
			auto pos = posToSpawn.front();
			posToSpawn.pop_front();
			state.current_battle->spawnUnit(state, aliens, entry.first,
			                                {pos.x + 0.5f, pos.y + 0.5f, pos.z + 0.1f}, facing,
			                                BodyState::Standing);
		}
	}
	return true;
}

void BattleUnit::die(GameState &state, StateRef<BattleUnit> attacker, bool violently)
{
	auto attackerOrg = attacker ? attacker->agent->owner : nullptr;
	auto ourOrg = agent->owner;
	if (attacker && attackerOrg == state.getPlayer() &&
	    attackerOrg->isRelatedTo(ourOrg) == Organisation::Relation::Hostile)
	{
		attacker->recordKill();
	}
	bool destroy = false;
	// Violent deaths (spawn stuff, blow up)
	if (violently)
	{
		for (auto &e : agent->equipment)
		{
			switch (e->type->type)
			{
				// Blow up
				case AEquipmentType::Type::Popper:
					state.current_battle->addExplosion(state, position,
					                                   e->type->damage_type->explosionDoodad,
					                                   e->type->damage_type, e->type->damage,
					                                   e->type->explosion_depletion_rate, owner);
					destroy = true;
					break;
				case AEquipmentType::Type::Spawner:
				{
					useSpawner(state, *e->type);
					break;
				}
				default:
					break;
			}
		}
	}
	// Clear focus
	for (auto &u : focusedByUnits)
	{
		u->focusUnit.clear();
	}
	focusedByUnits.clear();
	// Emit sound
	if (agent->type->dieSfx.find(agent->gender) != agent->type->dieSfx.end() &&
	    !agent->type->dieSfx.at(agent->gender).empty())
	{
		fw().soundBackend->playSample(pickRandom(state.rng, agent->type->dieSfx.at(agent->gender)),
		                              position);
	}
	// Morale and score
	auto player = state.getPlayer();
	// Find next highest ranking officer
	state.current_battle->refreshLeadershipBonus(ourOrg);
	if (attacker && attackerOrg == ourOrg)
	{
		attacker->combatRating -= agent->getScore();
	}
	// Morale after a death, as in the original game (TACP.EXE 0xb1e50 with a death). Each side
	// weighs its units by rank + 4. The victim's side loses morale in proportion to the victim's
	// share of that weight, less for the brave and for squads with a high-ranking leader; sides
	// hostile to it gain a little. Units with no bravery are unaffected.
	{
		const int victimWeight = static_cast<int>(agent->rank) + 4;
		int sideWeight = victimWeight;
		for (auto &u : state.current_battle->units)
		{
			if (u.first != id && !u.second->isDead() && u.second->agent->owner == ourOrg)
			{
				sideWeight += static_cast<int>(u.second->agent->rank) + 4;
			}
		}
		for (auto &u : state.current_battle->units)
		{
			auto &other = u.second;
			const int bravery = other->agent->modified_stats.bravery / 10;
			if (u.first == id || other->isDead() || bravery == 0)
			{
				continue;
			}
			if (other->agent->owner == ourOrg)
			{
				// Highest rank in the unit's squad (0xb1de0)
				int leaderRank = 0;
				for (auto &s : state.current_battle->units)
				{
					if (s.first != id && !s.second->isDead() && s.second->agent->owner == ourOrg &&
					    s.second->squadNumber == other->squadNumber)
					{
						leaderRank = std::max(leaderRank, static_cast<int>(s.second->agent->rank));
					}
				}
				const int loss = (12 - leaderRank) *
				                 ((15 - bravery) * (victimWeight * 100 / sideWeight) / 10) / 10;
				other->agent->modified_stats.loseMorale(loss);
			}
			else if (other->agent->owner->isRelatedTo(ourOrg) == Organisation::Relation::Hostile)
			{
				other->agent->modified_stats.gainMorale(
				    std::min(victimWeight * 15 / sideWeight, victimWeight));
			}
		}
	}
	// Adjust relationships
	if (attacker)
	{
		// If we're hostile to attacker - lose 5 points
		if (ourOrg->isRelatedTo(attackerOrg) == Organisation::Relation::Hostile)
		{
			ourOrg->adjustRelationTo(state, attackerOrg, -5.0f);
		}
		// If we're not hostile to attacker - lose 30 points
		else
		{
			ourOrg->adjustRelationTo(state, attackerOrg, -30.0f);
		}
		// Our allies lose 5 points, enemies gain 2 points
		for (auto &org : state.organisations)
		{
			if (org.first != attackerOrg.id && org.first != state.getCivilian().id)
			{
				if (org.second->isRelatedTo(ourOrg) == Organisation::Relation::Hostile)
				{
					org.second->adjustRelationTo(state, attackerOrg, 2.0f);
				}
				else if (org.second->isRelatedTo(ourOrg) == Organisation::Relation::Allied)
				{
					org.second->adjustRelationTo(state, attackerOrg, -5.0f);
				}
			}
		}
	}
	// Score for death/kill, as in the original game (TACP.EXE 0x601d9): a kill by X-COM adds the
	// victim's score to the combat rating if X-COM is hostile to the victim's side, and takes it
	// off otherwise (civilians, allies, X-COM's own units, who also count as casualties)
	if (ourOrg == player)
	{
		state.current_battle->score.casualtyPenalty -= agent->getScore();
	}
	if (attacker && attackerOrg == player)
	{
		if (player->isRelatedTo(ourOrg) == Organisation::Relation::Hostile)
		{
			attacker->combatRating += agent->getScore();
			attacker->experience.killScore += agent->getScore();
			state.current_battle->score.combatRating += agent->getScore();
		}
		else
		{
			state.current_battle->score.friendlyFire -= agent->getScore();
		}
	}
	// Events
	if (owner == state.current_battle->currentPlayer)
	{
		sendAgentEvent(state, GameEventType::AgentDiedBattle);
	}
	else if (state.current_battle->currentPlayer->isRelatedTo(owner) ==
	         Organisation::Relation::Hostile)
	{
		sendAgentEvent(state, GameEventType::HostileDied);
	}
	// Leave squad
	removeFromSquad(*state.current_battle);
	// Agent also dies
	agent->die(state);
	if (!destroy)
	{
		// Animate body
		dropDown(state);
	}
	else
	{
		// Remove body
		markUnVisible(state);
		if (shadowObject)
		{
			shadowObject->removeFromMap();
		}
		destroyed = true;
		tileObject->removeFromMap();
	}
}

void BattleUnit::fallUnconscious(GameState &state, StateRef<BattleUnit> attacker)
{
	// Adjust relationships
	if (attacker)
	{
		if (config().getBool("OpenApoc.Mod.StunHostileAction"))
		{
			auto attackerOrg = attacker->agent->owner;
			auto ourOrg = agent->owner;

			// If we're hostile to attacker - lose 3 points
			if (ourOrg->isRelatedTo(attackerOrg) == Organisation::Relation::Hostile)
			{
				ourOrg->adjustRelationTo(state, attackerOrg, -3.0f);
			}
			// If we're not hostile to attacker - lose 20 points
			else
			{
				ourOrg->adjustRelationTo(state, attackerOrg, -20.0f);
			}
			// Our allies lose 3 points, enemies gain 1.5 points
			for (auto &org : state.organisations)
			{
				if (org.first != attackerOrg.id && org.first != state.getCivilian().id)
				{
					if (org.second->isRelatedTo(ourOrg) == Organisation::Relation::Hostile)
					{
						org.second->adjustRelationTo(state, attackerOrg, 1.5f);
					}
					else if (org.second->isRelatedTo(ourOrg) == Organisation::Relation::Allied)
					{
						org.second->adjustRelationTo(state, attackerOrg, -3.0f);
					}
				}
			}
		}
	}
	sendAgentEvent(state, GameEventType::AgentUnconscious, true);
	dropDown(state);
}

void BattleUnit::beginBodyStateChange(GameState &state, BodyState bodyState)
{

	// This is ONLY called from BattleUnit::updateBody, which already ensures that:
	// - bodyState is legal for this unit
	// - there is no current body change going on
	// Therefore, we're not checking here for those conditions

	// Already in target body state -> Exit
	if (target_body_state == bodyState)
	{
		return;
	}

	// Cease hand animation immediately
	if (hand_animation_ticks_remaining != 0)
		setHandState(target_hand_state);

	// Find which animation is possible
	int frameCount = agent->getAnimationPack()->getFrameCountBody(displayedItem, current_body_state,
	                                                              bodyState, current_hand_state,
	                                                              current_movement_state, facing);
	// No such animation -> Try without movement
	if (frameCount == 0 && current_movement_state != MovementState::None)
	{
		frameCount = agent->getAnimationPack()->getFrameCountBody(displayedItem, current_body_state,
		                                                          bodyState, current_hand_state,
		                                                          MovementState::None, facing);
		if (frameCount != 0)
		{
			setMovementState(MovementState::None);
		}
	}
	// No such animation -> Try without aiming
	if (frameCount == 0 && current_hand_state != HandState::AtEase)
	{
		frameCount = agent->getAnimationPack()->getFrameCountBody(displayedItem, current_body_state,
		                                                          bodyState, HandState::AtEase,
		                                                          current_movement_state, facing);
		if (frameCount != 0)
		{
			setHandState(HandState::AtEase);
		}
	}
	// No such animation -> Try without both
	if (frameCount == 0 && current_movement_state != MovementState::None &&
	    current_hand_state != HandState::AtEase)
	{
		frameCount = agent->getAnimationPack()->getFrameCountBody(displayedItem, current_body_state,
		                                                          bodyState, HandState::AtEase,
		                                                          MovementState::None, facing);
		if (frameCount != 0)
		{
			setMovementState(MovementState::None);
			setHandState(HandState::AtEase);
		}
	}
	int ticks = frameCount * TICKS_PER_FRAME_UNIT;
	if (ticks > 0)
	{
		target_body_state = bodyState;
		body_animation_ticks_total = ticks;
		body_animation_ticks_remaining = ticks;
		// Updates bounds etc.
		if (tileObject)
		{
			setPosition(state, position);
		}
	}
	else
	{
		setBodyState(state, bodyState);
	}
}

Vec3<float> BattleUnit::getBrainsuckerAim(BattleUnit &target)
{
	// As in the original game (TACP.EXE 0x6bb5c-0x6bc6c): the middle of the target's tile, at the
	// top of its head, and if it is stepping between tiles its step velocity for the whole flight.
	// At a standing unit straight beside it, it aims at 29, which leaves room under a low ceiling
	int height = target.getCurrentHeight();
	const bool straight = (int)target.position.x == (int)position.x ||
	                      (int)target.position.y == (int)position.y;
	if (straight && height >= 30 && height <= 40)
	{
		height = 29;
	}
	Vec3<float> aim = {floorf(target.position.x) + 0.5f, floorf(target.position.y) + 0.5f,
	                   target.position.z + (float)height / 40.0f};
	Vec3<float> targetVectorXY;
	float velocityXY = 0.0f, velocityZ = 0.0f;
	if (canLaunch(aim, targetVectorXY, velocityXY, velocityZ) && velocityXY > 0.0f)
	{
		// Ticks in the air, and the target's movement per tick
		const float flightTicks = glm::length(targetVectorXY) * (float)TICK_SCALE / velocityXY;
		aim += target.getVelocity() / (float)TICK_SCALE / VELOCITY_SCALE_BATTLE * flightTicks;
	}
	return aim;
}

StateRef<BattleUnit> BattleUnit::findBrainsuckerTarget(GameState &state)
{
	// TACP.EXE 0x6b910: the first unit, in the order of the units, that is on one of the 8 tiles
	// around and at most 2 levels up (any depth down), seen by the side, conscious, an enemy, of a
	// kind it can take and with no Brainsucker on its head, if it can leap at it
	if (!agent->isBrainsucker || !tileObject || !isConscious() || falling)
	{
		return nullptr;
	}
	StateRef<DamageType> brainsucker = {&state, "DAMAGETYPE_BRAINSUCKER"};
	const Vec3<int> tile = tileObject->getOwningTile()->position;
	std::vector<StateRef<BattleUnit>> close;
	for (auto &enemy : state.current_battle->visibleEnemies[owner])
	{
		if (!enemy->tileObject || !enemy->isConscious() || enemy->brainSucker)
		{
			continue;
		}
		const Vec3<int> gap = enemy->tileObject->getOwningTile()->position - tile;
		if (std::abs(gap.x) > 1 || std::abs(gap.y) > 1 || (gap.x == 0 && gap.y == 0) || gap.z > 2 ||
		    owner->isRelatedTo(enemy->owner) != Organisation::Relation::Hostile ||
		    brainsucker->dealDamage(100, enemy->agent->type->damage_modifier) == 0)
		{
			continue;
		}
		close.push_back(enemy);
	}
	// Ids end in a number, so a shorter one comes first
	std::sort(close.begin(), close.end(),
	          [](const StateRef<BattleUnit> &a, const StateRef<BattleUnit> &b)
	          { return a.id.length() != b.id.length() ? a.id.length() < b.id.length() : a.id < b.id; });
	for (auto &enemy : close)
	{
		if (canLaunch(getBrainsuckerAim(*enemy)))
		{
			return enemy;
		}
	}
	return nullptr;
}

bool BattleUnit::useBrainsucker(GameState &state)
{
	auto target = findBrainsuckerTarget(state);
	if (!target)
	{
		return false;
	}
	// Go for the head!
	setMission(state, BattleUnitMission::jump(*this, getBrainsuckerAim(*target), BodyState::Jumping,
	                                          false));
	return true;
}

bool BattleUnit::useItem(GameState &state, sp<AEquipment> item)
{
	if (item->ownerAgent != agent || (item->equippedSlotType != EquipmentSlotType::RightHand &&
	                                  item->equippedSlotType != EquipmentSlotType::LeftHand))
	{
		LogError("Unit {0} attempting to use item that is not in hand or does not belong to us?",
		         id);
		return false;
	}
	switch (item->type->type)
	{
		// Items that cannot be used this way
		case AEquipmentType::Type::Weapon:
		case AEquipmentType::Type::Grenade:
		case AEquipmentType::Type::MindBender:
		case AEquipmentType::Type::Teleporter:
			return false;
		// Items that do nothing
		case AEquipmentType::Type::AlienDetector:
		case AEquipmentType::Type::Ammo:
		case AEquipmentType::Type::Armor:
		case AEquipmentType::Type::CloakingField:
		case AEquipmentType::Type::DimensionForceField:
		case AEquipmentType::Type::DisruptorShield:
		case AEquipmentType::Type::Loot:
		case AEquipmentType::Type::MultiTracker:
		case AEquipmentType::Type::StructureProbe:
		case AEquipmentType::Type::VortexAnalyzer:
			return false;
		case AEquipmentType::Type::MotionScanner:
			if (item->inUse)
			{
				state.current_battle->removeScanner(state, *item);
			}
			else
			{
				if (state.current_battle->mode == Battle::Mode::TurnBased)
				{
					// 10% of max TUs
					if (!spendTU(state, getMotionScannerCost()))
					{
						LogWarning("Notify unsufficient TU for motion scanner");
						return false;
					}
				}
				else
				{
					state.current_battle->addScanner(state, *item);
				}
			}
			item->inUse = !item->inUse;
			return true;
		case AEquipmentType::Type::MediKit:
			// Initial use of medikit just brings up interface, action and TU spent happens
			// when individual body part is clicked
			item->inUse = !item->inUse;
			return true;
		case AEquipmentType::Type::MindShield:
			item->inUse = !item->inUse;
			agent->updatePsiDefence();
			return true;
		case AEquipmentType::Type::Brainsucker:
			useBrainsucker(state);
			break;
		case AEquipmentType::Type::Popper:
		case AEquipmentType::Type::Spawner:
			// Just suicide, explosion/spawn will happen automatically
			die(state);
			return true;
	}

	return false;
}

bool BattleUnit::useMedikit(GameState &state, BodyPart part)
{
	if (fatalWounds[part] == 0)
	{
		return false;
	}

	if (state.current_battle->mode == Battle::Mode::TurnBased)
	{
		// 37.5% of max TUs
		if (!spendTU(state, getMedikitCost()))
		{
			LogWarning("Notify unsufficient TU for medikit");
			return false;
		}
		// As in the original game (TACP.EXE 0x40068), this closes the wound but heals no health,
		// unlike a medikit in real time
		fatalWounds[part]--;
	}
	else
	{
		if ((isHealing && healingBodyPart == part) ||
		    (isSecondHealing && secondHealingBodyPart == part))
		{
			return true;
		}
		// With a medikit in each hand, a second body part is treated alongside the first
		if (isHealing && countMedikitsInHand() >= 2)
		{
			isSecondHealing = true;
			secondHealingBodyPart = part;
			secondHealingTicksAccumulated = 0;
		}
		else
		{
			isHealing = true;
			healingBodyPart = part;
		}
	}
	return true;
}

int BattleUnit::countMedikitsInHand() const
{
	int count = 0;
	for (auto slot : {EquipmentSlotType::LeftHand, EquipmentSlotType::RightHand})
	{
		auto e = agent->getFirstItemInSlot(slot);
		if (e && e->type->type == AEquipmentType::Type::MediKit)
		{
			count++;
		}
	}
	return count;
}

unsigned int BattleUnit::getBodyAnimationFrame() const
{
	return body_animation_ticks_remaining > 0
	           ? (body_animation_ticks_remaining + TICKS_PER_FRAME_UNIT - 1) / TICKS_PER_FRAME_UNIT
	           : body_animation_ticks_static / TICKS_PER_FRAME_UNIT;
}

void BattleUnit::setBodyState(GameState &state, BodyState bodyState)
{
	if (!agent->isBodyStateAllowed(bodyState))
	{
		LogError("SetBodyState called on {0} ({1}) ({2}) with bodyState {3}", id, agent->name,
		         agent->type->id, (int)bodyState);
		return;
	}
	bool roseUp = current_body_state == BodyState::Downed;
	current_body_state = bodyState;
	target_body_state = bodyState;
	body_animation_ticks_remaining = 0;
	body_animation_ticks_total = 1;
	// Update things that require tileObject (or stuff loaded after battle::init)
	if (tileObject)
	{
		// Ensure we have frames in this state
		auto animationPack = agent->getAnimationPack();
		if (animationPack->getFrameCountBody(displayedItem, current_body_state, target_body_state,
		                                     current_hand_state, current_movement_state,
		                                     facing) == 0)
		{
			// No animation for target state -> Try without movement
			if (current_movement_state != MovementState::None &&
			    animationPack->getFrameCountBody(displayedItem, current_body_state,
			                                     target_body_state, current_hand_state,
			                                     MovementState::None, facing) != 0)
			{
				setMovementState(MovementState::None);
			}
			// No animation for target state -> Try without aiming
			else if (current_hand_state != HandState::AtEase &&
			         animationPack->getFrameCountBody(displayedItem, current_body_state,
			                                          target_body_state, HandState::AtEase,
			                                          current_movement_state, facing) != 0)
			{
				setHandState(HandState::AtEase);
			}
			// We know for sure this body state is allowed,
			// and we know for sure allowed body state has frames w/o aiming and moving
			else
			{
				setMovementState(MovementState::None);
				setHandState(HandState::AtEase);
			}
		}
		// Updates bounds etc.
		setPosition(state, position);
		// Update vision since our head position may have changed
		refreshUnitVision(state);
		// If rose up - update vision for units that see this
		if (roseUp)
		{
			refreshUnitVisibilityAndVision(state);
		}
	}
}

unsigned int BattleUnit::getHandAnimationFrame() const
{
	return ((firing_animation_ticks_remaining > 0 ? firing_animation_ticks_remaining
	                                              : hand_animation_ticks_remaining) +
	        TICKS_PER_FRAME_UNIT - 1) /
	       TICKS_PER_FRAME_UNIT;
}

bool BattleUnit::canHandStateChange(HandState state)
{
	return firing_animation_ticks_remaining == 0 && hand_animation_ticks_remaining == 0 &&
	       body_animation_ticks_remaining == 0 && target_hand_state != state &&
	       (state == HandState::AtEase ||
	        (agent->isFireDuringMovementStateAllowed(current_movement_state) &&
	         current_body_state != BodyState::Throwing &&
	         current_body_state != BodyState::Jumping &&
	         (current_movement_state == MovementState::None ||
	          current_body_state != BodyState::Prone)));
}

void BattleUnit::beginHandStateChange(HandState state)
{
	// This is ONLY called after confirming with canHandStateChange that change is valid
	// Therefore, we're not checking for conditions

	if (target_hand_state == state)
	{
		return;
	}

	int frameCount = agent->getAnimationPack()->getFrameCountHands(
	    displayedItem, current_body_state, current_hand_state, state, current_movement_state,
	    facing);
	int ticks = frameCount * TICKS_PER_FRAME_UNIT;

	if (ticks > 0 && target_hand_state != state)
	{
		target_hand_state = state;
		hand_animation_ticks_remaining = ticks;
	}
	else
	{
		setHandState(state);
	}
	residual_aiming_ticks_remaining = 0;
}

void BattleUnit::setHandState(HandState state)
{
	current_hand_state = state;
	target_hand_state = state;
	hand_animation_ticks_remaining = 0;
	firing_animation_ticks_remaining =
	    state != HandState::Firing
	        ? 0
	        : agent->getAnimationPack()->getFrameCountFiring(displayedItem, current_body_state,
	                                                         current_movement_state, facing) *
	              TICKS_PER_FRAME_UNIT;
	residual_aiming_ticks_remaining = state == HandState::Aiming ? TICKS_PER_SECOND / 3 : 0;
}

void BattleUnit::beginTurning(GameState &, Vec2<int> newFacing)
{
	goalFacing = newFacing;
	turning_animation_ticks_remaining = TICKS_PER_FRAME_UNIT;
}

void BattleUnit::setFacing(GameState &state, Vec2<int> newFacing)
{
	facing = newFacing;
	goalFacing = newFacing;
	turning_animation_ticks_remaining = 0;
	refreshUnitVision(state);
}

void BattleUnit::setMovementState(MovementState state)
{
	if (!agent->isMovementStateAllowed(state))
	{
		LogError("WTF? Where the hell you're going?");
		return;
	}

	if (current_movement_state == state)
	{
		return;
	}

	switch (state)
	{
		case MovementState::None:
			movement_ticks_passed = 0;
			movement_sounds_played = 0;
			ticksUntillNextTargetCheck = 0;
			break;
		case MovementState::Running:
			if (current_hand_state != HandState::AtEase || target_hand_state != HandState::AtEase)
			{
				setHandState(HandState::AtEase);
			}
			break;
		case MovementState::Strafing:
			// Nothing TBD
			break;
		default:
			break;
	}

	// Ensure we have frames in this state
	if (agent->getAnimationPack()->getFrameCountBody(displayedItem, current_body_state,
	                                                 target_body_state, current_hand_state, state,
	                                                 facing) == 0)
	{
		// No animation for target state -> Try without aiming
		if (current_hand_state != HandState::AtEase &&
		    agent->getAnimationPack()->getFrameCountBody(displayedItem, current_body_state,
		                                                 target_body_state, HandState::AtEase,
		                                                 state, facing) != 0)
		{
			setHandState(HandState::AtEase);
		}
		else if (state == MovementState::Running)
		{
			// No running animation in this body state: walk instead
			setMovementState(MovementState::Normal);
			return;
		}
		else
		{
			LogError("setMovementState {0} incompatible with current body states {1} to {2}",
			         (int)state, (int)current_body_state, (int)target_body_state);
			return;
		}
	}

	current_movement_state = state;
}

int BattleUnit::originalBehaviour() const
{
	switch (behavior_mode)
	{
		case BehaviorMode::Evasive:
			return 0;
		case BehaviorMode::Normal:
			return 1;
		case BehaviorMode::Aggressive:
			return 2;
	}
	return 1;
}

void BattleUnit::notifyPlayerOrder(GameState &state, bool attack, Vec3<int> target)
{
	// The order resets the AI's speed and stance
	aiRunning = false;
	clearAIStance();
	aiAttackOrdered = attack;
	aiDisplaced = false;
	if (!attack)
	{
		// The mission's own destination replaces this once the AI sees it (a group move gives
		// each unit its own tile)
		orderedPosition = target;
		aiMoveOrdered = true;
	}
	// A unit in a fight follows the order for (behaviour + 1) x 40 + 20 ticks before its
	// behaviour takes over again (TACP.EXE 0x3deda, 0xa1e83, 0xa1f19)
	if (!visibleEnemies.empty() || focusUnit)
	{
		aiObeyUntil = state.gameTime.getTicks() +
		              (uint64_t)((originalBehaviour() + 1) * 40 + 20) * TICKS_MULTIPLIER;
	}
}

void BattleUnit::setAIStance(BodyState state)
{
	aiStanceSet = true;
	aiStance = state;
}

void BattleUnit::setMovementMode(MovementMode mode)
{
	// A new stance mode drops the AI's stance, as the original resets its wanted body state from
	// the modes when they change (TACP.EXE 0x65d70)
	if (mode != movement_mode)
	{
		clearAIStance();
	}
	switch (mode)
	{
		case MovementMode::Prone:
			if (agent->isBodyStateAllowed(BodyState::Prone))
			{
				movement_mode = MovementMode::Prone;
			}
			break;
		case MovementMode::Walking:
			if (agent->isBodyStateAllowed(BodyState::Standing) ||
			    agent->isBodyStateAllowed(BodyState::Flying))
			{
				movement_mode = MovementMode::Walking;
			}
			break;
		case MovementMode::Running:
			if (agent->isMovementStateAllowed(MovementState::Running))
			{
				movement_mode = MovementMode::Running;
			}
			break;
	}
}

void BattleUnit::setKneelingMode(KneelingMode mode)
{
	if (mode != kneeling_mode)
	{
		clearAIStance();
	}
	kneeling_mode = mode;
}

void BattleUnit::setWeaponAimingMode(WeaponAimingMode mode) { fire_aiming_mode = mode; }

void BattleUnit::setFirePermissionMode(FirePermissionMode mode) { fire_permission_mode = mode; }

void BattleUnit::setBehaviorMode(BehaviorMode mode) { behavior_mode = mode; }

unsigned int BattleUnit::getWalkSoundIndex()
{
	if (current_movement_state == MovementState::Running)
	{
		return ((movement_sounds_played + UNITS_TRAVELLED_PER_SOUND_RUNNING_DIVISOR - 1) /
		        UNITS_TRAVELLED_PER_SOUND_RUNNING_DIVISOR) %
		       2;
	}
	else
	{
		return movement_sounds_played % 2;
	}
}

void BattleUnit::playWalkSound(GameState &state)
{
	sp<Sample> walkSfx = nullptr;
	if (agent->type->walkSfx.size() > 0)
	{
		walkSfx = agent->type->walkSfx[getWalkSoundIndex() % agent->type->walkSfx.size()];
	}
	else
	{
		auto t = tileObject->getOwningTile();
		if (t->walkSfx && t->walkSfx->size() > 0)
		{
			walkSfx = t->walkSfx->at(getWalkSoundIndex() % t->walkSfx->size());
		}
	}
	if (walkSfx)
	{
		playDistantSound(state, walkSfx);
	}
}

void BattleUnit::playDistantSound(GameState &state, sp<Sample> sfx, float gainMult)
{
	float distance = FLT_MAX;
	if (owner == state.current_battle->currentPlayer)
	{
		distance = 0.0f;
	}
	else
	{
		for (auto &u : state.current_battle->units)
		{
			if (u.second->owner != state.current_battle->currentPlayer || !u.second->isConscious())
			{
				continue;
			}
			distance = std::min(distance, glm::distance(u.second->position, position));
		}
	}
	if (distance < MAX_HEARING_DISTANCE)
	{

		fw().soundBackend->playSample(sfx, getPosition(),
		                              gainMult * (MAX_HEARING_DISTANCE - distance) /
		                                  MAX_HEARING_DISTANCE);
	}
}

void BattleUnit::initCryTimer(GameState &state)
{
	// FIXME: Implement proper cry timers
	ticksUntillNextCry =
	    2 * TICKS_PER_SECOND + randBoundsInclusive(state.rng, 0, 16 * (int)TICKS_PER_SECOND);
}

void BattleUnit::resetCryTimer(GameState &state)
{
	// FIXME: Implement proper cry timers
	ticksUntillNextCry =
	    8 * TICKS_PER_SECOND + randBoundsInclusive(state.rng, 0, 16 * (int)TICKS_PER_SECOND);
}

bool BattleUnit::getNewGoal(GameState &state)
{
	atGoal = true;
	launched = false;

	bool popped = false;
	bool acquired = false;
	popped = popFinishedMissions(state);
	if (retreated)
	{
		return false;
	}
	do
	{
		// Try to get new destination
		acquired = getNextDestination(state, goalPosition);
		// Pop finished missions if present
		popped = popFinishedMissions(state);
		if (retreated)
		{
			return false;
		}
	} while (popped && !acquired);
	if (acquired)
	{
		atGoal = false;
		startMoving(state);
	}
	else if (!hasMovementQueued())
	{
		setMovementState(MovementState::None);
	}
	return acquired;
}

Vec3<float> BattleUnit::getMuzzleLocation(BodyState bodyState) const
{
	return position +
	       Vec3<float>{0.0f, 0.0f,
	                   (float)agent->type->bodyType->muzzleZPosition.at(bodyState) / 40.0f};
}

Vec3<float> BattleUnit::getMuzzleLocation() const
{
	return position +
	       Vec3<float>{0.0f, 0.0f,
	                   ((float)agent->type->bodyType->muzzleZPosition.at(current_body_state) *
	                        (body_animation_ticks_remaining) +
	                    (float)agent->type->bodyType->muzzleZPosition.at(target_body_state) *
	                        (body_animation_ticks_total - body_animation_ticks_remaining)) /
	                       (float)body_animation_ticks_total / 40.0f};
}

Vec3<float> BattleUnit::getEyeLocation() const
{
	return Vec3<float>{(int)position.x + 0.5f, (int)position.y + 0.5f,
	                   (int)position.z +
	                       ((float)agent->type->bodyType->muzzleZPosition.at(current_body_state)) /
	                           40.0f};
}

Vec3<float> BattleUnit::getThrownItemLocation() const
{
	return position +
	       Vec3<float>{0.0f, 0.0f,
	                   ((float)agent->type->bodyType->height.at(BodyState::Throwing) - 4.0f) /
	                       2.0f / 40.0f};
}

unsigned int BattleUnit::getDistanceTravelled() const
{
	return movement_ticks_passed / TICKS_PER_UNIT_TRAVELLED_BATTLEUNIT;
}

bool BattleUnit::shouldPlaySoundNow()
{
	if (current_body_state == BodyState::Jumping && target_body_state == BodyState::Jumping)
	{
		return false;
	}
	bool play = false;
	unsigned int sounds_to_play = getDistanceTravelled() / UNITS_TRAVELLED_PER_SOUND;
	if (sounds_to_play != movement_sounds_played)
	{
		unsigned int divisor = (current_movement_state == MovementState::Running)
		                           ? UNITS_TRAVELLED_PER_SOUND_RUNNING_DIVISOR
		                           : 1;
		play = ((sounds_to_play + divisor - 1) % divisor) == 0;
		movement_sounds_played = sounds_to_play;
	}
	return play;
}

bool BattleUnit::popFinishedMissions(GameState &state)
{
	bool popped = false;
	while (missions.size() > 0 && missions.front()->isFinished(state, *this))
	{
		LogWarning("Unit {0} mission \"{1}\" finished", id, missions.front()->getName());
		missions.pop_front();
		popped = true;
		// We may have retreated as a result of finished mission
		if (retreated)
		{
			return popped;
		}

		if (!missions.empty())
		{
			missions.front()->start(state, *this);
			continue;
		}
		else
		{
			LogWarning("No next unit mission, going idle");
			break;
		}
	}
	return popped;
}

bool BattleUnit::hasMovementQueued()
{
	for (auto &m : missions)
	{
		if (m->type == BattleUnitMission::Type::GotoLocation ||
		    m->type == BattleUnitMission::Type::Brainsuck)
		{
			return true;
		}
	}
	return false;
}

bool BattleUnit::getNextDestination(GameState &state, Vec3<float> &dest)
{
	if (missions.empty())
	{
		return false;
	}
	return missions.front()->getNextDestination(state, *this, dest);
}

bool BattleUnit::getNextFacing(GameState &state, Vec2<int> &dest)
{
	if (missions.empty())
	{
		return false;
	}
	return missions.front()->getNextFacing(state, *this, dest);
}

bool BattleUnit::getNextBodyState(GameState &state, BodyState &dest)
{
	if (missions.empty())
	{
		return false;
	}
	return missions.front()->getNextBodyState(state, *this, dest);
}

bool BattleUnit::addMission(GameState &state, BattleUnitMission::Type type)
{
	switch (type)
	{
		case BattleUnitMission::Type::RestartNextMission:
			return addMission(state, BattleUnitMission::restartNextMission(*this));
		case BattleUnitMission::Type::ReachGoal:
			return addMission(state, BattleUnitMission::reachGoal(*this));
		case BattleUnitMission::Type::AcquireTU:
			return addMission(state, BattleUnitMission::acquireTU(*this));
		case BattleUnitMission::Type::DropItem:
		case BattleUnitMission::Type::ThrowItem:
		case BattleUnitMission::Type::Snooze:
		case BattleUnitMission::Type::ChangeBodyState:
		case BattleUnitMission::Type::Turn:
		case BattleUnitMission::Type::Brainsuck:
		case BattleUnitMission::Type::Jump:
		case BattleUnitMission::Type::GotoLocation:
		case BattleUnitMission::Type::Teleport:
			LogError("Cannot add mission by type if it requires parameters");
			break;
	}
	return false;
}

bool BattleUnit::cancelMissions(GameState &state, bool forced)
{
	if (forced)
	{
		// Drop gear used by missions, remove headcrab
		std::list<sp<AEquipment>> equipToDrop;
		for (auto &m : missions)
		{
			// Units without an inventory (base turrets) have built-in weapons and never drop
			if (m->item && m->item->ownerAgent && agent->type->inventory)
			{
				equipToDrop.push_back(m->item);
			}
			if (m->targetUnit && m->type == BattleUnitMission::Type::Brainsuck)
			{
				m->targetUnit->brainSucker.clear();
			}
		}
		missions.clear();
		for (auto &e : equipToDrop)
		{
			addMission(state, BattleUnitMission::dropItem(*this, e));
		}
	}
	else
	{
		popFinishedMissions(state);
		if (retreated)
		{
			return false;
		}
		if (missions.empty())
		{
			return true;
		}

		// Figure out if we can cancel the mission in front
		bool letFinish = false;
		int facingDelta = 0;
		switch (missions.front()->type)
		{
			// Missions that cannot be cancelled
			case BattleUnitMission::Type::ThrowItem:
			case BattleUnitMission::Type::Brainsuck:
				return false;
			// Jump can only be cancelled if we have not jumped yet
			case BattleUnitMission::Type::Jump:
				return !missions.front()->jumped;
			// Drop Item can only be cancelled if item is in agent's inventory
			case BattleUnitMission::Type::DropItem:
				if (missions.front()->item && !missions.front()->item->ownerAgent)
				{
					return false;
				}
				break;
			// Missions that must be let finish
			case BattleUnitMission::Type::ChangeBodyState:
			case BattleUnitMission::Type::Turn:
			case BattleUnitMission::Type::GotoLocation:
			case BattleUnitMission::Type::ReachGoal:
				letFinish = true;
				break;
			// Missions that can be cancelled
			case BattleUnitMission::Type::Snooze:
			case BattleUnitMission::Type::Teleport:
			case BattleUnitMission::Type::RestartNextMission:
			case BattleUnitMission::Type::AcquireTU:
				break;
		}

		// Figure out what to do with the unfinished mission
		if (letFinish)
		{
			auto &m = missions.front();
			// If turning - downgrade to a turning mission
			if (facing != goalFacing)
			{
				m->type = BattleUnitMission::Type::Turn;
				m->targetFacing = goalFacing;
				if (m->costPaidUpFront > 0)
				{
					// Refund queued action, subtract turning cost
					agent->modified_stats.time_units += m->costPaidUpFront - 1;
				}
			}
			// If changing body - downgrade to a body state change mission
			else if (current_body_state != target_body_state)
			{
				m->type = BattleUnitMission::Type::ChangeBodyState;
				m->targetBodyState = target_body_state;
			}
			else
			{
				facingDelta = m->facingDelta;
				letFinish = false;
			}
		}

		// Cancel missions
		while (missions.size() > (letFinish ? 1 : 0))
		{
			agent->modified_stats.time_units += missions.back()->costPaidUpFront;
			missions.pop_back();
		}
		if (missions.empty() && !atGoal)
		{
			addMission(state, BattleUnitMission::reachGoal(*this, facingDelta));
		}
	}
	return true;
}

bool BattleUnit::setMission(GameState &state, BattleUnitMission *mission)
{
	// Check if mission was actually passed
	// We can receive nullptr here in case mission was impossible
	if (!mission)
	{
		return false;
	}

	// Special checks and actions based on mission type
	switch (mission->type)
	{
		case BattleUnitMission::Type::Jump:
		case BattleUnitMission::Type::Turn:
			stopAttacking();
			break;
		default:
			// Nothing to check for in other missions
			break;
	}
	// Moving off drops the AI's cover stance, as the original clears its duck state when a unit
	// is sent somewhere (TACP.EXE 0x66e10)
	if (mission->type == BattleUnitMission::Type::GotoLocation ||
	    mission->type == BattleUnitMission::Type::Jump ||
	    mission->type == BattleUnitMission::Type::Teleport)
	{
		clearAIStance();
	}

	if (!cancelMissions(state))
	{
		delete mission;
		return false;
	}

	// There is a mission remaining that wants to let it finish
	if (!missions.empty())
	{
		switch (mission->type)
		{
			// Brainsuck overwhelms everything
			case BattleUnitMission::Type::Brainsuck:
			{
				setMovementState(MovementState::None);
				setBodyState(state, BodyState::Standing);
				setFacing(state, goalFacing);
				missions.clear();
				break;
			}
			// Instant throw always cancels if agent can afford it
			case BattleUnitMission::Type::ThrowItem:
			{
				// FIXME: actually read the option
				if (!config().getBool("OpenApoc.NewFeature.NoInstantThrows") &&
				    canAfford(state, getThrowCost(), true))
				{
					setMovementState(MovementState::None);
					setBodyState(state, BodyState::Standing);
					setFacing(state, BattleUnitMission::getFacing(*this, mission->targetLocation));
					missions.clear();
				}
				break;
			}
			// Turning can be cancelled if our mission will require us to turn in a different dir
			// Also reachGoal can be cancelled by GotoLocation
			case BattleUnitMission::Type::Turn:
			case BattleUnitMission::Type::GotoLocation:
			case BattleUnitMission::Type::ReachGoal:
			{
				if (missions.front()->type == BattleUnitMission::Type::ReachGoal &&
				    mission->type == BattleUnitMission::Type::GotoLocation)
				{
					missions.clear();
				}
				else if (facing != goalFacing)
				{
					Vec2<int> nextFacing;
					bool haveNextFacing = true;
					switch (mission->type)
					{
						case BattleUnitMission::Type::Turn:
							nextFacing =
							    BattleUnitMission::getFacingStep(*this, mission->targetFacing);
							break;
						case BattleUnitMission::Type::GotoLocation:
							// We have to start it in order to see where we're going
							mission->start(state, *this);
							if (mission->currentPlannedPath.empty())
							{
								haveNextFacing = false;
								break;
							}
							nextFacing = BattleUnitMission::getFacingStep(
							    *this, BattleUnitMission::getFacing(
							               *this, mission->currentPlannedPath.front()));
							break;
						case BattleUnitMission::Type::ReachGoal:
							nextFacing = BattleUnitMission::getFacingStep(
							    *this, BattleUnitMission::getFacing(*this, position, goalPosition));
							break;
						default: // don't cry about unhandled case, compiler
							break;
					}
					// If we are turning towards something that will not be our next facing when we
					// try
					// to execute our mission then we're better off canceling it
					if (haveNextFacing && nextFacing != goalFacing)
					{
						setFacing(state, facing);
						missions.clear();
					}
				}
				break;
			}
			default:
				break;
		}
	}

	// Finally, add the mission
	return addMission(state, mission);
}

bool BattleUnit::addMission(GameState &state, BattleUnitMission *mission, bool toBack)
{
	if (toBack)
	{
		missions.emplace_back(mission);
		return true;
	}

	switch (mission->type)
	{
		// Reach goal can only be added if it can overwrite the mission
		case BattleUnitMission::Type::ReachGoal:
		{
			if (missions.size() > 0)
			{
				switch (missions.front()->type)
				{
					// Missions that prevent going to goal
					case BattleUnitMission::Type::Snooze:
					case BattleUnitMission::Type::Jump:
					case BattleUnitMission::Type::ThrowItem:
					case BattleUnitMission::Type::ChangeBodyState:
					case BattleUnitMission::Type::ReachGoal:
					case BattleUnitMission::Type::DropItem:
					case BattleUnitMission::Type::Teleport:
					case BattleUnitMission::Type::RestartNextMission:
					case BattleUnitMission::Type::Brainsuck:
					case BattleUnitMission::Type::GotoLocation:
					case BattleUnitMission::Type::Turn:
						delete mission;
						return false;
					// Missions that can be overwritten
					case BattleUnitMission::Type::AcquireTU:
						break;
				}
			}
			missions.emplace_front(mission);
			mission->start(state, *this);
			break;
		}
		// Missions that can be added to the back at any time
		case BattleUnitMission::Type::Turn:
		case BattleUnitMission::Type::ChangeBodyState:
		case BattleUnitMission::Type::ThrowItem:
		case BattleUnitMission::Type::GotoLocation:
		case BattleUnitMission::Type::Jump:
		case BattleUnitMission::Type::Teleport:
			missions.emplace_back(mission);
			// Missions added to back normally start only if they are the only mission in the queue
			// Teleport always starts immediately, even if the agent is waiting to finish something
			if (missions.size() == 1 || mission->type == BattleUnitMission::Type::Teleport)
			{
				mission->start(state, *this);
			}
			break;
		// Missions that can be added to the front at any time
		case BattleUnitMission::Type::Snooze:
		case BattleUnitMission::Type::AcquireTU:
		case BattleUnitMission::Type::RestartNextMission:
		case BattleUnitMission::Type::DropItem:
		case BattleUnitMission::Type::Brainsuck:
			missions.emplace_front(mission);
			mission->start(state, *this);
			break;
	}
	return !mission->cancelled;
}

void BattleUnit::completedMission()
{
	if (agent)
	{
		agent->incrementMissionCount();
	}
}

void BattleUnit::recordKill()
{
	if (agent)
	{
		agent->incrementKillCount();
	}
}

} // namespace OpenApoc
