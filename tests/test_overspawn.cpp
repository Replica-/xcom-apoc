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
	bool framesOk = type->walk_sprites.size() == 4 && type->eat_sprites.size() == 4;
	for (auto &pair : type->walk_sprites)
	{
		framesOk = framesOk && pair.second.size() == 10;
	}
	for (auto &pair : type->eat_sprites)
	{
		framesOk = framesOk && pair.second.size() == 6;
	}
	check(framesOk, "it has 10 walking and 6 eating frames for each of its 4 facings");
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
	for (int i = 0; i < 4000 && !walkedAndAte; i++)
	{
		overspawn->update(*state, TICKS_PER_SECOND / 10);
		sawWalking = sawWalking || (overspawn->velocity.x > 0.0f && !overspawn->eating);
		sawEating = sawEating || overspawn->eating;
		walkedAndAte = solidTilesIn(city, *target) <= solidBefore - 3;
	}
	check(sawWalking && overspawn->position.x > startX + 2.0f,
	      "it walks along the street towards its building");
	check(sawEating && overspawn->getOverspawnImage() != nullptr,
	      "it stops to eat at the wall, with an image for that");
	check(walkedAndAte, "it eats through the building's walls (" +
	                        std::to_string(solidBefore - solidTilesIn(city, *target)) +
	                        " tiles gone)");
	check(overspawn->position.x > target->bounds.p0.x, "and walks on into the building as it eats");
	check(target->owner->getRelationTo(state->getAliens()) < relationBefore,
	      "the owner likes the aliens less for it");
	check(state->totalScore.cityDamage < damageBefore, "it counts as damage to the city");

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
