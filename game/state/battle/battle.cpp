#include "game/state/battle/battle.h"
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/sound.h"
#include "game/state/battle/ai/aitype.h"
#include "game/state/battle/ai/unitaibehavior.h"
#include "game/state/battle/battledoor.h"
#include "game/state/battle/battleexplosion.h"
#include "game/state/battle/battlehazard.h"
#include "game/state/battle/battleitem.h"
#include "game/state/battle/battlemappart.h"
#include "game/state/battle/battlescanner.h"
#include "game/state/battle/battleunit.h"
#include "game/state/city/agentmission.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/vehicle.h"
#include "game/state/city/vehiclemission.h"
#include "game/state/gameevent.h"
#include "game/state/gamestate.h"
#include "game/state/message.h"
#include "game/state/rules/aequipmenttype.h"
#include "game/state/rules/battle/battlecommonimagelist.h"
#include "game/state/rules/battle/battlecommonsamplelist.h"
#include "game/state/rules/battle/battlemap.h"
#include "game/state/rules/battle/battlemapparttype.h"
#include "game/state/rules/battle/battleunitanimationpack.h"
#include "game/state/rules/battle/battleunitimagepack.h"
#include "game/state/rules/battle/damage.h"
#include "game/state/rules/doodadtype.h"
#include "game/state/shared/aequipment.h"
#include "game/state/shared/doodad.h"
#include "game/state/shared/projectile.h"
#include "game/state/tilemap/collision.h"
#include "game/state/tilemap/tilemap.h"
#include "game/state/tilemap/tileobject_battlehazard.h"
#include "game/state/tilemap/tileobject_battleitem.h"
#include "game/state/tilemap/tileobject_battlemappart.h"
#include "game/state/tilemap/tileobject_battleunit.h"
#include "game/state/tilemap/tileobject_projectile.h"
#include "game/state/tilemap/tileobject_shadow.h"
#include "library/strings_format.h"
#include "library/xorshift.h"
#include <algorithm>
#include <climits>
#include <glm/glm.hpp>
#include <limits>

