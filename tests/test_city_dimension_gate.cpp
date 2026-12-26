#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/city/building.h"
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
#include "game/state/city/vequipment.h"
#include "game/state/rules/city/vequipmenttype.h"
#include "tests/crashtrace.h"
#include <cstdlib>
#include <ctime>
#include <set>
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
	if (!follower->heldUpWithoutRoutes(*state, goal))
	{
		LogError("Expected the car behind to wait for the one ahead");
		ok = false;
	}
	if (leader->heldUpWithoutRoutes(*state, goal + Vec3<float>{0.0f, -0.5f, 0.0f}))
	{
		LogError("Expected the car in front to drive on");
		ok = false;
	}
	// Oncoming traffic is in the other lane
	leader->facing = (float)M_PI;
	if (follower->heldUpWithoutRoutes(*state, goal))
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

// A straight north-south road at least 'length' tiles long going north from the tile returned,
// all at one level
static Vec3<int> findStraightRoad(StateRef<City> city, int length)
{
	auto rest = [&city](Vec3<int> tile) { return city->map->getTile(tile)->getRestingPosition(); };
	for (auto &s : city->scenery)
	{
		auto start = s->initialPosition;
		bool ok = true;
		for (int i = 0; i < length && ok; i++)
		{
			const Vec3<int> tile = start + Vec3<int>{0, -i, 0};
			SceneryTileType::RoadType roadType = {};
			ok = isRoad(city, tile, &roadType) &&
			     roadType == SceneryTileType::RoadType::StraightBend &&
			     rest(tile).z == rest(start).z;
			if (ok)
			{
				auto t = city->map->getTile(tile)->presentScenery->type;
				ok = t->connection.size() >= 4 && t->connection[0] && t->connection[2] &&
				     !t->connection[1] && !t->connection[3] && !t->isHill;
			}
		}
		if (ok)
		{
			return start;
		}
	}
	return {-1, -1, -1};
}

// Speeding up and slowing down by the vehicle's acceleration (UFO2P.EXE 0x34220, 0x773aa)
static bool test_road_acceleration(sp<GameState> state)
{
	LogInfo("Testing road acceleration...");
	bool ok = true;
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	StateRef<VehicleType> carType{state.get(), UString("VEHICLETYPE_POLICE_CAR")};
	StateRef<Organisation> police{state.get(), UString("ORG_MEGAPOL")};
	auto rest = [&city](Vec3<int> tile) { return city->map->getTile(tile)->getRestingPosition(); };

	const Vec3<int> start = findStraightRoad(city, 6);
	if (start.x < 0)
	{
		LogError("No straight north-south road 6 tiles long found");
		return false;
	}
	auto car = city->placeVehicle(*state, carType, police, rest(start), 0.0f);
	if (!car)
	{
		LogError("Failed to place the car");
		return false;
	}
	int power = 0;
	for (auto &e : car->equipment)
	{
		if (e->type->type == EquipmentSlotType::VehicleEngine)
		{
			power = e->type->power;
			break;
		}
	}
	const int acceleration = car->speedChange();
	const int expected = std::min(std::max(power / car->getWeight(), 1), 10);
	const float fullSpeed = car->getSpeed();
	if (acceleration != expected)
	{
		LogError("Expected acceleration {0} (power {1} / weight {2}), got {3}", expected, power,
		         car->getWeight(), acceleration);
		ok = false;
	}
	// From standing it gains its acceleration each update (2 of the original's 36ths of a
	// second) until it reaches its engine's speed
	car->setPosition(rest(start) + Vec3<float>{0.0f, 1.0f, 0.0f});
	car->setPosition(rest(start));
	car->goalPosition = car->position;
	car->currentSpeed = 0.0f;
	car->setMission(*state, VehicleMission::gotoLocation(*state, *car, start + Vec3<int>{0, -5, 0}));
	// It starts once it has its way planned
	for (int i = 0; i < 20 && car->goalPosition == car->position; i++)
	{
		car->update(*state, 2 * TICKS_MULTIPLIER);
	}
	float last = 0.0f;
	if (car->currentSpeed > 0.0f)
	{
		last = car->currentSpeed;
		if (std::abs(last - std::min((float)acceleration, fullSpeed)) > 0.001f)
		{
			LogError("Expected speed {0} after the first update moving, got {1}",
			         std::min((float)acceleration, fullSpeed), last);
			ok = false;
		}
	}
	int updates = 0;
	for (; updates < 50 && car->currentSpeed < fullSpeed; updates++)
	{
		car->update(*state, 2 * TICKS_MULTIPLIER);
		const float wanted = std::min(last + acceleration, fullSpeed);
		if (std::abs(car->currentSpeed - wanted) > 0.001f)
		{
			LogError("Expected speed {0} after update {1}, got {2}", wanted, updates + 1,
			         car->currentSpeed);
			ok = false;
			break;
		}
		last = car->currentSpeed;
	}
	if (car->currentSpeed != fullSpeed || car->position.y >= rest(start).y)
	{
		LogError("Expected the car to reach speed {0} driving north, got {1} at {2}", fullSpeed,
		         car->currentSpeed, car->position);
		ok = false;
	}
	else
	{
		LogInfo("Reached speed {0} with acceleration {1} in {2} updates", fullSpeed,
		        acceleration, updates);
	}
	// At full speed it goes the original's pace: its speed in 128ths of a tile each 36th of a
	// second (UFO2P.EXE 0x33d74)
	{
		const float startY = car->position.y;
		const unsigned updateTicks = 2 * TICKS_MULTIPLIER;
		for (int i = 0; i < 4; i++)
		{
			car->update(*state, updateTicks);
		}
		const float travelled = startY - car->position.y;
		const float wanted = fullSpeed * 4.0f * updateTicks / (128.0f * TICKS_MULTIPLIER);
		if (std::abs(travelled - wanted) > 0.01f)
		{
			LogError("Expected the car to go {0} tiles in 4 updates at speed {1}, it went {2}",
			         wanted, fullSpeed, travelled);
			ok = false;
		}
	}
	// Slowing down for a lower speed is as gradual
	car->changeSpeed(0.0f, TICKS_MULTIPLIER);
	if (std::abs(car->currentSpeed - (fullSpeed - acceleration / 2.0f)) > 0.001f)
	{
		LogError("Expected the car to slow by {0} in a 36th of a second, got speed {1}",
		         acceleration / 2.0f, car->currentSpeed);
		ok = false;
	}
	car->die(*state, true);
	return ok;
}

