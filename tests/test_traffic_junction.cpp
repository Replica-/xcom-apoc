// Two road vehicles in the same junction tile must not each hold the other up for ever. Run by
// hand on a new game:
//
//   test_traffic_junction <common gamestate> <gamestate>
//
// A car in a junction heading out of it, and a bike crossing the same junction, are each other's
// "crossing vehicle in the junction" (Vehicle::heldUpByTraffic). A vehicle already inside the
// junction has nothing to wait to enter, so neither may be held up by the other.
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/city/city.h"
#include "game/state/city/scenery.h"
#include "game/state/city/vehicle.h"
#include "game/state/gamestate.h"
#include "game/state/rules/city/scenerytiletype.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/shared/organisation.h"
#include "game/state/tilemap/tilemap.h"
#include <cstdio>
#include <iostream>

using namespace OpenApoc;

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
	if (!state->loadGame(config().getString("common")) ||
	    !state->loadGame(config().getString("gamestate")))
	{
		std::cerr << "Failed to load the gamestate\n";
		return EXIT_FAILURE;
	}
	state->startGame();
	state->initState();
	state->fillPlayerStartingProperty();

	auto &city = *state->current_city;
	auto &map = *city.map;
	// A road vehicle type, and an organisation that isn't X-COM's
	StateRef<VehicleType> roadType;
	for (auto &t : state->vehicle_types)
	{
		if (t.second->type == VehicleType::Type::Road)
		{
			roadType = {state.get(), t.first};
			break;
		}
	}
	StateRef<Organisation> owner = state->getGovernment();
	if (!roadType)
	{
		std::cerr << "No road vehicle type\n";
		return EXIT_FAILURE;
	}
	// A junction with room around it
	Vec3<int> junction = {-1, -1, -1};
	for (int z = 0; z < map.size.z && junction.x < 0; z++)
	{
		for (int y = 1; y < map.size.y - 1 && junction.x < 0; y++)
		{
			for (int x = 1; x < map.size.x - 1; x++)
			{
				auto &s = map.getTile(x, y, z)->presentScenery;
				if (s && s->type->tile_type == SceneryTileType::TileType::Road &&
				    s->type->road_type == SceneryTileType::RoadType::Junction)
				{
					junction = {x, y, z};
					break;
				}
			}
		}
	}
	if (junction.x < 0)
	{
		std::cerr << "No junction in this city\n";
		return EXIT_FAILURE;
	}
	printf("junction at {%d,%d,%d}\n", junction.x, junction.y, junction.z);

	const Vec3<float> centre = Vec3<float>(junction) + Vec3<float>{0.5f, 0.5f, 0.0f};
	// Heading north (facing 0 is towards -y) and leaving by the tile's north edge
	auto car = city.placeVehicle(*state, roadType, owner, centre, 0.0f);
	car->missions.clear();
	car->position = centre;
	car->goalPosition = centre + Vec3<float>{0.0f, -0.5f, 0.0f};
	// Heading east (facing 1.57), a little west of the middle, to the middle
	auto bike = city.placeVehicle(*state, roadType, owner, centre, 1.57f);
	bike->missions.clear();
	bike->position = centre + Vec3<float>{-0.23f, 0.0f, 0.0f};
	bike->goalPosition = centre;

	bool carHeld = car->heldUpByTraffic(*state, car->goalPosition);
	bool bikeHeld = bike->heldUpByTraffic(*state, bike->goalPosition);
	printf("car (heading out): held up %s, bike (crossing): held up %s\n", carHeld ? "yes" : "no",
	       bikeHeld ? "yes" : "no");
	if (carHeld && bikeHeld)
	{
		printf("FAIL: each holds the other up\n");
		return EXIT_FAILURE;
	}
	// A vehicle still outside the junction, heading north into it from the tile south of it, goal
	// on the junction's south edge, waits for the bike crossing it, as one coming from the north
	// does (the goal on that edge is in the tile it is leaving, not the junction)
	auto entrant = city.placeVehicle(*state, roadType, owner,
	                                 centre + Vec3<float>{0.0f, 0.75f, 0.0f}, 0.0f);
	entrant->missions.clear();
	entrant->position = centre + Vec3<float>{0.0f, 0.75f, 0.0f};
	entrant->goalPosition = centre + Vec3<float>{0.0f, 0.5f, 0.0f};
	bike->position = centre;
	bike->goalPosition = centre + Vec3<float>{0.25f, 0.0f, 0.0f};
	car->position = centre + Vec3<float>{0.0f, -0.4f, 0.0f};
	bool entrantHeld = entrant->heldUpByTraffic(*state, entrant->goalPosition);
	printf("vehicle entering from the south: held up %s\n", entrantHeld ? "yes" : "no");
	if (!entrantHeld)
	{
		printf("FAIL: a vehicle entering a junction a bike is crossing doesn't wait\n");
		return EXIT_FAILURE;
	}
	printf("PASS\n");
	return EXIT_SUCCESS;
}