namespace OpenApoc
{
// Promotions after a battle, as in the original game: at most this many, and only for units with
// at least this combat rating
static const size_t PROMOTIONS_PER_BATTLE = 7;
static const int PROMOTION_MIN_RATING = 5;

// An ordered list of the types drawn in each layer
// Within the same layer these are ordered by a calculated z based on the 'center' position
static std::vector<std::set<TileObject::Type>> layerMap = {
    // Draw ground first, then put stuff on top of that
    // In order for selectionBracket to be drawn properly, first layer must contain all mapparts and
    // the unit type
    {TileObject::Type::Ground, TileObject::Type::LeftWall, TileObject::Type::RightWall,
     TileObject::Type::Feature, TileObject::Type::Doodad, TileObject::Type::Projectile,
     TileObject::Type::Unit, TileObject::Type::Shadow, TileObject::Type::Item,
     TileObject::Type::Hazard},
};

Battle::~Battle()
{
	// Note due to backrefs to Tile*s etc. we need to destroy all tile objects
	// before the TileMap
	if (map)
	{
		map->ceaseUpdates = true;
	}
	for (auto &p : this->projectiles)
	{
		if (p->tileObject)
			p->tileObject->removeFromMap();
		p->tileObject = nullptr;
	}
	this->projectiles.clear();
	for (auto &s : this->map_parts)
	{
		if (s->tileObject)
		{
			s->tileObject->removeFromMap();
		}
		s->tileObject = nullptr;
	}
	this->map_parts.clear();
	this->activeMapParts.clear();
	for (auto &u : this->visibleUnits)
	{
		u.second.clear();
	}
	for (auto &u : this->units)
	{
		u.second->destroy();
	}
	for (auto &i : this->items)
	{
		if (i->tileObject)
			i->tileObject->removeFromMap();
		if (i->shadowObject)
			i->shadowObject->removeFromMap();
		i->tileObject = nullptr;
		i->item->ownerUnit.clear();
	}
	this->items.clear();
	this->doors.clear();
}

void Battle::initBattle(GameState &state, bool first)
{
	common_image_list = state.battle_common_image_list;
	common_sample_list = state.battle_common_sample_list;
	loadResources(state);
	saveMessages(state);
	auto stt = shared_from_this();
	for (auto &s : this->map_parts)
	{
		if (s->door)
		{
			s->door->mapParts.push_back(s);
			s->door->position = s->getPosition();
		}
	}
	for (auto &o : this->items)
	{
		o->item->ownerItem = o->shared_from_this();
		o->strategySprite = state.battle_common_image_list->strategyImages->at(480);
	}
	for (auto &o : this->units)
	{
		o.second->strategyImages = state.battle_common_image_list->strategyImages;
		o.second->burningDoodad = state.battle_common_image_list->burningDoodad;
		o.second->genericHitSounds = state.battle_common_sample_list->genericHitSounds;
		o.second->psiSuccessSounds = state.battle_common_sample_list->psiSuccessSounds;
		o.second->psiFailSounds = state.battle_common_sample_list->psiFailSounds;
	}
	if (forces.empty())
	{
		// Init forces and fill squads with nullptrs so that we have where to place units
		for (auto &o : this->participants)
		{
			forces[o];
			for (int i = 0; i < 6; i++)
			{
				forces[o].squads[i].units = std::vector<sp<BattleUnit>>(6);
			}
		}
		// Place units into squads directly to their positions
		for (auto &u : this->units)
		{
			if (u.second->squadNumber == -1)
			{
				continue;
			}
			forces[u.second->owner].squads[u.second->squadNumber].units[u.second->squadPosition] =
			    u.second;
		}
		// Trim nullptrs from squad units
		for (auto &o : this->participants)
		{
			for (int i = 0; i < 6; i++)
			{
				for (int j = 5; j >= 0; j--)
				{
					if (forces[o].squads[i].units[j])
					{
						break;
					}
					forces[o].squads[i].units.erase(forces[o].squads[i].units.begin() + j);
				}
			}
		}
	}
	initMap();
	// From here on, do what needs to be done after map was init
	for (auto &p : this->projectiles)
	{
		if (p->trackedUnit)
			p->trackedObject = p->trackedUnit->tileObject;
	}
	// Fill up los block randomizer
	for (int i = 0; i < (int)losBlocks.size(); i++)
	{
		for (int j = 0; j < losBlocks.at(i)->ai_patrol_priority; j++)
		{
			losBlockRandomizer.push_back(i);
		}
	}

	// Fill up tiles
	tileToLosBlock = std::vector<int>(size.x * size.y * size.z, 0);
	for (int i = 0; i < (int)losBlocks.size(); i++)
	{
		auto l = losBlocks[i];
		for (int x = l->start.x; x < l->end.x; x++)
		{
			for (int y = l->start.y; y < l->end.y; y++)
			{
				for (int z = l->start.z; z < l->end.z; z++)
				{
					tileToLosBlock[z * size.x * size.y + y * size.x + x] = i;
				}
			}
		}
	}
	// Hazards
	for (auto &h : hazards)
	{
		h->updateTileVisionBlock(state);
	}

	// On first run, init support links and items, do visibility and pathfinding, reset AI
	if (!first)
	{
		return;
	}
	initialMapPartRemoval(state);
	initialMapPartLinkUp();
	for (auto &o : this->items)
	{
		o->tryCollapse();
	}
	// Check which blocks and tiles are visible
	for (auto &u : units)
	{
		u.second->refreshUnitVision(state);
	}
	// Pathfinding
	updatePathfinding(state, 0);
	// AI
	aiBlock.init(state);
	for (auto &o : participants)
	{
		aiBlock.beginTurnRoutine(state, o);
	}
	// leadership
	for (auto &o : participants)
	{
		refreshLeadershipBonus(o);
	}
	// Let pre-placed fires spawn smokes
	StateRef<DamageType> dt = {&state, "DAMAGETYPE_INCENDIARY"};
	std::list<sp<BattleHazard>> fires;
	for (auto &h : hazards)
	{
		if (h->damageType == dt)
		{
			fires.push_back(h);
		}
	}
	for (auto &f : fires)
	{
		f->grow(state);
		f->grow(state);
		f->grow(state);
	}
	// Update units (uses TB function as that's the only thing that needs update)
	for (auto &u : units)
	{
		u.second->updateTB(state);
	}
	// Every thing TB
	if (state.current_battle->mode == Battle::Mode::TurnBased)
	{
		// As in the original game (TACP.EXE 0xb6e50), a new battle starts every unit with a quarter
		// of its time units; each side gets its full time units when its own turn begins. Until
		// then, a unit can only react with that quarter, and its reaction value is a quarter.
		for (auto &u : units)
		{
			u.second->agent->modified_stats.time_units = u.second->initialTU / 4;
		}
		state.current_battle->beginTurn(state);
	}
	// Maybe this battle has no enemies
	checkMissionEnd(state, false);
}

void Battle::initMap()
{
	// If we were generating the map, then map parts are already initiated and we need to init the
	// rest
	if (!this->map)
	{
		this->map.reset(new TileMap(this->size, VELOCITY_SCALE_BATTLE,
		                            {VOXEL_X_BATTLE, VOXEL_Y_BATTLE, VOXEL_Z_BATTLE}, layerMap));
		for (auto &s : this->map_parts)
		{
			if (s->destroyed)
			{
				continue;
			}
			this->map->addObjectToMap(s);
			if (s->type->exit)
			{
				exits.insert(s->position);
			}
		}
		for (auto &h : this->hazards)
		{
			this->map->addObjectToMap(h);
		}
		for (auto &o : this->items)
		{
			this->map->addObjectToMap(o);
		}
	}
	for (auto &u : this->units)
	{
		if (u.second->destroyed || u.second->retreated)
		{
			continue;
		}
		this->map->addObjectToMap(u.second);
	}
	for (auto &p : this->projectiles)
	{
		this->map->addObjectToMap(p);
	}
	for (auto &d : this->doodads)
	{
		this->map->addObjectToMap(d);
	}
}

bool Battle::initialMapCheck(GameState &state, std::list<StateRef<Agent>> agents)
{
	initMap();

	// No checks for base defense
	if (mission_type == MissionType::BaseDefense)
	{
		return true;
	}

	// Mark as low-priority all the enemy spawn los blocks that are seen from any player spawn block
	for (auto &playerSpawn : losBlocks)
	{
		if (playerSpawn->spawn_type != SpawnType::Player || playerSpawn->spawn_priority == 0)
		{
			continue;
		}
		auto sPos = Vec3<float>((playerSpawn->start.x + playerSpawn->end.x) / 2.0f + 0.5f,
		                        (playerSpawn->start.y + playerSpawn->end.y) / 2.0f + 0.5f,
		                        playerSpawn->start.z + 0.5f);
		for (auto &enemySpawn : losBlocks)
		{
			if (enemySpawn->spawn_type != SpawnType::Enemy || enemySpawn->spawn_priority == 0 ||
			    enemySpawn->low_priority)
			{
				continue;
			}
			auto ePos = Vec3<float>((enemySpawn->start.x + enemySpawn->end.x) / 2.0f + 0.5f,
			                        (enemySpawn->start.y + enemySpawn->end.y) / 2.0f + 0.5f,
			                        enemySpawn->start.z + 0.5f);
			if (glm::length(ePos - sPos) > VIEW_DISTANCE ||
			    map->findCollision(sPos, ePos, {}, nullptr, true))
			{
				continue;
			}
			LogWarning("Los block center {0} visible from {1}", ePos, sPos);
			enemySpawn->low_priority = true;
		}
	}

	// Find out spawn point ratio for enemies
	int spawnPoints = 0;
	int spawnPointsRequired = 0;

	for (auto &enemySpawn : losBlocks)
	{
		if (enemySpawn->spawn_type != SpawnType::Enemy || enemySpawn->low_priority)
		{
			continue;
		}
		for (int x = enemySpawn->start.x; x < enemySpawn->end.x; x++)
		{
			for (int y = enemySpawn->start.y; y < enemySpawn->end.y; y++)
			{
				auto tile = map->getTile(x, y, enemySpawn->start.z);
				if (tile->getCanStand())
				{
					spawnPoints++;
				}
			}
		}
	}
	auto player = state.getPlayer();
	auto civilian = state.getCivilian();
	for (auto &a : agents)
	{
		if (a->owner != player && a->owner != civilian)
		{
			spawnPointsRequired += a->type->bodyType->large ? 4 : 1;
		}
	}

	return spawnPointsRequired == 0 || spawnPoints / spawnPointsRequired >= 4;
}

void linkUpList(std::list<BattleMapPart *> list)
{
	auto next = list.begin();
	auto prev = next++;
	auto cur = next++;

	// In case we are linking to map edge, first map part may be falling and must be linked
	if ((*prev)->willCollapse())
	{
		(*prev)->cancelCollapse();
		(*cur)->supportedParts.emplace_back((*prev)->position, (*prev)->type->type);
	}
	// Link middle
	while (next != list.end())
	{
		(*cur)->cancelCollapse();
		(*prev)->supportedParts.emplace_back((*cur)->position, (*cur)->type->type);
		(*next)->supportedParts.emplace_back((*cur)->position, (*cur)->type->type);

		prev++;
		cur++;
		next++;
	}
	// In case we are linking to map edge, last map part may be falling and must be linked
	if ((*cur)->willCollapse())
	{
		(*cur)->cancelCollapse();
		(*prev)->supportedParts.emplace_back((*cur)->position, (*cur)->type->type);
	}
}

// Remove all solid walls and ground that ended up inside large units
// For now, removes only ground
void Battle::initialMapPartRemoval(GameState &state)
{
	std::ignore = state;
	for (auto &u : units)
	{
		if (!u.second->isLarge())
			continue;
		for (int x = 0; x < 1; x++)
		{
			for (int y = 0; y < 1; y++)
			{
				auto t = map->getTile(u.second->position + Vec3<float>{-x, -y, 1.0f});
				if (t && t->solidGround)
				{
					std::list<sp<TileObjectBattleMapPart>> partsToKill;
					for (auto &o : t->ownedObjects)
					{
						if (o->getType() == TileObject::Type::Ground)
						{
							partsToKill.push_back(
							    std::static_pointer_cast<TileObjectBattleMapPart>(o));
						}
					}
					for (auto &p : partsToKill)
					{
						LogWarning("Removing MP {0} at {1} as it's blocking unit {2}",
						           p->getOwner()->type.id, p->getPosition(), u.first);
						auto mp = p->getOwner();
						mp->destroyed = true;
						mp->tileObject->removeFromMap();
						mp->tileObject.reset();
					}
				}
			}
		}
	}
}

void Battle::initialMapPartLinkUp()
{
	LogWarning("Begun initial map parts link up!");
	auto &mapref = *map;

	for (auto &s : this->map_parts)
	{
		if (!s->destroyed)
		{
			s->queueCollapse();
		}
	}

	for (int z = 0; z < mapref.size.z; z++)
	{
		for (auto &s : this->map_parts)
		{
			if ((int)s->position.z == z && !s->destroyed && s->findSupport())
			{
				s->cancelCollapse();
			}
		}
	}
	LogWarning("Begun map parts link up cycle!");
	bool foundSupport;
	// Establish support based on existing supported map parts
	do
	{
		foundSupport = false;
		for (auto &s : this->map_parts)
		{
			if (!s->willCollapse())
			{
				continue;
			}
			if (s->findSupport())
			{
				s->cancelCollapse();
				foundSupport = true;
			}
		}
	} while (foundSupport);

	// Report unlinked parts
	for (auto &mp : this->map_parts)
	{
		if (mp->willCollapse())
		{
			auto pos = mp->tileObject->getOwningTile()->position;
			LogWarning("MP {0} SBT {1} at {2} is UNLINKED", mp->type.id,
			           (int)mp->type->getVanillaSupportedById(), pos);
		}
	}

	LogWarning("Attempting link up of unlinked parts");
	// Try to link to objects of same type first, then to anything
	for (int iteration = 0; iteration <= 2; iteration++)
	{
		bool skipTypeCheck = iteration > 0;
		bool skipHardCheck = iteration > 1;
		do
		{
			foundSupport = false;
			for (auto &s : this->map_parts)
			{
				if (!s->willCollapse())
				{
					continue;
				}
				if (s->attachToSomething(!skipTypeCheck, !skipHardCheck))
				{
					s->cancelCollapse();
					foundSupport = true;
				}
			}
		} while (foundSupport);
	}

	// Report unlinked parts
	for (auto &mp : this->map_parts)
	{
		if (mp->willCollapse())
		{
			auto pos = mp->tileObject->getOwningTile()->position;
			LogWarning("MP {0} SBT {1} at {2} is going to fall", mp->type.id,
			           (int)mp->type->getVanillaSupportedById(), pos);
		}
	}

	mapref.updateAllBattlescapeInfo();
	LogWarning("Link up finished!");
}

enum class UnitSize
{
	Small,
	Large,
	Any
};
enum class UnitMovement
{
	Walking,
	Flying,
	Any
};

int Battle::getSpawnBlockSides(Vec3<int> start, Vec3<int> end, Vec3<int> mapSize, bool oneSquad)
{
	// The original's bounds are inclusive
	const int x0 = start.x, y0 = start.y, x1 = end.x - 1, y1 = end.y - 1;
	const bool clearOfWestEast = oneSquad || (x0 > 6 && x1 < mapSize.x - 6);
	const bool clearOfNorthSouth = oneSquad || (y0 > 6 && y1 < mapSize.y - 6);
	int sides = 0;
	if (y0 < 6 && clearOfWestEast)
	{
		sides |= 1;
	}
	if (x1 > mapSize.x - 6 && clearOfNorthSouth)
	{
		sides |= 2;
	}
	if (y1 > mapSize.y - 6 && clearOfWestEast)
	{
		sides |= 4;
	}
	if (x0 < 6 && clearOfNorthSouth)
	{
		sides |= 8;
	}
	return sides;
}

int Battle::pickSquadSide(int allowedSides, int &usedSides, int startSlot)
{
	for (int i = 0; i < 4; i++)
	{
		int side = SQUAD_SIDE_SLOTS[(startSlot + i) % 4];
		if ((allowedSides & side) && !(usedSides & side))
		{
			usedSides |= side;
			return side;
		}
	}
	return 0;
}

int Battle::handOverSquadSide(int &usedSides, int currentSide)
{
	int slot = -1;
	for (int i = 0; i < 4; i++)
	{
		if (SQUAD_SIDE_SLOTS[i] == currentSide)
		{
			slot = i;
		}
	}
	// The squad gives its own side up and takes the first free one after it
	usedSides &= ~currentSide;
	for (int i = 1; i <= 4; i++)
	{
		int j = (slot + i + 4) % 4;
		if (slot != -1 && j == slot)
		{
			break;
		}
		int side = SQUAD_SIDE_SLOTS[j];
		if (!(usedSides & side))
		{
			usedSides |= side;
			return side;
		}
	}
	return -1;
}

int Battle::originalDirection(int dx, int dy)
{
	if (dy < 2 * dx && dy + 2 * dx <= 0)
		return 0;
	if (2 * dx + dy > 0 && 2 * dy + dx <= 0)
		return 1;
	if (2 * dy + dx > 0 && 2 * dy - dx <= 0)
		return 2;
	if (2 * dy - dx > 0 && dy - 2 * dx <= 0)
		return 3;
	if (dy - 2 * dx > 0 && 2 * dx + dy >= 0)
		return 4;
	if (2 * dx + dy < 0 && 2 * dy + dx >= 0)
		return 5;
	if (2 * dy + dx < 0 && 2 * dy - dx >= 0)
		return 6;
	return 7;
}

void Battle::initialUnitSpawn(GameState &state)
{
	class SpawnBlock
	{
	  public:
		// true = walker, false = flyer
		std::map<bool, std::set<Vec3<int>>> positions;
		Vec3<int> start;
		Vec3<int> end;
		// Map edges the block is on, see getSpawnBlockSides
		int sides = 0;
		int sidesOneSquad = 0;
		// The line-of-sight block it is, with its neighbours, large and walker flags
		sp<BattleMapSector::LineOfSightBlock> los;
	};
	class SpawnKey
	{
	  public:
		SpawnType spawnType = SpawnType::Player;
		UnitSize unitSize = UnitSize::Small;
		UnitMovement unitMovement = UnitMovement::Walking;
		bool lowPriority = false;
		SpawnKey() = default;
		SpawnKey(SpawnType spawnType, UnitSize unitSize, UnitMovement unitMovement,
		         bool lowPriority)
		    : spawnType(spawnType), unitSize(unitSize), unitMovement(unitMovement),
		      lowPriority(lowPriority)
		{
		}
		bool operator<(const SpawnKey &other) const
		{
			return std::tie(spawnType, unitSize, unitMovement, lowPriority) <
			       std::tie(other.spawnType, other.unitSize, other.unitMovement, other.lowPriority);
		}
	};

	// Spawn maps for specific units of specific orgs
	std::map<SpawnKey, std::list<sp<SpawnBlock>>> spawnMaps;
	// Spawn maps for units of different type (spawn aliens in civ spots etc.)
	std::map<SpawnKey, std::list<sp<SpawnBlock>>> spawnInverse;
	// Other blocks that have 0 spawn priority, to be used when all others are exhausted
	std::list<sp<SpawnBlock>> spawnOther;
	// Spawn types belonging to organisations
	// (X-Com -> Player, Security/Alien -> Enemy, Civ -> Civ)
	std::map<StateRef<Organisation>, SpawnType> spawnTypeMap;

	// Fill organisation -> spawnType maps
	for (auto &o : participants)
	{
		SpawnType spawnType = SpawnType::Enemy;
		if (o == state.getPlayer())
		{
			spawnType = SpawnType::Player;
		}
		else if (o == state.getCivilian())
		{
			spawnType = SpawnType::Civilian;
		}
		spawnTypeMap[o] = spawnType;
	}

	// Fill spawn blocks
	std::vector<sp<SpawnBlock>> spawnBlocks;
	for (size_t i = 0; i < losBlocks.size(); i++)
	{
		auto sb = mksp<SpawnBlock>();
		auto &lb = losBlocks[i];
		// The original tries every level of the block (TACP.EXE 0xa3b60)
		for (int z = lb->start.z; z < lb->end.z; z++)
		{
			for (int x = lb->start.x; x < lb->end.x; x++)
			{
				for (int y = lb->start.y; y < lb->end.y; y++)
				{
					auto tile = map->getTile(x, y, z);
					if (tile->getPassable(false, 32))
					{
						sb->positions[false].emplace(x, y, z);
						if (tile->getCanStand())
						{
							sb->positions[true].emplace(x, y, z);
						}
					}
				}
			}
		}
		sb->start = lb->start;
		sb->end = lb->end;
		sb->sides = getSpawnBlockSides(lb->start, lb->end, size);
		sb->sidesOneSquad = getSpawnBlockSides(lb->start, lb->end, size, true);
		sb->los = lb;
		spawnBlocks.push_back(sb);

		if (lb->spawn_priority == 0)
		{
			spawnOther.push_back(sb);
			continue;
		}
		for (int j = 0; j < lb->spawn_priority; j++)
		{
			spawnMaps[{lb->spawn_type, lb->spawn_large_units ? UnitSize::Large : UnitSize::Small,
			           lb->spawn_walking_units ? UnitMovement::Walking : UnitMovement::Flying,
			           lb->low_priority}]
			    .push_back(sb);
			spawnMaps[{lb->spawn_type, lb->spawn_large_units ? UnitSize::Large : UnitSize::Small,
			           UnitMovement::Any, lb->low_priority}]
			    .push_back(sb);
			spawnMaps[{lb->spawn_type, UnitSize::Any,
			           lb->spawn_walking_units ? UnitMovement::Walking : UnitMovement::Flying,
			           lb->low_priority}]
			    .push_back(sb);
			spawnMaps[{lb->spawn_type, UnitSize::Any, UnitMovement::Any, lb->low_priority}]
			    .push_back(sb);

			if (lb->also_allow_civilians)
			{
				spawnMaps[{SpawnType::Civilian,
				           lb->spawn_large_units ? UnitSize::Large : UnitSize::Small,
				           lb->spawn_walking_units ? UnitMovement::Walking : UnitMovement::Flying,
				           lb->low_priority}]
				    .push_back(sb);
				spawnMaps[{SpawnType::Civilian,
				           lb->spawn_large_units ? UnitSize::Large : UnitSize::Small,
				           UnitMovement::Any, lb->low_priority}]
				    .push_back(sb);
				spawnMaps[{SpawnType::Civilian, UnitSize::Any,
				           lb->spawn_walking_units ? UnitMovement::Walking : UnitMovement::Flying,
				           lb->low_priority}]
				    .push_back(sb);
				spawnMaps[{SpawnType::Civilian, UnitSize::Any, UnitMovement::Any, lb->low_priority}]
				    .push_back(sb);
			}

			for (int k = 0; k < 3; k++)
			{
				auto st = (SpawnType)k;
				if (st == lb->spawn_type || (st == SpawnType::Civilian && lb->also_allow_civilians))
				{
					continue;
				}
				spawnInverse[{st, lb->spawn_large_units ? UnitSize::Large : UnitSize::Small,
				              lb->spawn_walking_units ? UnitMovement::Walking
				                                      : UnitMovement::Flying,
				              lb->low_priority}]
				    .push_back(sb);
				spawnInverse[{st, lb->spawn_large_units ? UnitSize::Large : UnitSize::Small,
				              UnitMovement::Any, lb->low_priority}]
				    .push_back(sb);
				spawnInverse[{st, UnitSize::Any,
				              lb->spawn_walking_units ? UnitMovement::Walking
				                                      : UnitMovement::Flying,
				              lb->low_priority}]
				    .push_back(sb);
				spawnInverse[{st, UnitSize::Any, UnitMovement::Any, lb->low_priority}].push_back(
				    sb);
			}
		}
	}

	// Spawn agents with spawn locations provided
	for (auto &u : units)
	{
		if (u.second->retreated || spawnLocations[u.second->agent->type].empty())
		{
			continue;
		}
		auto pos = pickRandom(state.rng, spawnLocations[u.second->agent->type]);
		spawnLocations[u.second->agent->type].remove(pos);
		if (u.second->isLarge())
		{
			pos.x = std::max(pos.x, 1);
			pos.y = std::max(pos.y, 1);
			pos.z = std::min(pos.z, map->size.z - 2);
		}
		auto tile = map->getTile(pos.x, pos.y, pos.z);
		u.second->position = tile->getRestingPosition(u.second->isLarge());
	}

	// Tiles units already stand on. A large unit covers the tile it stands on and the ones
	// before it on x and y, on its level and the one above.
	std::set<Vec3<int>> occupied;
	auto footprint = [](const sp<BattleUnit> &u, Vec3<int> pos)
	{
		std::vector<Vec3<int>> tiles;
		if (u->isLarge())
		{
			for (int dz = 0; dz <= 1; dz++)
				for (int dx = -1; dx <= 0; dx++)
					for (int dy = -1; dy <= 0; dy++)
						tiles.push_back(pos + Vec3<int>{dx, dy, dz});
		}
		else
		{
			tiles.push_back(pos);
		}
		return tiles;
	};
	for (auto &u : units)
	{
		if (u.second->position != Vec3<float>{-1.0, -1.0, -1.0})
		{
			for (auto &t : footprint(u.second, (Vec3<int>)u.second->position))
			{
				occupied.insert(t);
			}
		}
	}
	// As in the original game (TACP.EXE 0xa3b60, 0xa3a10): a tile the unit can stand on (or,
	// for a flyer, any open tile), off the map's outer ring and clear of other units
	// With anyTile only the map's ring and other units are checked (the Queenspawn, 0xa4e20)
	auto canStartAt = [&](const sp<BattleUnit> &u, Vec3<int> pos, bool anyTile)
	{
		const int lo = u->isLarge() ? 2 : 1;
		if (pos.x < lo || pos.y < lo || pos.x > size.x - 2 || pos.y > size.y - 2 || pos.z < 0 ||
		    pos.z >= size.z)
		{
			return false;
		}
		auto tile = map->getTile(pos);
		if (!anyTile &&
		    (!tile->getPassable(u->isLarge(), u->agent->type->bodyType->maxHeight) ||
		     (!u->canFly() && !tile->getCanStand(u->isLarge()))))
		{
			return false;
		}
		for (auto &t : footprint(u, pos))
		{
			if (occupied.find(t) != occupied.end())
			{
				return false;
			}
		}
		return true;
	};
	// As in the original game (TACP.EXE 0xa3b60): from a random tile of the block, scan every
	// level, column by column to the block's far corner, for the first tile the unit can start
	// on. Each tile that won't do counts as a failure; after 25 the unit doesn't fit the block,
	// and a scan that starts on exactly 24 starts from the block's corner.
	auto placeInBlock = [&](const sp<BattleUnit> &u, SpawnBlock &block, bool anyTile = false)
	{
		int fails = 0;
		while (fails < 25)
		{
			Vec3<int> from = block.start;
			if (fails != 24)
			{
				from.x += randBoundsInclusive(state.rng, 0, block.end.x - 1 - block.start.x);
				from.y += randBoundsInclusive(state.rng, 0, block.end.y - 1 - block.start.y);
			}
			for (int z = block.start.z; z < block.end.z; z++)
			{
				for (int x = from.x; x < block.end.x; x++)
				{
					for (int y = from.y; y < block.end.y; y++)
					{
						Vec3<int> pos = {x, y, z};
						if (!canStartAt(u, pos, anyTile))
						{
							fails++;
							continue;
						}
						u->position = map->getTile(pos)->getRestingPosition(u->isLarge());
						for (auto &t : footprint(u, pos))
						{
							occupied.insert(t);
							block.positions[false].erase(t);
							block.positions[true].erase(t);
						}
						return true;
					}
				}
			}
		}
		return false;
	};

	// As in the original game (TACP.EXE 0xa3fd0, 0xa51d0): the map sides are taken per
	// organisation, not per squad. X-COM is the only organisation that takes one, so all its squads
	// share a side, picked from a random slot, and with a single organisation the corner limit
	// doesn't apply. X-COM is placed first.
	const bool xcomTakesSide = mission_type != Battle::MissionType::BaseDefense && battle_map;
	int allowedSides = 0;
	int usedSides = 0;
	int xcomSide = 0;
	if (xcomTakesSide)
	{
		static const std::pair<MapDirection, int> SIDES[] = {{MapDirection::North, 1},
		                                                     {MapDirection::East, 2},
		                                                     {MapDirection::South, 4},
		                                                     {MapDirection::West, 8}};
		for (auto &s : SIDES)
		{
			auto it = battle_map->allow_entrance.find(s.first);
			if (it != battle_map->allow_entrance.end() && it->second)
			{
				allowedSides |= s.second;
			}
		}
		// Kept open if nothing else would be left, as on a map too small for its big sector
		if (allowedSides & ~closedEntranceSides)
		{
			allowedSides &= ~closedEntranceSides;
		}
		xcomSide = pickSquadSide(allowedSides, usedSides, randBoundsInclusive(state.rng, 0, 3));
	}
	// As in the original game (TACP.EXE 0xa4e20): in an alien Spawning Chamber the Queenspawn
	// starts only in the civilian blocks of priority 4, on any tile, and the Multiworm eggs only in
	// the civilian blocks of priority 1, whatever the blocks take and whoever is in them
	if (mission_location_building && mission_location_building->function &&
	    mission_location_building->function.id == "BUILDINGFUNCTION_SPAWNING_CHAMBER")
	{
		for (auto &p : units)
		{
			auto u = p.second;
			if (u->retreated || u->owner != state.getAliens() ||
			    u->position != Vec3<float>{-1.0, -1.0, -1.0})
			{
				continue;
			}
			const bool queen = u->agent->type.id == "AGENTTYPE_QUEENSPAWN";
			const bool egg = u->agent->type.id == "AGENTTYPE_MULTIWORM_EGG";
			if (!queen && !egg)
			{
				continue;
			}
			std::vector<sp<SpawnBlock>> chamberBlocks;
			for (auto &sb : spawnBlocks)
			{
				if (sb->los && sb->los->spawn_type == SpawnType::Civilian &&
				    sb->los->spawn_priority == (queen ? 4 : 1))
				{
					chamberBlocks.push_back(sb);
				}
			}
			while (!chamberBlocks.empty())
			{
				auto b = pickRandom(state.rng, chamberBlocks);
				if (placeInBlock(u, *b, queen))
				{
					break;
				}
				chamberBlocks.erase(std::find(chamberBlocks.begin(), chamberBlocks.end(), b));
			}
			if (u->position == Vec3<float>{-1.0, -1.0, -1.0})
			{
				// No room left for it: it doesn't go anywhere else
				u->retreated = true;
				u->removeFromSquad(*this);
				LogWarning("{} did not fit the Spawning Chamber", u->agent->type.id);
			}
		}
	}

	// The original places units in up to 4 passes (TACP.EXE 0xa43b0)
	int spawnPass = 0;
	// As in the original game (0xa51d0): a block for the other sides that reaches the entrance
	// levels must be more than 6 + max(6, half the map's smaller side) tiles from X-COM's edge.
	// From pass 2 the margin is dropped.
	auto clearOfXcomSide = [&](const SpawnBlock &b)
	{
		if (xcomSide <= 0 || !battle_map || spawnPass >= 2)
		{
			return true;
		}
		const int z0 = b.start.z, z1 = b.end.z - 1;
		if (z1 < battle_map->entrance_level_min || z0 > battle_map->entrance_level_max)
		{
			return true;
		}
		const int margin = 6 + std::max(6, std::min(size.x / 2, size.y / 2));
		const int x0 = b.start.x, y0 = b.start.y, x1 = b.end.x - 1, y1 = b.end.y - 1;
		switch (xcomSide)
		{
			case 1:
				return y0 > margin;
			case 2:
				return x1 < size.x - margin;
			case 4:
				return y1 < size.y - margin;
			case 8:
				return x0 > margin;
		}
		return true;
	};
	// Whether a placed unit stands in the block; with an organisation, only one of another
	// organisation counts
	auto unitInBlock = [&](const SpawnBlock &b, const StateRef<Organisation> *org)
	{
		for (auto &other : units)
		{
			auto &o = other.second;
			if (o->retreated || o->position.x < 0 || (org && o->owner == *org))
			{
				continue;
			}
			const Vec3<int> pos = (Vec3<int>)o->position;
			if (pos.x >= b.start.x && pos.x < b.end.x && pos.y >= b.start.y && pos.y < b.end.y &&
			    pos.z >= b.start.z && pos.z < b.end.z)
			{
				return true;
			}
		}
		return false;
	};
	// As in the original game (TACP.EXE 0xa50c0): no unit of another organisation stands in the
	// block
	auto noOtherOrganisationIn = [&](const SpawnBlock &b, StateRef<Organisation> org)
	{ return !unitInBlock(b, &org); };
	// As in the original game (0xa43b0, 0xa50c0): a squad's block holds no unit at all, and from
	// pass 3 no unit of another organisation
	auto blockOpen = [&](const SpawnBlock &b, StateRef<Organisation> org)
	{ return spawnPass >= 3 ? noOtherOrganisationIn(b, org) : !unitInBlock(b, nullptr); };
	std::vector<std::pair<const StateRef<Organisation>, BattleForces> *> forceOrder;
	for (auto &f : state.current_battle->forces)
	{
		if (f.first == state.getPlayer())
		{
			forceOrder.insert(forceOrder.begin(), &f);
		}
		else
		{
			forceOrder.push_back(&f);
		}
	}

	// As in the original game (TACP.EXE 0xa43b0): up to 4 passes while a unit is unplaced. Each
	// pass starts from the full block lists; in pass 0 the enemies' large units go first.
	const auto spawnMapsStart = spawnMaps;
	const auto spawnInverseStart = spawnInverse;
	const auto spawnOtherStart = spawnOther;
	auto anyUnplaced = [&]()
	{
		for (auto &u : units)
		{
			if (!u.second->retreated && u.second->position == Vec3<float>{-1.0, -1.0, -1.0})
			{
				return true;
			}
		}
		return false;
	};
	for (spawnPass = 0; spawnPass < 4 && anyUnplaced(); spawnPass++)
	{
	spawnMaps = spawnMapsStart;
	spawnInverse = spawnInverseStart;
	spawnOther = spawnOtherStart;
	std::vector<std::pair<std::pair<const StateRef<Organisation>, BattleForces> *, bool>> stages;
	if (spawnPass == 0)
	{
		for (auto fp : forceOrder)
		{
			auto st = spawnTypeMap.find(fp->first);
			if (st != spawnTypeMap.end() && st->second == SpawnType::Enemy)
			{
				stages.emplace_back(fp, true);
			}
		}
	}
	for (auto fp : forceOrder)
	{
		stages.emplace_back(fp, false);
	}
	// Actually spawn agents
	for (auto &stage : stages)
	{
		auto &f = *stage.first;
		const bool largeOnly = stage.second;
		// Note if we need to spawn non-combatants at civilian spots
		bool baseDefendingSide =
		    state.current_battle->mission_type == Battle::MissionType::BaseDefense &&
		    f.first == state.current_battle->currentPlayer;

		// All units to spawn, grouped by squads, squadless in the back
		std::list<std::list<sp<BattleUnit>>> unitGroupsToSpawn;
		// Add squadless
		unitGroupsToSpawn.emplace_back();
		for (auto &u : units)
		{
			if (u.second->owner == f.first && u.second->squadNumber == -1 &&
			    !u.second->retreated && (!largeOnly || u.second->isLarge()) &&
			    u.second->position == Vec3<float>{-1.0, -1.0, -1.0})
			{
				unitGroupsToSpawn.front().push_back(u.second);
			}
		}
		// Add squads
		for (auto &s : f.second.squads)
		{
			unitGroupsToSpawn.emplace_front();
			for (auto &u : s.units)
			{
				if (!u->retreated && (!largeOnly || u->isLarge()) &&
				    u->position == Vec3<float>{-1.0, -1.0, -1.0})
				{
					unitGroupsToSpawn.front().push_back(u);
				}
			}
		}
		const bool squadsTakeSides = f.first == state.getPlayer() && !baseDefendingSide && xcomTakesSide;

		// Go through groups and spawn
		for (auto &list : unitGroupsToSpawn)
		{
			auto &unitsToSpawn = list;
			int &squadSide = xcomSide;

			while (unitsToSpawn.size() > 0)
			{
				// Determine what kind of units we're trying to spawn
				bool needWalker = false;
				bool needLarge = false;
				bool requestCivilian = false;
				for (auto &u : unitsToSpawn)
				{
					if (u->isLarge())
					{
						needLarge = true;
					}
					if (!u->canFly())
					{
						needWalker = true;
					}
					if (baseDefendingSide && !u->agent->type->inventory)
					{
						requestCivilian = true;
					}
				}

				// Make a list of priorities, in which order will we try to find a block
				sp<SpawnBlock> block = nullptr;
				std::list<std::list<sp<SpawnBlock>> *> priorityList;
				auto spawnType = requestCivilian ? SpawnType::Civilian : spawnTypeMap[{f.first}];
				if (needWalker && needLarge)
				{
					priorityList.push_back(
					    &spawnMaps[{spawnType, UnitSize::Large, UnitMovement::Walking, false}]);
					priorityList.push_back(
					    &spawnMaps[{spawnType, UnitSize::Large, UnitMovement::Walking, true}]);
					priorityList.push_back(
					    &spawnInverse[{spawnType, UnitSize::Large, UnitMovement::Walking, false}]);
					priorityList.push_back(
					    &spawnInverse[{spawnType, UnitSize::Large, UnitMovement::Walking, true}]);

					priorityList.push_back(
					    &spawnMaps[{spawnType, UnitSize::Large, UnitMovement::Flying, false}]);
					priorityList.push_back(
					    &spawnMaps[{spawnType, UnitSize::Large, UnitMovement::Flying, true}]);
					priorityList.push_back(
					    &spawnInverse[{spawnType, UnitSize::Large, UnitMovement::Flying, false}]);
					priorityList.push_back(
					    &spawnInverse[{spawnType, UnitSize::Large, UnitMovement::Flying, true}]);

					priorityList.push_back(
					    &spawnMaps[{spawnType, UnitSize::Small, UnitMovement::Walking, false}]);
					priorityList.push_back(
					    &spawnMaps[{spawnType, UnitSize::Small, UnitMovement::Walking, true}]);
					priorityList.push_back(
					    &spawnInverse[{spawnType, UnitSize::Small, UnitMovement::Walking, false}]);
					priorityList.push_back(
					    &spawnInverse[{spawnType, UnitSize::Small, UnitMovement::Walking, true}]);

					priorityList.push_back(
					    &spawnMaps[{spawnType, UnitSize::Small, UnitMovement::Flying, false}]);
					priorityList.push_back(
					    &spawnMaps[{spawnType, UnitSize::Small, UnitMovement::Flying, true}]);
					priorityList.push_back(
					    &spawnInverse[{spawnType, UnitSize::Small, UnitMovement::Flying, false}]);
					priorityList.push_back(
					    &spawnInverse[{spawnType, UnitSize::Small, UnitMovement::Flying, true}]);
				}
				else if (needLarge)
				{
					priorityList.push_back(
					    &spawnMaps[{spawnType, UnitSize::Large, UnitMovement::Any, false}]);
					priorityList.push_back(
					    &spawnMaps[{spawnType, UnitSize::Large, UnitMovement::Any, true}]);
					priorityList.push_back(
					    &spawnInverse[{spawnType, UnitSize::Large, UnitMovement::Any, false}]);
					priorityList.push_back(
					    &spawnInverse[{spawnType, UnitSize::Large, UnitMovement::Any, true}]);

					priorityList.push_back(
					    &spawnMaps[{spawnType, UnitSize::Small, UnitMovement::Any, false}]);
					priorityList.push_back(
					    &spawnMaps[{spawnType, UnitSize::Small, UnitMovement::Any, true}]);
					priorityList.push_back(
					    &spawnInverse[{spawnType, UnitSize::Small, UnitMovement::Any, false}]);
					priorityList.push_back(
					    &spawnInverse[{spawnType, UnitSize::Small, UnitMovement::Any, true}]);
				}
				else if (needWalker)
				{
					priorityList.push_back(
					    &spawnMaps[{spawnType, UnitSize::Any, UnitMovement::Walking, false}]);
					priorityList.push_back(
					    &spawnMaps[{spawnType, UnitSize::Any, UnitMovement::Walking, true}]);
					priorityList.push_back(
					    &spawnInverse[{spawnType, UnitSize::Any, UnitMovement::Walking, false}]);
					priorityList.push_back(
					    &spawnInverse[{spawnType, UnitSize::Any, UnitMovement::Walking, true}]);

					priorityList.push_back(
					    &spawnMaps[{spawnType, UnitSize::Any, UnitMovement::Flying, false}]);
					priorityList.push_back(
					    &spawnMaps[{spawnType, UnitSize::Any, UnitMovement::Flying, true}]);
					priorityList.push_back(
					    &spawnInverse[{spawnType, UnitSize::Any, UnitMovement::Flying, false}]);
					priorityList.push_back(
					    &spawnInverse[{spawnType, UnitSize::Any, UnitMovement::Flying, true}]);
				}
				else
				{
					priorityList.push_back(
					    &spawnMaps[{spawnType, UnitSize::Any, UnitMovement::Any, false}]);
					priorityList.push_back(
					    &spawnMaps[{spawnType, UnitSize::Any, UnitMovement::Any, true}]);
					priorityList.push_back(
					    &spawnInverse[{spawnType, UnitSize::Any, UnitMovement::Any, false}]);
					priorityList.push_back(
					    &spawnInverse[{spawnType, UnitSize::Any, UnitMovement::Any, true}]);
				}
				priorityList.push_back(&spawnOther);

				// Select a block randomly, on the squad's own side if it has one
				auto blockOnSide = [&](int side) -> sp<SpawnBlock>
				{
					for (auto &l : priorityList)
					{
						std::vector<sp<SpawnBlock>> onSide;
						for (auto &candidate : *l)
						{
							if ((candidate->sidesOneSquad & side) &&
							    !candidate->positions[needWalker].empty() &&
							    blockOpen(*candidate, f.first))
							{
								onSide.push_back(candidate);
							}
						}
						if (!onSide.empty())
						{
							return pickRandom(state.rng, onSide);
						}
					}
					return nullptr;
				};
				if (squadsTakeSides && squadSide > 0)
				{
					block = blockOnSide(squadSide);
				}
				// As in the original game (TACP.EXE 0xa4666-0xa46fb, 0xa40b0): when X-COM's side has
				// no block a squad fits, or X-COM has no side, X-COM moves on to the next side after
				// it, allowed or not, until one has room
				if (!block && squadsTakeSides && squadSide != -1)
				{
					const int firstSide = squadSide;
					for (int tries = 0; tries < 4 && !block; tries++)
					{
						squadSide = handOverSquadSide(usedSides, squadSide);
						if (squadSide == -1 || squadSide == firstSide)
						{
							break;
						}
						block = blockOnSide(squadSide);
					}
				}
				if (!block && !squadsTakeSides)
				{
					for (auto &l : priorityList)
					{
						std::vector<sp<SpawnBlock>> clear;
						for (auto &candidate : *l)
						{
							if (clearOfXcomSide(*candidate) && blockOpen(*candidate, f.first))
							{
								clear.push_back(candidate);
							}
						}
						if (!clear.empty())
						{
							block = pickRandom(state.rng, clear);
							break;
						}
					}
				}
				if (!block)
				{
					for (auto &l : priorityList)
					{
						std::vector<sp<SpawnBlock>> open;
						for (auto &candidate : *l)
						{
							if (blockOpen(*candidate, f.first))
							{
								open.push_back(candidate);
							}
						}
						if (!open.empty())
						{
							block = pickRandom(state.rng, open);
							break;
						}
					}
				}

				// As in the original game (TACP.EXE 0xa43b0): with no block left, the units wait for
				// the next pass, and after the last pass they are left out
				if (!block)
				{
					break;
				}

				// Spawn units within a block
				int numSpawned = 0;
				while (!unitsToSpawn.empty())
				{
					auto u = unitsToSpawn.back();
					bool placed = placeInBlock(u, *block);
					// As in the original game (TACP.EXE 0xa4857): a squad member that doesn't fit
					// its leader's block tries the block's neighbours, and the first that takes it
					// becomes the squad's block
					if (!placed && numSpawned > 0 && block->los)
					{
						for (int n : block->los->neighbours)
						{
							if (n < 0 || n >= (int)spawnBlocks.size())
							{
								continue;
							}
							auto nb = spawnBlocks[n];
							if (!nb->los || nb->los->neighbours.empty() ||
							    (needLarge && !nb->los->spawn_large_units) ||
							    (needWalker && !nb->los->spawn_walking_units) ||
							    !noOtherOrganisationIn(*nb, f.first))
							{
								continue;
							}
							if (placeInBlock(u, *nb))
							{
								block = nb;
								placed = true;
								break;
							}
						}
					}
					if (!placed)
					{
						break;
					}
					unitsToSpawn.pop_back();
					numSpawned++;
					// FIXME: Consider prone units
					// This makes us spawn every civilian and loner individually
					// Except X-Com scientists
					if (!requestCivilian &&
					    (u->getAIType() == AIType::None || u->getAIType() == AIType::Loner ||
					     u->getAIType() == AIType::Civilian))
					{
						break;
					}
				}

				// If failed to spawn anything, then this block is no longer appropriate
				if (numSpawned == 0)
				{
					for (auto &l : spawnMaps)
					{
						while (true)
						{
							auto pos = std::find(l.second.begin(), l.second.end(), block);
							if (pos == l.second.end())
								break;
							l.second.erase(pos);
						}
					}
					for (auto &l : spawnInverse)
					{
						while (true)
						{
							auto pos = std::find(l.second.begin(), l.second.end(), block);
							if (pos == l.second.end())
								break;
							l.second.erase(pos);
						}
					}
					{
						while (true)
						{
							auto pos = std::find(spawnOther.begin(), spawnOther.end(), block);
							if (pos == spawnOther.end())
								break;
							spawnOther.erase(pos);
						}
					}
				} // finished erasing filled block
			}
		}
	}
	} // passes

	// As in the original game (TACP.EXE 0xa43b0): units still unplaced are left out of the battle,
	// and if none of the player's units fit, the battle ends
	int leftOut = 0;
	bool playerPlaced = false;
	for (auto &p : units)
	{
		auto u = p.second;
		if (u->retreated)
		{
			continue;
		}
		if (u->position == Vec3<float>{-1.0, -1.0, -1.0})
		{
			u->retreated = true;
			u->removeFromSquad(*this);
			leftOut++;
		}
		else if (u->owner == state.getPlayer())
		{
			playerPlaced = true;
		}
	}
	if (leftOut > 0)
	{
		LogWarning("{} units did not fit the map and were left out of the battle", leftOut);
	}

	// As in the original game (TACP.EXE 0xa4e70): X-COM's units face the map's centre, everyone
	// else faces away from it, in 8 directions
	// Also make sure they're facing in a valid direction
	// And stand in a valid pose
	static const Vec2<int> DIRECTIONS[8] = {{0, -1}, {1, -1}, {1, 0},  {1, 1},
	                                        {0, 1},  {-1, 1}, {-1, 0}, {-1, -1}};
	for (auto &p : units)
	{
		auto u = p.second;
		if (u->retreated)
		{
			continue;
		}
		const int dx = size.x / 2 - (int)u->position.x;
		const int dy = size.y / 2 - (int)u->position.y;
		u->facing = u->owner == state.getPlayer() ? DIRECTIONS[originalDirection(dx, dy)]
		                                          : DIRECTIONS[originalDirection(-dx, -dy)];
		// Facing
		if (!u->agent->isFacingAllowed(u->facing))
		{
			u->facing = pickRandom(state.rng, *u->agent->getAllowedFacings());
		}
		// Stance
		u->setBodyState(state, u->agent->type->bodyType->getFirstAllowedState());
		if (config().getBool("OpenApoc.NewFeature.RunAndKneel") && u->owner == state.getPlayer())
		{
			u->setKneelingMode(KneelingMode::Kneeling);
			u->setMovementMode(MovementMode::Running);
		}
		else
		{
			if (u->current_body_state == BodyState::Kneeling ||
			    u->current_body_state == BodyState::Prone)
			{
				u->setMovementMode(MovementMode::Prone);
			}
			else
			{
				u->setMovementMode(MovementMode::Walking);
			}
		}
		// Miscellaneous
		u->beginTurn(state);
		u->resetGoal();
	}
	if (!playerPlaced)
	{
		LogWarning("None of the player's units fit the map: the battle ends");
		checkMissionEnd(state, true, true);
	}
}

void Battle::setMode(Mode mode) { this->mode = mode; }

sp<Doodad> Battle::placeDoodad(StateRef<DoodadType> type, Vec3<float> position)
{
	auto doodad = mksp<Doodad>(position, type);
	if (map)
	{
		map->addObjectToMap(doodad);
	}
	this->doodads.push_back(doodad);
	return doodad;
}

sp<BattleUnit> Battle::spawnUnit(GameState &state, StateRef<Organisation> owner,
                                 StateRef<AgentType> agentType, Vec3<float> position,
                                 Vec2<int> facing, BodyState curState, BodyState tarState)
{
	auto agent = state.agent_generator.createAgent(state, owner, agentType);
	agent->city = state.current_city;
	auto unit = state.current_battle->placeUnit(state, agent, position);
	unit->falling = true;
	if (facing.x == 0 && facing.y == 0)
	{
		if (agentType->bodyType->allowed_facing.empty())
		{
			facing = {randBoundsInclusive(state.rng, 0, 1), randBoundsInclusive(state.rng, 0, 1)};
			if (facing.x == 0 && facing.y == 0)
			{
				facing.y = 1;
			}
		}
		else
		{
			facing =
			    pickRandom(state.rng, agentType->bodyType->allowed_facing.at(agent->appearance));
		}
	}
	unit->setFacing(state, facing);
	unit->setBodyState(state, curState);
	unit->setMission(state, BattleUnitMission::changeStance(*unit, tarState));
	unit->assignToSquad(*state.current_battle);
	unit->refreshUnitVisibilityAndVision(state);

	unit->strategyImages = state.battle_common_image_list->strategyImages;
	unit->burningDoodad = state.battle_common_image_list->burningDoodad;
	unit->genericHitSounds = state.battle_common_sample_list->genericHitSounds;
	unit->psiSuccessSounds = state.battle_common_sample_list->psiSuccessSounds;
	unit->psiFailSounds = state.battle_common_sample_list->psiFailSounds;

	return unit;
}

sp<BattleExplosion> Battle::addExplosion(GameState &state, Vec3<int> position,
                                         StateRef<DoodadType> doodadType,
                                         StateRef<DamageType> damageType, int power,
                                         int depletionRate, StateRef<Organisation> ownerOrg,
                                         StateRef<BattleUnit> ownerUnit, bool timedFuse)
{
	// As in the original game, blasts and fire are heard, and any other kind if it went off by a
	// timer: the rest go off without the delay it takes for the noise (TACP.EXE 0x58ac4, 0x58648)
	if (ownerUnit && (timedFuse || damageType.id == "DAMAGETYPE_EXPLOSIVE" ||
	                  damageType.id == "DAMAGETYPE_INCENDIARY"))
	{
		ownerUnit->makeBlastNoise(state, position, power, depletionRate);
	}
	// Doodad
	if (!doodadType)
	{
		doodadType = {&state, "DOODAD_30_EXPLODING_PAYLOAD"};
	}
	placeDoodad(doodadType, position);

	// Sound
	if (!damageType->explosionSounds.empty())
	{
		fw().soundBackend->playSample(pickRandom(state.rng, damageType->explosionSounds), position);
	}

	// Explosion
	auto explosion = mksp<BattleExplosion>(
	    position, damageType, power, depletionRate,
	    !config().getBool("OpenApoc.NewFeature.InstantExplosionDamage"), ownerOrg, ownerUnit);
	explosions.insert(explosion);
	return explosion;
}

sp<BattleUnit> Battle::placeUnit(GameState &state, StateRef<Agent> agent)
{
	auto unit = mksp<BattleUnit>();
	UString id = BattleUnit::generateObjectID(state);
	unit->id = id;
	unit->agent = agent;
	unit->strategyImages = state.battle_common_image_list->strategyImages;
	unit->genericHitSounds = state.battle_common_sample_list->genericHitSounds;
	unit->squadNumber = -1;
	unit->cloakTicksAccumulated = CLOAK_TICKS_REQUIRED_UNIT;
	unit->initCryTimer(state);
	unit->position = {-1.0, -1.0, -1.0};
	units[id] = unit;
	// Units the battle creates itself (everyone but X-COM's agents) are raised by the difficulty,
	// as in the original game (TACP.EXE 0x1fb07); natural armour gets +16% a level (0x1fef6),
	// kept as negative wear on the unit
	if (agent->owner != state.getPlayer())
	{
		agent->applyBattleDifficulty(state.difficulty);
		for (auto &entry : agent->type->armor)
		{
			unit->naturalArmorWear[entry.first] = -(entry.second * 16 * state.difficulty / 100);
		}
	}
	unit->init(state);
	return unit;
}

sp<BattleUnit> Battle::placeUnit(GameState &state, StateRef<Agent> agent, Vec3<float> position)
{
	auto u = placeUnit(state, agent);
	if (map && u->isLarge())
	{
		position.x = std::max(position.x, 1.0f);
		position.y = std::max(position.y, 1.0f);
		position.z = std::min(position.z, (float)map->size.z - 2.0f);
	}
	u->position = position;
	// A new unit is standing; one whose body can't stand (a Multiworm, say) takes a state its body
	// has before it goes on the map, where its sight is worked out from that state's eye height
	auto &body = *agent->type->bodyType;
	if (!body.allowed_body_states.count(u->current_body_state))
	{
		u->current_body_state = body.getFirstAllowedState();
		u->target_body_state = u->current_body_state;
	}
	if (map)
	{
		map->addObjectToMap(u);
	}
	return u;
}

sp<BattleDoor> Battle::addDoor(GameState &state)
{
	auto door = mksp<BattleDoor>();
	UString id = BattleDoor::generateObjectID(state);
	door->id = id;
	door->doorSound = state.battle_common_sample_list->door;
	doors[id] = door;
	return door;
}

sp<BattleItem> Battle::placeItem(GameState &state, sp<AEquipment> item, Vec3<float> position)
{
	auto bitem = mksp<BattleItem>();
	bitem->strategySprite = state.battle_common_image_list->strategyImages->at(480);
	bitem->item = item;
	item->ownerItem = bitem;
	if (item->ownerUnit)
	{
		bitem->owner = item->ownerUnit->owner;
	}
	else if (item->ownerAgent)
	{
		bitem->owner = item->ownerAgent->owner;
	}
	else
	{
		bitem->owner = item->ownerOrganisation;
	}
	bitem->position = position;
	if (map)
	{
		map->addObjectToMap(bitem);
	}
	items.push_back(bitem);
	return bitem;
}

sp<BattleHazard> Battle::placeHazard(GameState &state, StateRef<Organisation> owner,
                                     StateRef<BattleUnit> unit, StateRef<DamageType> type,
                                     Vec3<int> position, int ttl, int power,
                                     int initialAgeTTLDivizor, bool delayVisibility)
{
	bool fire = type->hazardType->fire;
	auto hazard = mksp<BattleHazard>(state, type, delayVisibility);
	hazard->ownerOrganisation = owner;
	hazard->ownerUnit = unit;
	hazard->position = position;
	hazard->position += Vec3<float>{0.5f, 0.5f, 0.5f};
	if (fire)
	{
		// lifetime means nothing for fire
		hazard->lifetime = 0;
		// age means how "powerful" the fire is, where 10 is most powerful and 110 is almost dead
		hazard->age = 100 - ttl * 6;
		// Fire is growing, when fading this will be negative
		hazard->power = randBoundsInclusive(state.rng, 1, 2);
	}
	else
	{
		hazard->lifetime = ttl;
		hazard->age = hazard->lifetime * (initialAgeTTLDivizor - 1) / initialAgeTTLDivizor;
		hazard->power = power;
	}
	// Remove existing hazard, ensure possible to do this, place this
	if (map)
	{
		auto tile = map->getTile(position);
		if (!tile)
		{
			return nullptr;
		}
		// Cannot add non-fire hazard if tile is blocked or fire hazard if nothing is there to burn
		// at
		if ((!fire && tile->height * 40.0f > 38.0f) || (fire && tile->height * 40.0f < 1.0f))
		{
			return nullptr;
		}
		// Clear existing hazards
		sp<BattleHazard> existingHazard;
		for (auto &obj : tile->ownedObjects)
		{
			if (obj->getType() == TileObject::Type::Hazard)
			{
				existingHazard = std::static_pointer_cast<TileObjectBattleHazard>(obj)->getHazard();
			}
		}
		if (existingHazard)
		{
			// Fire cannot spread into another fire
			if (fire && existingHazard->hazardType->fire)
			{
				return nullptr;
			}
			else
			{
				// Nothing can spread into a fire that's eating up a feature
				if (existingHazard->hazardType->fire)
				{
					LogWarning(
					    "Ensure we are not putting out a fire that is attached to a feature!");
				}
				existingHazard->dieAndRemove(state, false);
			}
		}
		map->addObjectToMap(hazard);
		hazard->updateTileVisionBlock(state);
	}
	// Insert new hazard
	hazards.insert(hazard);
	return hazard;
}

sp<BattleScanner> Battle::addScanner(GameState &state, AEquipment &item)
{
	auto scanner = mksp<BattleScanner>();
	UString id = BattleScanner::generateObjectID(state);
	item.battleScanner = {&state, id};
	scanner->holder = item.ownerAgent->unit;
	scanner->lastPosition = scanner->holder->position;
	scanners[id] = scanner;
	return scanner;
}

void Battle::removeScanner(GameState &state, AEquipment &item)
{
	state.current_battle->scanners.erase(item.battleScanner.id);
	item.battleScanner.clear();
}

void Battle::updateProjectiles(GameState &state, unsigned int ticks)
{
	for (auto it = this->projectiles.begin(); it != this->projectiles.end();)
	{
		auto p = *it++;
		p->update(state, ticks);
	}
	// Since projectiles can kill projectiles just kill everyone in the end
	std::set<std::tuple<sp<Projectile>, bool, bool>> deadProjectiles;
	for (auto &p : projectiles)
	{
		notifyAction(p->position);
		auto c = p->checkProjectileCollision(*map);
		if (c)
		{
			// Alert intended unit that he's on fire
			auto unit = c.projectile->trackedUnit;
			if (unit)
			{
				unit->notifyUnderFire(state, c.projectile->firerPosition,
				                      c.projectile->firerUnit->owner == unit->owner ||
				                          visibleUnits[unit->owner].find(c.projectile->firerUnit) !=
				                              visibleUnits[unit->owner].end());
			}
			// Handle collision
			bool playSound = true;
			bool displayDoodad = true;
			if (c.projectile->damageType->explosive)
			{
				displayDoodad = false;
				// As in the original game (TACP.EXE 0x5d890, 0x5db0f): an explosive round that
				// hits a unit deals it a direct hit as well, and the blast goes off where the unit
				// stands
				if (c.obj->getType() == TileObject::Type::Unit)
				{
					auto unit = std::static_pointer_cast<TileObjectBattleUnit>(c.obj)->getUnit();
					unit->handleCollision(state, c);
					c.projectile->position = unit->position;
				}
			}
			else
			{
				switch (c.obj->getType())
				{
					case TileObject::Type::Unit:
					{
						auto unit =
						    std::static_pointer_cast<TileObjectBattleUnit>(c.obj)->getUnit();
						displayDoodad = !unit->handleCollision(state, c);
						playSound = false;
						break;
					}
					case TileObject::Type::Ground:
					case TileObject::Type::LeftWall:
					case TileObject::Type::RightWall:
					case TileObject::Type::Feature:
					{
						auto mapPartTile = std::static_pointer_cast<TileObjectBattleMapPart>(c.obj);
						displayDoodad = !mapPartTile->getOwner()->handleCollision(state, c);
						playSound = displayDoodad;
						break;
					}
					default:
						LogError("Collision with non-collidable object");
				}
			}
			deadProjectiles.emplace(c.projectile->shared_from_this(), displayDoodad, playSound);
		}
	}
	// Kill projectiles that collided
	for (auto &p : deadProjectiles)
	{
		std::get<0>(p)->die(state, std::get<1>(p), std::get<2>(p));
	}
}

void Battle::updateVision(GameState &state)
{
	std::set<sp<BattleUnit>> unitsToUpdate;
	for (auto &entry : units)
	{
		auto unit = entry.second;
		if (!unit->isConscious())
		{
			continue;
		}
		for (auto &pos : tilesChangedForVision)
		{
			auto vec = pos - (Vec3<int>)unit->position;
			// Quick check it's to the right side of us and in range
			// FIXME: Should we check more thoroughly to save CPU time (probably)?
			if ((vec.x > 0 && unit->facing.x < 0) || (vec.y > 0 && unit->facing.y < 0) ||
			    (vec.x < 0 && unit->facing.x > 0) || (vec.y < 0 && unit->facing.y > 0) ||
			    (vec.x * vec.x + vec.y * vec.y + vec.z * vec.z > 400))
			{
				continue;
			}
			unitsToUpdate.insert(unit);
			break;
		}
	}
	for (auto &unit : unitsToUpdate)
	{
		unit->refreshUnitVision(state);
	}
	tilesChangedForVision.clear();
}

bool findLosBlockCenter(TileMap &map, BattleUnitType type,
                        const BattleMapSector::LineOfSightBlock &lb, Vec3<int> center,
                        Vec3<int> &closestValidPos)
{
	bool large = type == BattleUnitType::LargeFlyer || type == BattleUnitType::LargeWalker;
	bool flying = type == BattleUnitType::LargeFlyer || type == BattleUnitType::SmallFlyer;
	int height = large ? 70 : 32;
	int dist = -1;
	bool somethingHappened;
	do
	{
		dist++;
		somethingHappened = false;
		for (int dx = -dist; dx <= dist; dx++)
		{
			int x = center.x + dx;
			if (x < lb.start.x || x >= lb.end.x)
			{
				continue;
			}
			for (int dy = -dist; dy <= dist; dy++)
			{
				int y = center.y + dy;
				if (y < lb.start.y || y >= lb.end.y)
				{
					continue;
				}
				for (int dz = -dist; dz <= dist; dz++)
				{
					int z = center.z + dz;
					if (z < lb.start.z || z >= lb.end.z)
					{
						continue;
					}
					// At least one coord must be at the edge so that we don't re-check already
					// checked points
					if (std::abs(dx) != dist && std::abs(dy) != dist && std::abs(dz) != dist)
					{
						continue;
					}
					somethingHappened = true;

					auto t = map.getTile(x, y, z);
					if (t->getPassable(large, height) && (flying || t->getCanStand(large)))
					{
						closestValidPos = {x, y, z};
						return true;
					}
				}
			}
		}
	} while (somethingHappened);

	return false;
}

void Battle::updatePathfinding(GameState &, unsigned int ticks)
{
	// Throttling updates so that big explosions won't lag
	static const int LIMIT_PER_TICK = 10;

	// How much attempts are given to the pathfinding until giving up and concluding that
	// there is no path between two sectors. This is a multiplier for "distance", which is
	// a minimum number of iterations required to pathfind between two locations
	static const int PATH_ITERATION_LIMIT_MULTIPLIER = 2;

	// How much can resulting path differ from optimal path
	static const int PATH_COST_LIMIT_MULTIPLIER = 2;

	if (std::find(blockNeedsUpdate.begin(), blockNeedsUpdate.end(), true) ==
	        blockNeedsUpdate.end() &&
	    std::find(linkNeedsUpdate.begin(), linkNeedsUpdate.end(), true) == linkNeedsUpdate.end())
	{
		return;
	}

	int lbCount = losBlocks.size();
	auto &mapRef = *map;

	// Fill up map of helpers
	// It would be appropriate to use a std::map here, alas, it doesn't work when there's
	// no default constructor available, so I have to use this kludge
	std::vector<BattleUnitTileHelper> helperMap = {BattleUnitTileHelper(mapRef, (BattleUnitType)0),
	                                               BattleUnitTileHelper(mapRef, (BattleUnitType)1),
	                                               BattleUnitTileHelper(mapRef, (BattleUnitType)2),
	                                               BattleUnitTileHelper(mapRef, (BattleUnitType)3)};

	// First update all center positions
	for (int i = 0; i < lbCount; i++)
	{
		if (!blockNeedsUpdate[i])
		{
			continue;
		}
		blockNeedsUpdate[i] = false;

		// Mark all paths including this block as needing an update
		for (int j = 0; j < lbCount; j++)
		{
			if (linkAvailable[i + lbCount * j])
			{
				linkNeedsUpdate[std::min(i, j) + std::max(i, j) * lbCount] = true;
			}
		}

		// Find closest to center valid position for every kind of unit
		auto &lb = *losBlocks[i];
		auto center = (lb.start + lb.end) / 2;
		for (auto &type : BattleUnitTypeList)
		{
			blockAvailable[type][i] =
			    findLosBlockCenter(mapRef, type, lb, center, blockCenterPos[type][i]);
		}
	}

	int updatesRemaining = ticks > 0 ? LIMIT_PER_TICK * ticks : -1;

	// Now update all paths
	for (int i = 0; i < lbCount - 1; i++)
	{
		for (int j = i + 1; j < lbCount; j++)
		{
			if (!linkNeedsUpdate[i + j * lbCount])
			{
				continue;
			}
			if (updatesRemaining > 0)
			{
				updatesRemaining--;
				if (updatesRemaining == 0)
				{
					return;
				}
			}
			linkNeedsUpdate[i + j * lbCount] = false;

			// Update link for every kind of unit
			for (auto &type : BattleUnitTypeList)
			{
				// Do not try if one of blocks is unavailable
				if (!blockAvailable[type][i] || !blockAvailable[type][j])
				{
					linkCost[type][i + j * lbCount] = -1;
					linkCost[type][j + i * lbCount] = -1;
					continue;
				}

				// See if path from one center to another center is possible
				// within reasonable number of attempts
				int dX = std::abs(blockCenterPos[type][i].x - blockCenterPos[type][j].x);
				int dY = std::abs(blockCenterPos[type][i].y - blockCenterPos[type][j].y);
				int dZ = std::abs(blockCenterPos[type][i].z - blockCenterPos[type][j].z);
				int distance = (dX + dY + dZ + std::max(dX, std::max(dY, dZ))) / 2;

				float cost = 0.0f;

				auto path = mapRef.findShortestPath(
				    blockCenterPos[type][i], blockCenterPos[type][j],
				    distance * PATH_ITERATION_LIMIT_MULTIPLIER, helperMap[(int)type], false, true,
				    true, true, &cost, distance * 4 * PATH_COST_LIMIT_MULTIPLIER);

				if (path.empty() || (*path.rbegin()) != blockCenterPos[type][j])
				{
					linkCost[type][i + j * lbCount] = -1;
					linkCost[type][j + i * lbCount] = -1;
				}
				else
				{
					linkCost[type][i + j * lbCount] = (int)cost;
					linkCost[type][j + i * lbCount] = (int)cost;
				}
			}
		}
	}
}

void Battle::update(GameState &state, unsigned int ticks)
{

	if (missionEndTimer > 0)
	{
		updateMissionEnd(state, ticks);
		ticksWithoutAction = 0;
		for (auto &p : participants)
		{
			ticksWithoutSeenAction[p] = 0;
		}
	}
	switch (mode)
	{
		case Mode::TurnBased:
		{
			updateTB(state, ticks);
			break;
		}
		case Mode::RealTime:
		{
			updateRT(state, ticks);
			break;
		}
	}
	updateProjectiles(state, ticks);
	for (auto &o : this->doors)
	{
		o.second->update(state, ticks);
	}
	for (auto it = this->doodads.begin(); it != this->doodads.end();)
	{
		auto d = *it++;
		d->update(state, ticks);
	}
	for (auto it = this->hazards.begin(); it != this->hazards.end();)
	{
		if ((*it)->update(state, ticks))
			it = hazards.erase(it);
		else
			++it;
	}
	for (auto it = this->explosions.begin(); it != this->explosions.end();)
	{
		auto d = *it++;
		d->update(state, ticks);
	}
	if (activeMapPartsOf != map_parts.size() ||
	    activeMapPartsChange != BattleMapPart::changes)
	{
		activeMapPartsOf = map_parts.size();
		activeMapPartsChange = BattleMapPart::changes;
		activeMapParts.clear();
		for (auto &o : this->map_parts)
		{
			if (o->needsUpdate())
			{
				activeMapParts.push_back(o);
			}
		}
	}
	for (auto &o : activeMapParts)
	{
		o->update(state, ticks);
	}
	for (auto it = this->items.begin(); it != this->items.end();)
	{
		auto p = *it++;
		p->update(state, ticks);
	}
	for (auto &o : this->scanners)
	{
		o.second->update(state, ticks);
	}
	for (auto &o : this->units)
	{
		o.second->update(state, ticks);
	}
	{
		auto result = aiBlock.think(state);
		for (auto &entry : result)
		{
			BattleUnit::executeGroupAIDecision(state, entry.second, entry.first);
		}
	}
	psiAI.update(state);

	// Now after we called update() for everything, we update what needs to be updated last

	// Update unit vision for units that see changes in terrain or hazards
	updateVision(state);
	updateSightings(state);
	updatePathfinding(state, ticks);
}

bool Battle::isSeenBySide(StateRef<Organisation> side, StateRef<BattleUnit> unit) const
{
	for (auto &u : units)
	{
		if (u.second->owner == side && u.second->visibleUnits.count(unit) > 0)
		{
			return true;
		}
	}
	return false;
}

void Battle::updateSightings(GameState &state)
{
	const auto now = state.gameTime.getTicks();
	if (!fadingSightingsFound)
	{
		fadingSightingsFound = true;
		for (auto &side : visibleUnits)
		{
			for (auto &unit : side.second)
			{
				if (!isSeenBySide(side.first, unit))
				{
					fadingSightings[side.first].emplace(unit, now + TICKS_PER_SECOND);
				}
			}
		}
	}
	for (auto &side : fadingSightings)
	{
		for (auto it = side.second.begin(); it != side.second.end();)
		{
			const auto unit = it->first;
			// TACP.EXE 0x72277: in a turn of X-Com's the sightings of all others don't run out, and
			// in one of the aliens' those of X-Com's units don't
			const bool held =
			    mode == Mode::TurnBased &&
			    ((currentActiveOrganisation == state.getPlayer() &&
			      unit->owner != state.getPlayer()) ||
			     (currentActiveOrganisation == state.getAliens() &&
			      unit->owner == state.getPlayer()));
			if (now < it->second || held)
			{
				++it;
				continue;
			}
			if (!isSeenBySide(side.first, unit))
			{
				visibleUnits[side.first].erase(unit);
				visibleEnemies[side.first].erase(unit);
				lastVisibleTime[side.first][unit] = now;
			}
			it = side.second.erase(it);
		}
	}
}

void Battle::noteEnemy(GameState &state, StateRef<Organisation> side, const BattleUnit &enemy,
                       int speed, bool seen)
{
	noteEnemyAt(state, side, enemy, enemy.position, speed, seen, 0);
}

void Battle::noteEnemyAt(GameState &state, StateRef<Organisation> side, const BattleUnit &enemy,
                         Vec3<int> tile, int speed, bool seen, int age)
{
	if (side == enemy.owner ||
	    side->isRelatedTo(enemy.owner) != Organisation::Relation::Hostile ||
	    enemy.owner == state.getCivilian())
	{
		return;
	}
	const uint64_t now = state.gameTime.getTicks();
	knownEnemies[side][{&state, enemy.id}] = {now - std::min<uint64_t>(now, age * TICKS_MULTIPLIER),
	                                          getLosBlockID(tile.x, tile.y, tile.z), speed,
	                                          seen && enemy.canFly()};
}

bool Battle::isBlockInEarshot(int from, int to) const
{
	return from == to || linkAvailable[from + to * losBlocks.size()];
}

void Battle::updateKnownEnemies(GameState &state, StateRef<Organisation> side)
{
	const auto now = state.gameTime.getTicks();
	for (auto &enemy : visibleEnemies[side])
	{
		if (enemy->tileObject && enemy->isConscious())
		{
			noteEnemy(state, side, *enemy, enemy->getVanillaSpeed(), true);
		}
	}
	auto &known = knownEnemies[side];
	for (auto it = known.begin(); it != known.end();)
	{
		if (!remembersEnemy((int64_t)(now - it->second.ticks) / TICKS_MULTIPLIER,
		                    it->second.speed))
		{
			it = known.erase(it);
		}
		else
		{
			++it;
		}
	}
}

BlockLinks Battle::getBlockLinks(BattleUnitType type) const
{
	const size_t count = losBlocks.size();
	BlockLinks links(count);
	auto &costs = linkCost.at(type);
	auto &walking = linkCost.at(BattleUnitType::SmallWalker);
	auto &flying = linkCost.at(BattleUnitType::SmallFlyer);
	for (size_t i = 0; i < count; i++)
	{
		for (size_t j = 0; j < count; j++)
		{
			const size_t link = i + j * count;
			// The original has a link where some unit can go, and gives it cost 0 for the kind that
			// can't
			if (i == j || !linkAvailable[link] || (walking[link] < 0 && flying[link] < 0))
			{
				continue;
			}
			// Its costs are twice OpenApoc's, and at least what the distance takes (0xb5a06)
			const int cost = costs[link] < 0
			                     ? 0
			                     : std::max(2 * costs[link],
			                                4 * blockDistance(losBlocks[i]->centre,
			                                                  losBlocks[j]->centre));
			links[i].push_back({(int)j, cost});
		}
	}
	return links;
}

std::vector<Vec3<int>> Battle::getBlockCentres() const
{
	std::vector<Vec3<int>> centres;
	for (auto &block : losBlocks)
	{
		centres.push_back(block->centre);
	}
	return centres;
}

const std::vector<int> &Battle::getDanger(GameState &state, StateRef<Organisation> side)
{
	const auto now = state.gameTime.getTicks();
	auto &map = dangerMaps[side];
	// The original goes on to the next unit each tick, so a side's map comes round about this often
	if (!map.second.empty() && now >= map.first && now < map.first + TICKS_PER_SECOND)
	{
		return map.second;
	}
	updateKnownEnemies(state, side);
	map.first = now;
	map.second.assign(losBlocks.size(), 0);
	const auto walking = getBlockLinks(BattleUnitType::SmallWalker);
	const auto flying = getBlockLinks(BattleUnitType::SmallFlyer);
	auto seesBlock = [this](int from, int to)
	{
		auto &a = *losBlocks[from];
		auto &b = *losBlocks[to];
		const Vec3<int> last{1, 1, 1};
		const Vec3<float> middle{0.5f, 0.5f, 0.5f};
		return blocksLineUp(a.start, a.end - last, a.centre, b.start, b.end - last, b.centre) &&
		       this->map->hasTileLine(Vec3<float>(a.centre) + middle,
		                              Vec3<float>(b.centre) + middle);
	};
	// Where a unit is now, even if the side only remembers it: the original does the same
	auto blockOf = [this](const BattleUnit &u)
	{
		const Vec3<int> tile = u.position;
		return getLosBlockID(tile.x, tile.y, tile.z);
	};
	for (auto &known : knownEnemies[side])
	{
		auto &enemy = *known.first;
		if (enemy.tileObject && !enemy.isDead() && !enemy.retreated)
		{
			spreadDanger(map.second, known.second.flies ? flying : walking, blockOf(enemy),
			             dangerReach((int64_t)(now - known.second.ticks) / TICKS_MULTIPLIER,
			                         known.second.speed),
			             ENEMY_DANGER, seesBlock);
		}
	}
	for (auto &entry : units)
	{
		auto &u = *entry.second;
		if (u.owner == side && u.tileObject && u.isConscious() && !u.retreated &&
		    UnitAIPsi::heldWeapons(u) > 0)
		{
			spreadDanger(map.second, walking, blockOf(u), 0, FRIEND_DANGER, seesBlock);
		}
	}
	return map.second;
}

int Battle::getSafestBlock(GameState &state, const BattleUnit &unit)
{
	// TACP.EXE 0x986b2: any of the blocks with the least danger, the safe ones all alike. Up to 20
	// tries at one there is a way to
	const auto &danger = getDanger(state, unit.owner);
	const auto links = getBlockLinks(unit.getType());
	const auto centres = getBlockCentres();
	const auto &available = blockAvailable.at(unit.getType());
	const Vec3<int> tile = unit.position;
	const int from = getLosBlockID(tile.x, tile.y, tile.z);
	std::vector<int> left;
	for (size_t i = 0; i < losBlocks.size(); i++)
	{
		if (available[i])
		{
			left.push_back((int)i);
		}
	}
	for (int attempt = 0; attempt < 20 && !left.empty(); attempt++)
	{
		int least = INT_MAX;
		std::vector<size_t> best;
		for (size_t i = 0; i < left.size(); i++)
		{
			const int here = std::max(0, danger[left[i]]);
			if (here < least)
			{
				least = here;
				best.clear();
			}
			if (here == least)
			{
				best.push_back(i);
			}
		}
		const size_t pick = pickRandom(state.rng, best);
		const int block = left[pick];
		bool arrives = false;
		if (block != from)
		{
			findSafeBlockRoute(links, centres, danger, from, block, arrives);
		}
		if (arrives)
		{
			return block;
		}
		left.erase(left.begin() + pick);
	}
	return -1;
}

std::list<Vec3<int>> Battle::findSafePath(GameState &state, BattleUnit &unit, Vec3<int> origin,
                                          Vec3<int> target, bool approachOnly,
                                          bool ignoreStaticUnits, bool ignoreMovingUnits)
{
	const auto &danger = getDanger(state, unit.owner);
	const int from = getLosBlockID(origin.x, origin.y, origin.z);
	const int to = getLosBlockID(target.x, target.y, target.z);
	if (from == to ||
	    std::none_of(danger.begin(), danger.end(), [](int d) { return d >= 8; }))
	{
		return {};
	}
	bool arrives = false;
	auto route = findSafeBlockRoute(getBlockLinks(unit.getType()), getBlockCentres(), danger, from,
	                                to, arrives);
	if (!arrives || route.size() < 2)
	{
		return {};
	}
	// The last leg goes to the target itself
	route.pop_back();
	const BattleUnitTileHelper helper{*map, unit};
	std::list<Vec3<int>> path = {origin};
	auto limit = [&](Vec3<int> goal)
	{ return (unsigned)(helper.getDistance(path.back(), goal) * 2.0f) + 200; };
	auto addLeg = [&](std::list<Vec3<int>> leg)
	{
		if (!leg.empty() && leg.front() == path.back())
		{
			leg.pop_front();
		}
		path.splice(path.end(), leg);
	};
	for (const int id : route)
	{
		auto &block = *losBlocks[id];
		addLeg(map->findShortestPath(path.back(), block.start, block.end, limit(block.centre),
		                             helper, false, ignoreStaticUnits, ignoreMovingUnits));
		const auto at = path.back();
		if (getLosBlockID(at.x, at.y, at.z) != id)
		{
			return {};
		}
	}
	const auto before = path.back();
	addLeg(map->findShortestPath(before, target, limit(target), helper, approachOnly,
	                             ignoreStaticUnits, ignoreMovingUnits));
	const auto gap = path.back() - target;
	if (std::max({std::abs(gap.x), std::abs(gap.y), std::abs(gap.z)}) > (approachOnly ? 1 : 0))
	{
		return {};
	}
	return path;
}

int Battle::getKnownEnemyBlock(GameState &state, const BattleUnit &unit)
{
	updateKnownEnemies(state, unit.owner);
	auto &known = knownEnemies[unit.owner];
	const Vec3<int> tile = unit.position;
	const int ownBlock = getLosBlockID(tile.x, tile.y, tile.z);
	const auto &centers = blockCenterPos.at(unit.getType());
	int nearest = -1;
	float nearestDistance = 0.0f;
	for (auto &entry : known)
	{
		const int block = entry.second.block;
		const float distance = glm::distance(Vec3<float>(centers[block]), unit.position);
		if (block != ownBlock && (nearest == -1 || distance < nearestDistance))
		{
			nearest = block;
			nearestDistance = distance;
		}
	}
	return nearest;
}

bool Battle::isQuiet() const
{
	// TACP.EXE 0xbcc40: a turn is over when no projectile, explosion or thrown item is left and no
	// unit is busy
	if (!projectiles.empty() || !explosions.empty())
	{
		return false;
	}
	for (auto &i : items)
	{
		if (i->falling)
		{
			return false;
		}
	}
	for (auto &entry : units)
	{
		auto &u = *entry.second;
		if (u.retreated || u.isDead())
		{
			continue;
		}
		if (u.falling || u.current_body_state != u.target_body_state)
		{
			return false;
		}
		if (!u.isConscious())
		{
			continue;
		}
		if (u.isAttacking() || u.isThrowing() || u.psiStatus != PsiStatus::NotEngaged ||
		    u.facing != u.goalFacing || u.firing_animation_ticks_remaining > 0 ||
		    (!u.missions.empty() &&
		     u.missions.front()->type == BattleUnitMission::Type::Snooze &&
		     u.missions.front()->timeToSnooze > 0))
		{
			return false;
		}
	}
	return true;
}

bool Battle::isActionOver() const
{
	if (ticksWithoutAction >= TICKS_END_TURN)
	{
		return true;
	}
	const bool playersOwn = currentActiveOrganisation == currentPlayer && interruptUnits.empty();
	const unsigned quietTicks = playersOwn ? TICKS_END_TURN_QUIET_PLAYER : TICKS_END_TURN_QUIET;
	if (ticksWithoutAction < quietTicks)
	{
		return false;
	}
	// Panicking units take their time between actions
	for (auto &u : interruptUnits)
	{
		if (u.first->moraleState != MoraleState::Normal)
		{
			return false;
		}
	}
	return isQuiet();
}

void Battle::updateTB(GameState &state, unsigned int ticks)
{
	ticksWithoutAction += ticks;
	for (auto &p : participants)
	{
		ticksWithoutSeenAction[p] += ticks;
	}
	// Interrupt for lowmorales
	if (!lowMoraleProcessed && interruptQueue.empty() && interruptUnits.empty())
	{
		lowMoraleProcessed = true;
		for (auto &u : units)
		{
			if (u.second->owner != currentActiveOrganisation || !u.second->isConscious() ||
			    u.second->moraleState == MoraleState::Normal ||
			    u.second->agent->modified_stats.time_units == 0)
			{
				continue;
			}
			lowMoraleProcessed = false;
			ticksWithoutAction = TICKS_BEGIN_INTERRUPT;
			interruptQueue.emplace(StateRef<BattleUnit>(&state, u.first), 0);
			if (u.second->owner == currentPlayer ||
			    visibleUnits[currentPlayer].find({&state, u.first}) !=
			        visibleUnits[currentPlayer].end())
			{
				fw().pushEvent(new GameLocationEvent(GameEventType::ZoomView, u.second->position));
			}
			break;
		}
	}
	// Add units from queue to interrupt list
	if (!interruptQueue.empty() && ticksWithoutAction >= TICKS_BEGIN_INTERRUPT)
	{
		for (auto &e : interruptQueue)
		{
			interruptUnits.emplace(e.first, e.second);
		}
		interruptQueue.clear();
		notifyAction();
		turnEndAllowed = false;
	}
	// Turn end condition
	if (isActionOver())
	{
		if (interruptUnits.empty())
		{
			if (turnEndAllowed)
			{
				endTurn(state);
			}
		}
		else
		{
			// Spend remaining TUs of low morale units
			for (auto &e : interruptUnits)
			{
				if (e.first->moraleState != MoraleState::Normal)
				{
					e.first.getSp()->spendRemainingTU(state);
					e.first.getSp()->focusUnit.clear();
				}
			}
			interruptUnits.clear();
			notifyAction();
			turnEndAllowed = false;
		}
	}
}

void Battle::updateRT(GameState &state, unsigned int ticks)
{
	// Spawn reinforcements
	if (reinforcementsInterval > 0)
	{
		ticksUntilNextReinforcement -= ticks;
		while (ticksUntilNextReinforcement <= 0)
		{
			ticksUntilNextReinforcement += reinforcementsInterval;
			spawnReinforcements(state);
		}
	}
}

void Battle::updateTBBegin(GameState &state)
{
	notifyAction();
	turnEndAllowed = false;
	lowMoraleProcessed = false;

	if (reinforcementsInterval > 0 && currentActiveOrganisation == locationOwner)
	{
		// The original moves its timers on 400 of its ticks each turn (TACP.EXE 0xb6f80)
		ticksUntilNextReinforcement -= 400 * TICKS_MULTIPLIER;
		while (ticksUntilNextReinforcement <= 0)
		{
			ticksUntilNextReinforcement += reinforcementsInterval;
			spawnReinforcements(state);
		}
	}

	for (auto &o : this->units)
	{
		if (o.second->owner == currentActiveOrganisation)
		{
			o.second->updateTB(state);
		}
	}
}

void Battle::updateTBEnd(GameState &state)
{
	// As in the original game (TACP.EXE 0xb95c2): the side's units take the gas and burning doses
	// for the TU they left unused
	for (auto &u : units)
	{
		if (u.second->owner == currentActiveOrganisation && !u.second->isDead() &&
		    !u.second->retreated)
		{
			u.second->applyGasDoses(state, u.second->agent->modified_stats.time_units);
		}
	}
	for (auto it = this->hazards.begin(); it != this->hazards.end();)
	{
		if ((*it)->ownerOrganisation == currentActiveOrganisation && (*it)->updateTB(state))
			it = hazards.erase(it);
		else
			++it;
	}
	for (auto it = this->items.begin(); it != this->items.end();)
	{
		auto p = *it++;
		if (p->owner == currentActiveOrganisation)
		{
			p->updateTB(state);
		}
	}

	// Hide units no one in our organisation sees anymore.
	for (auto it = visibleUnits[currentActiveOrganisation].begin();
	     it != visibleUnits[currentActiveOrganisation].end();)
	{
		bool someoneSees = false;

		for (const auto &u : this->units)
		{
			const auto &unit = u.second;
			if ((unit->owner == currentActiveOrganisation) &&
			    (unit->visibleUnits.find(*it) != unit->visibleUnits.end()))
			{
				someoneSees = true;
				break;
			}
		}
		if (!someoneSees)
		{
			visibleEnemies[currentActiveOrganisation].erase(*it);
			it = visibleUnits[currentActiveOrganisation].erase(it);
		}
		else
		{
			it++;
		}
	}
}

int Battle::getLosBlockID(int x, int y, int z) const
{
	return tileToLosBlock.at(z * size.x * size.y + y * size.x + x);
}

bool Battle::getVisible(StateRef<Organisation> org, int x, int y, int z) const
{
	return visibleTiles.at(org).at(z * size.x * size.y + y * size.x + x);
}

void Battle::setVisible(StateRef<Organisation> org, int x, int y, int z, bool val)
{
	visibleTiles[org][z * size.x * size.y + y * size.x + x] = val;
}

void Battle::queueVisionRefresh(Vec3<int> tile) { tilesChangedForVision.insert(tile); }

void Battle::notifyScanners(Vec3<int> position)
{
	for (auto &s : scanners)
	{
		s.second->notifyMovement(position);
	}
}

void Battle::notifyAction(Vec3<int> location, StateRef<BattleUnit> actorUnit)
{
	ticksWithoutAction = 0;
	if (location == EventMessage::NO_LOCATION)
	{
		return;
	}
	for (auto &p : participants)
	{
		if (actorUnit && actorUnit->owner != p &&
		    visibleUnits[p].find(actorUnit) == visibleUnits[p].end())
		{
			continue;
		}
		ticksWithoutSeenAction[p] = 0;
		lastSeenActionLocation[p] = location;
	}
}

bool Battle::isLostOnAbort(GameState &state, BattleUnit &unit)
{
	// TACP.EXE 0x127f0 works this out for each unit of the side, for the count it shows and again
	// when the abort goes ahead (the lost ones are killed with no killer, 0x60080)
	if (unit.isUnconscious())
	{
		return true;
	}
	if (auto behavior = UnitAIBehavior::of(unit))
	{
		if (behavior->isAlert(state, unit))
		{
			return true;
		}
	}
	// seen by a conscious unit hostile to it, either way round (0x21b30)
	StateRef<BattleUnit> self(&state, unit.id);
	for (auto &other : units)
	{
		if (!other.second->isConscious() || other.second->owner == unit.owner)
		{
			continue;
		}
		if (unit.owner->isRelatedTo(other.second->owner) != Organisation::Relation::Hostile &&
		    other.second->owner->isRelatedTo(unit.owner) != Organisation::Relation::Hostile)
		{
			continue;
		}
		// in its seen list, or in sight of its eyes from the unit's (0x73780)
		auto &seen = other.second->visibleUnits;
		if (seen.find(self) != seen.end() ||
		    (unit.tileObject && other.second->tileObject &&
		     unit.hasSightLineToUnit(*other.second)))
		{
			return true;
		}
	}
	return false;
}

int Battle::killStrandedUnits(GameState &state, StateRef<Organisation> org, bool preview)
{
	int countKilled = 0;

	for (auto &u : units)
	{
		if (u.second->owner != org || u.second->isDead() || u.second->retreated)
		{
			continue;
		}
		if (isLostOnAbort(state, *u.second))
		{
			countKilled++;
			if (!preview)
			{
				u.second->agent->modified_stats.health = 0;
				u.second->die(state);
			}
		}
	}
	return countKilled;
}

void Battle::abortMission(GameState &state)
{
	killStrandedUnits(state, currentPlayer);
	auto player = state.getPlayer();
	for (auto &u : units)
	{
		if (u.second->owner == u.second->agent->owner && u.second->owner == player &&
		    !u.second->isDead() && !u.second->retreated)
		{
			u.second->retreat(state);
		}
	}
}

void Battle::checkMissionEnd(GameState &state, bool retreated, bool forceReCheck)
{
	auto endBeginTimer = std::max((unsigned)1, missionEndTimer);
	if (forceReCheck)
	{
		missionEndTimer = 0;
	}
	else if (missionEndTimer > 0)
	{
		return;
	}
	loserHasRetreated = retreated;
	switch (getOutcome(state))
	{
		case 1:
			playerWon = true;
			missionEndTimer = endBeginTimer;
			break;
		case -1:
			playerWon = false;
			missionEndTimer = endBeginTimer;
			break;
		default:
			missionEndTimer = 0;
			break;
	}
}

bool Battle::isOutcomeExempt(GameState &state, const BattleUnit &unit) const
{
	// TACP.EXE 0x23150: in a base defence (mission type 2), an alien standing in a line of sight
	// block whose spawn type (byte 0x84 of the block's record) is 1, the enemy's, doesn't keep
	// the battle going. The unit's block is the one at its position (unit word +0x2c0)
	if (mission_type != MissionType::BaseDefense || unit.owner != state.getAliens())
	{
		return false;
	}
	Vec3<int> tile = unit.position;
	if (tile.x < 0 || tile.y < 0 || tile.z < 0 || tile.x >= size.x || tile.y >= size.y ||
	    tile.z >= size.z)
	{
		return false;
	}
	auto block = getLosBlockID(tile.x, tile.y, tile.z);
	return block >= 0 && block < (int)losBlocks.size() &&
	       losBlocks[block]->spawn_type == SpawnType::Enemy;
}

int Battle::getOutcome(GameState &state) const
{
	// TACP.EXE 0x23190: every conscious unit counts but the Multiworm egg, the Chrysalis and the
	// base turret. One of the player's organisation keeps the battle going for the player; one
	// of an organisation hostile to the player, either way round (0x21b30), for the enemy
	auto player = state.getPlayer();
	bool playerUp = false, hostileUp = false, playerOnMap = false;
	for (auto &u : units)
	{
		auto &unit = *u.second;
		if (unit.owner == player && !unit.isDead() && !unit.retreated)
		{
			playerOnMap = true;
		}
		if (!unit.isConscious() || !unit.agent->type->countsForBattleOutcome())
		{
			continue;
		}
		if (unit.owner == player)
		{
			playerUp = true;
		}
		else if (!isOutcomeExempt(state, unit) &&
		         (player->isRelatedTo(unit.owner) == Organisation::Relation::Hostile ||
		          unit.owner->isRelatedTo(player) == Organisation::Relation::Hostile))
		{
			hostileUp = true;
		}
	}
	// In an alien building the player also needs the objective gone (0x232b2); and with none of
	// the player's units up, the objective being gone turns a defeat into a win (0x23303)
	const bool objectiveGone = !isAlienBuildingObjective() || tryDisableBuilding();
	if (playerUp)
	{
		return hostileUp || !objectiveGone ? 0 : 1;
	}
	if (hostileUp)
	{
		return isAlienBuildingObjective() && objectiveGone ? 1 : -1;
	}
	// With no one up on either side the original lets the battle go on until someone gets up.
	// OpenApoc's own rule: with none of the player's units left on the map, nobody will
	return playerOnMap ? 0 : -1;
}

void Battle::updateMissionEnd(GameState &state, unsigned int ticks)
{
	if (missionEndTimer == 0 || missionEndTimer > TICKS_END_MISSION)
	{
		return;
	}
	// TACP.EXE 0x11cd0: the countdown starts once no shots or explosions are left, runs 50 of
	// the original's ticks, and when they are gone again the outcome is decided once more. If
	// the battle is no longer decided it goes on
	bool quiet = projectiles.empty() && explosions.empty();
	if (missionEndTimer == 1 && !quiet)
	{
		return;
	}
	if (missionEndTimer < TICKS_END_MISSION)
	{
		missionEndTimer = std::min(TICKS_END_MISSION, missionEndTimer + ticks);
		return;
	}
	if (!quiet)
	{
		return;
	}
	checkMissionEnd(state, loserHasRetreated, true);
	if (missionEndTimer > 0)
	{
		missionEndTimer = TICKS_END_MISSION + 1;
	}
}

void Battle::checkIfBuildingDisabled(GameState &state [[maybe_unused]])
{
	if (!buildingCanBeDisabled || buildingDisabled || !tryDisableBuilding())
	{
		return;
	}
	buildingDisabled = true;
	fw().pushEvent(new GameEvent(GameEventType::BuildingDisabled));
	// The original works the outcome out as soon as the objective is gone (TACP.EXE 0x62b3a)
	if (isAlienBuildingObjective())
	{
		checkMissionEnd(state, false);
	}
}

bool Battle::isAlienBuildingObjective() const
{
	return mission_type == MissionType::RaidAliens;
}

bool Battle::tryDisableBuilding() const
{
	// Find a mission objective unit
	for (auto &u : units)
	{
		if (u.second->owner != locationOwner)
		{
			continue;
		}
		// The Spawning Chamber's objective stands while a Queenspawn or egg is up (TACP.EXE
		// 0x259b0: health above stun)
		if (u.second->agent->type->missionObjective && !u.second->isDead() &&
		    !u.second->isUnconscious())
		{
			// Mission objective unit found alive
			return false;
		}
	}
	// Find a mission objective object
	for (auto &mp : map_parts)
	{
		if (mp->type->missionObjective && !mp->destroyed)
		{
			// Mission objective unit found alive
			return false;
		}
	}
	// Found nothing, building disabled
	return true;
}

void Battle::refreshLeadershipBonus(StateRef<Organisation> org)
{
	Rank highestRank = Rank::Rookie;
	for (auto &u : units)
	{
		if (u.second->owner != org || u.second->isDead() || u.second->retreated)
		{
			continue;
		}
		if ((int)u.second->agent->rank > (int)highestRank)
		{
			highestRank = u.second->agent->rank;
		}
	}
	switch (highestRank)
	{
		case Rank::Rookie:
		case Rank::Squaddie:
			leadershipBonus[org] = 0;
			break;
		case Rank::SquadLeader:
			leadershipBonus[org] = 5;
			break;
		case Rank::Sergeant:
			leadershipBonus[org] = 10;
			break;
		case Rank::Captain:
			leadershipBonus[org] = 15;
			break;
		case Rank::Colonel:
			leadershipBonus[org] = 25;
			break;
		case Rank::Commander:
			leadershipBonus[org] = 50;
			break;
	}
}

void Battle::spawnReinforcements(GameState &state)
{
	if (locationOwner->guard_types_reinforcements.empty())
	{
		return;
	}
	// The original's reinforcements (TACP.EXE 0x24640): one unit at a time.
	// It holds 60 units in a battle, and only a dead alien's place can be reused
	static const int ORIGINAL_UNIT_SLOTS = 60;
	int countUnits = 0;
	// OpenApoc's squads also hold no more than 36 living units a side, and a unit left out of
	// them can't be commanded
	int countAlive = 0;
	// Only the kinds that have been in this battle, alive or dead, can arrive
	std::set<UString> presentTypes;
	for (auto &u : units)
	{
		if (u.second->owner == locationOwner)
		{
			presentTypes.insert(u.second->agent->type.id);
			if (u.second->isDead())
			{
				continue;
			}
			if (!u.second->retreated)
			{
				countAlive++;
			}
		}
		countUnits++;
	}
	if (countUnits >= ORIGINAL_UNIT_SLOTS || countAlive >= MAX_UNITS_PER_SIDE)
	{
		return;
	}
	std::vector<StateRef<AgentType>> types;
	for (auto &t : locationOwner->guard_types_reinforcements)
	{
		if (presentTypes.find(t.id) != presentTypes.end())
		{
			types.push_back(t);
		}
	}
	if (types.empty())
	{
		return;
	}
	// A pad is a square of ground parts 208 to 211; a destroyed part puts it out of use
	std::map<Vec3<int>, int> padParts;
	for (auto &mp : map_parts)
	{
		if (!mp->type->reinforcementSpawner || mp->destroyed)
		{
			continue;
		}
		for (int i = 0; i < 4; i++)
		{
			if (ends_with(mp->type.id, format("GD_{0}", 208 + i)))
			{
				padParts[mp->position] = i;
			}
		}
	}
	std::vector<Vec3<int>> pads;
	for (auto &p : padParts)
	{
		auto has = [&](int x, int y, int part) {
			auto it = padParts.find(p.first + Vec3<int>{x, y, 0});
			return it != padParts.end() && it->second == part;
		};
		if (p.second == 0 && has(1, 0, 1) && has(0, 1, 2) && has(1, 1, 3))
		{
			pads.push_back(p.first);
		}
	}
	if (pads.empty())
	{
		return;
	}
	auto pad = pickRandom(state.rng, pads);
	// The unit takes the first free tile of the pad, and doesn't come if there is none
	for (auto &offset : {Vec3<int>{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}})
	{
		auto pos = pad + offset;
		if (map->getTile(pos)->getUnitIfPresent(true, true))
		{
			continue;
		}
		auto type = pickRandom(state.rng, types);
		spawnUnit(state, locationOwner, type, {pos.x + 0.5f, pos.y + 0.5f, pos.z + 0.1f}, {0, 0},
		          type->bodyType->getFirstAllowedState());
		return;
	}
}

void Battle::handleProjectileHit(GameState &state, sp<Projectile> projectile, bool displayDoodad,
                                 bool playSound, bool expired)
{
	if (projectile->damageType->explosive)
	{
		auto explosion =
		    addExplosion(state, projectile->position, projectile->doodadType,
		                 projectile->damageType, projectile->damage, projectile->depletionRate,
		                 projectile->firerUnit->owner, projectile->firerUnit);
	}
	if (displayDoodad && projectile->doodadType)
	{
		this->placeDoodad(projectile->doodadType, projectile->position);
	}
	if (playSound && projectile->impactSfx &&
	    (!expired || projectile->splitIntoTypesBattle.empty()))
	{
		fw().soundBackend->playSample(projectile->impactSfx, projectile->position);
	}
	if (expired)
	{
		std::set<sp<Sample>> fireSounds;
		for (auto &p : projectile->splitIntoTypesBattle)
		{
			auto direction = (float)randBoundsInclusive(state.rng, 0, 628) / 100.0f;
			auto velocity = glm::normalize(
			    VehicleType::directionToVector(VehicleType::getDirectionLarge(direction)));
			velocity *= p->speed * PROJECTILE_VELOCITY_MULTIPLIER;
			auto newProj = mksp<Projectile>(
			    p->guided ? Projectile::Type::Missile : Projectile::Type::Beam,
			    projectile->firerUnit, projectile->trackedUnit, projectile->targetPosition,
			    projectile->position, velocity, p->turn_rate, p->ttl, p->damage, 0, 0, p->tail_size,
			    p->projectile_sprites, p->impact_sfx, p->explosion_graphic, p->damage_type);
			map->addObjectToMap(newProj);
			projectiles.insert(newProj);
			fireSounds.insert(p->fire_sfx);
		}
		for (auto &s : fireSounds)
		{
			fw().soundBackend->playSample(s, projectile->position);
		}
	}
	projectiles.erase(projectile);
}

void Battle::queuePathfindingRefresh(Vec3<int> tile)
{
	blockNeedsUpdate[getLosBlockID(tile.x, tile.y, tile.z)] = true;
	auto tXgt0 = tile.x > 0;
	auto tYgt0 = tile.y > 0;
	auto tZgt0 = tile.z > 0;
	if (tXgt0)
	{
		blockNeedsUpdate[getLosBlockID(tile.x - 1, tile.y, tile.z)] = true;
		if (tYgt0)
		{
			blockNeedsUpdate[getLosBlockID(tile.x - 1, tile.y - 1, tile.z)] = true;
			if (tZgt0)
			{
				blockNeedsUpdate[getLosBlockID(tile.x - 1, tile.y - 1, tile.z - 1)] = true;
			}
		}
		if (tZgt0)
		{
			blockNeedsUpdate[getLosBlockID(tile.x - 1, tile.y, tile.z - 1)] = true;
		}
	}
	if (tYgt0)
	{
		blockNeedsUpdate[getLosBlockID(tile.x, tile.y - 1, tile.z)] = true;
		if (tZgt0)
		{
			blockNeedsUpdate[getLosBlockID(tile.x, tile.y - 1, tile.z - 1)] = true;
		}
	}
	if (tZgt0)
	{
		blockNeedsUpdate[getLosBlockID(tile.x, tile.y, tile.z - 1)] = true;
	}
}

void Battle::accuracyAlgorithmBattle(GameState &state, Vec3<float> firePosition,
                                     Vec3<float> &target, int accuracy, bool cloaked, bool thrown)
{
	float dispersion = 100 - accuracy;
	// Introduce minimal dispersion?
	dispersion = std::max(0.0f, dispersion);

	if (cloaked)
	{
		dispersion *= dispersion;
		float cloakDispersion =
		    2000.0f / (BattleUnitTileHelper::getDistanceStatic(firePosition, target) / 4.0f + 3.0f);
		dispersion += cloakDispersion * cloakDispersion;
		dispersion = sqrtf(dispersion);
	}

	auto delta = (target - firePosition) * dispersion / 1000.0f;
	if (delta.x == 0.0f && delta.y == 0.0f && delta.z == 0.0f)
	{
		return;
	}

	float length_vector =
	    1.0f / std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);