// A craft turning onto a step faces the step's way at once (UFO2P.EXE 0x3a762), shows the
// original's banked turn pictures over the first part of the step (table 0xd6b80), then flies
// flat, and on a quarter turn is held to 25000 over its weight (0x39cda)
static bool test_flying_turn(sp<GameState> state)
{
	LogInfo("Testing a flying craft's turn...");
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	StateRef<VehicleType> craftType{state.get(), UString("VEHICLETYPE_VALKYRIE_INTERCEPTOR")};
	if (!city || !city->map || !craftType)
	{
		LogError("No city or no Valkyrie Interceptor");
		return false;
	}
	const Vec3<float> start = Vec3<float>{20.5f, 30.5f, 8.5f};
	// Facing north, sent east
	auto craft = city->placeVehicle(*state, craftType, state->getPlayer(), start, 0.0f);
	if (!craft || !craft->tileObject)
	{
		LogError("Couldn't place a Valkyrie");
		return false;
	}
	craft->setMission(*state, VehicleMission::gotoLocation(*state, *craft, {32, 30, 8}));
	for (int i = 0; i < 400 && craft->position == start; i++)
	{
		craft->update(*state, 1);
	}
	bool ok = true;
	if (craft->position == start)
	{
		LogError("The Valkyrie didn't set off");
		craft->die(*state, true);
		return false;
	}
	if (std::abs(craft->facing - (float)M_PI * 0.5f) > 0.001f || craft->turnFrom != 0 ||
	    craft->turnTo != 2)
	{
		LogError("Expected the Valkyrie to face east at once, turning from north (0) to east (2), "
		         "got facing {0}, turn {1} to {2}",
		         craft->facing, craft->turnFrom, craft->turnTo);
		ok = false;
	}
	const float cap = std::max(25000 / craft->getWeight(), 1);
	// The pictures of the turn, right-banked from north round to east (27 to 31), then flat east
	const std::vector<VehicleType::Direction> wanted = {
	    VehicleType::Direction::N, VehicleType::Direction::NNE, VehicleType::Direction::NE,
	    VehicleType::Direction::NEE, VehicleType::Direction::E};
	std::vector<VehicleType::Direction> seen;
	const Vec3<float> firstGoal = craft->goalPosition;
	while (craft->goalPosition == firstGoal && craft->position != firstGoal)
	{
		if (craft->turnSlice() >= 0)
		{
			if (craft->banking != VehicleType::Banking::Right)
			{
				LogError("Expected the Valkyrie to bank right on its turn");
				ok = false;
				break;
			}
			if (seen.empty() || seen.back() != craft->direction)
			{
				seen.push_back(craft->direction);
			}
			if (craft->currentSpeed > cap + 0.001f)
			{
				LogError("Expected the Valkyrie held to {0} on its turn, got {1}", cap,
				         craft->currentSpeed);
				ok = false;
				break;
			}
		}
		// After it, flat, or climbing or descending if the step changes level
		else if (craft->banking == VehicleType::Banking::Right ||
		         craft->banking == VehicleType::Banking::Left ||
		         craft->direction != VehicleType::Direction::E)
		{
			LogError("Expected the Valkyrie unbanked and facing east after its turn, got banking {0} "
			         "direction {1} at {2} after {3} pictures",
			         (int)craft->banking, (int)craft->direction, craft->position, seen.size());
			ok = false;
			break;
		}
		craft->update(*state, 1);
	}
	if (seen != wanted)
	{
		LogError("Expected the Valkyrie to show 5 turn pictures from north to east, saw {0}",
		         seen.size());
		ok = false;
	}
	if (ok)
	{
		LogInfo("Valkyrie turned from north to east in {0} pictures, held to speed {1}",
		        seen.size(), cap);
	}
	craft->die(*state, true);
	return ok;
}

