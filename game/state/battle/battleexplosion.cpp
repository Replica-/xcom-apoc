#include "game/state/battle/battleexplosion.h"
#include "framework/configfile.h"
#include "framework/framework.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battlehazard.h"
#include "game/state/battle/battleitem.h"
#include "game/state/battle/battlemappart.h"
#include "game/state/battle/battleunit.h"
#include "game/state/gamestate.h"
#include "game/state/rules/battle/battlemapparttype.h"
#include "game/state/rules/battle/damage.h"
#include "game/state/rules/doodadtype.h"
#include "game/state/tilemap/tilemap.h"
#include "game/state/tilemap/tileobject_battlehazard.h"
#include "game/state/tilemap/tileobject_battleitem.h"
#include "game/state/tilemap/tileobject_battlemappart.h"
#include "game/state/tilemap/tileobject_battleunit.h"
#include "library/strings_format.h"
#include <cmath>

namespace OpenApoc
{
BattleExplosion::BattleExplosion(Vec3<int> position, StateRef<DamageType> damageType, int power,
                                 int depletionRate, bool damageInTheEnd,
                                 StateRef<Organisation> ownerOrg, StateRef<BattleUnit> ownerUnit)
    : position(position), power(power), ticksUntilExpansion(TICKS_MULTIPLIER * 2),
      locationsToExpand({{{position, {power, power}}}, {}, {}}), damageInTheEnd(damageInTheEnd),
      locationsVisited({position}), damageType(damageType), depletionRate(depletionRate),
      ownerUnit(ownerUnit), ownerOrganisation(ownerOrg)
{
	this->depletionRate = getOriginalDepletionRate(power, depletionRate);
}

int BattleExplosion::getOriginalDepletionRate(int power, int depletionRate)
{
	// As in the original game (TACP.EXE 0x7c600): an explosion loses at least a tenth of its
	// power (plus one) for each tile, so no blast reaches past ten tiles
	if (10 * depletionRate < power)
	{
		return power / 10 + 1;
	}
	return depletionRate;
}

int BattleExplosion::getStepLossSixteenths(Vec3<int> dir)
{
	// As in the original game (TACP.EXE table at 0x293178): a step loses the depletion rate times
	// 16/16 straight, 22/16 diagonally, 26/16 up or down, 30/16 up or down and straight, and
	// 34/16 up or down and diagonally
	static const int table[27] = {34, 30, 34, 30, 26, 30, 34, 30, 34, 22, 16, 22, 16, 0,
	                              16, 22, 16, 22, 34, 30, 34, 30, 26, 30, 34, 30, 34};
	auto clampStep = [](int v) { return v < 0 ? -1 : (v > 0 ? 1 : 0); };
	return table[(clampStep(dir.z) + 1) * 9 + (clampStep(dir.y) + 1) * 3 + clampStep(dir.x) + 1];
}

void BattleExplosion::die(GameState &state)
{
	auto this_shared = shared_from_this();
	state.current_battle->explosions.erase(this_shared);
	// Deal damage
	if (damageInTheEnd)
	{
		auto &map = *state.current_battle->map;
		for (auto &pos : locationsToDamage)
		{
			damage(state, map, pos.first, pos.second);
		}
	}
	// Hack to make all hazards update at once
	auto &map = *state.current_battle->map;
	for (auto &pos : locationsVisited)
	{
		auto tile = map.getTile(pos.x, pos.y, pos.z);
		sp<BattleHazard> existingHazard;
		for (auto &obj : tile->ownedObjects)
		{
			if (obj->getType() == TileObject::Type::Hazard)
			{
				existingHazard = std::static_pointer_cast<TileObjectBattleHazard>(obj)->getHazard();
				break;
			}
		}
		if (existingHazard)
		{
			existingHazard->nextUpdateTicksAccumulated = 0;
		}
	}
}

void BattleExplosion::update(GameState &state, unsigned int ticks)
{
	ticksUntilExpansion -= ticks;
	while (ticksUntilExpansion <= 0)
	{
		ticksUntilExpansion += TICKS_MULTIPLIER * 2;
		grow(state);
		if (locationsToExpand[0].empty() && locationsToExpand[1].empty() &&
		    locationsToExpand[2].empty())
		{
			die(state);
			return;
		}
	}
}

void BattleExplosion::damage(GameState &state, const TileMap &map, Vec3<int> pos, int damage)
{
	auto tile = map.getTile(pos);
	// Map parts this explosion breaks here
	int partsBroken = 0;
	// Explosions with no custom explosion doodad spawn hazards when dealing damage
	if (damageType->hazardType && !damageType->explosionDoodad)
	{
		state.current_battle->placeHazard(state, ownerOrganisation, ownerUnit, damageType, pos,
		                                  damageType->hazardType->getLifetime(state), damage, 1,
		                                  false);
	}
	// Gas does no direct damage
	if (damageType->doesImpactDamage())
	{
		auto set = tile->ownedObjects;
		for (auto &obj : set)
		{
			if (tile->ownedObjects.find(obj) == tile->ownedObjects.end())
			{
				continue;
			}
			if (obj->getType() == TileObject::Type::Ground ||
			    obj->getType() == TileObject::Type::Feature ||
			    obj->getType() == TileObject::Type::LeftWall ||
			    obj->getType() == TileObject::Type::RightWall)
			{
				auto mp = std::static_pointer_cast<TileObjectBattleMapPart>(obj)->getOwner();
				switch (damageType->effectType)
				{
					case DamageType::EffectType::Fire:
						// Nothing, map parts are not damaged by fire at explosion time
						break;
					default:
						// Explosive damage to map parts has no random spread, so this is what
						// applyDamage will decide
						if (mp->tileObject && !mp->falling && damageType->explosive &&
						    damageType->dealDamage(damage, mp->type->damageModifier) >
						        mp->type->constitution)
						{
							partsBroken++;
						}
						mp->applyDamage(state, damage, damageType);
						break;
				}
			}
			else if (obj->getType() == TileObject::Type::Unit)
			{
				StateRef<BattleUnit> u = {
				    &state, std::static_pointer_cast<TileObjectBattleUnit>(obj)->getUnit()->id};
				if (affectedUnits.find(u) != affectedUnits.end())
				{
					continue;
				}
				affectedUnits.insert(u);
				// Determine direction of hit
				Vec3<float> velocity = -position;
				velocity -= Vec3<float>{0.5f, 0.5f, 0.5f};
				velocity += u->position;
				if (velocity.x == 0.0f && velocity.y == 0.0f)
				{
					velocity.z = 1.0f;
				}
				// Determine whether to hit head, legs or torso
				auto cposition = u->position;
				// Hit torso if coming from the side, not from above or below
				if (sqrtf(velocity.x * velocity.x + velocity.y * velocity.y) > std::abs(velocity.z))
				{
					cposition.z += (float)u->getCurrentHeight() / 2.0f / 40.0f;
				}
				// Hit head if coming from above
				else if (velocity.z < 0)
				{
					cposition.z += (float)u->getCurrentHeight() / 40.0f;
				}
				// Hit legs if coming from below
				else
				{
					// Legs are default already
				}
				// Apply
				const auto bodyPart = u->determineBodyPartHit(damageType, cposition, velocity);
				u->applyDamage(state, damage, damageType, bodyPart, DamageSource::Impact,
				               ownerUnit);
				// As in the original game (TACP.EXE 0x7d656): a blast over 8 also deals a
				// stun hit of an eighth of its power, through shield and armour, to a unit it
				// didn't kill
				if (damageType->explosive &&
				    damageType->effectType == DamageType::EffectType::None && damage > 8 &&
				    !u->isDead())
				{
					u->applyStunHit(state, damage / 8, {&state, "DAMAGETYPE_STUN"}, bodyPart);
				}
			}
			else if (obj->getType() == TileObject::Type::Item)
			{
				// Special effects do not damage items, fire damages items differently and not on
				// explosion impact
				if (damageType->effectType == DamageType::EffectType::None)
				{
					auto i = std::static_pointer_cast<TileObjectBattleItem>(obj)->getItem();
					i->applyDamage(state, damage, damageType);
				}
			}
		}
	}
	// As in the original game (TACP.EXE 0x7d23e): an explosion with no gas or fire of its own
	// leaves smoke only where it breaks map parts, 15 for each, up to 63
	if (!damageType->hazardType && partsBroken > 0)
	{
		StateRef<DamageType> dtSmoke = {&state, "DAMAGETYPE_SMOKE"};
		sp<BattleHazard> existingHazard;
		for (auto &obj : tile->ownedObjects)
		{
			if (obj->getType() == TileObject::Type::Hazard)
			{
				existingHazard = std::static_pointer_cast<TileObjectBattleHazard>(obj)->getHazard();
				break;
			}
		}
		if (!existingHazard)
		{
			auto hazard = state.current_battle->placeHazard(
			    state, ownerOrganisation, ownerUnit, dtSmoke, pos,
			    dtSmoke->hazardType->getLifetime(state),
			    std::min(SMOKE_MAX_POWER, SMOKE_PER_BROKEN_PART * partsBroken), 2, false);
			if (hazard)
			{
				hazard->densityGas = true;
				hazard->updateAgeFromDensity();
			}
		}
		else if (existingHazard->hazardType == dtSmoke->hazardType)
		{
			existingHazard->power = std::min(
			    SMOKE_MAX_POWER, existingHazard->power + SMOKE_PER_BROKEN_PART * partsBroken);
			if (existingHazard->densityGas)
			{
				existingHazard->updateAgeFromDensity();
			}
		}
	}
}

void BattleExplosion::expand(GameState &state, const TileMap &map, const Vec3<int> &from,
                             const Vec3<int> &to, int nextPower)
{
	// list of coordinates to check
	static const std::map<Vec3<int>, std::list<std::pair<Vec3<int>, std::set<TileObject::Type>>>>
	    searchPattern = {
	        // Vertical
	        {{0, 0, 1}, {{{0, 0, 1}, {TileObject::Type::Ground, TileObject::Type::Feature}}}},
	        {{0, 0, -1},
	         {{{0, 0, 0}, {TileObject::Type::Ground}}, {{0, 0, -1}, {TileObject::Type::Feature}}}},
	        // Horizontal direct
	        {{0, -1, 0},
	         {{{0, 0, 0}, {TileObject::Type::RightWall}},
	          {{0, -1, 0}, {TileObject::Type::Feature}}}},
	        {{0, 1, 0},
	         {{{0, 1, 0}, {TileObject::Type::RightWall}},
	          {{0, 1, 0}, {TileObject::Type::Feature}}}},
	        {{-1, 0, 0},
	         {{{0, 0, 0}, {TileObject::Type::LeftWall}},
	          {{-1, 0, 0}, {TileObject::Type::Feature}}}},
	        {{1, 0, 0},
	         {{{1, 0, 0}, {TileObject::Type::LeftWall}}, {{1, 0, 0}, {TileObject::Type::Feature}}}},
	        // Horizontal top-left
	        {{-1, -1, 0},
	         {
	             {{-1, -1, 0}, {TileObject::Type::Feature}},
	             {{-1, 0, 0}, {TileObject::Type::Feature}},
	             {{0, -1, 0}, {TileObject::Type::Feature}},
	             {{-1, 0, 0}, {TileObject::Type::RightWall}},
	             {{0, -1, 0}, {TileObject::Type::LeftWall}},
	             {{0, 0, 0}, {TileObject::Type::RightWall}},
	             {{0, 0, 0}, {TileObject::Type::LeftWall}},
	         }},
	        // Horizontal bottom-right
	        {{1, 1, 0},
	         {
	             {{1, 1, 0}, {TileObject::Type::Feature}},
	             {{0, 1, 0}, {TileObject::Type::Feature}},
	             {{1, 0, 0}, {TileObject::Type::Feature}},
	             {{0, 1, 0}, {TileObject::Type::RightWall}},
	             {{1, 0, 0}, {TileObject::Type::LeftWall}},
	             {{1, 1, 0}, {TileObject::Type::RightWall}},
	             {{1, 1, 0}, {TileObject::Type::LeftWall}},
	         }},
	        // Horizontal top-right
	        {{1, -1, 0},
	         {
	             {{1, -1, 0}, {TileObject::Type::Feature}},
	             {{1, 0, 0}, {TileObject::Type::Feature}},
	             {{0, -1, 0}, {TileObject::Type::Feature}},
	             {{0, 0, 0}, {TileObject::Type::RightWall}},
	             {{1, -1, 0}, {TileObject::Type::LeftWall}},
	             {{1, 0, 0}, {TileObject::Type::RightWall}},
	             {{1, 0, 0}, {TileObject::Type::LeftWall}},
	         }},
	        // Horizontal bottom-left
	        {{-1, 1, 0},
	         {
	             {{-1, 1, 0}, {TileObject::Type::Feature}},
	             {{-1, 0, 0}, {TileObject::Type::Feature}},
	             {{0, 1, 0}, {TileObject::Type::Feature}},
	             {{-1, 1, 0}, {TileObject::Type::RightWall}},
	             {{0, 0, 0}, {TileObject::Type::LeftWall}},
	             {{0, 1, 0}, {TileObject::Type::RightWall}},
	             {{0, 1, 0}, {TileObject::Type::LeftWall}},
	         }},
	    };

	// As in the original game (TACP.EXE 0x7c020), an explosion goes on spreading while it has any
	// power left
	if (to.x < 0 || to.x >= map.size.x || to.y < 0 || to.y >= map.size.y || to.z < 0 ||
	    to.z >= map.size.z || nextPower <= 0 || locationsVisited.find(to) != locationsVisited.end())
	{
		return;
	}
	locationsVisited.insert(to);
	auto dir = to - from;
	int depletionThis = 0;
	int depletionNext = 0;

	// Deplete explosion according to map parts encountered
	for (auto &pair : searchPattern.at(dir))
	{
		auto pos = pair.first + from;
		auto tile = map.getTile(pos);
		if (!tile)
		{
			continue;
		}
		for (auto &obj : tile->ownedObjects)
		{
			if (pair.second.find(obj->getType()) != pair.second.end())
			{
				auto mp = std::static_pointer_cast<TileObjectBattleMapPart>(obj)->getOwner();

				int depletion = 2 * mp->type->block[damageType->blockType];

				depletionNext = std::max(depletionNext, depletion);
				// Feature in target tile does not block damage to the tile
				if (!(pos == to && obj->getType() == TileObject::Type::Feature))
				{
					depletionThis = std::max(depletionThis, depletion);
				}
			}
		}
	}
	// FIXME: Actually read this option
	int distance = (1 + (dir.x != 0 ? 1 : 0) + (dir.y != 0 ? 1 : 0) + (dir.z != 0 ? 2 : 0));
	nextPower -= depletionRate * getStepLossSixteenths(dir) / 16;

	// If we reach the tile, and our type has no range dissipation, just apply power
	int thisPower = nextPower - depletionThis;
	if (thisPower > 0 && !damageType->hasDamageDissipation())
	{
		thisPower = power;
	}
	nextPower -= depletionNext;

	// Add this tile to those which will be visited in the future
	if (thisPower > 0)
	{
		// Queue damage application
		locationsToExpand[distance].emplace(to, Vec2<int>{thisPower, nextPower});
		// Spawn doodad
		auto doodadType = damageType->explosionDoodad;
		if (!doodadType)
		{
			auto velocity = to - position;
			auto absx = std::abs(velocity.x);
			velocity.x /= std::max(1, absx);
			auto absy = std::abs(velocity.y);
			velocity.y /= std::max(1, absy);
			if (velocity.x != 0 && velocity.y != 0)
			{
				// Determine sprite direction
				// If within +-22.5 degrees of an axis, which has a tan of ~0.414,
				// we use four-directional sprite, else diagonal sprite
				if ((float)std::min(absx, absy) / std::max(absx, absy) < 0.414)
				{
					if (absx > absy)
						velocity.y = 0;
					else
						velocity.x = 0;
				}
			}
			doodadType = {&state,
			              format("DOODAD_BATTLE_EXPLOSION_{0}{1}", velocity.x + 1, velocity.y + 1)};
		}
		Vec3<float> doodadPos = to;
		doodadPos += Vec3<float>{0.5f, 0.5f, 0.5f};
		state.current_battle->placeDoodad(doodadType, doodadPos);
	}
}

void BattleExplosion::grow(GameState &state)
{
	auto &map = *state.current_battle->map;

	state.current_battle->notifyAction(position);

	for (int i = 0; i < 2; i++)
	{
		locationsToExpand.emplace_back();
		// Deal damage and expand in four straight directions
		for (auto &pos : locationsToExpand[0])
		{
			// As in the original game (TACP.EXE 0x7ca96, 0x7cbc1, 0x7ccf1): a gas cloud only fills
			// a tile the explosion reaches with power over 24
			if (damageType->hazardType && damageType->explosionDoodad &&
			    (damageType->blockType != DamageType::BlockType::Gas ||
			     pos.second.y > GAS_MIN_POWER))
			{
				bool gas = damageType->blockType == DamageType::BlockType::Gas;
				// As in the original game (TACP.EXE 0x7ca96): a gas tile's density is the
				// explosion's power there, up to 63, and it then spreads by density
				auto hazard = state.current_battle->placeHazard(
				    state, ownerOrganisation, ownerUnit, damageType, pos.first,
				    damageType->hazardType->getLifetime(state),
				    gas ? std::min(pos.second.y, (int)BattleHazard::MAX_GAS_DENSITY)
				        : pos.second.x);
				if (hazard && gas)
				{
					hazard->densityGas = true;
					hazard->updateAgeFromDensity();
				}
			}
			if (damageInTheEnd)
			{
				locationsToDamage.emplace(pos.first, pos.second.x);
			}
			else
			{
				damage(state, map, pos.first, pos.second.x);
			}
			auto dir = pos.first - position;
			int minX = dir.x <= 0 ? -1 : 0;
			int maxX = dir.x >= 0 ? 1 : 0;
			int minY = dir.y <= 0 ? -1 : 0;
			int maxY = dir.y >= 0 ? 1 : 0;

			for (int x = minX; x <= maxX; x++)
			{
				expand(state, map, pos.first, {pos.first.x + x, pos.first.y, pos.first.z},
				       pos.second.y);
			}
			for (int y = minY; y <= maxY; y++)
			{
				expand(state, map, pos.first, {pos.first.x, pos.first.y + y, pos.first.z},
				       pos.second.y);
			}
		}
		// Expand in diagonal directions that were left, as well as vertically
		for (auto &pos : locationsToExpand[0])
		{
			auto dir = pos.first - position;
			int minX = dir.x <= 0 ? -1 : 0;
			int maxX = dir.x >= 0 ? 1 : 0;
			int minY = dir.y <= 0 ? -1 : 0;
			int maxY = dir.y >= 0 ? 1 : 0;

			for (int z = -1; z <= 1; z += 2)
			{
				expand(state, map, pos.first, {pos.first.x, pos.first.y, pos.first.z + z},
				       pos.second.y);
			}
			for (int x = minX; x <= maxX; x++)
			{
				for (int y = minY; y <= maxY; y++)
				{
					expand(state, map, pos.first, {pos.first.x + x, pos.first.y + y, pos.first.z},
					       pos.second.y);
				}
			}
		}
		// Current entry is processed now
		locationsToExpand.erase(locationsToExpand.begin());
	}
}

} // namespace OpenApoc