	std::vector<float> rnd(3);
	while (true)
	{
		rnd[1] = (float)randBoundsExclusive(state.rng, 0, 100000) / 100000.0f;
		rnd[2] = (float)randBoundsExclusive(state.rng, 0, 100000) / 100000.0f;
		rnd[0] = rnd[1] * rnd[1] + rnd[2] * rnd[2];
		if (rnd[0] > 0.0f && rnd[0] < 1.0f)
		{
			break;
		}
	}

	float k1 = (2 * randBoundsInclusive(state.rng, 0, 1) - 1) * rnd[1] *
	           std::sqrt(-2 * std::log(rnd[0]) / rnd[0]);
	float k2 = (2 * randBoundsInclusive(state.rng, 0, 1) - 1) * rnd[2] *
	           std::sqrt(-2 * std::log(rnd[0]) / rnd[0]);

	// Vertical misses only go down
	auto diffVertical =
	    Vec3<float>{length_vector * delta.x * delta.z, length_vector * delta.y * delta.z,
	                std::min(0.0f, -length_vector * (delta.x * delta.x + delta.y * delta.y))} *
	    k1;
	auto diffHorizontal = Vec3<float>{-delta.y, delta.x, 0.0f} * k2;
	auto diff = (diffVertical + diffHorizontal) *
	            (thrown ? Vec3<float>{3.0f, 3.0f, 0.0f} : Vec3<float>{1.0f, 1.0f, 0.33f});
	target += diff;
}