// A flying craft moves a straight step of a tile in 128 / speed of the original's 36ths of a second,
// and a diagonal step in half as long again (UFO2P.EXE 0x39d4f)
static bool test_flying_pace(sp<GameState> state)
{
	LogInfo("Testing the flying pace...");
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	StateRef<VehicleType> craftType{state.get(), UString("VEHICLETYPE_VALKYRIE_INTERCEPTOR")};
	if (!city || !city->map || !craftType)
	{
		LogError("No city or no Valkyrie Interceptor");
		return false;
	}
	bool ok = true;
	const unsigned updateTicks = 2 * TICKS_MULTIPLIER;
	struct Leg
	{
		const char *name;
		Vec3<int> from;
		Vec3<int> to;
		float stepTime; // in straight steps' time per tile along x
	};
	const Leg legs[] = {{"straight", {20, 30, 8}, {32, 30, 8}, 1.0f},
	                    {"diagonal", {20, 40, 8}, {32, 52, 8}, 1.5f}};
	for (auto &leg : legs)
	{
		const Vec3<float> start = Vec3<float>{leg.from} + Vec3<float>{0.5f, 0.5f, 0.5f};
		auto craft = city->placeVehicle(*state, craftType, state->getPlayer(), start,
		                                leg.stepTime > 1.0f ? (float)M_PI * 0.75f
		                                                    : (float)M_PI * 0.5f);
		if (!craft || !craft->tileObject)
		{
			LogError("Couldn't place a Valkyrie at {0}", leg.from);
			return false;
		}
		// With no craft to attack or follow, it cruises at two thirds of full speed (0x59a3f)
		const float speed = static_cast<float>(static_cast<int>(craft->getSpeed()) * 2 / 3);
		const int acceleration = craft->speedChange();
		craft->setMission(*state, VehicleMission::gotoLocation(*state, *craft, leg.to));
		// It plans its way, then speeds up from standing by its acceleration each update, as on
		// the road (0x39bb3)
		for (int i = 0; i < 20 && craft->currentSpeed == 0.0f; i++)
		{
			craft->update(*state, updateTicks);
		}
		float last = craft->currentSpeed;
		if (std::abs(last - std::min((float)acceleration, speed)) > 0.001f)
		{
			LogError("Expected a Valkyrie to start at speed {0}, got {1}",
			         std::min((float)acceleration, speed), last);
			ok = false;
		}
		for (int i = 0; i < 50 && craft->currentSpeed < speed; i++)
		{
			craft->update(*state, updateTicks);
			const float wanted = std::min(last + acceleration, speed);
			if (std::abs(craft->currentSpeed - wanted) > 0.001f)
			{
				LogError("Expected a Valkyrie's speed to go from {0} to {1}, got {2}", last, wanted,
				         craft->currentSpeed);
				ok = false;
				break;
			}
			last = craft->currentSpeed;
		}
		if (craft->position.x <= start.x)
		{
			LogError("The Valkyrie didn't move east on the {0} leg", leg.name);
			ok = false;
		}
		const float startX = craft->position.x;
		for (int i = 0; i < 4; i++)
		{
			craft->update(*state, updateTicks);
		}
		const float travelled = craft->position.x - startX;
		const float wanted =
		    speed * 4.0f * updateTicks / (128.0f * TICKS_MULTIPLIER * leg.stepTime);
		// The mover counts the ticks to a step's end in whole ticks, so it may gain up to a tick's
		// travel when it passes one
		const float oneTick = speed / (128.0f * TICKS_MULTIPLIER * leg.stepTime);
		if (std::abs(travelled - wanted) > oneTick + 0.001f)
		{
			LogError("Expected a Valkyrie at speed {0} to go {1} tiles east in 4 updates on a {2} "
			         "leg, it went {3}",
			         speed, wanted, leg.name, travelled);
			ok = false;
		}
		else
		{
			LogInfo("Valkyrie at speed {0} went {1} tiles east in 4 updates on a {2} leg", speed,
			        travelled, leg.name);
		}
		craft->die(*state, true);
	}

	// Attacking a craft, it keeps at its attack mode's distance (0x596a0): standard, 8 tiles.
	// Far off or too close it goes at full speed; just outside the distance at the target's
	// speed + 1, and at it at the target's speed.
	{
		StateRef<VehicleType> ufoType{state.get(), UString("VEHICLETYPE_ALIEN_ASSAULT_SHIP")};
		auto craft = city->placeVehicle(*state, craftType, state->getPlayer(),
		                                Vec3<float>{20.5f, 60.5f, 8.5f}, 0.0f);
		auto ufo = ufoType ? city->placeVehicle(*state, ufoType, state->getAliens(),
		                                        Vec3<float>{40.5f, 60.5f, 8.5f}, 0.0f)
		                   : nullptr;
		if (!craft || !ufo)
		{
			LogError("Couldn't place a Valkyrie and an Assault Ship");
			return false;
		}
		craft->attackMode = Vehicle::AttackMode::Standard;
		craft->setMission(*state, VehicleMission::attackVehicle(*state, *craft,
		                                                        {state.get(), ufo}));
		ufo->aimSpeed = 5.0f;
		const float full = craft->getSpeed();
		struct Case
		{
			float gap;
			float wanted;
		};
		const Case cases[] = {{20.0f, full}, {11.0f, 6.0f}, {9.0f, 5.0f}, {7.0f, 5.0f},
		                      {5.0f, full}};
		for (auto &c : cases)
		{
			ufo->setPosition(craft->position + Vec3<float>{c.gap, 0.0f, 0.0f});
			const float aim = craft->flyingAimSpeed(*state);
			if (aim != c.wanted)
			{
				LogError("Expected a Valkyrie {0} tiles from its target to aim for speed {1}, "
				         "got {2}",
				         c.gap, c.wanted, aim);
				ok = false;
			}
		}
		// Where it flies to (0x59287): the target's column at its own level, near it once it is over
		// it, and a level over a ground vehicle
		{
			const Vec3<int> own = craft->tileObject->getOwningTile()->position;
			craft->altitude = Vehicle::Altitude::High;
			const Vec3<int> away = own + Vec3<int>{12, 3, -4};
			auto goal = craft->getChaseGoal(*state, away, false);
			auto free = [&](Vec3<int> t)
			{
				for (auto &o : city->map->getTile(t)->ownedObjects)
				{
					if (o->getType() == TileObject::Type::Scenery)
					{
						return false;
					}
				}
				return true;
			};
			int level = (int)craft->altitude;
			while (level > 1 && !free({away.x, away.y, level}))
			{
				level--;
			}
			if (goal != Vec3<int>{away.x, away.y, level})
			{
				LogError("Expected a Valkyrie to chase to {0} at level {1}, got {2}", away, level,
				         goal);
				ok = false;
			}
			const Vec3<int> car = {away.x, away.y, 2};
			goal = craft->getChaseGoal(*state, car, true);
			if (goal != Vec3<int>{car.x, car.y, 3})
			{
				LogError("Expected a Valkyrie to go a level over a car at {0}, got {1}", car, goal);
				ok = false;
			}
			std::set<std::pair<int, int>> spots;
			for (int i = 0; i < 1000; i++)
			{
				goal = craft->getChaseGoal(*state, {own.x, own.y, 2}, false);
				if (std::abs(goal.x - own.x) > 2 || std::abs(goal.y - own.y) > 2)
				{
					LogError("Expected a spot within 2 tiles of {0}, got {1}", own, goal);
					ok = false;
					break;
				}
				spots.insert({goal.x, goal.y});
			}
			if (spots.size() != 24)
			{
				LogError("Expected all 24 spots round a craft over its target, got {0}",
				         spots.size());
				ok = false;
			}
			craft->altitude = Vehicle::Altitude::Standard;
		}
		// Too close to an armed enemy, a craft attacking it makes for a point further off (0x38e10);
		// far away it goes straight for it
		{
			for (auto &c : {std::pair<float, bool>{5.0f, true}, {25.0f, false}})
			{
				craft->setMission(*state, VehicleMission::attackVehicle(*state, *craft,
				                                                        {state.get(), ufo}));
				craft->setPosition(Vec3<float>{20.5f, 60.5f, 8.5f});
				craft->goalPosition = craft->position;
				craft->goalWaypoints.clear();
				craft->facing = craft->goalFacing = (float)M_PI * 0.5f;
				craft->direction = VehicleType::Direction::E;
				craft->velocity = {1.0f, 0.0f, 0.0f};
				ufo->setPosition(craft->position + Vec3<float>{c.first, 0.0f, 0.0f});
				// One with nowhere to go is no threat until it fires
				ufo->setMission(*state, VehicleMission::patrol(*state, *ufo));
				// The first tile of a path is the one it is on
				for (int i = 0; i < 3 && craft->goalPosition == craft->position; i++)
				{
					craft->update(*state, 1);
				}
				const float step = craft->goalPosition.x - 20.5f;
				if (c.second ? step >= 0.0f : step <= 0.0f)
				{
					LogError("Expected a Valkyrie {0} tiles west of its target to step {1}, it "
					         "stepped {2} tiles east",
					         c.first, c.second ? "west" : "east", step);
					ok = false;
				}
			}
			// A minute's flight against a UFO that is after it: the more careful the attack mode, the
			// further off the craft stays, and it never stops flying about
			float lastGap = 1000.0f;
			for (auto mode : {Vehicle::AttackMode::Defensive, Vehicle::AttackMode::Standard,
			                  Vehicle::AttackMode::Aggressive})
			{
				craft->attackMode = mode;
				for (auto &pair : {std::make_pair(craft, ufo), std::make_pair(ufo, craft)})
				{
					auto &v = pair.first;
					v->setPosition(Vec3<float>{v == craft ? 50.5f : 60.5f, 60.5f, 9.5f});
					v->goalPosition = v->position;
					v->goalWaypoints.clear();
					v->facing = v->goalFacing;
					v->fireTarget = pair.second;
					v->setMission(*state, VehicleMission::attackVehicle(*state, *v,
					                                                    {state.get(), pair.second}));
				}
				float gaps = 0.0f, flown = 0.0f;
				const int updates = 60 * TICKS_PER_SECOND / 4;
				for (int i = 0; i < updates; i++)
				{
					const auto before = craft->position;
					craft->health = craft->type->health;
					ufo->health = ufo->type->health;
					craft->update(*state, 4);
					ufo->update(*state, 4);
					flown += glm::length(craft->position - before);
					gaps += glm::length(craft->position - ufo->position) / updates;
				}
				LogWarning("Dogfight, mode {0}: mean gap {1} tiles, {2} tiles flown", (int)mode, gaps,
				           flown);
				if (gaps >= lastGap || flown < 60.0f)
				{
					LogError("Expected a Valkyrie in mode {0} to keep closer than {1} tiles and to "
					         "keep moving, it kept {2} and flew {3}",
					         (int)mode, lastGap, gaps, flown);
					ok = false;
				}
				lastGap = gaps;
			}
			craft->attackMode = Vehicle::AttackMode::Standard;
			craft->setPosition(Vec3<float>{20.5f, 60.5f, 8.5f});
			ufo->fireTarget.reset();
			craft->fireTarget.reset();
			ufo->missions.clear();
			ufo->aimSpeed = 5.0f;
			craft->goalPosition = craft->position;
			craft->goalWaypoints.clear();
			craft->facing = craft->goalFacing;
			craft->setMission(*state, VehicleMission::attackVehicle(*state, *craft,
			                                                        {state.get(), ufo}));
		}
		// A UFO keeps 5 tiles from the craft it picked to fire at (+0x158), and that craft, with no
		// target of its own, counts as chased and goes at full speed
		{
			craft->missions.clear();
			ufo->fireTarget = craft;
			craft->aimSpeed = 4.0f;
			const float ufoFull = ufo->getSpeed();
			ufo->setPosition(craft->position + Vec3<float>{20.0f, 0.0f, 0.0f});
			if (ufo->flyingAimSpeed(*state) != ufoFull)
			{
				LogError("Expected a UFO 20 tiles from its target to aim for full speed {0}, got {1}",
				         ufoFull, ufo->flyingAimSpeed(*state));
				ok = false;
			}
			ufo->setPosition(craft->position + Vec3<float>{5.0f, 0.0f, 0.0f});
			if (ufo->flyingAimSpeed(*state) != std::min(4.0f, ufoFull))
			{
				LogError("Expected a UFO 5 tiles from its target to match its speed 4, got {0}",
				         ufo->flyingAimSpeed(*state));
				ok = false;
			}
			if (craft->flyingAimSpeed(*state) != full)
			{
				LogError("Expected a Valkyrie chased by a UFO to aim for full speed {0}, got {1}",
				         full, craft->flyingAimSpeed(*state));
				ok = false;
			}
			ufo->fireTarget.reset();
			if (craft->flyingAimSpeed(*state) != static_cast<float>(static_cast<int>(full) * 2 / 3))
			{
				LogError("Expected a Valkyrie no one chases to aim for {0}, got {1}",
				         static_cast<int>(full) * 2 / 3, craft->flyingAimSpeed(*state));
				ok = false;
			}
		}
		// Fired on, each step it picks two thirds of full speed plus up to a third more (0x3d638)
		craft->ticksFiredOn = 35 * updateTicks;
		const int fullInt = static_cast<int>(full);
		for (int i = 0; i < 20; i++)
		{
			craft->pickStepSpeed(*state);
			if (craft->underFireSpeed < fullInt * 2 / 3 || craft->underFireSpeed > full)
			{
				LogError("Expected a Valkyrie under fire to pick a speed from {0} to {1}, got {2}",
				         fullInt * 2 / 3, full, craft->underFireSpeed);
				ok = false;
				break;
			}
		}
		// Group control (0x596e3): with several craft selected, the others keep to the first one's
		// speed as if following it, at their attack mode's distance (standard: 8 tiles)
		{
			craft->missions.clear();
			craft->attackMode = Vehicle::AttackMode::Standard;
			auto leader = city->placeVehicle(*state, craftType, state->getPlayer(),
			                                 Vec3<float>{20.5f, 40.5f, 8.5f}, 0.0f);
			if (!leader)
			{
				LogError("Couldn't place a second Valkyrie");
				return false;
			}
			leader->aimSpeed = 4.0f;
			city->cityViewSelectedOwnedVehicles = {{state.get(), leader}, {state.get(), craft}};
			struct GroupCase
			{
				float gap;
				float wanted;
			};
			const GroupCase groupCases[] = {{20.0f, full}, {11.0f, 5.0f}, {9.0f, 4.0f},
			                                {7.0f, 4.0f},  {5.0f, full}};
			for (auto &c : groupCases)
			{
				craft->setPosition(leader->position + Vec3<float>{c.gap, 0.0f, 0.0f});
				const float aim = craft->flyingAimSpeed(*state);
				if (aim != c.wanted)
				{
					LogError("Expected a selected Valkyrie {0} tiles behind the first to aim for "
					         "speed {1}, got {2}",
					         c.gap, c.wanted, aim);
					ok = false;
				}
			}
			// The first one, and any craft not selected, don't follow
			if (leader->flyingAimSpeed(*state) != static_cast<float>(static_cast<int>(full) * 2 / 3))
			{
				LogError("Expected the first selected Valkyrie to aim for {0}, got {1}",
				         static_cast<int>(full) * 2 / 3, leader->flyingAimSpeed(*state));
				ok = false;
			}
			city->cityViewSelectedOwnedVehicles.clear();
			if (craft->flyingAimSpeed(*state) != static_cast<float>(static_cast<int>(full) * 2 / 3))
			{
				LogError("Expected a Valkyrie no longer selected to aim for {0}, got {1}",
				         static_cast<int>(full) * 2 / 3, craft->flyingAimSpeed(*state));
				ok = false;
			}
			leader->die(*state, true);
		}
		craft->die(*state, true);
		ufo->die(*state, true);
	}
	return ok;
}

