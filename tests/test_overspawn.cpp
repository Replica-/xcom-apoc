// Headless check of the Overspawn (no window, no audio): its extracted vehicle type and frames,
// the Alien Mothership dropping it, its walk, eating its way into a building, and other craft
// firing at it whatever their relations.
#include "framework/configfile.h"
#include "framework/data.h"
#include "framework/framework.h"
#include "framework/image.h"
#include "framework/logger.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/scenery.h"
#include "game/state/city/vehicle.h"
#include "game/state/city/vehiclemission.h"
#include "game/state/gamestate.h"
#include "game/state/gametime.h"
#include "game/state/rules/city/scenerytiletype.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/shared/organisation.h"
#include "game/state/tilemap/tilemap.h"
#include "game/state/tilemap/tileobject_scenery.h"
#include "game/state/tilemap/tileobject_vehicle.h"
#include <glm/geometric.hpp>
#include <iostream>

using namespace OpenApoc;

namespace
{
int failures = 0;

bool check(bool cond, const std::string &what)
{
	std::cout << (cond ? "  PASS: " : "  FAIL: ") << what << "\n";
	if (!cond)
	{
		failures++;
	}
	return cond;
}

int solidTilesIn(City &city, const Building &b)
{
	int count = 0;
	for (int x = b.bounds.p0.x; x < b.bounds.p1.x; x++)
	{
		for (int y = b.bounds.p0.y; y < b.bounds.p1.y; y++)
		{
			for (int z = 2; z < 5; z++)
			{
				for (auto &obj : city.map->getTile(x, y, z)->ownedObjects)
				{
					if (obj->getType() != TileObject::Type::Scenery)
					{
						continue;
					}
					auto sc = std::static_pointer_cast<TileObjectScenery>(obj)->getOwner();
					if (sc->isAlive() && sc->type->walk_mode == SceneryTileType::WalkMode::None)
					{
						count++;
					}
				}
			}
		}
	}
	return count;
}

bool streetTile(City &city, int x, int y)
{
	if (!city.map->tileIsValid(x, y, 2))
	{
		return false;
	}
	for (int z = 2; z < 5; z++)
	{
		for (auto &obj : city.map->getTile(x, y, z)->ownedObjects)
		{
			if (obj->getType() == TileObject::Type::Scenery &&
			    std::static_pointer_cast<TileObjectScenery>(obj)->getOwner()->type->walk_mode ==
			        SceneryTileType::WalkMode::None)
			{
				return false;
			}
		}
	}
	return true;
}

sp<Vehicle> findOverspawn(GameState &state)
{
	for (auto &v : state.vehicles)
	{
		if (v.second->type->eatsScenery)
		{
			return v.second;
		}
	}
	return nullptr;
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
	Framework fw("OpenApoc", false);

	auto state = mksp<GameState>();
	if (!check(state->loadGame(config().getString("common")) &&
	               state->loadGame(config().getString("gamestate")),
	           "game state loads"))
	{
		return EXIT_FAILURE;
	}
	state->startGame();
	state->initState();

	std::cout << "Vehicle type\n";
	auto typeIt = state->vehicle_types.find("VEHICLETYPE_OVERSPAWN");
	if (!check(typeIt != state->vehicle_types.end(), "the Overspawn vehicle type is extracted"))
	{
		std::cout << "SOME CHECKS FAILED\n";
		return EXIT_FAILURE;
	}
	auto type = typeIt->second;
	check(type->eatsScenery && type->type == VehicleType::Type::ATV && type->health == 1800 &&
	          type->armour[VehicleType::ArmourDirection::Front] == 17 && type->top_speed == 4,
	      "it walks, eats scenery, and has 1800 constitution, armour 17 and speed 4");
	using D = VehicleType::Direction;
	bool framesOk = type->walk_sprites.size() == 8 && type->eat_sprites.size() == 8;
	for (auto d : {D::N, D::E, D::S, D::W})
	{
		framesOk =
		    framesOk && type->walk_sprites[d].size() == 10 && type->eat_sprites[d].size() == 6;
	}
	for (auto d : {D::NE, D::SE, D::SW, D::NW})
	{
		// UFO2P.EXE 0x411d0: a diagonal facing shows the 8 standing frames, also to eat
		framesOk = framesOk && type->walk_sprites[d].size() == 8 &&
		           type->eat_sprites[d].size() == 6 &&
		           type->eat_sprites[d][0] == type->walk_sprites[d][0];
	}
	check(framesOk, "it has 10 walking and 6 eating frames facing straight, and 8 standing "
	                "frames (6 to eat) facing diagonally");
	check(type->walk_sprites[D::S][0]->path != type->eat_sprites[D::S][0]->path &&
	          type->walk_sprites[D::S][0]->path.find(":0") == std::string::npos,
	      "walking south starts on its second frame, not the one lying down");
	{
		auto image = std::dynamic_pointer_cast<PaletteImage>(
		    fw.data->loadImage(type->walk_sprites[VehicleType::Direction::S][3]->path));
		int pixels = 0;
		if (image)
		{
			PaletteImageLock lock(image, ImageLockUse::Read);
			for (unsigned y = 0; y < image->size.y; y++)
			{
				for (unsigned x = 0; x < image->size.x; x++)
				{
					pixels += lock.get({x, y}) != 0 ? 1 : 0;
				}
			}
		}
		check(image && image->size == Vec2<unsigned>{168, 144} && pixels > 1000,
		      "its frames load from the extracted file and show the creature (" +
		          std::to_string(pixels) + " pixels)");
	}

	auto cityRef = StateRef<City>{state.get(), "CITYMAP_HUMAN"};
	auto &city = *cityRef;

	// A building that is not the aliens' with an open street tile in front of its west side
	StateRef<Building> target;
	Vec2<int> street;
	for (auto &b : city.buildings)
	{
		if (!b->isAlive() || b->owner == state->getAliens() || b->base ||
		    solidTilesIn(city, *b) < 4)
		{
			continue;
		}
		int y = (b->bounds.p0.y + b->bounds.p1.y) / 2;
		if (streetTile(city, b->bounds.p0.x - 1, y))
		{
			target = b;
			street = {b->bounds.p0.x - 1, y};
			break;
		}
	}
	if (!check((bool)target, "found a building with a street beside it"))
	{
		std::cout << "SOME CHECKS FAILED\n";
		return EXIT_FAILURE;
	}
	std::cout << "  target " << target.id << " from street " << street.x << "," << street.y << "\n";

	std::cout << "Dropped by a mothership\n";
	{
		// The mothership has already flown over the middle of the building
		const Vec2<int> middle = {(target->bounds.p0.x + target->bounds.p1.x) / 2,
		                          (target->bounds.p0.y + target->bounds.p1.y) / 2};
		auto ufo = city.placeVehicle(*state, {state.get(), "VEHICLETYPE_ALIEN_MOTHERSHIP"},
		                             state->getAliens(),
		                             Vec3<float>{middle.x + 0.5f, middle.y + 0.5f, 11.5f}, 0.0f);
		auto mission = VehicleMission::infiltrateOrSubvertBuilding(*state, *ufo, false, target);
		mission.overspawn = true;
		mission.start(*state, *ufo);
		auto overspawn = findOverspawn(*state);
		check(overspawn && overspawn->city == cityRef && overspawn->tileObject,
		      "arriving over the building, the mothership drops an Overspawn");
		check(mission.isFinished(*state, *ufo), "and its drop mission is over, so it leaves");
		if (overspawn)
		{
			const int x = (int)overspawn->position.x;
			const int y = (int)overspawn->position.y;
			const bool outside = x < target->bounds.p0.x || x >= target->bounds.p1.x ||
			                     y < target->bounds.p0.y || y >= target->bounds.p1.y;
			const int distance =
			    std::max(std::max(target->bounds.p0.x - x, x - target->bounds.p1.x + 1),
			             std::max(target->bounds.p0.y - y, y - target->bounds.p1.y + 1));
			check(outside && streetTile(city, x, y) && overspawn->position.z == 3.5f &&
			          distance <= 6,
			      "the Overspawn goes down on open ground next to the building (" +
			          std::to_string(distance) + " tiles out)");
			check(overspawn->owner == state->getAliens() && overspawn->missions.empty(),
			      "it belongs to the aliens and has no missions");
			overspawn->die(*state, true);
		}
		ufo->die(*state, true);
		state->cleanUpDeathNote();
	}

	std::cout << "Walking and eating\n";
	auto overspawn = Vehicle::placeOverspawn(*state, cityRef, state->getAliens(),
	                                         Vec2<float>{street.x - 3.0f, (float)street.y});
	if (!check(overspawn != nullptr, "an Overspawn can be placed"))
	{
		std::cout << "SOME CHECKS FAILED\n";
		return EXIT_FAILURE;
	}
	// Send it straight into the building
	overspawn->goalPosition = {target->bounds.p1.x - 0.5f, street.y + 0.5f, overspawn->position.z};
	const auto startX = overspawn->position.x;
	const int solidBefore = solidTilesIn(city, *target);
	const float relationBefore = target->owner->getRelationTo(state->getAliens());
	const int damageBefore = state->totalScore.cityDamage;
	bool sawWalking = false;
	bool sawEating = false;
	bool walkedAndAte = false;
	// One update per eating frame, 2 of the original's ticks
	const unsigned step = 2 * TICKS_MULTIPLIER;
	int eatingFrom = -1;
	int firstBite = -1;
	bool wasEating = false;
	int solidNow = solidBefore;
	for (int i = 0; i < 40000 && !walkedAndAte; i++)
	{
		overspawn->update(*state, step);
		sawWalking = sawWalking || (overspawn->velocity.x > 0.0f && !overspawn->eating);
		sawEating = sawEating || overspawn->eating;
		// It may stop first for something in the street; time the bite from when it last began
		if (overspawn->eating && !wasEating && firstBite < 0)
		{
			eatingFrom = i;
		}
		wasEating = overspawn->eating;
		const int solid = solidTilesIn(city, *target);
		if (solid < solidNow && firstBite < 0)
		{
			firstBite = i;
		}
		solidNow = solid;
		walkedAndAte = solid <= solidBefore - 3;
	}
	check(sawWalking && overspawn->position.x > startX + 2.0f,
	      "it walks along the street towards its building");
	check(sawEating && overspawn->getOverspawnImage() != nullptr,
	      "it stops to eat at the wall, with an image for that");
	check(walkedAndAte, "it eats through the building's walls (" +
	                        std::to_string(solidBefore - solidTilesIn(city, *target)) +
	                        " tiles gone)");
	// UFO2P.EXE 0x39ab0, 0x41580: 6 eating frames, one every 2 ticks, then a bite
	check(eatingFrom >= 0 && firstBite - eatingFrom == 6,
	      "its first bite comes after a whole eating cycle, 12 of the original's ticks (" +
	          std::to_string((firstBite - eatingFrom) * 2) + ")");
	check(overspawn->position.x > target->bounds.p0.x, "and walks on into the building as it eats");
	check(target->owner->getRelationTo(state->getAliens()) < relationBefore,
	      "the owner likes the aliens less for it");
	check(state->totalScore.cityDamage < damageBefore, "it counts as damage to the city");

	std::cout << "Turning and walking frames\n";
	{
		// Facing north, sent west along the street: it turns anticlockwise, one eighth of a turn
		// every 2 of the original's ticks, without moving (0x39a07, 0x41c00)
		auto walker = Vehicle::placeOverspawn(*state, cityRef, state->getAliens(),
		                                      Vec2<float>{street.x - 3.0f, (float)street.y});
		check(walker != nullptr, "another Overspawn can be placed");
		if (walker)
		{
			walker->facing = 0.0f;
			walker->goalPosition = {walker->position.x - 6.0f, walker->position.y,
			                        walker->position.z};
			const auto start = walker->position;
			walker->update(*state, step);
			auto image = walker->getOverspawnImage();
			const bool firstTurn =
			    fabsf(walker->facing - 7.0f * (float)M_PI / 4.0f) < 0.01f &&
			    walker->position == start && image &&
			    image->path == type->walk_sprites[VehicleType::Direction::NW][0]->path;
			walker->update(*state, step);
			const bool secondTurn = fabsf(walker->facing - 6.0f * (float)M_PI / 4.0f) < 0.01f &&
			                        walker->position == start;
			check(firstTurn && secondTurn,
			      "it turns on the spot through north-west to west, showing the diagonal "
			      "standing frame on the way");
			// Walking, the frame follows the step: 10 frames a tile (0x3102d)
			bool framesFollow = true;
			for (int i = 0; i < 2000 && walker->position.x > start.x - 3.0f; i++)
			{
				walker->update(*state, TICKS_MULTIPLIER);
				if (walker->eating)
				{
					continue;
				}
				const float walked = start.x - walker->position.x;
				const int expected = std::min(9, (int)((walked - floorf(walked)) * 384.0f / 39.0f));
				// Allow for rounding at a frame's edge, also from the last frame to the first
				const int off = ((int)walker->overspawnFrame - expected + 10) % 10;
				framesFollow = framesFollow && (off == 0 || off == 1 || off == 9);
			}
			image = walker->getOverspawnImage();
			check(
			    framesFollow && walker->position.x <= start.x - 3.0f && image &&
			        image->path ==
			            type->walk_sprites[VehicleType::Direction::W][walker->overspawnFrame]->path,
			    "walking west, its frame is how far it is through the tile, a cycle a tile");
			walker->die(*state, true);
			state->cleanUpDeathNote();
		}
	}

	std::cout << "Targeted by everyone\n";
	{
		// A craft whose owner is friendly with the aliens still fires at the Overspawn
		StateRef<Organisation> friendly;
		for (auto &org : state->organisations)
		{
			StateRef<Organisation> ref{state.get(), org.first};
			if (ref != state->getAliens() && ref != state->getPlayer() &&
			    ref != state->getCivilian())
			{
				friendly = ref;
				break;
			}
		}
		friendly->current_relations[state->getAliens()] = 100.0f;
		state->getAliens()->current_relations[friendly] = 100.0f;
		auto craft = city.placeVehicle(
		    *state, {state.get(), "VEHICLETYPE_POLICE_HOVERCAR"}, friendly,
		    Vec3<float>{overspawn->position.x, overspawn->position.y + 2.5f, 6.5f}, 0.0f);
		check(friendly->isRelatedTo(state->getAliens()) != Organisation::Relation::Hostile,
		      "the craft's owner is not hostile to the aliens");
		auto enemy = craft->findClosestEnemy(*state, craft->tileObject, {8, 8});
		check(enemy && enemy->getVehicle() == overspawn,
		      "but the craft picks the Overspawn as its target");
		craft->die(*state, true);
		state->cleanUpDeathNote();
	}

	std::cout << "In the running city\n";
	{
		// Let the whole city run for two game hours with the Overspawn loose in it
		state->current_city = cityRef;
		const auto start = overspawn->position;
		const int damageBefore = state->totalScore.cityDamage;
		bool stillThere = true;
		int seconds = 0;
		bool everAttacked = false;
		for (int i = 0; i < 2 * 60 * 6 && stillThere; i++)
		{
			state->update(TICKS_PER_SECOND * 10);
			seconds += 10;
			stillThere = findOverspawn(*state) == overspawn;
			everAttacked =
			    everAttacked || (stillThere && overspawn->health < overspawn->type->health);
		}
		std::cout << "    after " << seconds / 60 << " game minutes: "
		          << (stillThere ? "still alive, health " + std::to_string(overspawn->health)
		                         : std::string("killed"))
		          << ", city damage " << damageBefore - state->totalScore.cityDamage << "\n";
		if (stillThere)
		{
			check(glm::length(overspawn->position - start) > 1.0f && overspawn->missions.empty(),
			      "it keeps walking on its own, with no missions given to it");
		}
		else
		{
			check(everAttacked || seconds > 60, "the city's craft shot it down");
		}
	}

	std::cout << "Killing it\n";
	{
		auto another = Vehicle::placeOverspawn(*state, cityRef, state->getAliens(),
		                                       Vec2<float>{street.x - 3.0f, (float)street.y});
		another->applyDamage(*state, 100000, 0.0f);
		state->cleanUpDeathNote();
		bool gone = true;
		for (auto &v : state->vehicles)
		{
			gone = gone && v.second != another;
		}
		check(gone || another->health <= 0 || another->crashed, "enough damage kills it");

		// UFO2P.EXE 0x57d5b: its death makes the Overspawn Autopsy available, nothing to recover
		auto unlock = state->research.topics.find("RESEARCH_UNLOCK_OVERSPAWN_AUTOPSY");
		auto autopsy = state->research.topics.find("RESEARCH_OVERSPAWN_AUTOPSY");
		bool ok = unlock != state->research.topics.end() &&
		          autopsy != state->research.topics.end() && unlock->second->isComplete();
		if (ok)
		{
			for (auto &b : state->player_bases)
			{
				ok = ok && autopsy->second->dependencies.satisfied({state.get(), b.first});
			}
		}
		check(ok, "once it's dead, the Overspawn Autopsy can be researched at every base");
	}

	std::cout << (failures == 0 ? "ALL CHECKS PASSED\n" : "SOME CHECKS FAILED\n");
	return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