void Battle::beginTurn(GameState &state)
{
	if (mode != Mode::TurnBased)
	{
		LogError("beginTurn called in real time?");
		return;
	}

	// Cancel mind control
	for (auto &u : units)
	{
		if (u.second->owner != currentActiveOrganisation)
		{
			continue;
		}
		u.second->stopAttackPsi(state);
	}

	// Update everything related to this turn
	updateTBBegin(state);

	// Unit's begin turn routine
	for (auto &u : units)
	{
		if (u.second->owner != currentActiveOrganisation)
		{
			continue;
		}
		u.second->beginTurn(state);
	}

	aiBlock.beginTurnRoutine(state, currentActiveOrganisation);

	for (auto &p : participants)
	{
		ticksWithoutSeenAction[p] = TICKS_PER_TURN;
	}

	fw().pushEvent(new GameBattleEvent(GameEventType::NewTurn, shared_from_this()));
}

void Battle::endTurn(GameState &state)
{
	updateTBEnd(state);

	// Pass turn to next org, if final org - increment turn counter and pass to first org
	auto it = ++std::find(participants.begin(), participants.end(), currentActiveOrganisation);
	if (it == participants.end())
	{
		currentTurn++;
		it = participants.begin();
	}
	currentActiveOrganisation = *it;

	beginTurn(state);
}