// Up a hill and on: the tile after the hill keeps the side the vehicle came in by, and on the
// hill it is drawn in its lane (the original's hill routes, UFO2P.EXE 0xd6a00 entries 16 to 47)
static bool test_road_hill(sp<GameState> state)
{
	LogInfo("Testing driving up a hill...");
	bool ok = true;
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	StateRef<VehicleType> carType{state.get(), UString("VEHICLETYPE_POLICE_CAR")};
	StateRef<Organisation> police{state.get(), UString("ORG_MEGAPOL")};
	auto rest = [&city](Vec3<int> tile) { return city->map->getTile(tile)->getRestingPosition(); };

	// A hill going up northwards, with road south of it and two tiles of road north of it a
	// level up
	Vec3<int> hill = {-1, -1, -1};
	for (auto &s : city->scenery)
	{
		auto t = s->type;
		if (t->tile_type != SceneryTileType::TileType::Road || t->hill.size() < 4 || !t->hill[0])
		{
			continue;
		}
		auto pos = s->initialPosition;
		if (isRoad(city, pos + Vec3<int>{0, 1, 0}, nullptr) &&
		    isRoad(city, pos + Vec3<int>{0, -1, 1}, nullptr) &&
		    isRoad(city, pos + Vec3<int>{0, -2, 1}, nullptr))
		{
			hill = pos;
			break;
		}
	}
	if (hill.x < 0)
	{
		LogError("No hill going up northwards found");
		return false;
	}
	const Vec3<int> below = hill + Vec3<int>{0, 1, 0};
	const Vec3<int> top = hill + Vec3<int>{0, -1, 1};
	// Only this car is moved here, so a vehicle that the traffic check above happened to leave near
	// the hill would hold it up for good
	std::vector<sp<Vehicle>> inTheWay;
	for (auto &v : state->vehicles)
	{
		if (v.second->city == city && v.second->tileObject && v.second->type->isGround() &&
		    glm::length(v.second->position - rest(hill)) < 8.0f)
		{
			inTheWay.push_back(v.second);
		}
	}
	for (auto &v : inTheWay)
	{
		v->die(*state, true);
	}
	auto car = city->placeVehicle(*state, carType, police, rest(below), 0.0f);
	if (!car)
	{
		LogError("Failed to place the car");
		return false;
	}
	car->setPosition(rest(below) + Vec3<float>{0.0f, 1.0f, 0.0f});
	car->setPosition(rest(below));
	car->goalPosition = car->position;
	car->setMission(*state, VehicleMission::gotoLocation(*state, *car, top + Vec3<int>{0, -1, 0}));
	bool onHill = false, onTop = false;
	for (int i = 0; i < 400 && ok && car->position.y > top.y + 0.2f; i++)
	{
		car->update(*state, 2 * TICKS_MULTIPLIER);
		const auto drawn = car->tileObject->getPosition();
		if (car->roadTile == hill)
		{
			onHill = true;
			if (car->roadEntrySide != 2 || std::abs(drawn.x - (hill.x + 20.5f / 32.0f)) > 0.01f)
			{
				LogError("Expected the car in the northbound lane up the hill, got side {0} at {1}",
				         car->roadEntrySide, drawn);
				ok = false;
			}
		}
		else if (car->roadTile == top)
		{
			onTop = true;
			if (car->roadEntrySide != 2 || car->roadFacing < 0.0f ||
			    std::abs(drawn.x - (top.x + 20.5f / 32.0f)) > 0.01f)
			{
				LogError("Expected the car on its route after the hill, got side {0} at {1} "
				         "facing {2}",
				         car->roadEntrySide, drawn, car->roadFacing);
				ok = false;
			}
		}
		else if (car->position.y < below.y && car->roadTile != below)
		{
			LogError("Expected the car on the hill or the road after it, it is at {0} on {1}",
			         car->position, car->roadTile);
			ok = false;
		}
	}
	if (!onHill || !onTop)
	{
		LogError("Expected the car to drive up the hill and on, it is at {0}", car->position);
		ok = false;
	}
	car->die(*state, true);
	return ok;
}

