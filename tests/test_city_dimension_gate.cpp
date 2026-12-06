#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/city/city.h"
#include "game/state/city/roadroutes.h"
#include "game/state/city/scenery.h"
#include "game/state/rules/city/scenerytiletype.h"
#include "game/state/tilemap/tilemap.h"
#include "game/state/tilemap/tileobject_vehicle.h"
#include "game/state/shared/doodad.h"
#include <glm/geometric.hpp>
#include "game/state/city/vehicle.h"
#include "game/state/city/vehiclemission.h"
#include "game/state/gamestate.h"
#include "game/state/rules/city/vehicletype.h"
#include <iostream>

using namespace OpenApoc;

// This reproduces the escape without going through the dimension-gate sound/portal machinery:
// it moves the target the same way enterDimensionGate()/leaveDimensionGate() do at the
// storage level (removeFromMap, reassign city, addObjectToMap on the other city's map), which is
// enough to give the target a live tileObject in a city that is no longer the pursuer's.
static bool test_attack_mission_ends_when_target_leaves_city(sp<GameState> state)
{
	LogInfo("Testing AttackVehicle mission ends when target leaves the pursuer's city...");

	StateRef<City> cityHuman{state.get(), UString("CITYMAP_HUMAN")};
	StateRef<City> cityAlien{state.get(), UString("CITYMAP_ALIEN")};
	if (!cityHuman || !cityAlien || !cityHuman->map || !cityAlien->map)
	{
		LogError("CITYMAP_HUMAN/CITYMAP_ALIEN not available with a built tile map");
		return false;
	}

	StateRef<VehicleType> pursuerType{state.get(), UString("VEHICLETYPE_VALKYRIE_INTERCEPTOR")};
	StateRef<VehicleType> targetType{state.get(), UString("VEHICLETYPE_ALIEN_ASSAULT_SHIP")};
	if (!pursuerType || !targetType)
	{
		LogError("Expected vehicle types missing");
		return false;
	}

	auto pursuer =
	    cityHuman->placeVehicle(*state, pursuerType, state->getPlayer(), {20, 20, 2}, 0.0f);
	auto target =
	    cityHuman->placeVehicle(*state, targetType, state->getAliens(), {30, 30, 2}, 0.0f);
	if (!pursuer || !target || !pursuer->tileObject || !target->tileObject)
	{
		LogError("Failed to place pursuer/target on CITYMAP_HUMAN");
		return false;
	}

	StateRef<Vehicle> targetRef{state.get(), target};
	pursuer->setMission(*state, VehicleMission::attackVehicle(*state, *pursuer, targetRef));
	if (pursuer->missions.empty())
	{
		LogError("AttackVehicle mission was not set");
		return false;
	}

	if (pursuer->missions.front().isFinished(*state, *pursuer))
	{
		LogError("Mission reported finished before the target ever left the city");
		return false;
	}

	// Move the target to the other city the way a dimension-gate transition does: gone from
	// one map, re-added live on the other, in a single atomic step.
	target->removeFromMap(*state);
	target->city = cityAlien;
	cityAlien->map->addObjectToMap(*state, target);
	if (!target->tileObject || target->city != cityAlien)
	{
		LogError("Failed to relocate target to CITYMAP_ALIEN");
		return false;
	}

	if (!pursuer->missions.front().isFinished(*state, *pursuer))
	{
		LogError("Mission still reports unfinished after the target left the city");
		return false;
	}

	if (!pursuer->popFinishedMissions(*state))
	{
		LogError("popFinishedMissions() did not pop the stale AttackVehicle mission");
		return false;
	}
	if (!pursuer->missions.empty())
	{
		LogError("Pursuer still carries a mission after the phantom AttackVehicle was popped");
		return false;
	}

	LogInfo("AttackVehicle dimension-gate test passed");
	return true;
}