void Battle::giveInterruptChanceToUnits(GameState &state, StateRef<BattleUnit> giver,
                                        int reactionValue)
{
	if (mode != Mode::TurnBased)
	{
		return;
	}
	for (auto &u : units)
	{
		if (u.second->visibleEnemies.find(giver) != u.second->visibleEnemies.end())
		{
			giveInterruptChanceToUnit(state, giver, {&state, u.second->id}, reactionValue);
		}
	}
	// TACP.EXE 0xbd270, 0xbd3e0 (result 2 and 3): a unit that qualifies to react, whose side sees
	// the actor, that has a clear line to it within range but doesn't have it in its view cone,
	// turns to face it when it has more than 4 TU. It doesn't fire
	for (auto &u : units)
	{
		auto &unit = *u.second;
		if (unit.owner == giver->owner || unit.owner == currentActiveOrganisation ||
		    unit.getAIType() == AIType::None || unit.getAIType() == AIType::Civilian ||
		    !unit.isConscious() || unit.isBusy() || !unit.tileObject || !giver->tileObject ||
		    unit.agent->type.id == "AGENTTYPE_CHRYSALIS" ||
		    unit.agent->type.id == "AGENTTYPE_QUEENSPAWN" ||
		    unit.agent->modified_stats.time_units <= 4 ||
		    unit.owner->isRelatedTo(giver->owner) != Organisation::Relation::Hostile)
		{
			continue;
		}
		auto sideSees = visibleEnemies.find(unit.owner);
		if (sideSees == visibleEnemies.end() || sideSees->second.find(giver) == sideSees->second.end() ||
		    unit.visibleEnemies.find(giver) != unit.visibleEnemies.end() ||
		    unit.agent->getReactionValue() <= reactionValue)
		{
			continue;
		}
		// Within 1200 of its eyes, with a sight line to the actor's eyes
		if (BattleUnit::originalDistance(unit.getEyeLocation(), giver->getSightTarget()) >=
		        BattleUnit::SIGHT_RANGE ||
		    !unit.hasSightLineToUnit(*giver))
		{
			continue;
		}
		if (BattleUnitMission::getFacing(unit, giver->position) == unit.goalFacing)
		{
			continue;
		}
		// These two don't turn: they have one reaction whichever way they face (0xbd405, 0xbd424)
		if (unit.agent->isBrainsucker || unit.agent->type.id == "AGENTTYPE_POPPER")
		{
			giveInterruptChanceToUnit(state, giver, {&state, unit.id}, reactionValue);
			continue;
		}
		unit.setMission(state, BattleUnitMission::turn(unit, giver->position));
	}
}

