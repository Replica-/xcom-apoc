#include "game/state/city/city.h"
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/sound.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/city/scenery.h"
#include "game/state/city/vehicle.h"
#include "game/state/gamestate.h"
#include "game/state/rules/city/citycommonimagelist.h"
#include "game/state/rules/city/scenerytiletype.h"
#include "game/state/rules/city/vequipmenttype.h"
#include "game/state/rules/doodadtype.h"
#include "game/state/shared/doodad.h"
#include "game/state/shared/projectile.h"
#include "game/state/tilemap/collision.h"
#include "game/state/tilemap/tilemap.h"
#include "game/state/tilemap/tileobject_projectile.h"
#include "game/state/tilemap/tileobject_scenery.h"
#include "game/state/tilemap/tileobject_vehicle.h"
#include <algorithm>
#include <functional>
#include <future>
#include <glm/glm.hpp>
#include <limits>

namespace OpenApoc
{

// Most a vehicle can be repaired in an hour, in a repair bay or at an organisation's building
static const int VEHICLE_REPAIR_MAX = 12;

// An ordered list of the types drawn in each layer
// Within the same layer these are ordered by a calculated z based on the 'center' position
static std::vector<std::set<TileObject::Type>> layerMap = {
    // Draw all scenery first, then put stuff on top of that
    {TileObject::Type::Scenery, TileObject::Type::Doodad, TileObject::Type::Vehicle},
    {TileObject::Type::Projectile, TileObject::Type::Shadow},
};

City::~City()
{
	// Note due to backrefs to Tile*s etc. we need to destroy all tile objects
	// before the TileMap
	for (auto &p : this->projectiles)
	{
		if (p->tileObject)
			p->tileObject->removeFromMap();
		p->tileObject = nullptr;
	}
	this->projectiles.clear();
	for (auto &s : this->scenery)
	{
		if (s->tileObject)
			s->tileObject->removeFromMap();
		s->tileObject = nullptr;
		s->overlayDoodad = nullptr;
		s->city.clear();
		s->building.clear();
		s->clearSupportedParts();
	}
	for (auto &b : this->buildings)
	{
		b->currentVehicles.clear();
		b->currentAgents.clear();
		b->city.clear();
		b->base.clear();
	}
}

void City::initCity(GameState &state)
{
	if (this->map)
	{
		LogError("Called on city with existing map");
		return;
	}
	this->map.reset(new TileMap(this->size, VELOCITY_SCALE_CITY,
	                            {VOXEL_X_CITY, VOXEL_Y_CITY, VOXEL_Z_CITY}, layerMap));
	for (auto &s : this->scenery)
	{
		s->city = {&state, id};
		if (!s->destroyed)
		{
			this->map->addObjectToMap(s);
		}
		if (!s->building)
		{
			continue;
		}
		if (s->type->isLandingPad)
		{
			s->building->landingPadLocations.insert(s->initialPosition);
		}
		if ((s->type->connection[0] || s->type->connection[1] || s->type->connection[2] ||
		     s->type->connection[3]) &&
		    s->type->road_type == SceneryTileType::RoadType::Terminal)
		{
			if (s->building->carEntranceLocation.x != -1)
			{
				LogWarning("Building has multiple car entrances? {0}", s->building->name);
			}
			s->building->carEntranceLocation = s->initialPosition;
			// crew quarters is the closest to camera spot with vehicle access
			if (s->initialPosition.z > s->building->crewQuarters.z ||
			    (s->initialPosition.z == s->building->crewQuarters.z &&
			     s->initialPosition.y > s->building->crewQuarters.y) ||
			    (s->initialPosition.z == s->building->crewQuarters.z &&
			     s->initialPosition.y == s->building->crewQuarters.y &&
			     s->initialPosition.x > s->building->crewQuarters.x))
			{
				s->building->crewQuarters = s->initialPosition;
			}
		}
	}

	int subtotalIncome = 0;
	for (auto &b : this->buildings)
	{
		if (b->landingPadLocations.empty())
		{
			LogError("Building {0} has no landing pads", b.id);
		}
		LogInfo("Building {0} has {1} landing pads:", b.id,
		        (unsigned)b->landingPadLocations.size());
		for (auto &loc : b->landingPadLocations)
		{
			LogInfo("Pad: {0}", loc);
		}
		LogInfo("Car: {0}", b->carEntranceLocation);
		if (b->crewQuarters == Vec3<int>{-1, -1, -1})
		{
			LogWarning("Building {0} has no car exit?", b.id);
			b->crewQuarters = {(b->bounds.p0.x + b->bounds.p1.x) / 2,
			                   (b->bounds.p0.y + b->bounds.p1.y) / 2, 2};
		}
		LogInfo("Crew Quarters: {0}", b->crewQuarters);
		if (b->function.id == "BUILDINGFUNCTION_SPACE_PORT")
		{
			spaceports.emplace_back(&state, b.id);
		}
		b->owner->buildings.emplace_back(&state, b.id);

		populationWorking += b->currentWorkforce;
		populationUnemployed += b->maximumWorkforce - b->currentWorkforce;
		subtotalIncome += b->currentWage;
	}
	averageWage = (populationWorking) ? subtotalIncome / populationWorking : 0;
	populationUnemployed += 500; // original adjustment

	for (auto &p : this->projectiles)
	{
		this->map->addObjectToMap(p);
	}
	for (auto &d : this->doodads)
	{
		this->map->addObjectToMap(d);
	}
	for (auto &p : this->portals)
	{
		this->map->addObjectToMap(p);
	}
}

int City::getRoadSegmentID(const Vec3<int> &position) const
{
	return tileToRoadSegmentMap.at(position.z * map->size.x * map->size.y +
	                               position.y * map->size.x + position.x);
}

const RoadSegment &City::getRoadSegment(const Vec3<int> &position) const
{
	return roadSegments.at(tileToRoadSegmentMap.at(position.z * map->size.x * map->size.y +
	                                               position.y * map->size.x + position.x));
}

void City::notifyRoadChange(const Vec3<int> &position, bool intact)
{
	auto segId = getRoadSegmentID(position);
	if (segId != -1)
	{
		roadSegments.at(segId).notifyRoadChange(position, intact);
	}
}

void City::handleProjectileHit(GameState &state, sp<Projectile> projectile, bool displayDoodad,
                               bool playSound, bool expired)
{
	if (displayDoodad && projectile->doodadType)
	{
		placeDoodad(projectile->doodadType, projectile->position);
	}

	if (playSound && projectile->impactSfx && (!expired || projectile->splitIntoTypesCity.empty()))
	{
		fw().soundBackend->playSample(projectile->impactSfx, projectile->position);
	}
	if (expired)
	{
		std::set<sp<Sample>> fireSounds;
		for (auto &p : projectile->splitIntoTypesCity)
		{
			auto direction = (float)randBoundsInclusive(state.rng, 0, 628) / 100.0f;
			auto velocity = glm::normalize(
			    VehicleType::directionToVector(VehicleType::getDirectionLarge(direction)));
			velocity *= p->speed * PROJECTILE_VELOCITY_MULTIPLIER;
			auto newProj = mksp<Projectile>(
			    p->guided ? Projectile::Type::Missile : Projectile::Type::Beam,
			    projectile->firerVehicle, projectile->trackedVehicle, projectile->targetPosition,
			    projectile->position, velocity, p->turn_rate, p->ttl, p->damage, 0, 0, p->tail_size,
			    p->projectile_sprites, p->impact_sfx, p->explosion_graphic,
			    state.city_common_image_list->projectileVoxelMap, p->stunTicks, p->splitIntoTypes,
			    projectile->manualFire);
			map->addObjectToMap(newProj);
			projectiles.insert(newProj);
			if (p->fire_sfx)
			{
				fireSounds.insert(p->fire_sfx);
			}
		}
		for (auto &s : fireSounds)
		{
			fw().soundBackend->playSample(s, projectile->position);
		}
	}
	projectiles.erase(projectile);
}

void City::update(GameState &state, unsigned int ticks)
{
	/* FIXME: Temporary 'get something working' HACK
	 * Every now and then give a landed vehicle a new 'goto random building' mission, so there's
	 * some activity in the city*/
	std::uniform_int_distribution<int> bld_distribution(0, (int)this->buildings.size() - 1);

	// Need to use a 'safe' iterator method (IE keep the next it before calling ->update)
	// as update() calls can erase it's object from the lists

	for (auto it = this->projectiles.begin(); it != this->projectiles.end();)
	{
		auto p = *it++;
		// Projectile can die here
		p->update(state, ticks);
	}
	// Since projectiles can kill projectiles just kill everyone in the end
	std::set<std::tuple<sp<Projectile>, bool, bool>> deadProjectiles;
	for (auto &p : projectiles)
	{
		auto c = p->checkProjectileCollision(*map);
		if (c)
		{
			bool displayDoodad = true;
			bool playSound = true;
			switch (c.obj->getType())
			{
				case TileObject::Type::Vehicle:
				{
					auto vehicle = std::static_pointer_cast<TileObjectVehicle>(c.obj)->getVehicle();
					displayDoodad = !vehicle->handleCollision(state, c, playSound);
					break;
				}
				case TileObject::Type::Scenery:
				{
					auto sceneryTile = std::static_pointer_cast<TileObjectScenery>(c.obj);
					displayDoodad = !sceneryTile->getOwner()->handleCollision(state, c);
					playSound = displayDoodad;
					break;
				}
				case TileObject::Type::Projectile:
				{
					deadProjectiles.emplace(
					    std::static_pointer_cast<TileObjectProjectile>(c.obj)->getProjectile(),
					    true, true);
					break;
				}
				default:
					LogError("Collision with non-collidable object");
			}
			deadProjectiles.emplace(c.projectile->shared_from_this(), displayDoodad, playSound);
		}
	}
	// Kill projectiles that collided
	for (auto &p : deadProjectiles)
	{
		std::get<0>(p)->die(state, std::get<1>(p), std::get<2>(p));
	}

	for (auto &s : this->scenery)
	{
		s->update(state, ticks);
	}
	for (auto it = this->doodads.begin(); it != this->doodads.end();)
	{
		auto d = *it++;
		d->update(state, ticks);
	}

	for (auto it = this->portals.begin(); it != this->portals.end();)
	{
		auto p = *it++;
		p->update(state, ticks);
	}
}

void City::hourlyLoop(GameState &state)
{
	repairVehicles(state);
	updateInfiltration(state);
}

void City::dailyLoop(GameState &state)
{
	// The original doesn't rebuild during the day: buildings are rebuilt when the city starts
	// (rebuildBuildings)
	if (state.cities["CITYMAP_ALIEN"] != shared_from_this())
	{
		// check if employment situation changes in the building
		for (auto &b : buildings)
		{
			b->updateWorkforce();
		}
	}
}

bool City::canPlacePortal(Vec3<int> position) const
{
	// Tiles off the original's map, or off OpenApoc's, count as empty
	const int lo = PORTAL_MAP_OFFSET, hi = PORTAL_MAP_OFFSET + PORTAL_MAP_SIZE;
	for (int z = position.z - 1; z <= position.z + 1; z++)
	{
		for (int y = position.y - 1; y <= position.y + 1; y++)
		{
			for (int x = position.x - 1; x <= position.x + 1; x++)
			{
				Vec3<int> tile = {x, y, z};
				if (x < lo || x >= hi || y < lo || y >= hi || !map->tileIsValid(tile))
				{
					continue;
				}
				for (auto &o : map->getTile(tile)->ownedObjects)
				{
					if (o->getType() == TileObject::Type::Scenery)
					{
						return false;
					}
				}
			}
		}
	}
	return true;
}

void City::generatePortals(GameState &state)
{
	auto addPortal = [&](Vec3<int> anchor)
	{
		auto doodad = mksp<Doodad>((Vec3<float>)anchor + Vec3<float>{0.5f, 0.5f, 0.5f},
		                           StateRef<DoodadType>{&state, "DOODAD_6_DIMENSION_GATE"});
		doodad->voxelMap = state.city_common_image_list->portalVoxelMap;
		map->addObjectToMap(doodad);
		this->portals.push_back(doodad);
	};
	const int lo = PORTAL_MAP_OFFSET;

	if (portals.empty() && initial_portals.empty())
	{
		// A new game (0x6eb10, three times): each gate's anchor goes anywhere on the original's
		// map with room for the 2-tile gate (0 to 97 across, levels 2 to 7), as long as no
		// scenery is within a tile of it. The original tries until it finds a spot.
		for (int p = 0; p < 3; p++)
		{
			for (int i = 0; i < 100000; i++)
			{
				Vec3<int> pos = {randBoundsInclusive(state.rng, 0, 99),
				                 randBoundsInclusive(state.rng, 0, 99),
				                 randBoundsInclusive(state.rng, 0, 6) + 2};
				if (pos.z + 2 >= 10 || pos.y + 2 >= 100 || pos.x + 2 >= 100)
				{
					continue;
				}
				pos += Vec3<int>{lo, lo, 0};
				if (canPlacePortal(pos))
				{
					addPortal(pos);
					break;
				}
			}
		}
		return;
	}
	if (!portals.empty() && this->id == "CITYMAP_HUMAN")
	{
		// Each time the UFO launch timer runs out (0x70790), each gate gets 5 tries at a spot
		// up to 2 x week + 15 tiles away on each axis, up to 10 tiles past the original map's
		// edges, on levels 2 to 8. If all 5 are blocked it stays.
		const int range = portalMoveRange(state.gameTime.getWeek());
		std::vector<Vec3<int>> anchors;
		for (auto &p : portals)
		{
			anchors.push_back({(int)floorf(p->position.x), (int)floorf(p->position.y),
			                   (int)floorf(p->position.z)});
			p->remove(state);
		}
		portals.clear();
		for (auto anchor : anchors)
		{
			auto roll = [&](int from)
			{
				int v;
				do
				{
					v = from - range + randBoundsInclusive(state.rng, 0, 2 * range);
				} while (v > lo + 110 || v < lo - 10);
				return v;
			};
			for (int attempt = 0; attempt < 5; attempt++)
			{
				Vec3<int> pos;
				pos.x = roll(anchor.x);
				pos.y = roll(anchor.y);
				pos.z = randBoundsInclusive(state.rng, 0, 6) + 2;
				if (canPlacePortal(pos))
				{
					anchor = pos;
					break;
				}
			}
			addPortal(anchor);
		}
		return;
	}
	if (portals.empty())
	{
		// The alien city's gates are fixed (0x6ee50)
		for (auto &p : initial_portals)
		{
			addPortal(p);
		}
		cityViewScreenCenter = pickRandom(state.rng, initial_portals);
	}
}

void City::updateInfiltration(GameState &state)
{
	// As in the original game, aliens in every building grow (UFO2P.EXE 0x6f3c0), then aliens in
	// every building may move (0x6f800)
	for (auto &b : buildings)
	{
		b->alienGrowth(state);
	}
	for (auto &b : buildings)
	{
		b->alienMovement(state);
	}
}

int City::rebuildBuildings(GameState &state)
{
	// Tiles that differ from the starting map
	std::map<Vec3<int>, sp<Scenery>> changed;
	for (auto &s : scenery)
	{
		auto it = initial_tiles.find(s->initialPosition);
		if (it == initial_tiles.end())
		{
			continue;
		}
		if (!s->isAlive() || s->damaged || s->type != it->second)
		{
			changed[s->initialPosition] = s;
		}
	}
	if (changed.empty())
	{
		return 0;
	}

	// Each organisation restores up to its rebuilding rate of tiles inside its buildings' bounds,
	// level by level, then building by building in the original's order, then column by column
	// across the building. Each tile costs 1000 x its type's value, with no check that the owner
	// can pay. X-COM isn't charged.
	std::map<StateRef<Organisation>, int> remaining;
	auto player = state.getPlayer();
	int restored = 0;
	for (int z = 1; z <= 10; z++)
	{
		for (auto &b : buildings)
		{
			auto owner = b->owner;
			if (!owner)
			{
				continue;
			}
			auto left = remaining.find(owner);
			if (left == remaining.end())
			{
				left = remaining.emplace(owner, (int)owner->rebuildingRate).first;
			}
			for (int x = b->bounds.p0.x; x < b->bounds.p1.x; x++)
			{
				for (int y = b->bounds.p0.y; y < b->bounds.p1.y && left->second > 0; y++)
				{
					auto it = changed.find({x, y, z});
					if (it == changed.end())
					{
						continue;
					}
					auto s = it->second;
					changed.erase(it);
					left->second--;
					if (owner != player)
					{
						owner->balance -= 1000 * initial_tiles[s->initialPosition]->value;
					}
					s->repair(state);
					restored++;
				}
			}
		}
	}
	return restored;
}

void City::repairScenery(GameState &state, bool debugRepair)
{
	// Work Around to Save Cost Modifier and max Tile Repair to .conf File w/o user Input to enable
	// Manual Editing
	// TODO: Remove this once These Settings are available in the more Options Menu
	config().set("OpenApoc.Mod.SceneryRepairCostFactor",
	             config().getFloat("OpenApoc.Mod.SceneryRepairCostFactor"));
	config().set("OpenApoc.Mod.MaxTileRepair", config().getInt("OpenApoc.Mod.MaxTileRepair"));

	// Step 01: Repair damaged scenery one by one
	std::list<sp<Scenery>> sceneryToUndamage;
	for (auto &s : scenery)
	{
		if (s->damaged && s->isAlive())
		{
			sceneryToUndamage.push_back(s);
		}
	}
	for (auto &s : sceneryToUndamage)
	{
		auto initialType = initial_tiles[s->initialPosition];
		auto owner = s->building && !initialType->commonProperty ? s->building->owner
		                                                         : state.getGovernment();
		if (owner->balance > initialType->value)
		{
			owner->balance -= initialType->value;
			s->damaged = false;
			s->type = initialType;
			if (s->type->tile_type == SceneryTileType::TileType::Road)
			{
				notifyRoadChange(s->initialPosition, true);
			}
		}
	}

	std::set<sp<OpenApoc::Vehicle>> constructionVehicles = findConstructionVehicles(state);
	bool ownBuildingsOnly = true;

	while (!constructionVehicles.empty() || debugRepair)
	{
		// Step 02: Repair destroyed scenery
		LogInfo("Repair Cycle starting");
		std::set<sp<Scenery>> sceneryToRepair;
		for (auto &s : scenery)
		{
			if (!s->isAlive())
			{
				sceneryToRepair.insert(s);
			}
		}

		std::queue<sp<Scenery>> repairQueue;
		// Find all scenery which should be repaired this night and add them to the repair Queue
		// Allows repair for all Scenery which does not need support or has valid support below
		while (!sceneryToRepair.empty())
		{
			std::set<sp<Scenery>> repairedTogether;
			std::set<Vec3<int>> addedPositions;
			auto nextScenery = *sceneryToRepair.begin();
			repairedTogether.insert(nextScenery);
			sceneryToRepair.erase(nextScenery);

			std::string pos = std::to_string(nextScenery->initialPosition.x) + ", " +
			                  std::to_string(nextScenery->initialPosition.y) + ", " +
			                  std::to_string(nextScenery->initialPosition.z);
			LogInfo("Currently Processing Tile: " + pos);

			if (nextScenery->supportedBy.empty())
			{
				LogInfo("Tile at " + pos +
				        " is has no support requirement, adding to repair queue");
				repairQueue.push(nextScenery);
			}
			else
			{
				for (auto &p : nextScenery->supportedBy)
				{
					auto &support = map->getTile(p)->presentScenery;

					if (!support || !support->isAlive())
					{
						LogInfo("Tile at " + pos + " has no support due to destroyed tile below");
					}
					else
					{
						LogInfo("Tile at " + pos + " has support below, adding to repair queue");
						repairQueue.push(nextScenery);
					}
				}
			}
		}

		int tilesRepaired = 0;
		// Actually start repairing as long as enought funds and construction vehicles are available
		// this night
		while (!repairQueue.empty())
		{
			auto &s = repairQueue.front();
			auto initialType = initial_tiles[s->initialPosition];
			auto buildingOwner = s->building && !initialType->commonProperty
			                         ? s.get()->building->owner
			                         : state.getGovernment();

			// search for available construction vehicles
			sp<OpenApoc::Vehicle> currentVehicle = NULL;
			if (ownBuildingsOnly)
			{
				for (auto &v : constructionVehicles)
				{
					if (v->owner == buildingOwner)
					{
						currentVehicle = v;
						break;
					}
				}
			}
			else
			{
				for (auto &v : constructionVehicles)
				{
					// if relation is friendly or allied, help them bros out
					if (buildingOwner->getRelationTo(v->owner) > +24.0f)
					{
						currentVehicle = v;
						break;
					}
				}
			}
			// check if sufficient funds are available, the tile is still dead and a construction
			// vehicle is available
			if (buildingOwner->balance < initialType->value || s->isAlive() ||
			    (currentVehicle == NULL && !debugRepair))
			{
				repairQueue.pop();
				continue;
			}
			else
			{
				// pay
				buildingOwner->balance -=
				    initialType->value * config().getFloat("OpenApoc.Mod.SceneryRepairCostFactor");
				// repair
				s->repair(state);
				// delete out of list to prevent repairing again
				repairQueue.pop();
				tilesRepaired++;
				if (currentVehicle &&
				    currentVehicle->tilesRepaired++ > config().getInt("OpenApoc.Mod.MaxTileRepair"))
				{
					constructionVehicles.erase(currentVehicle);
				}
			}
		}
		// No Tiles repaired in last iteration due to no funds or vehicle match, look to help
		// allies, otherwise break
		if (tilesRepaired <= 0 || debugRepair)
		{
			if (ownBuildingsOnly && !debugRepair)
			{
				ownBuildingsOnly = false;
				continue;
			}
			else
			{
				break;
			}
		}
	}

	// Reset Vehicles to be ready for the next repair cycle
	constructionVehicles = findConstructionVehicles(state);
	for (auto &v : constructionVehicles)
	{
		v->tilesRepaired = 0;
	}

	LogInfo("Repair Cycle Complete");
}

std::set<sp<OpenApoc::Vehicle>> City::findConstructionVehicles(GameState &state)
{
	std::set<sp<OpenApoc::Vehicle>> constructionVehicles;
	// find available construction vehicles
	for (auto &v : state.vehicles)
	{
		if (v.second->name.find("Construction") != std::string::npos && !v.second->crashed)
		{
			constructionVehicles.insert(v.second);
		}
	}

	return constructionVehicles;
}

void City::repairVehicles(GameState &state [[maybe_unused]])
{
	for (auto &b : buildings)
	{
		// X-COM's vehicles are repaired in repair bays, as in the original game (UFO2P.EXE
		// 0x6ca40): every hour, each damaged vehicle at the base gains
		// 12 x repair bays / damaged vehicles, at least 1 and at most 12. A bay's 12 points are its
		// capacity, so this is capacity / damaged vehicles.
		if (b->base)
		{
			int repairPoints = b->base->getCapacityTotal(FacilityType::Capacity::Repair);
			if (repairPoints == 0)
			{
				continue;
			}
			std::list<StateRef<Vehicle>> vehiclesToRepair;
			for (auto &v : b->currentVehicles)
			{
				if (v->homeBuilding == v->currentBuilding && v->getHealth() < v->getMaxHealth())
				{
					vehiclesToRepair.push_back(v);
				}
			}
			if (!vehiclesToRepair.empty())
			{
				int repairPerVehicle =
				    std::clamp(repairPoints / (int)vehiclesToRepair.size(), 1, VEHICLE_REPAIR_MAX);
				for (auto &v : vehiclesToRepair)
				{
					auto veh = v;
					veh->health += std::min(repairPerVehicle, v->getMaxHealth() - v->getHealth());
				}
			}
		}
		// Corps get repaired by 12 flat
		else
		{
			for (auto &v : b->currentVehicles)
			{
				if (v->homeBuilding == v->currentBuilding)
				{
					int repair = std::min(VEHICLE_REPAIR_MAX, v->getMaxHealth() - v->getHealth());
					auto veh = v;
					veh->health += repair;
				}
			}
		}
	}
}

void City::initialSceneryLinkUp()
{
	LogWarning("Begun scenery link up!");
	auto &mapref = *map;

	for (auto &s : this->scenery)
	{
		if (!s->destroyed)
		{
			s->queueCollapse();
		}
	}

	for (int z = 0; z < mapref.size.z; z++)
	{
		for (auto &s : this->scenery)
		{
			if ((int)s->currentPosition.z == z && !s->destroyed && s->findSupport())
			{
				s->cancelCollapse();
			}
		}
	}
	LogWarning("Begun scenery link up cycle!");
	bool foundSupport;
	// First support without clinging to establish proper links
	do
	{
		foundSupport = false;
		for (auto &s : this->scenery)
		{
			if (!s->willCollapse())
			{
				continue;
			}
			if (s->findSupport(false))
			{
				s->cancelCollapse();
				foundSupport = true;
			}
		}
	} while (foundSupport);
	// Then cling remaining items
	do
	{
		foundSupport = false;
		for (auto &s : this->scenery)
		{
			if (!s->willCollapse())
			{
				continue;
			}
			if (s->findSupport(true))
			{
				s->cancelCollapse();
				foundSupport = true;
			}
		}
	} while (foundSupport);

	// Report unlinked parts
	for (auto &mp : this->scenery)
	{
		if (mp->willCollapse())
		{
			auto pos = mp->tileObject->getOwningTile()->position;
			LogWarning("SC {0} at {1} is UNLINKED", mp->type.id, pos);
		}
	}

	LogWarning("Attempting link up of unlinked parts");
	do
	{
		foundSupport = false;
		for (auto &s : this->scenery)
		{
			if (!s->willCollapse())
			{
				continue;
			}
			if (s->attachToSomething())
			{
				s->cancelCollapse();
				foundSupport = true;
			}
		}
	} while (foundSupport);

	// Report unlinked parts
	for (auto &mp : this->scenery)
	{
		if (mp->willCollapse())
		{
			auto pos = mp->tileObject->getOwningTile()->position;
			LogWarning("SC {0} at {1} is going to fall", mp->type.id, pos);
		}
	}

	mapref.updateAllCityInfo();
	LogWarning("Link up finished!");
}

sp<Doodad> City::placeDoodad(StateRef<DoodadType> type, Vec3<float> position)
{
	auto doodad = mksp<Doodad>(position, type);
	map->addObjectToMap(doodad);
	this->doodads.push_back(doodad);
	return doodad;
}

sp<Vehicle> City::createVehicle(GameState &state, StateRef<VehicleType> type,
                                StateRef<Organisation> owner)
{
	auto v = mksp<Vehicle>();
	v->type = type;
	if (owner == state.getPlayer())
	{
		// As in the original game, X-COM's vehicles are numbered 1, 2, 3... per type,
		// separately from the other organisations' vehicles
		if (type->numCreatedByPlayer == 0)
		{
			// Saves from before this counter existed: start after the vehicles X-COM owns
			for (const auto &existing : state.vehicles)
			{
				if (existing.second->owner == owner && existing.second->type == type)
				{
					type->numCreatedByPlayer++;
				}
			}
		}
		v->name = format("{0} {1}", type->name, ++type->numCreatedByPlayer);
	}
	else
	{
		v->name = format("{0} {1}", type->name, ++type->numCreated);
	}
	v->city = {&state, id};
	v->owner = owner;
	v->health = type->health;
	v->strategyImages = state.city_common_image_list->strategyImages;
	v->owner = owner;
	v->setupMover();

	// Vehicle::equipDefaultEquipment uses the state reference from itself, so make sure the
	// vehicle table has the entry before calling it
	UString vID = Vehicle::generateObjectID(state);
	state.vehicles[vID] = v;

	return v;
}
sp<Vehicle> City::createVehicle(GameState &state, StateRef<VehicleType> type,
                                StateRef<Organisation> owner, StateRef<Building> building)
{
	if (building->city.id != id)
	{
		LogError("Adding vehicle to a building in a different city?");
		return nullptr;
	}
	auto v = createVehicle(state, type, owner);

	v->enterBuilding(state, building);

	return v;
}

sp<Vehicle> City::placeVehicle(GameState &state, StateRef<VehicleType> type,
                               StateRef<Organisation> owner)
{
	auto v = createVehicle(state, type, owner);
	v->equipDefaultEquipment(state);
	return v;
}

sp<Vehicle> City::placeVehicle(GameState &state, StateRef<VehicleType> type,
                               StateRef<Organisation> owner, StateRef<Building> building)
{
	if (building->city.id != id)
	{
		LogError("Adding vehicle to a building in a different city?");
		return nullptr;
	}
	auto v = placeVehicle(state, type, owner);

	v->enterBuilding(state, building);

	return v;
}

sp<Vehicle> City::placeVehicle(GameState &state, StateRef<VehicleType> type,
                               StateRef<Organisation> owner, Vec3<float> position, float facing)
{
	auto v = placeVehicle(state, type, owner);

	v->leaveBuilding(state, position, facing);

	return v;
}

template <> sp<City> StateObject<City>::get(const GameState &state, const UString &id)
{
	auto it = state.cities.find(id);
	if (it == state.cities.end())
	{
		LogError("No citymap matching ID \"{0}\"", id);
		return nullptr;
	}
	return it->second;
}

template <> const UString &StateObject<City>::getPrefix()
{
	static UString prefix = "CITYMAP_";
	return prefix;
}
template <> const UString &StateObject<City>::getTypeName()
{
	static UString name = "City";
	return name;
}

template <> const UString &StateObject<City>::getId(const GameState &state, const sp<City> ptr)
{
	static const UString emptyString = "";
	for (auto &c : state.cities)
	{
		if (c.second == ptr)
		{
			return c.first;
		}
	}
	LogError("No city matching pointer {0:p}", static_cast<void *>(ptr.get()));
	return emptyString;
}

void City::accuracyAlgorithmCity(GameState &state, Vec3<float> firePosition, Vec3<float> &target,
                                 int spread)
{
	// UFO2P.EXE 0x5bed0: the miss is Gaussian, scaled by the distance x spread / 1000, and a
	// third of it goes up or down
	float dispersion = std::max(0, spread);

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

	// Misses can go both ways on the axis
	auto diffVertical =
	    Vec3<float>{length_vector * delta.x * delta.z, length_vector * delta.y * delta.z,
	                -length_vector * (delta.x * delta.x + delta.y * delta.y)} *
	    k1;
	auto diffHorizontal = Vec3<float>{-delta.y, delta.x, 0.0f} * k2;
	auto diff = (diffVertical + diffHorizontal) * Vec3<float>{1.0f, 1.0f, 0.33f};

	target += diff;
}

void RoadSegment::notifyRoadChange(const Vec3<int> &position, bool newIntact)
{
	for (size_t i = 0; i < tilePosition.size(); i++)
	{
		if (tilePosition.at(i) == position)
		{
			tileIntact.at(i) = newIntact;
			break;
		}
	}
	intact = true;
	for (size_t i = 0; i < tileIntact.size(); i++)
	{
		if (!tileIntact[i])
		{
			intact = false;
			break;
		}
	}
}

void RoadSegment::finalizeStats()
{
	length = (int)tilePosition.size();
	intact = true;
	tileIntact.resize(length, true);
	if (empty())
	{
		return;
	}
	middle = tilePosition.at(length / 2);
}

bool RoadSegment::empty() const { return tilePosition.empty(); }

const Vec3<int> &RoadSegment::getFirst() const { return tilePosition[0]; }

const Vec3<int> &RoadSegment::getLast() const { return tilePosition[length - 1]; }

const Vec3<int> &RoadSegment::getByConnectID(int id) const
{
	return id == 0 ? getFirst() : getLast();
}

bool RoadSegment::getIntactFirst() const { return tileIntact[0]; }

bool RoadSegment::getIntactLast() const { return tileIntact[length - 1]; }

bool RoadSegment::getIntactByConnectID(int id) const
{
	return id == 0 ? getIntactFirst() : getIntactLast();
}

bool RoadSegment::getIntactByTile(const Vec3<int> &position) const
{
	for (size_t i = 0; i < tilePosition.size(); i++)
	{
		if (tilePosition[i] == position)
		{
			return tileIntact[i];
		}
	}
	LogError("Invalid position supplied to getIntactByTile");
	return false;
}

RoadSegment::RoadSegment(Vec3<int> tile) { tilePosition.emplace_back(tile); }

RoadSegment::RoadSegment(Vec3<int> tile, int connection) : RoadSegment(tile)
{
	connections.emplace_back(connection);
}

} // namespace OpenApoc