// As in the original (UFO2P.EXE 0x6d9c0): a craft doesn't come out of a gate while another
// craft is where it would appear, and it keeps waiting for the same gate
static bool test_exit_gate_blocked(sp<GameState> state)
{
	LogInfo("Testing a craft waits while its exit gate is blocked...");

	StateRef<City> cityHuman{state.get(), UString("CITYMAP_HUMAN")};
	if (cityHuman->portals.size() < 2)
	{
		LogError("Expected the human city to have its gates");
		return false;
	}
	StateRef<VehicleType> ufoType{state.get(), UString("VEHICLETYPE_ALIEN_ASSAULT_SHIP")};
	const auto gate = cityHuman->portals[1]->getPosition();
	auto blocker = cityHuman->placeVehicle(*state, ufoType, state->getAliens(), gate, 0.0f);
	auto arriving =
	    cityHuman->placeVehicle(*state, ufoType, state->getAliens(), {20, 20, 8}, 0.0f);
	if (!blocker || !arriving)
	{
		LogError("Failed to place the craft");
		return false;
	}

	arriving->dimensionGate = 1;
	if (arriving->chooseExitGate(*state) != 1)
	{
		LogError("Expected the craft to keep its linked gate");
		return false;
	}
	if (!arriving->exitGateBlocked(*state, 1))
	{
		LogError("Expected gate 1 to be blocked by the craft sitting in it");
		return false;
	}
	if (arriving->exitGateBlocked(*state, 0) &&
	    glm::length(cityHuman->portals[0]->getPosition() - gate) > 4.0f)
	{
		LogError("Expected gate 0 to be free");
		return false;
	}
	blocker->setPosition(gate + Vec3<float>{10.0f, 10.0f, 0.0f});
	if (arriving->exitGateBlocked(*state, 1))
	{
		LogError("Expected gate 1 to be free once the craft moved away");
		return false;
	}

	LogInfo("Exit gate test passed");
	return true;
}

// Road traffic as in the original (UFO2P.EXE 0xd50a0 lanes, 0x32000 queueing): vehicles drive in
// the right-hand lane, and one waits behind another going the same way
static bool test_road_traffic(sp<GameState> state)
{
	LogInfo("Testing road lanes and queueing...");

	StateRef<City> cityHuman{state.get(), UString("CITYMAP_HUMAN")};
	// A straight north-south road with road on the next tile north too
	Vec3<int> roadTile = {-1, -1, -1};
	for (auto &s : cityHuman->scenery)
	{
		auto t = s->type;
		if (t->tile_type != SceneryTileType::TileType::Road ||
		    t->road_type != SceneryTileType::RoadType::StraightBend || t->connection.size() < 4 ||
		    !t->connection[0] || !t->connection[2] || t->connection[1] || t->connection[3])
		{
			continue;
		}
		auto pos = s->initialPosition;
		auto north = pos + Vec3<int>{0, -1, 0};
		if (!cityHuman->map->tileIsValid(north))
		{
			continue;
		}
		auto &n = cityHuman->map->getTile(north)->presentScenery;
		if (n && n->type->tile_type == SceneryTileType::TileType::Road)
		{
			roadTile = pos;
			break;
		}
	}
	if (roadTile.x < 0)
	{
		LogError("No straight north-south road found");
		return false;
	}
	StateRef<VehicleType> carType{state.get(), UString("VEHICLETYPE_POLICE_CAR")};
	StateRef<Organisation> police{state.get(), UString("ORG_MEGAPOL")};
	const auto centre = Vec3<float>(roadTile) + Vec3<float>{0.5f, 0.5f, 0.5f};
	// Facing 0 is north; the leader is half a tile ahead
	auto follower = cityHuman->placeVehicle(*state, carType, police, centre, 0.0f);
	auto leader = cityHuman->placeVehicle(*state, carType, police,
	                                      centre + Vec3<float>{0.0f, -0.5f, 0.0f}, 0.0f);
	if (!follower || !leader)
	{
		LogError("Failed to place the cars");
		return false;
	}
	const auto goal = centre + Vec3<float>{0.0f, -1.0f, 0.0f};
	bool ok = true;
	// Northbound traffic keeps to the east side: 4.5/32 of a tile right of the centre line
	auto lane = follower->laneOffset();
	if (std::abs(lane.x - 4.5f / 32.0f) > 0.001f || std::abs(lane.y) > 0.001f)
	{
		LogError("Expected a northbound car 4.5/32 of a tile east of the centre, got {0}", lane);
		ok = false;
	}
	if (!follower->heldUpByTraffic(*state, goal))
	{
		LogError("Expected the car behind to wait for the one ahead");
		ok = false;
	}
	if (leader->heldUpByTraffic(*state, goal + Vec3<float>{0.0f, -0.5f, 0.0f}))
	{
		LogError("Expected the car in front to drive on");
		ok = false;
	}
	// Oncoming traffic is in the other lane
	leader->facing = (float)M_PI;
	if (follower->heldUpByTraffic(*state, goal))
	{
		LogError("Expected oncoming traffic not to hold a car up");
		ok = false;
	}
	follower->die(*state, true);
	leader->die(*state, true);

	// Traffic keeps flowing: over two game minutes most road vehicles get somewhere
	state->current_city = cityHuman;
	state->fillOrgStartingProperty();
	for (int minute = 0; minute < 10 && ok; minute++)
	{
		std::map<UString, Vec3<float>> before;
		for (auto &v : state->vehicles)
		{
			if (v.second->tileObject && v.second->type->isGround() &&
			    v.second->city == cityHuman)
			{
				before[v.first] = v.second->position;
			}
		}
		for (int i = 0; i < 12 * 60; i++)
		{
			state->update(TICKS_PER_SECOND / 60);
		}
		int moved = 0, stayed = 0;
		for (auto &b : before)
		{
			auto it = state->vehicles.find(b.first);
			if (it == state->vehicles.end() || !it->second->tileObject)
			{
				continue;
			}
			if (glm::length(it->second->position - b.second) > 0.5f)
			{
				moved++;
			}
			else
			{
				stayed++;
			}
		}
		LogInfo("Road traffic, 12 s: {0} moved, {1} didn't", moved, stayed);
		if (moved + stayed >= 4 && stayed > moved)
		{
			LogError("Expected most road vehicles to keep moving");
			ok = false;
		}
	}

	if (ok)
	{
		LogInfo("Road traffic test passed");
	}
	return ok;
}