void Battle::giveInterruptChanceToUnit(GameState &state, StateRef<BattleUnit> giver,
                                       StateRef<BattleUnit> receiver, int reactionValue)
{
	if (mode != Mode::TurnBased || receiver->owner == currentActiveOrganisation ||
	    receiver->getAIType() == AIType::None || receiver->getAIType() == AIType::Civilian ||
	    interruptQueue.find(receiver) != interruptQueue.end())
	{
		return;
	}

	if (receiver->agent->getReactionValue() > reactionValue)
	{
		receiver->focusUnit = giver;
		auto decision = receiver->aiList.think(state, *receiver, true);
		if (decision.isEmpty())
		{
			receiver->focusUnit.clear();
		}
		else
		{
			LogWarning("Interrupting AI {0} for unit {1} decided to {2}", decision.ai, receiver->id,
			           decision.getName());
			receiver->aiList.reset(state, *receiver);
			if (interruptQueue.empty())
			{
				fw().pushEvent(new GameLocationEvent(GameEventType::ZoomView, receiver->position));
			}
			interruptQueue.emplace(receiver, receiver->agent->getTULimit(reactionValue));
		}
	}
}

// To be called when battle must be started, before showing battle briefing screen
// In case battle is in a craft (UFO)
void Battle::beginBattle(GameState &state, bool hotseat, StateRef<Organisation> opponent,
                         std::list<StateRef<Agent>> &player_agents,
                         const std::map<StateRef<AgentType>, int> *aliens,
                         StateRef<Vehicle> player_craft, StateRef<Vehicle> target_craft)
{
	if (state.current_battle)
	{
		LogError("Battle::beginBattle called while another battle is in progress!");
		return;
	}
	auto b =
	    BattleMap::createBattle(state, opponent, player_agents, aliens, player_craft, target_craft);
	if (!b)
	{
		return;
	}
	b->locationOwner = target_craft->owner;
	b->hotseat = hotseat;
	state.current_battle = b;
}

// To be called when battle must be started, before showing battle briefing screen
// In case battle is in a building
void Battle::beginBattle(GameState &state, bool hotseat, StateRef<Organisation> opponent,
                         std::list<StateRef<Agent>> &player_agents,
                         const std::map<StateRef<AgentType>, int> *aliens, const int *guards,
                         const int *civilians, StateRef<Vehicle> player_craft,
                         StateRef<Building> target_building)
{
	if (state.current_battle)
	{
		LogError("Battle::beginBattle called while another battle is in progress!");
		return;
	}
	auto b = BattleMap::createBattle(state, opponent, player_agents, aliens, guards, civilians,
	                                 player_craft, target_building);
	if (!b)
	{
		return;
	}
	b->hotseat = hotseat;
	b->locationOwner = target_building->owner;
	b->buildingCanBeDisabled = !b->tryDisableBuilding();
	state.current_battle = b;
}

// To be called when battle must be started, after the player has assigned agents to squads
void Battle::enterBattle(GameState &state)
{
	if (!state.current_battle)
	{
		LogError("Battle::enterBattle called with no battle!");
		return;
	}

	auto &b = state.current_battle;
	b->hotseat = b->hotseat && b->mode == Battle::Mode::TurnBased;

	state.current_battle->initialUnitSpawn(state);

	state.current_battle->initBattle(state, true);

	if (b->mission_type == MissionType::BaseDefense)
	{
		for (size_t i = 0; i < b->visibleTiles[b->locationOwner].size(); i++)
		{
			b->visibleTiles[b->locationOwner][i] = true;
		}
		for (size_t i = 0; i < b->visibleBlocks[b->locationOwner].size(); i++)
		{
			b->visibleBlocks[b->locationOwner][i] = true;
		}
	}

	for (auto &u : state.current_battle->units)
	{
		u.second->updateCheckBeginFalling(state);
		// Reload empty weapons at start of battle if needed
		if (config().getBool("OpenApoc.NewFeature.AutoReload"))
		{
			u.second->reloadWeapons(state);
		}
	}

	// Find first player unit
	sp<BattleUnit> firstPlayerUnit = nullptr;
	for (auto &f : state.current_battle->forces[state.getPlayer()].squads)
	{
		if (f.getNumUnits() > 0)
		{
			firstPlayerUnit = f.units.front();
			break;
		}
	}
	if (!firstPlayerUnit)
	{
		LogError("WTF, no player units found?");
		state.current_battle->battleViewScreenCenter = state.current_battle->map->size / 2;
		state.current_battle->battleViewZLevel = state.current_battle->map->size.z / 2 + 1;
	}
	else
	{
		state.current_battle->battleViewScreenCenter = firstPlayerUnit->position;
		state.current_battle->battleViewZLevel = (int)ceilf(firstPlayerUnit->position.z);
	}
	state.current_battle->battleViewGroupMove = true;

	// Remember time
	state.updateBeforeBattle();

	// Clear selected units in case they die
	state.current_city->cityViewSelectedSoldiers.clear();
	state.current_city->cityViewSelectedCivilians.clear();
}