// The Superhuman city's lower highway is a loop with no junction and no ramps (#1750). Its road
// segments used to keep one link, so pathfinding read a second past the end. A road vehicle that
// falls onto it can't drive home, so it now crashes rather than being stranded there.
static bool test_road_loop(sp<GameState> state)
{
	LogInfo("Testing the closed road loop...");
	bool ok = true;
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	auto &segs = city->roadSegments;
	int bad = 0;
	for (size_t i = 0; i < segs.size(); i++)
	{
		if (segs[i].tilePosition.size() > 1 && segs[i].connections.size() != 2)
		{
			LogError("Road segment {0} from {1} has {2} tiles and {3} links", i,
			         segs[i].tilePosition.front(), segs[i].tilePosition.size(),
			         segs[i].connections.size());
			bad++;
		}
		for (auto c : segs[i].connections)
		{
			if (c < 0 || c >= (int)segs.size())
			{
				LogError("Road segment {0} links to {1}, out of range", i, c);
				bad++;
			}
		}
	}
	if (bad)
	{
		ok = false;
	}

	// The parts of the road network, by the links between segments either way
	std::vector<std::vector<int>> links(segs.size());
	for (size_t i = 0; i < segs.size(); i++)
	{
		for (auto c : segs[i].connections)
		{
			if (c >= 0 && c < (int)segs.size())
			{
				links[i].push_back(c);
				links[c].push_back((int)i);
			}
		}
	}
	std::vector<int> part(segs.size(), -1);
	std::vector<int> partTiles;
	for (size_t i = 0; i < segs.size(); i++)
	{
		if (part[i] != -1 || segs[i].tilePosition.empty())
		{
			continue;
		}
		int p = (int)partTiles.size();
		partTiles.push_back(0);
		std::vector<int> todo = {(int)i};
		part[i] = p;
		while (!todo.empty())
		{
			int s = todo.back();
			todo.pop_back();
			partTiles[p] += (int)segs[s].tilePosition.size();
			for (auto c : links[s])
			{
				if (part[c] == -1)
				{
					part[c] = p;
					todo.push_back(c);
				}
			}
		}
	}
	int mainPart = 0;
	for (int p = 0; p < (int)partTiles.size(); p++)
	{
		if (partTiles[p] > partTiles[mainPart])
		{
			mainPart = p;
		}
	}
	// A long road cut off from the main network (the upper highway runs just above it), and a road
	// on the main network. The Griffon is dropped inside the road's own tile.
	Vec3<int> loopTile = {-1, -1, -1}, mainTile = {-1, -1, -1};
	int loopParts = 0;
	for (int p = 0; p < (int)partTiles.size(); p++)
	{
		if (p != mainPart && partTiles[p] >= 100)
		{
			LogInfo("Road cut off from the rest: {0} tiles", partTiles[p]);
			loopParts++;
		}
	}
	for (size_t i = 0; i < segs.size(); i++)
	{
		if (segs[i].tilePosition.size() < 3)
		{
			continue;
		}
		auto tile = segs[i].tilePosition[segs[i].tilePosition.size() / 2];
		if (part[i] == mainPart && mainTile.x < 0)
		{
			mainTile = tile;
		}
		else if (part[i] != mainPart && partTiles[part[i]] >= 100 && loopTile.x < 0)
		{
			loopTile = tile;
		}
	}
	if (loopTile.x < 0 || mainTile.x < 0)
	{
		LogError("Expected a long road cut off from the rest, found {0}, and a main road, found {1}",
		         loopTile, mainTile);
		return false;
	}
	// A home on the main network
	StateRef<Building> home;
	for (auto &b : city->buildings)
	{
		auto entrance = b->carEntranceLocation;
		if (entrance.x >= 0 && city->getRoadSegmentID(entrance) >= 0 &&
		    part[city->getRoadSegmentID(entrance)] == mainPart)
		{
			home = b;
			break;
		}
	}
	if (!home)
	{
		LogError("No building with a car entrance on the main road network");
		return false;
	}

	StateRef<VehicleType> griffonType{state.get(), UString("VEHICLETYPE_GRIFFON_AFV")};
	auto drop = [&](Vec3<int> tile)
	{
		Vec3<float> pos = {tile.x + 0.5f, tile.y + 0.5f, tile.z + 0.9f};
		auto v = city->placeVehicle(*state, griffonType, state->getPlayer(), pos, 0.0f);
		v->homeBuilding = home;
		v->startFalling(*state);
		for (int i = 0; i < 400 && v->falling; i++)
		{
			v->update(*state, TICKS_MULTIPLIER);
		}
		return v;
	};
	auto stranded = drop(loopTile);
	if (stranded->falling || !(stranded->sliding || stranded->crashed))
	{
		LogError("Expected a Griffon falling onto the road loop at {0} to crash, falling {1} "
		         "sliding {2} crashed {3}",
		         loopTile, stranded->falling, stranded->sliding, stranded->crashed);
		ok = false;
	}
	stranded->die(*state, true);
	auto fine = drop(mainTile);
	if (fine->falling || fine->sliding || fine->crashed)
	{
		LogError("Expected a Griffon falling onto the main road at {0} to drive on, falling {1} "
		         "sliding {2} crashed {3}",
		         mainTile, fine->falling, fine->sliding, fine->crashed);
		ok = false;
	}
	fine->die(*state, true);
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
	traceCrashes();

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

	// The game's own seed is the time too, but isn't shown. TEST_SEED replays a run
	const auto seed = getenv("TEST_SEED") ? strtoull(getenv("TEST_SEED"), nullptr, 10)
	                                      : (unsigned long long)std::time(nullptr);
	LogWarning("Seed {0}", seed);
	OpenApoc::config().set("OpenApoc.NewFeature.SeedRng", false);
	state->rng.seed(seed);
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
	if (!test_road_acceleration(state))
	{
		LogError("Road acceleration test failed");
		return EXIT_FAILURE;
	}
	if (!test_road_hill(state))
	{
		LogError("Road hill test failed");
		return EXIT_FAILURE;
	}
	if (!test_flying_pace(state))
	{
		LogError("Flying pace test failed");
		return EXIT_FAILURE;
	}
	if (!test_flying_turn(state))
	{
		LogError("Flying turn test failed");
		return EXIT_FAILURE;
	}

	// The Superhuman city, which has the closed road loop
	auto superhumanName = common_name;
	auto at = superhumanName.rfind("difficulty0");
	if (at == UString::npos)
	{
		LogError("Expected the difficulty to be difficulty0, got \"{0}\"", common_name);
		return EXIT_FAILURE;
	}
	superhumanName.replace(at, 11, "difficulty4");
	auto superhuman = OpenApoc::mksp<OpenApoc::GameState>();
	if (!superhuman->loadGame(superhumanName) || !superhuman->loadGame(gamestate_name))
	{
		LogError("Failed to load \"{0}\"", superhumanName);
		return EXIT_FAILURE;
	}
	superhuman->startGame();
	superhuman->initState();
	if (!test_road_loop(superhuman))
	{
		LogError("Road loop test failed");
		return EXIT_FAILURE;
	}

	LogInfo("test_city_dimension_gate success - all tests passed");
	return EXIT_SUCCESS;
}