static bool isRoad(StateRef<City> &city, Vec3<int> tile, SceneryTileType::RoadType *roadType)
{
	if (!city->map->tileIsValid(tile))
	{
		return false;
	}
	auto &s = city->map->getTile(tile)->presentScenery;
	if (!s || s->type->tile_type != SceneryTileType::TileType::Road)
	{
		return false;
	}
	if (roadType)
	{
		*roadType = s->type->road_type;
	}
	return true;
}

// The original's road routes (UFO2P.EXE 0xd6a00): curves through turns, slowing for them, and
// turning round after waiting too long on a straight road (0x329d0)
static bool test_road_routes(sp<GameState> state)
{
	LogInfo("Testing road routes...");
	auto routes = RoadRoutes::get();
	if (!routes)
	{
		LogError("Road routes not read from ufo2p.exe");
		return false;
	}
	bool ok = true;
	// Northbound straight: in the lane 4.5/32 east of the centre line, no speed limit
	const auto &straight = routes->route(2, 0);
	for (auto &p : straight.points)
	{
		if (std::abs(p.offset.x - 20.5f / 32.0f) > 0.001f || std::abs(p.facing) > 0.001f)
		{
			LogError("Expected the northbound route at x 20.5/32 facing north, got {0} {1}",
			         p.offset, p.facing);
			ok = false;
			break;
		}
	}
	if (straight.turnSpeed != 0 || routes->route(0, 0).turnSpeed != 2 ||
	    routes->route(2, 1).turnSpeed != 3 || routes->route(2, 3).turnSpeed != 3)
	{
		LogError("Unexpected turn speeds {0} {1} {2} {3}", straight.turnSpeed,
		         routes->route(0, 0).turnSpeed, routes->route(2, 1).turnSpeed,
		         routes->route(2, 3).turnSpeed);
		ok = false;
	}

	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	StateRef<VehicleType> carType{state.get(), UString("VEHICLETYPE_POLICE_CAR")};
	StateRef<Organisation> police{state.get(), UString("ORG_MEGAPOL")};
	auto rest = [&city](Vec3<int> tile) { return city->map->getTile(tile)->getRestingPosition(); };

	// A junction with straight road two tiles south of it and road east of it
	Vec3<int> junction = {-1, -1, -1};
	for (auto &s : city->scenery)
	{
		if (s->type->tile_type != SceneryTileType::TileType::Road ||
		    s->type->road_type != SceneryTileType::RoadType::Junction)
		{
			continue;
		}
		auto pos = s->initialPosition;
		SceneryTileType::RoadType south = {}, south2 = {};
		if (isRoad(city, pos + Vec3<int>{0, 1, 0}, &south) &&
		    isRoad(city, pos + Vec3<int>{0, 2, 0}, &south2) &&
		    isRoad(city, pos + Vec3<int>{1, 0, 0}, nullptr) &&
		    south == SceneryTileType::RoadType::StraightBend &&
		    rest(pos).z == rest(pos + Vec3<int>{0, 1, 0}).z &&
		    rest(pos).z == rest(pos + Vec3<int>{1, 0, 0}).z)
		{
			junction = pos;
			break;
		}
	}
	if (junction.x < 0)
	{
		LogError("No junction with road to the south and east found");
		return false;
	}
	const Vec3<int> before = junction + Vec3<int>{0, 1, 0};
	const Vec3<int> east = junction + Vec3<int>{1, 0, 0};
	auto car = city->placeVehicle(*state, carType, police, rest(before + Vec3<int>{0, 1, 0}), 0.0f);
	if (!car)
	{
		LogError("Failed to place the car");
		return false;
	}
	// It drives north onto the tile before the junction, heading for the junction, then east
	car->goalPosition = rest(junction);
	car->goalWaypoints = {rest(east)};
	car->setPosition(rest(before + Vec3<int>{0, 1, 0}));
	car->setPosition(rest(before) + Vec3<float>{0.0f, 0.25f, 0.0f});
	auto drawn = car->tileObject->getPosition();
	if (car->roadEntrySide != 2 || std::abs(drawn.x - (before.x + 20.5f / 32.0f)) > 0.01f ||
	    std::abs(car->roadFacing) > 0.001f)
	{
		LogError("Expected the car in the northbound lane, got side {0} at {1} facing {2}",
		         car->roadEntrySide, drawn, car->roadFacing);
		ok = false;
	}
	if (car->roadSpeedLimit() != 3)
	{
		LogError("Expected the car to slow to 3 before turning at the junction, got {0}",
		         car->roadSpeedLimit());
		ok = false;
	}
	car->goalWaypoints = {rest(junction + Vec3<int>{0, -1, 0})};
	if (car->roadSpeedLimit() != 0)
	{
		LogError("Expected no speed limit going straight over the junction, got {0}",
		         car->roadSpeedLimit());
		ok = false;
	}
	// On the junction, turning right: the original's right-turn curve, at its speed
	car->goalWaypoints = {rest(east)};
	car->setPosition(rest(junction) + Vec3<float>{0.0f, 0.1f, 0.0f});
	drawn = car->tileObject->getPosition();
	const auto expected = routes->route(2, 1).at(0.4f);
	if (car->roadSpeedLimit() != routes->route(2, 1).turnSpeed ||
	    glm::length(Vec2<float>{drawn.x - (float)junction.x, drawn.y - (float)junction.y} -
	                expected.offset) > 0.01f ||
	    std::abs(car->roadFacing - expected.facing) > 0.001f)
	{
		LogError("Expected the car on the right-turn route at {0}, got {1} facing {2}, limit {3}",
		         expected.offset, drawn, car->roadFacing, car->roadSpeedLimit());
		ok = false;
	}
	car->die(*state, true);

	// Turning round: a car waiting behind one that doesn't move turns round after 60 updates
	Vec3<int> road = {-1, -1, -1};
	for (auto &s : city->scenery)
	{
		auto t = s->type;
		if (t->tile_type != SceneryTileType::TileType::Road ||
		    t->road_type != SceneryTileType::RoadType::StraightBend || t->connection.size() < 4 ||
		    !t->connection[0] || !t->connection[2] || t->connection[1] || t->connection[3])
		{
			continue;
		}
		auto pos = s->initialPosition;
		if (isRoad(city, pos + Vec3<int>{0, -1, 0}, nullptr) &&
		    rest(pos).z == rest(pos + Vec3<int>{0, -1, 0}).z)
		{
			road = pos;
			break;
		}
	}
	if (road.x < 0)
	{
		LogError("No straight north-south road found");
		return false;
	}
	const Vec3<int> ahead = road + Vec3<int>{0, -1, 0};
	auto follower = city->placeVehicle(*state, carType, police, rest(road), 0.0f);
	auto blocker = city->placeVehicle(*state, carType, police, rest(ahead), 0.0f);
	if (!follower || !blocker)
	{
		LogError("Failed to place the cars");
		return false;
	}
	follower->setPosition(rest(road) + Vec3<float>{0.0f, 1.0f, 0.0f});
	follower->setPosition(rest(road) + Vec3<float>{0.0f, 0.3f, 0.0f});
	follower->goalPosition = follower->position;
	follower->setMission(*state, VehicleMission::gotoLocation(*state, *follower, ahead));
	bool turned = false;
	int updates = 0;
	for (; updates < 200 && !turned; updates++)
	{
		follower->update(*state, 2 * TICKS_MULTIPLIER);
		turned = follower->roadTurnRoundTile == road;
	}
	if (!turned)
	{
		LogError("Expected the car held up behind a standing car to turn round");
		ok = false;
	}
	else if (updates < 60)
	{
		LogError("Expected the car to wait 60 updates before turning round, it waited {0}",
		         updates);
		ok = false;
	}
	else
	{
		LogInfo("Turned round after {0} updates", updates);
		// It then drives off the way it came, not back into the queue
		bool leftSouth = false;
		for (int i = 0; i < 300 && !leftSouth; i++)
		{
			follower->update(*state, 2 * TICKS_MULTIPLIER);
			leftSouth = follower->position.y >= road.y + 1.0f;
		}
		if (!leftSouth)
		{
			LogError("Expected the car to drive off south after turning round, it is at {0}",
			         follower->position);
			ok = false;
		}
	}
	follower->die(*state, true);
	blocker->die(*state, true);

	if (ok)
	{
		LogInfo("Road routes test passed");
	}
	return ok;
}