// To be called when battle must be finished and before showing score screen
void Battle::finishBattle(GameState &state)
{
	if (!state.current_battle)
	{
		LogError("Battle::FinishBattle called with no battle!");
		return;
	}

	auto player = state.getPlayer();
	auto aliens = state.getAliens();
	state.current_battle->unloadResources(state);

	// Remove active battle scanners and deactivate medikits and motion scanners
	// and unprime any grenades or proximity mines
	for (auto &u : state.current_battle->units)
	{
		for (auto &e : u.second->agent->equipment)
		{
			e->battleScanner.clear();
			e->inUse = false;
			e->primed = false;

			// Recharge all equipment
			auto payload = e->getPayloadType();
			if (payload && payload->recharge && e->ammo < payload->max_ammo)
			{
				e->ammo = payload->max_ammo;
			}
		}
	}

	// Units under mind control: the original (TACP.EXE 0x88210, from 0xb20b4) knocks each one out
	// (stun = health + 1) and gives it back to its own side, then decides the outcome again
	// (0xb20ca). So an alien the player controls is captured alive, and an agent the aliens
	// control comes back knocked out
	bool released = false;
	for (auto &u : state.current_battle->units)
	{
		if (u.second->owner != u.second->agent->owner)
		{
			if (!u.second->isDead())
			{
				u.second->stunDamage = u.second->agent->getHealth() + 1;
				released = true;
			}
			u.second->owner = u.second->agent->owner;
		}
	}
	if (released)
	{
		auto outcome = state.current_battle->getOutcome(state);
		if (outcome != 0)
		{
			state.current_battle->playerWon = outcome > 0;
		}
	}

	// Unless the battle was won, the original saves every knocked-out X-COM unit back to its agent
	// with no health (TACP.EXE 0x1577c, from 0x156a0, which checks the outcome flag is not 1 and
	// the unit's stun is at least its health), so a defeat or a retreat costs the agents it left
	// lying
	if (!state.current_battle->playerWon && !state.current_battle->skirmish)
	{
		for (auto &u : state.current_battle->units)
		{
			if (u.second->owner == player && !u.second->isDead() && u.second->isUnconscious())
			{
				u.second->agent->modified_stats.health = 0;
			}
		}
	}

	// Loot (temporary storage for items that become loot)
	std::list<sp<AEquipment>> loot;

	//	- Prepare list of surviving aliens
	std::list<sp<BattleUnit>> retreatedAliens;
	std::list<sp<BattleUnit>> liveAliens;
	std::list<sp<BattleUnit>> deadAliens;
	for (auto &u : state.current_battle->units)
	{
		if (u.second->owner != aliens)
		{
			continue;
		}
		if (u.second->retreated)
		{
			retreatedAliens.push_back(u.second);
		}
		else if (u.second->isDead())
		{
			deadAliens.push_back(u.second);
		}
		else
		{
			liveAliens.push_back(u.second);
		}
	}

	// Process player agents
	// - strip them of bio items and artifacts
	// - strip dead ones
	// - mark as fought
	// - give mission to return if need to
	for (auto &u : state.current_battle->units)
	{
		if (u.second->owner != player)
		{
			continue;
		}
		u.second->agent->recentlyFought = true;
		std::list<sp<AEquipment>> itemsToStrip;
		for (auto &e : u.second->agent->equipment)
		{
			// A built-in weapon (a base turret's gun) is part of the unit, never loot (#1561)
			if (e->type == u.second->agent->type->built_in_weapon_right ||
			    e->type == u.second->agent->type->built_in_weapon_left)
			{
				continue;
			}
			if (u.second->isDead() || e->type->bioStorage || !e->type->canBeUsed(state, player) ||
			    (e->payloadType && !e->payloadType->canBeUsed(state, player)))
			{
				itemsToStrip.push_back(e);
			}
			else
			{
				// Reward for captured loot that stayed on agents
				if (e->ownerOrganisation != player)
				{
					state.current_battle->score.equipmentCaptured += e->type->score;
				}
			}
		}
		for (auto &e : itemsToStrip)
		{
			u.second->agent->removeEquipment(state, e);
			auto clip = e->unloadAmmo();
			if (clip)
			{
				loot.push_back(clip);
			}
			loot.push_back(e);
		}
		// Send home if not on vehicle. Note that some units may not have a home building
		if (!u.second->agent->currentVehicle && !state.current_battle->skirmish &&
		    u.second->agent->homeBuilding != nullptr)
		{
			u.second->agent->setMission(state, AgentMission::gotoBuilding(state, *u.second->agent));
		}
	}

	// If mission == Alien extermination, remove the red alien spotted circle
	if (state.current_battle->mission_type == Battle::MissionType::AlienExtermination)
	{
		StateRef<Building> location = state.current_battle->mission_location_building;
		location->detected = false;
	}

	// If player won and didn't retreat, player secures the area
	// - give him loot
	// - give him alien remains
	if (state.current_battle->playerWon && !state.current_battle->winnerHasRetreated)
	{
		// As in the original game (UFO2P.EXE 0xb0f0d sets the flag TACP.EXE reads at 0x1ed350):
		// live aliens count as captured when a craft at the mission site carries alien
		// containment (0x72f80 sums a craft's bio modules), or at a UFO (the city program's mission
		// kind 2, which is the one with a vehicle and no building: 0xb0ee0); otherwise
		// their score goes to the combat rating instead (TACP.EXE 0x23540). The base's own
		// containment doesn't count, only craft parked there.
		auto craftAtSite = Battle::getPlayerVehicles(state);
		if (auto building = state.current_battle->mission_location_building)
		{
			for (auto &v : building->currentVehicles)
			{
				if (v->owner == player)
				{
					craftAtSite.push_back(v);
				}
			}
		}
		const auto playerHasAlienStorage =
		    Battle::isBioCarrierPresent(craftAtSite) ||
		    state.current_battle->mission_type == Battle::MissionType::UfoRecovery;

		// As in the original game (TACP.EXE 0x2336e): hostile non-alien units left unconscious
		// at a victory count towards the combat rating as if killed
		for (auto &u : state.current_battle->units)
		{
			if (u.second->owner == player || u.second->owner == aliens || u.second->isDead() ||
			    u.second->isConscious() || u.second->retreated)
			{
				continue;
			}
			if (player->isRelatedTo(u.second->owner) == Organisation::Relation::Hostile)
			{
				state.current_battle->score.combatRating += u.second->agent->getScore();
			}
		}

		// As in the original game (TACP.EXE 0x2345c): a raid on an alien building can be won with
		// enemies still standing, once the objective is gone. Each conscious hostile unit, but the
		// Chrysalis and the Multiworm egg, then counts towards the combat rating as if killed
		if (state.current_battle->isAlienBuildingObjective())
		{
			for (auto &u : state.current_battle->units)
			{
				if (u.second->owner == player || u.second->isDead() || u.second->retreated ||
				    !u.second->isConscious() || !u.second->agent->type->countsForBattleOutcome())
				{
					continue;
				}
				if (player->isRelatedTo(u.second->owner) == Organisation::Relation::Hostile ||
				    u.second->owner->isRelatedTo(player) == Organisation::Relation::Hostile)
				{
					state.current_battle->score.combatRating += u.second->agent->getScore();
				}
			}
		}

		// Live alien loot
		for (auto &u : liveAliens)
		{
			if (u->agent->type->liveSpeciesItem)
			{
				// A conscious alien left at a raid's victory was scored above (0x2345c)
				const bool scoredAsStanding =
				    u->isConscious() && u->agent->type->countsForBattleOutcome();
				if (!scoredAsStanding)
				{
					if (playerHasAlienStorage)
					{
						state.current_battle->score.liveAlienCaptured += u->agent->getScore();
					}
					else
					{
						state.current_battle->score.combatRating += u->agent->getScore();
					}
				}

				if (u->agent->type->liveSpeciesItem->bioStorage)
				{
					state.current_battle->bioLoot[u->agent->type->liveSpeciesItem] += 1;
				}
				else
				{
					state.current_battle->cargoLoot[u->agent->type->liveSpeciesItem] += 1;
				}
			}
			else
			{
				// Maybe alien has only a dead option?
				deadAliens.push_back(u);
			}
		}
		// Dead alien loot
		for (auto &u : deadAliens)
		{
			if (u->agent->type->deadSpeciesItem && !u->destroyed)
			{
				if (u->agent->type->deadSpeciesItem->bioStorage)
				{
					state.current_battle->bioLoot[u->agent->type->deadSpeciesItem] += 1;
				}
				else
				{
					state.current_battle->cargoLoot[u->agent->type->deadSpeciesItem] += 1;
				}
			}
		}
		// Item loot
		for (auto &e : state.current_battle->items)
		{
			loot.push_back(e->item);
		}
		LogWarning("Implement UFO parts loot");
	}
	// Player didn't secure the area
	// - doesn't get loot
	// - kill all items (and make player suffer penalties)
	// - deal with surviving aliens
	else
	{
		std::list<sp<BattleItem>> itemsToKill;
		for (auto &e : state.current_battle->items)
		{
			itemsToKill.push_back(e);
		}
		for (auto &e : itemsToKill)
		{
			e->die(state, false);
		}
		// If UFO - aliens retreat,
		if (state.current_battle->mission_type == Battle::MissionType::UfoRecovery)
		{
			for (auto &a : liveAliens)
			{
				retreatedAliens.push_back(a);
			}
		}
		// If non-alien building - aliens get back in
		// If alien building - all aliens vanish
		else
		{
			StateRef<Building> location = state.current_battle->mission_location_building;
			if (location->owner != aliens)
			{
				for (auto &a : liveAliens)
				{
					location->current_crew[a->agent->type] += 1;
				}
			}
			else
			{
				liveAliens.clear();
				retreatedAliens.clear();
			}
		}
	}
	// Regardless what happened, give player loot (if player retreated - will only get agent loot)
	for (auto &e : loot)
	{
		// Reward for captured loot
		if (e->ownerOrganisation != player)
		{
			state.current_battle->score.equipmentCaptured += e->type->score;
		}

		int mult = e->type->type == AEquipmentType::Type::Ammo ? e->ammo : 1;
		if (e->type->bioStorage)
		{
			state.current_battle->bioLoot[e->type] += mult;
		}
		else
		{
			state.current_battle->cargoLoot[e->type] += mult;
		}
	}
	// Regardless of what happened, retreated aliens go to a nearby building
	if (!retreatedAliens.empty())
	{
		// FIXME: Should find 15 closest buildings that are intact and within 15 tiles
		// (center to center) and pick one of them
		LogWarning("Properly find building to house retreated aliens");
		Vec2<int> battleLocation;
		StateRef<City> city;
		if (state.current_battle->mission_type == Battle::MissionType::UfoRecovery)
		{
			StateRef<Vehicle> location = state.current_battle->mission_location_vehicle;
			city = location->city;
			battleLocation = {location->position.x, location->position.y};
		}
		else
		{
			StateRef<Building> location = state.current_battle->mission_location_building;
			city = location->city;
			battleLocation = location->bounds.p0;
		}
		StateRef<Building> closestBuilding;
		int closestDistance = INT_MAX;
		for (auto &b : city->buildings)
		{
			int distance = std::abs(b->bounds.p0.x - battleLocation.x) +
			               std::abs(b->bounds.p0.y - battleLocation.y);
			if (distance < closestDistance)
			{
				closestDistance = distance;
				closestBuilding = b;
			}
		}
		if (!closestBuilding)
		{
			LogError("WTF? No building in city closer than INT_MAX?");
			return;
		}
		for (auto &a : retreatedAliens)
		{
			closestBuilding->current_crew[a->agent->type] += 1;
		}
	}
	// Remove dead player agents and all enemy agents from the game and from vehicles
	std::list<sp<BattleUnit>> unitsToRemove;
	for (auto &u : state.current_battle->units)
	{
		if (u.second->owner != player || u.second->isDead() || u.second->agent->destroyAfterBattle)
		{
			unitsToRemove.push_back(u.second);
		}
	}
	for (auto &u : unitsToRemove)
	{
		u->agent->die(state, true);
		u->agent->destroy();
		state.agentsDeathNote.insert(u->agent.id);
		u->destroy();
		state.current_battle->units.erase(u->id);
	}

	// Apply experience to stats of living agents + promotions
	// Create list of units ranked by combatRating
	std::map<int, std::list<sp<BattleUnit>>> unitsByRating;
	for (auto &u : state.current_battle->units)
	{
		if (!u.second->agent->type->allowsDirectControl)
		{
			continue;
		}
		u.second->processExperience(state);
		u.second->completedMission();
		unitsByRating[-u.second->combatRating].push_back(u.second);
	}
	// Create count of ranks
	std::map<Rank, int> countRanks;
	for (auto &a : state.agents)
	{
		if (!a.second->type->allowsDirectControl ||
		    a.second->type->role != AgentType::Role::Soldier)
		{
			continue;
		}
		countRanks[a.second->rank]++;
	}
	// Promotions, as in the original game (TACP.EXE 0xb26f0): going down from the best combat
	// rating to 5, promote units whose rank can take it, at most 7 a battle. Each promotion counts
	// towards the new rank straight away (the old rank's count is left as it is, as in the
	// original).
	for (auto &l : unitsByRating)
	{
		if (-l.first < PROMOTION_MIN_RATING)
		{
			break;
		}
		for (auto &u : l.second)
		{
			switch (u->agent->rank)
			{
				case Rank::Rookie:
					if (u->combatRating < 9)
					{
						continue;
					}
					break;
				case Rank::Squaddie:
					if (countRanks[Rank::Squaddie] / (countRanks[Rank::SquadLeader] + 1) +
					        countRanks[Rank::Rookie] <=
					    4)
					{
						continue;
					}
					break;
				case Rank::SquadLeader:
					if (countRanks[Rank::SquadLeader] / (countRanks[Rank::Sergeant] + 1) <= 3)
					{
						continue;
					}
					break;
				case Rank::Sergeant:
					if (countRanks[Rank::Sergeant] / (countRanks[Rank::Captain] + 1) <= 2)
					{
						continue;
					}
					break;
				case Rank::Captain:
					if (countRanks[Rank::Captain] / (countRanks[Rank::Colonel] + 1) <= 2)
					{
						continue;
					}
					break;
				case Rank::Colonel:
					if (countRanks[Rank::Commander] > 0 || countRanks[Rank::Colonel] <= 1)
					{
						continue;
					}
					break;
				case Rank::Commander:
					continue;
			}
			u->agent->rank = (Rank)(((int)u->agent->rank) + 1);
			countRanks[u->agent->rank]++;
			state.current_battle->unitsPromoted.push_back({&state, u->id});
			if (state.current_battle->unitsPromoted.size() >= PROMOTIONS_PER_BATTLE)
			{
				break;
			}
		}
		if (state.current_battle->unitsPromoted.size() >= PROMOTIONS_PER_BATTLE)
		{
			break;
		}
	}
}

// To be called after battle was finished, score screen was shown and before returning to cityscape
void Battle::exitBattle(GameState &state)
{
	if (!state.current_battle)
	{
		LogError("Battle::ExitBattle called with no battle!");
		return;
	}
	// Load cityscape messages
	state.current_battle->loadMessages(state);

	// Fake battle, remove fake stuff, restore relationships
	if (state.current_battle->skirmish)
	{
		// Erase agents
		for (auto &a : state.agents)
		{
			if (!a.second->city)
			{
				if (a.second->currentBuilding)
				{
					a.second->currentBuilding->currentAgents.erase({&state, a.first});
				}
				if (a.second->currentVehicle)
				{
					a.second->currentVehicle->currentAgents.erase({&state, a.first});
				}
				state.agentsDeathNote.insert(a.first);
			}
		}

		// Erase base and building
		StateRef<Base> fakeBase = {&state, "BASE_SKIRMISH"};
		auto city = fakeBase->building->city;
		fakeBase->building->currentAgents.clear();
		fakeBase->building->base.clear();
		fakeBase->building.clear();
		auto &cityBuildings = city->buildings;
		cityBuildings.erase(std::remove_if(cityBuildings.begin(), cityBuildings.end(),
		                                   [](const StateRef<Building> &b)
		                                   { return b.id == "BUILDING_SKIRMISH"; }),
		                    cityBuildings.end());
		state.buildings.erase("BUILDING_SKIRMISH");
		state.player_bases.erase("BASE_SKIRMISH");

		// Erase vehicle
		if (state.current_battle->player_craft)
		{
			state.current_battle->player_craft->die(state, true);
		}

		// Restore relationships
		for (auto e : state.current_battle->relationshipsBeforeSkirmish)
		{
			auto org = e.first;
			org->current_relations[state.getPlayer()] = e.second;
			state.getPlayer()->current_relations[e.first] = e.second;
		}

		// Restore score
		state.totalScore.tacticalMissions = state.current_battle->scoreBeforeSkirmish;

		// That's it for fake battle, return
		state.current_battle = nullptr;
		return;
	}

	// Restore X-Com relationship to organisations
	auto player = state.getPlayer();
	for (auto &o : state.organisations)
	{
		if (o.second == player.getSp())
		{
			continue;
		}
		player->current_relations[{&state, o.first}] = o.second->getRelationTo(player);
	}

	// Apply score to player score
	state.totalScore.tacticalMissions += state.current_battle->score.getTotal();
	state.weekScore.tacticalMissions += state.current_battle->score.getTotal();

	// LOOT!

	// Compile list of player vehicles
	auto playerVehicles = Battle::getPlayerVehicles(state);
	std::set<StateRef<Vehicle>> returningVehicles;

	if (state.current_battle->player_craft)
	{
		returningVehicles.insert(state.current_battle->player_craft);
	}

	// List of vehicle loot
	std::map<StateRef<VEquipmentType>, int> vehicleLoot;

	if (state.current_battle->mission_type == MissionType::UfoRecovery)
	{
		auto vehicle = state.current_battle->mission_location_vehicle;
		for (auto &e : vehicle->loot)
		{
			vehicleLoot[e]++;
		}
	}

	// List of bio-containment leftover loot
	std::map<StateRef<AEquipmentType>, int> leftoverBioLoot;
	// List of cargo bay leftover loot
	std::map<StateRef<AEquipmentType>, int> leftoverCargoLoot;
	// List of vehicle leftover loot
	std::map<StateRef<VEquipmentType>, int> leftoverVehicleLoot;

	// Check cargo limits (this can move loot into leftover loot)
	if (config().getBool("OpenApoc.NewFeature.EnforceCargoLimits"))
	{
		LogWarning("Implement feature: Enforce containment limits");

		// FIXME: Implement enforce cargo limits
		// Basically here we should open a window where we offer to leave behind
		// loot that won't fit combined cargo capacity and alien capacity of player craft
		// That loot is moved to leftover loot
	}

	// If player has vehicle with cargo capacity all cargo goes to leftover loot
	// If player has vehicle with bio capacity then all bio loot goes to leftover loot
	// This is regardless of "enforce limits" which only makes us enforce it
	// on vehicles that have capacity in the first place
	const auto cargoCarrierPresent = Battle::isCargoCarrierPresent(playerVehicles);
	const auto bioCarrierPresent = Battle::isBioCarrierPresent(playerVehicles);
	const auto baseDefenseWithItemStorage =
	    isBaseDefenseWithStorage(state, FacilityType::Capacity::Stores);
	const auto baseDefenseWithAlienStorage =
	    isBaseDefenseWithStorage(state, FacilityType::Capacity::Aliens);

	if (!cargoCarrierPresent && !baseDefenseWithItemStorage)
	{
		for (auto &e : state.current_battle->cargoLoot)
		{
			leftoverCargoLoot[e.first] = e.second;
		}
		for (auto &e : vehicleLoot)
		{
			leftoverVehicleLoot[e.first] = e.second;
		}
		state.current_battle->cargoLoot.clear();
	}
	if (!bioCarrierPresent && !baseDefenseWithAlienStorage)
	{
		for (auto &e : state.current_battle->bioLoot)
		{
			leftoverBioLoot[e.first] = e.second;
		}
		state.current_battle->bioLoot.clear();
	}

	// Bio loot remaining?
	if (!leftoverBioLoot.empty())
	{
		// Bio loot is wasted if can't be loaded on player craft
		LogWarning("Bio loot remaining");
	}

	// Cargo loot remaining?
	if (leftoverCargoLoot.empty() &&
	    config().getBool("OpenApoc.NewFeature.AllowBuildingLootDeposit"))
	{
		if (state.current_battle->mission_type == Battle::MissionType::UfoRecovery)
		{
			// Still can't do anything if we're recovering UFO
			LogWarning("AllowBuildingLootDeposit and UfoRecovery mission type");
		}
		else
		{
			// Deposit loot into building, call for pickup
			StateRef<Building> location = state.current_battle->mission_location_building;
			auto homeBuilding =
			    playerVehicles.empty() ? nullptr : playerVehicles.front()->homeBuilding;
			if (!homeBuilding)
			{
				homeBuilding = state.player_bases.begin()->second->building;
			}

			// Main loop only starts with leftoverCargoLoot.empty()
			// This means that the following inner loop will NEVER be executed!
			// TODO: check if this can be removed
			for (auto &e : leftoverCargoLoot)
			{
				int price = 0;
				location->cargo.emplace_back(state, e.first, e.second, price, nullptr,
				                             homeBuilding);
			}
			for (auto &e : leftoverVehicleLoot)
			{
				int price = 0;
				location->cargo.emplace_back(state, e.first, e.second, price, nullptr,
				                             homeBuilding);
			}
		}
	}

	// Base defense missions only check for vehicles if no storage is available
	// Items saved in this condition must NOT be saved again into vehicles!
	if (state.current_battle->mission_type == Battle::MissionType::BaseDefense)
	{
		const auto defendedBase = getCurrentDefendedBase(state);

		const auto lootTypeList = {
		    std::tuple(FacilityType::Capacity::Stores, &state.current_battle->cargoLoot,
		               &defendedBase->inventoryAgentEquipment),
		    std::tuple(FacilityType::Capacity::Aliens, &state.current_battle->bioLoot,
		               &defendedBase->inventoryBioEquipment)};

		for (const auto &lootType : lootTypeList)
		{
			const auto facilityTypeEnum = std::get<0>(lootType);
			auto &lootList = *std::get<1>(lootType);
			auto &inventoryEquipment = *std::get<2>(lootType);

			if (!isBaseDefenseWithStorage(state, facilityTypeEnum))
				continue;

			std::list<StateRef<AEquipmentType>> lootToRemove = {};

			for (const auto &loot : lootList)
			{
				if (loot.second > 0)
					inventoryEquipment[loot.first.id] += loot.second;

				lootToRemove.push_back(loot.first);
			}

			for (const auto &loot : lootToRemove)
			{
				lootList.erase(loot);
			}
		}
	}

	// Load cargo/bio into vehicles
	if (!playerVehicles.empty())
	{
		// Go through every vehicle loot position
		// Try to load into every vehicle until amount remaining is zero
		std::list<StateRef<VEquipmentType>> vehicleLootToRemove;
		for (auto &e : vehicleLoot)
		{
			for (auto &v : playerVehicles)
			{
				if (v->getMaxCargo() == 0)
				{
					continue;
				}
				if (e.second == 0)
				{
					continue;
				}
				int maxAmount = config().getBool("OpenApoc.NewFeature.EnforceCargoLimits")
				                    ? std::min(e.second, (v->getMaxCargo() - v->getCargo()) /
				                                             e.first->store_space)
				                    : e.second;
				if (maxAmount > 0)
				{
					e.second -= maxAmount;
					int price = 0;
					v->cargo.emplace_back(state, e.first, maxAmount, price, nullptr,
					                      v->homeBuilding);
					returningVehicles.insert(v);
				}
			}
			if (e.second == 0)
			{
				vehicleLootToRemove.push_back(e.first);
			}
		}
		// Remove stored loot
		for (auto &e : vehicleLootToRemove)
		{
			vehicleLoot.erase(e);
		}
		// Put remainder on first vehicle
		for (auto &e : vehicleLoot)
		{
			for (auto &v : playerVehicles)
			{
				if (v->getMaxCargo() == 0)
				{
					continue;
				}
				int maxAmount = e.second;
				if (maxAmount > 0)
				{
					e.second -= maxAmount;
					int price = 0;
					v->cargo.emplace_back(state, e.first, maxAmount, price, nullptr,
					                      v->homeBuilding);
					returningVehicles.insert(v);
				}
			}
		}
		// Go through every loot position
		// Try to load into every vehicle until amount remaining is zero
		std::list<StateRef<AEquipmentType>> cargoLootToRemove;
		for (auto &e : state.current_battle->cargoLoot)
		{
			for (auto &v : playerVehicles)
			{
				if (v->getMaxCargo() == 0)
				{
					continue;
				}
				if (e.second == 0)
				{
					continue;
				}
				int divisor = e.first->type == AEquipmentType::Type::Ammo ? e.first->max_ammo : 1;
				int maxAmount = config().getBool("OpenApoc.NewFeature.EnforceCargoLimits")
				                    ? std::min(e.second, (v->getMaxCargo() - v->getCargo()) /
				                                             e.first->store_space * divisor)
				                    : e.second;
				if (maxAmount > 0)
				{
					e.second -= maxAmount;
					int price = 0;
					v->cargo.emplace_back(state, e.first, maxAmount, price, nullptr,
					                      v->homeBuilding);
					returningVehicles.insert(v);
				}
			}
			if (e.second == 0)
			{
				cargoLootToRemove.push_back(e.first);
			}
		}
		// Remove stored loot
		for (auto &e : cargoLootToRemove)
		{
			state.current_battle->cargoLoot.erase(e);
		}
		// Put remainder on first vehicle
		for (auto &e : state.current_battle->cargoLoot)
		{
			for (auto &v : playerVehicles)
			{
				if (v->getMaxCargo() == 0)
				{
					continue;
				}
				int maxAmount = e.second;
				if (maxAmount > 0)
				{
					e.second -= maxAmount;
					int price = 0;
					v->cargo.emplace_back(state, e.first, maxAmount, price, nullptr,
					                      v->homeBuilding);
					returningVehicles.insert(v);
				}
			}
		}
		// Go through every bio loot position
		// Try to load into every vehicle until amount remaining is zero
		std::list<StateRef<AEquipmentType>> bioLootToRemove;
		for (auto &e : state.current_battle->bioLoot)
		{
			for (auto &v : playerVehicles)
			{
				if (v->getMaxBio() == 0)
				{
					continue;
				}
				if (e.second == 0)
				{
					continue;
				}
				int divisor = e.first->type == AEquipmentType::Type::Ammo ? e.first->max_ammo : 1;
				int maxAmount = config().getBool("OpenApoc.NewFeature.EnforceCargoLimits")
				                    ? std::min(e.second, (v->getMaxBio() - v->getBio()) /
				                                             e.first->store_space * divisor)
				                    : e.second;
				if (maxAmount > 0)
				{
					e.second -= maxAmount;
					int price = 0;
					v->cargo.emplace_back(state, e.first, maxAmount, price, nullptr,
					                      v->homeBuilding);
					returningVehicles.insert(v);
				}
			}
			if (e.second == 0)
			{
				bioLootToRemove.push_back(e.first);
			}
		}
		// Remove stored loot
		for (auto &e : bioLootToRemove)
		{
			state.current_battle->bioLoot.erase(e);
		}
		// Put remainder on first vehicle
		for (auto &e : state.current_battle->bioLoot)
		{
			for (auto &v : playerVehicles)
			{
				if (v->getMaxCargo() == 0)
				{
					continue;
				}
				int maxAmount = e.second;
				if (maxAmount > 0)
				{
					e.second -= maxAmount;
					int price = 0;
					v->cargo.emplace_back(state, e.first, maxAmount, price, nullptr,
					                      v->homeBuilding);
					returningVehicles.insert(v);
				}
			}
		}
	}

	// Sending vehicles back to base
	for (auto &v : playerVehicles)
	{
		if (v->city.id == "CITYMAP_HUMAN")
		{
			v->setMission(state, VehicleMission::gotoBuilding(state, *v));
			v->addMission(state, VehicleMission::offerService(state, *v), true);
		}
		else
		{
			v->setMission(state, VehicleMission::gotoPortal(state, *v));
		}
	}

	// The original restarts the city after every battle, and the city's start-up rebuilds
	// organisations' buildings (UFO2P.EXE 0x7f690)
	if (state.current_city)
	{
		state.current_city->rebuildBuildings(state);
	}

	// Event and result
	// FIXME: IS there a better way to pass events? They get cleared if we just pushEvent() them!
	bool victory = false;
	switch (state.current_battle->mission_type)
	{
		case Battle::MissionType::RaidAliens:
		{
			if (state.current_battle->playerWon)
			{
				state.eventFromBattle = GameEventType::MissionCompletedBuildingAlien;
				auto building = state.current_battle->mission_location_building;
				for (auto &u : building->researchUnlock)
				{
					u->forceComplete();
				}
				victory = building->victory;
				// As in the original game (UFO2P.EXE 0xb402b, values at 0x1304d8 by building
				// function), destroying an alien building scores in its own category
				static const std::map<UString, int> ALIEN_BUILDING_SCORE = {
				    {"BUILDINGFUNCTION_INCUBATOR_CHAMBER", 400},
				    {"BUILDINGFUNCTION_SPAWNING_CHAMBER", 400},
				    {"BUILDINGFUNCTION_FOOD_CHAMBER", 300},
				    {"BUILDINGFUNCTION_MEGAPOD_CHAMBER", 500},
				    {"BUILDINGFUNCTION_SLEEPING_CHAMBER", 300},
				    {"BUILDINGFUNCTION_ORGANIC_FACTORY", 250},
				    {"BUILDINGFUNCTION_ALIEN_FARM", 250},
				    {"BUILDINGFUNCTION_CONTROL_CHAMBER", 350},
				    {"BUILDINGFUNCTION_MAINTENANCE_FACTORY", 300},
				    {"BUILDINGFUNCTION_DIMENSION_GATE_GENERATOR", 500}};
				auto scoreIt = ALIEN_BUILDING_SCORE.find(building->function.id);
				if (scoreIt != ALIEN_BUILDING_SCORE.end())
				{
					state.weekScore.alienBuildingsDestroyed += scoreIt->second;
					state.totalScore.alienBuildingsDestroyed += scoreIt->second;
				}
				// As in the original game (UFO2P.EXE 0xb4095): destroying the Control Chamber
				// makes the aliens' next launch a mass attack on the city
				if (building->function.id == "BUILDINGFUNCTION_CONTROL_CHAMBER")
				{
					state.alienMassAttack = true;
				}
				building->collapse(state);
				for (auto v : returningVehicles)
				{
					v->addMission(state, VehicleMission::snooze(state, *v, 3 * TICKS_PER_SECOND));
				}
			}
			break;
		}
		case Battle::MissionType::AlienExtermination:
		{
			state.eventFromBattle = GameEventType::MissionCompletedBuildingNormal;
			state.missionLocationBattleBuilding = state.current_battle->mission_location_building;
			break;
		}
		case Battle::MissionType::BaseDefense:
		{
			if (state.current_battle->playerWon)
			{
				state.eventFromBattle = GameEventType::MissionCompletedBase;
				state.missionLocationBattleBuilding =
				    state.current_battle->mission_location_building;
			}
			else
			{
				auto building = state.current_battle->mission_location_building;
				state.eventFromBattle = GameEventType::BaseDestroyed;
				state.missionLocationBattleBuilding =
				    state.current_battle->mission_location_building;
				state.eventFromBattleText = building->base->name;
				building->base->die(state, false);
			}
			break;
		}
		case Battle::MissionType::RaidHumans:
		{
			state.eventFromBattle = GameEventType::MissionCompletedBuildingRaid;
			state.missionLocationBattleBuilding = state.current_battle->mission_location_building;
			if (state.current_battle->playerWon)
			{
				auto building = state.current_battle->mission_location_building;
				for (auto &u : building->researchUnlock)
				{
					u->forceComplete();
				}
				victory = building->victory;
				if (config().getBool("OpenApoc.NewFeature.CollapseRaidedBuilding"))
				{
					building->collapse(state);
					for (auto v : returningVehicles)
					{
						v->addMission(state,
						              VehicleMission::snooze(state, *v, 3 * TICKS_PER_SECOND));
					}
				}
			}
			break;
		}
		case Battle::MissionType::UfoRecovery:
		{
			state.eventFromBattle = GameEventType::MissionCompletedVehicle;
			auto vehicle = state.current_battle->mission_location_vehicle;
			for (auto &u : vehicle->type->researchUnlock)
			{
				u->forceComplete();
			}
			vehicle->die(state, true);
			break;
		}
	}

	if (victory)
	{
		state.eventFromBattle = GameEventType::GameWon;
	}

	state.current_battle = nullptr;

	// Remove all dead vehicles from the state
	state.cleanUpDeathNote();
}

sp<Base> Battle::getCurrentDefendedBase(GameState &state)
{
	if (state.current_battle->mission_type != Battle::MissionType::BaseDefense)
		return {};

	for (const auto &base : state.player_bases)
	{
		if (base.first == state.current_base.id)
			return base.second;
	}

	return {};
}

bool Battle::isBaseDefenseWithStorage(GameState &state, const FacilityType::Capacity capacityType)
{
	// Check if mission is base defense, and defended base has alien containment facility to store
	// live aliens from battle
	if (state.current_battle->mission_type != Battle::MissionType::BaseDefense)
		return false;

	const auto defendedBase = getCurrentDefendedBase(state);

	// If base not found
	if (!defendedBase)
		return false;

	const auto availableStorageAtBase = defendedBase->getCapacityTotal(capacityType) > 0;

	return availableStorageAtBase;
}

void Battle::loadResources(GameState &state)
{
	battle_map->loadTilesets(state);
	loadImagePacks(state);
	loadAnimationPacks(state);
}

void Battle::unloadResources(GameState &state)
{
	BattleMap::unloadTilesets(state);
	unloadImagePacks(state);
	unloadAnimationPacks(state);
}

void Battle::loadImagePacks(GameState &state)
{
	if (state.battle_unit_image_packs.size() > 0)
	{
		LogInfo("Image packs are already loaded.");
		return;
	}
	// Find out all image packs used by map's units and items
	std::set<UString> imagePacks;
	UString brainsucker = "bsk";
	bool brainsuckerFound = false;
	UString hyperworm = "hypr";
	UString multiworm = "multi";
	bool hyperwormFound = false;

	for (auto &o : participants)
	{
		for (auto &t : o->guard_types_reinforcements)
		{
			{
				auto packName = BattleUnitImagePack::getNameFromID(t->shadow_pack.id);
				if (imagePacks.find(packName) == imagePacks.end())
					imagePacks.insert(packName);
			}
			for (auto &pv : t->image_packs)
			{
				for (auto &ip : pv)
				{
					auto packName = BattleUnitImagePack::getNameFromID(ip.second.id);
					if (imagePacks.find(packName) == imagePacks.end())
						imagePacks.insert(packName);
					if (packName == hyperworm)
					{
						hyperwormFound = true;
					}
					if (!hyperwormFound && packName == multiworm)
					{
						imagePacks.insert(hyperworm);
						imagePacks.insert(hyperworm + "s");
						hyperwormFound = true;
					}
					if (packName == brainsucker)
					{
						brainsuckerFound = true;
					}
				}
			}
		}
	}

	for (auto &p : units)
	{
		auto &bu = p.second;
		{
			auto packName = BattleUnitImagePack::getNameFromID(bu->agent->type->shadow_pack.id);
			if (imagePacks.find(packName) == imagePacks.end())
				imagePacks.insert(packName);
		}
		for (auto &pv : bu->agent->type->image_packs)
		{
			for (auto &ip : pv)
			{
				auto packName = BattleUnitImagePack::getNameFromID(ip.second.id);
				if (imagePacks.find(packName) == imagePacks.end())
					imagePacks.insert(packName);
				if (packName == hyperworm)
				{
					hyperwormFound = true;
				}
				if (!hyperwormFound && packName == multiworm)
				{
					imagePacks.insert(hyperworm);
					imagePacks.insert(hyperworm + "s");
					hyperwormFound = true;
				}
				if (packName == brainsucker)
				{
					brainsuckerFound = true;
				}
			}
		}
		for (auto &ae : bu->agent->equipment)
		{
			{
				auto packName = BattleUnitImagePack::getNameFromID(ae->type->body_image_pack.id);
				if (imagePacks.find(packName) == imagePacks.end())
					imagePacks.insert(packName);
			}
			{
				auto packName = BattleUnitImagePack::getNameFromID(ae->type->held_image_pack.id);
				if (imagePacks.find(packName) == imagePacks.end())
					imagePacks.insert(packName);
			}
			if (!brainsuckerFound && ae->getPayloadType() && ae->getPayloadType()->damage_type &&
			    ae->getPayloadType()->damage_type->effectType ==
			        DamageType::EffectType::Brainsucker)
			{
				imagePacks.insert(brainsucker);
				imagePacks.insert(brainsucker + "s");
				brainsuckerFound = true;
			}
		}
	}
	for (auto &bi : items)
	{
		{
			auto packName = BattleUnitImagePack::getNameFromID(bi->item->type->body_image_pack.id);
			if (imagePacks.find(packName) == imagePacks.end())
				imagePacks.insert(packName);
		}
		{
			auto packName = BattleUnitImagePack::getNameFromID(bi->item->type->held_image_pack.id);
			if (imagePacks.find(packName) == imagePacks.end())
				imagePacks.insert(packName);
		}
	}
	// Load all used image packs
	for (auto &imagePackName : imagePacks)
	{
		if (imagePackName.length() == 0)
			continue;
		auto imagePackPath = BattleUnitImagePack::getImagePackPath() + "/" + imagePackName;
		LogInfo("Loading image pack \"{0}\" from \"{1}\"", imagePackName, imagePackPath);
		auto imagePack = mksp<BattleUnitImagePack>();
		if (!imagePack->loadImagePack(state, imagePackPath))
		{
			LogError("Failed to load image pack \"{0}\" from \"{1}\"", imagePackName,
			         imagePackPath);
			continue;
		}
		state.battle_unit_image_packs[format("{0}{1}", BattleUnitImagePack::getPrefix(),
		                                     imagePackName)] = imagePack;
		LogInfo("Loaded image pack \"{0}\" from \"{1}\"", imagePackName, imagePackPath);
	}
}

void Battle::unloadImagePacks(GameState &state)
{
	state.battle_unit_image_packs.clear();
	LogInfo("Unloaded all image packs.");
}

void Battle::loadAnimationPacks(GameState &state)
{
	if (state.battle_unit_animation_packs.size() > 0)
	{
		LogInfo("Animation packs are already loaded.");
		return;
	}
	// Find out all animation packs used by units
	std::set<UString> animationPacks;
	UString brainsucker = "bsk";
	bool brainsuckerFound = false;
	UString hyperworm = "hypr";
	UString multiworm = "multi";
	bool hyperwormFound = false;
	for (auto &o : participants)
	{
		for (auto &t : o->guard_types_reinforcements)
		{
			for (auto &ap : t->animation_packs)
			{
				auto packName = BattleUnitAnimationPack::getNameFromID(ap.id);
				if (animationPacks.find(packName) == animationPacks.end())
				{
					animationPacks.insert(packName);
				}
				if (packName == hyperworm)
				{
					hyperwormFound = true;
				}
				if (!hyperwormFound && packName == multiworm)
				{
					animationPacks.insert(hyperworm);
					hyperwormFound = true;
				}
				if (packName == brainsucker)
				{
					brainsuckerFound = true;
				}
			}
		}
	}
	for (auto &u : units)
	{
		for (auto &ap : u.second->agent->type->animation_packs)
		{
			auto packName = BattleUnitAnimationPack::getNameFromID(ap.id);
			if (animationPacks.find(packName) == animationPacks.end())
			{
				animationPacks.insert(packName);
			}
			if (packName == hyperworm)
			{
				hyperwormFound = true;
			}
			if (!hyperwormFound && packName == multiworm)
			{
				animationPacks.insert(hyperworm);
				hyperwormFound = true;
			}
			if (packName == brainsucker)
			{
				brainsuckerFound = true;
			}
		}
		if (!brainsuckerFound)
		{
			for (auto &e : u.second->agent->equipment)
			{
				if (e->getPayloadType() && e->getPayloadType()->damage_type &&
				    e->getPayloadType()->damage_type->effectType ==
				        DamageType::EffectType::Brainsucker)
				{
					animationPacks.insert(brainsucker);
					brainsuckerFound = true;
					break;
				}
			}
		}
	}
	// Load all used animation packs
	for (auto &animationPackName : animationPacks)
	{
		auto animationPackPath =
		    BattleUnitAnimationPack::getAnimationPackPath() + "/" + animationPackName;
		LogInfo("Loading animation pack \"{0}\" from \"{1}\"", animationPackName,
		        animationPackPath);
		auto animationPack = mksp<BattleUnitAnimationPack>();
		if (!animationPack->loadAnimationPack(state, animationPackPath))
		{
			LogError("Failed to load animation pack \"{0}\" from \"{1}\"", animationPackName,
			         animationPackPath);
			continue;
		}
		state.battle_unit_animation_packs[format("{0}{1}", BattleUnitAnimationPack::getPrefix(),
		                                         animationPackName)] = animationPack;
		LogInfo("Loaded animation pack \"{0}\" from \"{1}\"", animationPackName, animationPackPath);
	}
}

void Battle::unloadAnimationPacks(GameState &state)
{
	state.battle_unit_animation_packs.clear();
	LogInfo("Unloaded all animation packs.");
}

void Battle::saveMessages(GameState &state)
{
	if (!state.messages.empty())
	{
		state.cityMessages.clear();
		for (auto &m : state.messages)
		{
			state.cityMessages.push_back(m);
		}
		state.messages.clear();
	}
}

void Battle::loadMessages(GameState &state)
{
	state.messages.clear();
	if (!state.cityMessages.empty())
	{
		for (auto &m : state.cityMessages)
		{
			state.messages.push_back(m);
		}
		state.cityMessages.clear();
	}
}

const std::list<StateRef<Vehicle>> Battle::getPlayerVehicles(GameState &state)
{
	std::list<StateRef<Vehicle>> playerVehicles;
	const auto playerCraft = state.current_battle->player_craft;

	if (playerCraft)
	{
		playerVehicles.push_back(playerCraft);
	}

	if (config().getBool("OpenApoc.NewFeature.AllowNearbyVehicleLootPickup"))
	{
		if (state.current_battle->mission_type == Battle::MissionType::UfoRecovery)
		{
			StateRef<City> city;
			StateRef<Vehicle> location = state.current_battle->mission_location_vehicle;
			city = location->city;

			for (const auto &v : state.vehicles)
			{
				// Check every player owned vehicle located in city
				const auto isVehiclePlayerOwned = v.second->owner == state.player;
				const auto isVehicleInTheCity =
				    v.second->city == city && !v.second->currentBuilding;

				// Player's vehicle was already added and has priority
				const auto isVehiclePlayerCraft = v.first == playerCraft.id;

				if (!isVehiclePlayerOwned || !isVehicleInTheCity || isVehiclePlayerCraft)
				{
					continue;
				}

				if (glm::length(location->position - v.second->position) < VEHICLE_NEARBY_THRESHOLD)
				{
					playerVehicles.emplace_back(&state, v.first);
				}
			}
		}
		else
		{
			StateRef<Building> location = state.current_battle->mission_location_building;
			for (const auto &v : location->currentVehicles)
			{
				// Player's vehicle was already added and has priority
				if (v->owner == state.player && v != playerCraft)
				{
					playerVehicles.push_back(v);
				}
			}
		}
	}

	return playerVehicles;
}

const bool Battle::isCargoCarrierPresent(const std::list<StateRef<Vehicle>> &playerVehicles)
{
	for (const auto &v : playerVehicles)
	{
		if (v->getMaxCargo() > 0)
		{
			return true;
		}
	}

	return false;
}

const bool Battle::isBioCarrierPresent(const std::list<StateRef<Vehicle>> &playerVehicles)
{
	for (const auto &v : playerVehicles)
	{
		if (v->getMaxBio() > 0)
		{
			return true;
		}
	}

	return false;
}

int BattleScore::getLeadershipBonus()
{
	// As in the original game (TACP.EXE 0x234ea): heavy losses (a casualty penalty of 34 or more)
	// cancel the bonus rather than turn it negative
	if (casualtyPenalty * 30 < -1000)
	{
		return 0;
	}
	// The base is the score won from hostiles (0x2333a, 0x233eb): kills, and units left
	// unconscious, live aliens included. Score lost on non-hostile kills is left out.
	return (100 + 3 * casualtyPenalty) * (combatRating + liveAlienCaptured) / 100;
}

int BattleScore::getTotal()
{
	return getCombatRating() + casualtyPenalty + getLeadershipBonus() + liveAlienCaptured +
	       equipmentCaptured + equipmentLost;
}

UString BattleScore::getText()
{
	auto total = getTotal();
	if (total > 500)
	{
		return tr("Very Good");
	}
	else if (total > 200)
	{
		return tr("Good");
	}
	else if (total > 0)
	{
		return tr("OK");
	}
	else if (total > -200)
	{
		return tr("Poor");
	}
	else
	{
		return tr("Very Poor");
	}
}

} // namespace OpenApoc