int main(int argc, char **argv)
{
	OpenApoc::config().addPositionalArgument("common", "Common gamestate to load");
	OpenApoc::config().addPositionalArgument("gamestate", "Gamestate to load");

	if (OpenApoc::config().parseOptions(argc, argv))
	{
		return EXIT_FAILURE;
	}

	auto gamestate_name = OpenApoc::config().getString("gamestate");
	auto common_name = OpenApoc::config().getString("common");
	if (common_name.empty() || gamestate_name.empty())
	{
		std::cerr << "Must provide common and gamestate\n";
		OpenApoc::config().showHelp();
		return EXIT_FAILURE;
	}

	OpenApoc::Framework fw("OpenApoc", false);

	LogInfo("Loading common gamestate \"{0}\"", common_name);
	auto state = OpenApoc::mksp<OpenApoc::GameState>();
	if (!state->loadGame(common_name))
	{
		LogError("Failed to load common gamestate");
		return EXIT_FAILURE;
	}

	LogInfo("Loading gamestate \"{0}\"", gamestate_name);
	if (!state->loadGame(gamestate_name))
	{
		LogError("Failed to load supplied gamestate");
		return EXIT_FAILURE;
	}

	state->startGame();
	state->initState();

	if (!test_attack_mission_ends_when_target_leaves_city(state))
	{
		LogError("AttackVehicle dimension-gate test failed");
		return EXIT_FAILURE;
	}

	if (!test_exit_gate_blocked(state))
	{
		LogError("Exit gate test failed");
		return EXIT_FAILURE;
	}
	if (!test_road_routes(state))
	{
		LogError("Road routes test failed");
		return EXIT_FAILURE;
	}
	if (!test_road_traffic(state))
	{
		LogError("Road traffic test failed");
		return EXIT_FAILURE;
	}

	LogInfo("test_city_dimension_gate success - all tests passed");
	return EXIT_SUCCESS;
}
