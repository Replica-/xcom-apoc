#ifndef _USE_MATH_DEFINES
#define _USE_MATH_DEFINES
#endif

#include "game/state/city/vehicle.h"
#include "game/state/city/steer.h"
#include "game/state/hitside.h"
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "framework/sound.h"
#include "game/state/city/agentmission.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/roadroutes.h"
#include "game/state/city/roadtraffic.h"
#include "game/state/city/scenery.h"
#include "game/state/city/vehiclemission.h"
#include "game/state/city/vequipment.h"
#include "game/state/gameevent.h"
#include "game/state/gamestate.h"
#include "game/state/gametime.h"
#include "game/state/rules/aequipmenttype.h"
#include "game/state/rules/city/citycommonsamplelist.h"
#include "game/state/rules/city/scenerytiletype.h"
#include "game/state/rules/city/vammotype.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/rules/city/vequipmenttype.h"
#include "game/state/shared/doodad.h"
#include "game/state/shared/organisation.h"
#include "game/state/shared/projectile.h"
#include "game/state/tilemap/collision.h"
#include "game/state/tilemap/tilemap.h"
#include "game/state/tilemap/tileobject_projectile.h"
#include "game/state/tilemap/tileobject_scenery.h"
#include "game/state/tilemap/tileobject_shadow.h"
#include "game/state/tilemap/tileobject_vehicle.h"
#include "library/sp.h"
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <glm/glm.hpp>
#include <glm/gtx/vector_angle.hpp>
#include <iostream>
#include <limits>
#include <random>

namespace OpenApoc
{

namespace
{
static const float M_2xPI = 2.0f * M_PI;
float xyToFacing(const Vec2<float> &xy)
{
	float a1 = acosf(-xy.y);
	float a2 = asinf(xy.x);
	return a2 >= 0 ? a1 : M_2xPI - a1;
}
Vec2<float> facingToXY(float facing) { return {sinf(facing), -cosf(facing)}; }
// return the difference f1-f2 in the range [-pi;pi]
// a negative return value means f1 is CCW from f2.
float facingDistance(float f1, float f2)
{
	float result = f1 - f2;
	while (result > M_PI)
	{
		result -= M_2xPI;
	}
	while (result <= -M_PI)
	{
		result += M_2xPI;
	}
	return result;
}

// The original moves a flying craft a step of its path at a time (UFO2P.EXE 0x39960): one tile
// across, one level up or down, or both, in 384 units of progress. Each frame adds speed × 3 ×
// the game speed setting, or speed × 2 on a diagonal step (0x39d4f), and a frame moves the game on
// by the setting in 36ths of a second. So a straight step takes 128 / speed 36ths of a second, and
// a diagonal one half as long again.
static constexpr float FLYING_STEP_PROGRESS = 128.0f;
// At the same speed, a straight step is this many times quicker than OpenApoc's old pace (2.25)
static constexpr float FLYING_PACE =
    TICK_SCALE * VELOCITY_SCALE_CITY_X / (FLYING_STEP_PROGRESS * TICKS_MULTIPLIER);

// How many straight steps' time a move (in tiles and levels) takes
float flyingSteps(Vec3<float> move)
{
	const Vec3<float> size = glm::abs(move);
	return std::max(std::max(size.x, size.y), size.z) + 0.5f * std::min(size.x, size.y);
}

// The velocity that makes the move at the original's pace for this speed
Vec3<float> flyingVelocity(Vec3<float> move, float speed)
{
	const float steps = flyingSteps(move);
	if (steps <= 0.0f || speed <= 0.0f)
	{
		return {0.0f, 0.0f, 0.0f};
	}
	const float ticks = steps * FLYING_STEP_PROGRESS * TICKS_MULTIPLIER / speed;
	return move * VELOCITY_SCALE_CITY * (float)TICK_SCALE / ticks;
}

// The speed a flying craft's velocity stands for (the reverse of flyingVelocity)
float flyingSpeedOf(Vec3<float> velocity)
{
	return flyingSteps(velocity / VELOCITY_SCALE_CITY) * FLYING_STEP_PROGRESS *
	       TICKS_MULTIPLIER / (float)TICK_SCALE;
}

// The original's turn pictures for flying craft (UFO2P.EXE 0xd6b80). For each turn from one of
// the 8 directions to another (row from × 8 + to, clockwise from north), the picture shown in
// each 40 units of the step's 384 of progress, -1 once the turn is over, and last the slowdown:
// on the turn the craft's speed is held to it over the craft's weight (0x39cda). Pictures 24 to
// 39 bank right and 40 to 55 bank left, 16 directions each, in the order the extractor loads
// them (24 faces west-north-west, 27 north; 40 west-south-west, 51 north).
constexpr int CRAFT_TURNS[64][10] = {
    {-1, -1, -1, -1, -1, -1, -1, -1, -1, 0},      {27, 27, 28, 28, 29, 29, -1, -1, -1, 0},
    {27, 28, 29, 30, 31, 31, -1, -1, -1, 25000},  {27, 28, 29, 30, 31, 32, 33, -1, -1, 15000},
    {27, 28, 29, 30, 31, 32, 33, 34, 35, 15000},  {51, 52, 53, 54, 55, 40, 41, -1, -1, 15000},
    {51, 52, 53, 54, 55, 55, -1, -1, -1, 25000},  {51, 51, 52, 52, 53, 53, -1, -1, -1, 0},
    {49, 49, 50, 50, 51, 51, -1, -1, -1, 0},      {-1, -1, -1, -1, -1, -1, -1, -1, -1, 0},
    {29, 29, 30, 30, 31, 31, -1, -1, -1, 0},      {29, 30, 31, 32, 33, 33, -1, -1, -1, 25000},
    {29, 30, 31, 32, 33, 34, 35, -1, -1, 15000},  {29, 30, 31, 32, 33, 34, 35, 36, 37, 15000},
    {49, 50, 51, 52, 53, 54, 55, -1, -1, 15000},  {49, 50, 52, 52, 53, 53, -1, -1, -1, 25000},
    {47, 48, 49, 50, 51, 51, -1, -1, -1, 25000},  {47, 47, 48, 48, 49, 49, -1, -1, -1, 0},
    {-1, -1, -1, -1, -1, -1, -1, -1, -1, 0},      {31, 31, 32, 32, 33, 33, -1, -1, -1, 0},
    {31, 32, 33, 34, 35, 35, -1, -1, -1, 25000},  {31, 32, 33, 34, 35, 36, 37, -1, -1, 15000},
    {31, 32, 33, 34, 35, 36, 37, 38, 39, 15000},  {47, 48, 49, 50, 51, 52, 53, -1, -1, 15000},
    {45, 46, 47, 48, 49, 50, 51, -1, -1, 15000},  {45, 46, 47, 48, 49, 49, -1, -1, -1, 25000},
    {45, 45, 46, 46, 47, 47, -1, -1, -1, 0},      {-1, -1, -1, -1, -1, -1, -1, -1, -1, 0},
    {33, 33, 34, 34, 35, 35, -1, -1, -1, 0},      {33, 34, 35, 36, 37, 37, -1, -1, -1, 25000},
    {33, 34, 35, 36, 37, 38, 39, -1, -1, 15000},  {33, 34, 35, 36, 37, 38, 39, 24, 25, 15000},
    {35, 36, 37, 38, 39, 24, 25, 26, 27, 15000},  {43, 44, 45, 46, 47, 48, 49, -1, -1, 15000},
    {43, 44, 45, 46, 47, 47, -1, -1, -1, 25000},  {43, 43, 44, 44, 45, 45, -1, -1, -1, 0},
    {-1, -1, -1, -1, -1, -1, -1, -1, -1, 0},      {35, 35, 36, 36, 37, 37, -1, -1, -1, 0},
    {35, 36, 37, 38, 39, 39, -1, -1, -1, 25000},  {35, 36, 37, 38, 39, 24, 25, -1, -1, 15000},
    {37, 38, 39, 24, 25, 26, 27, -1, -1, 15000},  {37, 38, 39, 24, 25, 26, 27, 28, 29, 15000},
    {41, 42, 43, 44, 45, 46, 47, -1, -1, 15000},  {41, 42, 43, 44, 45, 45, -1, -1, -1, 25000},
    {41, 41, 42, 42, 43, 43, -1, -1, -1, 0},      {-1, -1, -1, -1, -1, -1, -1, -1, -1, 0},
    {37, 37, 38, 38, 39, 39, -1, -1, -1, 0},      {37, 38, 39, 24, 25, 25, -1, -1, -1, 25000},
    {39, 24, 25, 26, 27, 27, -1, -1, -1, 25000},  {39, 24, 25, 26, 27, 28, 29, -1, -1, 15000},
    {39, 24, 25, 26, 27, 28, 29, 30, 31, 15000},  {55, 40, 41, 42, 43, 44, 45, -1, -1, 15000},
    {55, 40, 41, 42, 43, 43, -1, -1, -1, 25000},  {55, 55, 40, 40, 41, 41, -1, -1, -1, 0},
    {-1, -1, -1, -1, -1, -1, -1, -1, -1, 0},      {39, 39, 24, 24, 25, 25, -1, -1, -1, 0},
    {25, 25, 26, 26, 27, 27, -1, -1, -1, 0},      {25, 26, 27, 28, 29, 29, -1, -1, -1, 25000},
    {25, 26, 27, 28, 29, 30, 31, -1, -1, 15000},  {25, 26, 27, 28, 29, 30, 31, 32, 33, 15000},
    {53, 54, 55, 40, 41, 42, 43, -1, -1, 15000},  {53, 54, 55, 40, 41, 41, -1, -1, -1, 25000},
    {53, 53, 54, 54, 55, 55, -1, -1, -1, 0},      {-1, -1, -1, -1, -1, -1, -1, -1, -1, 0},
};
constexpr int CRAFT_TURN_SLOWDOWN = 9;
// A step is 384 units of progress, and a turn picture lasts 40 of them; past 360 there are none
constexpr float TURN_STEP_PROGRESS = 384.0f;
constexpr int TURN_SLICE_PROGRESS = 40;
constexpr int TURN_PROGRESS_END = 360;

// The banked pictures' directions, as the extractor loads them from picture 24 (right) and 40
// (left) on
const VehicleType::Direction TURN_DIRECTIONS_RIGHT[16] = {
    VehicleType::Direction::NWW, VehicleType::Direction::NW,  VehicleType::Direction::NNW,
    VehicleType::Direction::N,   VehicleType::Direction::NNE, VehicleType::Direction::NE,
    VehicleType::Direction::NEE, VehicleType::Direction::E,   VehicleType::Direction::SEE,
    VehicleType::Direction::SE,  VehicleType::Direction::SSE, VehicleType::Direction::S,
    VehicleType::Direction::SSW, VehicleType::Direction::SW,  VehicleType::Direction::SWW,
    VehicleType::Direction::W};
const VehicleType::Direction TURN_DIRECTIONS_LEFT[16] = {
    VehicleType::Direction::SWW, VehicleType::Direction::SW,  VehicleType::Direction::SSW,
    VehicleType::Direction::S,   VehicleType::Direction::SSE, VehicleType::Direction::SE,
    VehicleType::Direction::SEE, VehicleType::Direction::E,   VehicleType::Direction::NEE,
    VehicleType::Direction::NE,  VehicleType::Direction::NNE, VehicleType::Direction::N,
    VehicleType::Direction::NNW, VehicleType::Direction::NW,  VehicleType::Direction::NWW,
    VehicleType::Direction::W};
const VehicleType::Direction EIGHT_DIRECTIONS[8] = {
    VehicleType::Direction::N, VehicleType::Direction::NE, VehicleType::Direction::E,
    VehicleType::Direction::SE, VehicleType::Direction::S, VehicleType::Direction::SW,
    VehicleType::Direction::W, VehicleType::Direction::NW};

// The nearest of the 8 directions to a facing, clockwise from north
int eighthOf(float facing)
{
	return static_cast<int>(std::lround(facing / (M_PI / 4.0))) & 7;
}
} // namespace

int Vehicle::turnSlice() const
{
	if (turnFrom < 0 || turnTo < 0 || type->isGround())
	{
		return -1;
	}
	const float length = glm::length(goalPosition - stepStart);
	if (length <= 0.0f)
	{
		return -1;
	}
	const float done = 1.0f - std::min(glm::length(goalPosition - position) / length, 1.0f);
	const int progress = static_cast<int>(done * TURN_STEP_PROGRESS);
	if (progress >= TURN_PROGRESS_END)
	{
		return -1;
	}
	const int slice = progress / TURN_SLICE_PROGRESS;
	return CRAFT_TURNS[turnFrom * 8 + turnTo][slice] >= 0 ? slice : -1;
}

float Vehicle::turnSpeedCap() const
{
	// Only craft with directional pictures, not UFOs (the type's first word, 0x1285ec)
	if (type->type != VehicleType::Type::Flying || turnSlice() < 0)
	{
		return 0.0f;
	}
	const int slowdown = CRAFT_TURNS[turnFrom * 8 + turnTo][CRAFT_TURN_SLOWDOWN];
	const int weight = getWeight();
	if (slowdown == 0 || weight <= 0)
	{
		return 0.0f;
	}
	return static_cast<float>(std::max(slowdown / weight, 1));
}

template <> const UString &StateObject<Vehicle>::getPrefix()
{
	static UString prefix = "VEHICLE_";
	return prefix;
}

template <> const UString &StateObject<Vehicle>::getTypeName()
{
	static UString name = "Vehicle";
	return name;
}

template <>
const UString &StateObject<Vehicle>::getId(const GameState &state, const sp<Vehicle> ptr)
{
	static const UString emptyString = "";
	for (auto &v : state.vehicles)
	{
		if (v.second == ptr)
			return v.first;
	}
	LogError("No vehicle matching pointer {0:p}", static_cast<void *>(ptr.get()));
	return emptyString;
}

class FlyingVehicleMover : public VehicleMover
{
  public:
	FlyingVehicleMover(Vehicle &v) : VehicleMover(v) {}
	// Vehicle is considered idle whenever it's at goal in its tile, even if it has missions to do
	void updateIdle(GameState &state)
	{
		// Crashed/falling/sliding aren't doing anything
		if (vehicle.crashed || vehicle.falling || vehicle.sliding)
		{
			return;
		}
		// Vehicles on take off mission don't do anything
		if (!vehicle.missions.empty())
		{
			if (vehicle.missions.front().type == VehicleMission::MissionType::TakeOff ||
			    vehicle.missions.front().type == VehicleMission::MissionType::Land)
			{
				return;
			}
		}
		// Vehicles below ground don't do anything
		if (vehicle.position.z < 2.0f)
		{
			return;
		}
		if (steerFromThreats(state))
		{
			return;
		}
		// Don't idle every frame
		if (vehicle.ticksAutoActionAvailable > state.gameTime.getTicks())
		{
			return;
		}
		vehicle.ticksAutoActionAvailable = state.gameTime.getTicks() + TICKS_AUTO_ACTION_DELAY;

		// Step 01: Drop carried vehicle if we ever are w/o mission
		if (vehicle.missions.empty() && vehicle.carriedVehicle)
		{
			vehicle.dropCarriedVehicle(state);
		}

		// Step 02: Try to move to preferred altitude if no mission
		if (vehicle.missions.empty() && (int)vehicle.position.z != (int)vehicle.altitude)
		{
			auto targetPos = vehicle.position;
			float diff = std::abs((int)vehicle.position.z - (int)vehicle.altitude);
			if (vehicle.position.z < (int)vehicle.altitude)
			{
				targetPos.z += diff;
			}
			else
			{
				targetPos.z -= diff;
			}
			auto tFrom = vehicle.tileObject->getOwningTile();
			auto tTo = tFrom->map.getTile(targetPos);
			if (FlyingVehicleTileHelper{vehicle.tileObject->map, vehicle}.canEnterTile(tFrom, tTo))
			{
				if (!vehicle.missions.empty())
				{
					// Will need new path after moving
					vehicle.missions.front().currentPlannedPath.clear();
				}
				auto adjustHeightMission = VehicleMission::gotoLocation(state, vehicle, targetPos);
				adjustHeightMission.currentPlannedPath.emplace_front(targetPos);
				adjustHeightMission.currentPlannedPath.emplace_front(vehicle.position);
				vehicle.addMission(state, adjustHeightMission);
				return;
			}
		}

	}

	// Whether a loaded weapon has the point within its firing arc (0x5b900), or there is none
	bool weaponBears(Vec3<float> point) const
	{
		const auto facing = vehicle.type->directionToVector(vehicle.direction);
		const auto gap = point - vehicle.position;
		const float flat = sqrtf(gap.x * gap.x + gap.y * gap.y);
		const float across =
		    flat > 0.0f ? glm::angle(glm::normalize(Vec2<float>{facing.x, facing.y}),
		                             Vec2<float>{gap.x, gap.y} / flat)
		                : 0.0f;
		const float climb = atan2f(std::abs(gap.z), flat);
		bool armed = false;
		for (auto &e : vehicle.equipment)
		{
			if (e->type->type != EquipmentSlotType::VehicleWeapon ||
			    (e->type->max_ammo > 0 && e->ammo <= 0))
			{
				continue;
			}
			armed = true;
			if (across <= (float)e->type->firing_arc_1 * (float)M_PI / 8.0f &&
			    climb <= (float)e->type->firing_arc_2 * (float)M_PI / 8.0f)
			{
				return true;
			}
		}
		return !armed;
	}

	// As in the original game (UFO2P.EXE 0x38e10, called from 0x3d5b4 before each step is planned):
	// with armed enemies about, a craft makes for the best of 8 points around it instead of where
	// it was going, and plans again after each step. Nothing in the original looks at shots coming
	// in. Returns whether it set off.
	bool steerFromThreats(GameState &state)
	{
		if (vehicle.missions.empty() || !vehicle.tileObject ||
		    vehicle.health < vehicle.type->crash_health)
		{
			return false;
		}
		auto &mission = vehicle.missions.front();
		const bool isAlien = vehicle.owner == state.getAliens();
		sp<Vehicle> attacked;
		Vec3<int> goal;
		switch (mission.type)
		{
			case VehicleMission::MissionType::AttackVehicle:
				if (!mission.targetVehicle || !mission.targetVehicle->tileObject)
				{
					return false;
				}
				attacked = mission.targetVehicle.getSp();
				goal = attacked->position;
				break;
			case VehicleMission::MissionType::GotoLocation:
			case VehicleMission::MissionType::GotoBuilding:
			case VehicleMission::MissionType::GotoPortal:
			case VehicleMission::MissionType::Patrol:
			case VehicleMission::MissionType::AttackBuilding:
				if (mission.currentPlannedPath.empty())
				{
					return false;
				}
				goal = mission.currentPlannedPath.back();
				break;
			default:
				return false;
		}
		const Vec3<int> tile = vehicle.position;
		if (goal == tile)
		{
			return false;
		}
		// X-COM's craft only do it on an order to attack (0x3d508)
		if (vehicle.owner == state.getPlayer() && !attacked)
		{
			return false;
		}
		auto target = vehicle.fireTarget.lock();
		// Others than the aliens go straight on while none of their weapons bears on what they are
		// up against, so as to turn towards it (0x3de60)
		auto against = attacked ? attacked : target;
		if (!isAlien && against && against->tileObject && !against->crashed &&
		    !weaponBears(against->position))
		{
			return false;
		}
		// The distance the attack mode keeps (table 0x12d8c0)
		int keep = 5;
		if (!isAlien)
		{
			switch (vehicle.attackMode)
			{
				case Vehicle::AttackMode::Evasive:
					keep = 20;
					break;
				case Vehicle::AttackMode::Defensive:
					keep = 12;
					break;
				case Vehicle::AttackMode::Standard:
					keep = 8;
					break;
				case Vehicle::AttackMode::Aggressive:
					keep = 4;
					break;
			}
		}
		// The rule itself is checked against the original's code in tests/test_steer.cpp
		SteerRequest request;
		request.tile = {tile.x, tile.y};
		request.goal = {goal.x, goal.y};
		request.facing = eighthOf(vehicle.facing);
		request.keep = keep;
		request.onlyTarget = !isAlien && vehicle.attackMode == Vehicle::AttackMode::Evasive;
		request.hardHit = isAlien && vehicle.recentDamage > vehicle.health / 10;
		// Nobody further off can matter
		const int reach = std::max(30, 2 * keep + 4);
		std::vector<SteerCraft> others;
		for (auto &entry : state.vehicles)
		{
			auto &other = entry.second;
			if (other->city != vehicle.city || !other->tileObject ||
			    other == vehicle.shared_from_this())
			{
				continue;
			}
			SteerCraft s;
			s.tile = {(int)other->position.x, (int)other->position.y};
			if (steerDistance(request.tile, s.tile) > reach)
			{
				continue;
			}
			s.hostile =
			    vehicle.owner->isRelatedTo(other->owner) == Organisation::Relation::Hostile;
			s.armed = Vehicle::isArmed(*other);
			s.crashed = other->crashed || other->falling;
			s.arrived = other->missions.empty();
			s.firedOnUs = vehicle.ticksFiredOn > 0;
			s.attacked = other == attacked;
			s.target = other == target;
			others.push_back(s);
		}
		int score[8], radius = 0;
		if (!steerScores(request, others, score, radius))
		{
			return false;
		}
		auto &map = vehicle.tileObject->map;
		FlyingVehicleTileHelper helper{map, vehicle};
		auto from = vehicle.tileObject->getOwningTile();
		bool found = false;
		Vec3<int> bestTile;
		// The best direction it can take a step in, towards the goal's level if it can
		for (int tries = 0; tries < 8 && !found; tries++)
		{
			const int i = steerBest(score);
			score[i] = std::numeric_limits<int>::min();
			const int climb = goal.z > tile.z ? 1 : (goal.z < tile.z ? -1 : 0);
			for (int z : {climb, 0})
			{
				const Vec3<int> next = {tile.x + STEER_RING[i].x, tile.y + STEER_RING[i].y,
				                        tile.z + z};
				if (map.tileIsValid(next) && next.z >= 2 &&
				    helper.canEnterTile(from, map.getTile(next)))
				{
					bestTile = next;
					found = true;
					break;
				}
			}
		}
		if (!found)
		{
			return false;
		}
		// Will need new path after moving
		mission.currentPlannedPath.clear();
		auto steer = VehicleMission::gotoLocation(state, vehicle, bestTile);
		steer.currentPlannedPath.emplace_front(bestTile);
		steer.currentPlannedPath.emplace_front(vehicle.position);
		vehicle.addMission(state, steer);
		return true;
	}

	void update(GameState &state, unsigned int ticks) override
	{
		if (vehicle.falling)
		{
			updateFalling(state, ticks);
			return;
		}
		if (vehicle.sliding)
		{
			updateSliding(state, ticks);
			return;
		}
		if (vehicle.carriedByVehicle)
		{
			if (vehicle.tileObject)
			{
				auto newPos = vehicle.carriedByVehicle->position;
				newPos.z = std::max(0.0f, newPos.z - 0.5f);
				vehicle.setPosition(newPos);
				vehicle.facing = vehicle.carriedByVehicle->facing;
				vehicle.updateSprite(state);
			}
			return;
		}
		if (vehicle.crashed)
		{
			if (vehicle.smokeDoodad)
			{
				vehicle.smokeDoodad->update(state, ticks);
			}
			if (vehicle.type->type != VehicleType::Type::UFO)
			{
				updateCrashed(state, ticks);
				return;
			}
		}
		auto ticksToTurn = ticks;
		auto ticksToMove = ticks;

		unsigned lastTicksToTurn = 0;
		unsigned lastTicksToMove = 0;

		// The mark of a shot fired at it wears off (0x57870)
		vehicle.ticksFiredOn = vehicle.ticksFiredOn > ticks ? vehicle.ticksFiredOn - ticks : 0;
		// The speed it should go at: the speed picked for this step under fire, or by its target
		// and attack mode (0x596a0)
		vehicle.aimSpeed = vehicle.underFireSpeed > 0.0f ? vehicle.underFireSpeed
		                                                 : vehicle.flyingAimSpeed(state);

		// Ticks a straight step of a tile takes at the original's pace (0x39960)
		int ticksPerTile = FLYING_STEP_PROGRESS * TICKS_MULTIPLIER / vehicle.aimSpeed;

		// The speed moves towards that by the craft's acceleration (0x39bb3, as on roads), and the
		// velocity for this step with it
		{
			const float before = vehicle.currentSpeed;
			if (state.skipTurboCalculations)
			{
				vehicle.currentSpeed = vehicle.aimSpeed;
			}
			else
			{
				vehicle.changeSpeed(vehicle.aimSpeed, ticks);
			}
			// On a sharp turn it is held to the turn's speed for its weight (0x39cda)
			const float turnCap = vehicle.turnSpeedCap();
			if (turnCap > 0.0f && vehicle.currentSpeed > turnCap)
			{
				vehicle.currentSpeed = turnCap;
			}
			if (vehicle.position != vehicle.goalPosition)
			{
				if (before <= 0.0f || glm::length(vehicle.velocity) <= 0.0f)
				{
					vehicle.velocity = flyingVelocity(vehicle.goalPosition - vehicle.position,
					                                  vehicle.currentSpeed);
				}
				else
				{
					vehicle.velocity *= vehicle.currentSpeed / before;
				}
			}
		}

		// Flag whether we need to update banking and direction
		bool updateSprite = false;
		// Move until we become idle or run out of ticks
		while (ticksToMove != lastTicksToMove || ticksToTurn != lastTicksToTurn)
		{
			lastTicksToMove = ticksToMove;
			lastTicksToTurn = ticksToTurn;

			// We may have left the map and need to cease to move
			auto vehicleTile = this->vehicle.tileObject;
			if (!vehicleTile)
			{
				break;
			}

			// Advance vehicle facing to goal
			if (ticksToTurn > 0 && vehicle.facing != vehicle.goalFacing)
			{
				updateSprite = true;
				if (vehicle.ticksToTurn > 0)
				{
					if (vehicle.ticksToTurn > ticksToTurn)
					{
						vehicle.ticksToTurn -= ticksToTurn;
						vehicle.facing += vehicle.angularVelocity * (float)ticksToTurn;
						ticksToTurn = 0;
						if (vehicle.facing < 0.0f)
						{
							vehicle.facing += M_2xPI;
						}
						if (vehicle.facing >= M_2xPI)
						{
							vehicle.facing -= M_2xPI;
						}
					}
					else
					{
						ticksToTurn -= vehicle.ticksToTurn;
						vehicle.facing = vehicle.goalFacing;
						vehicle.ticksToTurn = 0;
						vehicle.angularVelocity = 0.0f;
						vehicle.ticksAutoActionAvailable = 0;
					}
				}
			}

			// Advance vehicle position to goal
			if (ticksToMove > 0 && vehicle.goalPosition != vehicle.position)
			{
				updateSprite = true;
				Vec3<float> vectorToGoal = vehicle.goalPosition - vehicle.position;
				int distanceToGoal =
				    glm::length(vectorToGoal * VELOCITY_SCALE_CITY) /
				    std::max(0.00001f, glm::length(vehicle.velocity / (float)TICK_SCALE));
				// Cannot reach in one go
				if (distanceToGoal > ticksToMove)
				{
					auto newPos = vehicle.position;
					newPos += vehicle.velocity * (float)ticksToMove / VELOCITY_SCALE_CITY /
					          (float)TICK_SCALE;
					vehicle.setPosition(newPos);
					ticksToMove = 0;
				}
				else
				// Can reach in one go
				{
					vehicle.setPosition(vehicle.goalPosition);
					vehicle.velocity = {0.0f, 0.0f, 0.0f};
					ticksToMove -= distanceToGoal;
				}
			}

			// Request new goal
			if (vehicle.position == vehicle.goalPosition && vehicle.facing == vehicle.goalFacing)
			{
				// Need to pop before checking idle
				vehicle.popFinishedMissions(state);
				// Vehicle is considered idle if at goal even if there's more missions to do
				updateIdle(state);
				int turboTiles = state.skipTurboCalculations ? ticksToMove / ticksPerTile : 0;
				int turboTilesBefore = turboTiles;
				// Get new goal from mission
				if (!vehicle.getNewGoal(state, turboTiles))
				{
					// Arrived: it hovers, keeping its speed for its next move, as in the original
					if (!vehicle.tileObject)
					{
						return;
					}
					break;
				}
				// Turbo movement
				int turboTilesMoved = turboTilesBefore - turboTiles;
				if (turboTilesMoved > 0)
				{
					// Figure out facing
					Vec3<float> vectorToGoal = vehicle.goalPosition - vehicle.position;
					Vec2<float> targetFacingVector = {vectorToGoal.x, vectorToGoal.y};
					// New facing as well?
					if (targetFacingVector.x != 0.0f || targetFacingVector.y != 0.0f)
					{
						targetFacingVector = glm::normalize(targetFacingVector);
						vehicle.goalFacing = xyToFacing(targetFacingVector);
					}
					// Move and turn instantly
					vehicle.position = vehicle.goalPosition;
					vehicle.facing = vehicle.goalFacing;
					vehicle.ticksToTurn = 0;
					vehicle.angularVelocity = 0.0f;
					updateSprite = true;
					ticksToMove -= ticksPerTile * turboTilesMoved;
				}
				// New position goal acquired, set velocity and angles
				if (vehicle.position != vehicle.goalPosition)
				{
					// Under fire, each step picks its speed (0x3d5b9)
					vehicle.pickStepSpeed(state);
					if (vehicle.underFireSpeed > 0.0f)
					{
						vehicle.aimSpeed = vehicle.underFireSpeed;
					}
					// From standing it sets off at 2 (0x4df5f)
					if (vehicle.currentSpeed <= 0.0f)
					{
						vehicle.currentSpeed = std::min(2.0f, vehicle.aimSpeed);
					}
					Vec3<float> vectorToGoal =
					    (vehicle.goalPosition - vehicle.position) * VELOCITY_SCALE_CITY;
					Vec2<float> targetFacingVector = {vectorToGoal.x, vectorToGoal.y};
					// The original faces the craft the step's way at once (0x3a762), and shows
					// the turn from the way it last went across in pictures (0x3a6d0); a step
					// only up or down keeps its facing and shows none
					vehicle.stepStart = vehicle.position;
					vehicle.turnFrom = -1;
					vehicle.turnTo = -1;
					if (targetFacingVector.x != 0.0f || targetFacingVector.y != 0.0f)
					{
						targetFacingVector = glm::normalize(targetFacingVector);
						vehicle.goalFacing = xyToFacing(targetFacingVector);
						vehicle.turnFrom = eighthOf(vehicle.facing);
						vehicle.turnTo = eighthOf(vehicle.goalFacing);
						vehicle.facing = vehicle.goalFacing;
						vehicle.ticksToTurn = 0;
						vehicle.angularVelocity = 0.0f;
						// On a sharp turn it starts the step no faster than the turn allows
						const float turnCap = vehicle.turnSpeedCap();
						if (turnCap > 0.0f && vehicle.currentSpeed > turnCap)
						{
							vehicle.currentSpeed = turnCap;
						}
					}
					vehicle.velocity = flyingVelocity(vehicle.goalPosition - vehicle.position,
					                                  vehicle.currentSpeed);
				}
				// If new position requires new facing or we acquired new facing only
				if (vehicle.facing != vehicle.goalFacing)
				{
					float d = facingDistance(vehicle.goalFacing, vehicle.facing);
					if (d > 0.0f)
					{
						// Rotate CW towards goal
						vehicle.angularVelocity = std::min(vehicle.getAngularSpeed(), d);
					}
					else
					{
						// Rotate CCW towards goal
						vehicle.angularVelocity = std::max(-vehicle.getAngularSpeed(), d);
					}
					// Establish ticks to turn
					// (turn further than we need, again, for animation purposes)
					// d += 0.12f * (float)M_PI;
					vehicle.ticksToTurn = floorf(d / vehicle.angularVelocity);

					// Here we just slow down velocity if we're moving too quickly
					if (vehicle.position != vehicle.goalPosition &&
					    glm::length(vehicle.velocity) > 0.0f)
					{
						Vec3<float> vectorToGoal =
						    (vehicle.goalPosition - vehicle.position) * VELOCITY_SCALE_CITY;
						int ticksToMove =
						    std::max(floorf(glm::length(vectorToGoal) /
						                    glm::length(vehicle.velocity) * (float)TICK_SCALE) -
						                 5.0f,
						             2.0f);
						if (ticksToMove < vehicle.ticksToTurn)
						{
							// The turning speed is FLYING_PACE times what this was made for
							vehicle.velocity *= std::abs(vehicle.angularVelocity) *
							                    TURNING_SLOW_DOWN_CORRECTION / FLYING_PACE;
						}
					}
				}
			}
		}
		// Update sprite if required
		if (updateSprite)
		{
			vehicle.updateSprite(state);
		}
	}
};

// The original's road routes run 4.5 / 32 of a tile right of the tile's centre line
// (UFO2P.EXE 0xd50a0: northbound at x = 20, southbound at x = 11 of 32)
static constexpr float ROAD_LANE_OFFSET = 4.5f / 32.0f;
// The original moves a road vehicle along its route by its speed each 36th of a second, with 128
// to a tile (UFO2P.EXE 0x33d74: by speed × the game speed setting each frame; 0x33d96), so
// speed / (128 × TICKS_MULTIPLIER) tiles a tick. A velocity moves a vehicle velocity /
// (TICK_SCALE × VELOCITY_SCALE_CITY_X) tiles a tick, so a road vehicle's velocity is its speed
// times this (2.25).
static constexpr float ROAD_TILE_PROGRESS = 128.0f;
static constexpr float ROAD_VELOCITY_SCALE =
    TICK_SCALE * VELOCITY_SCALE_CITY_X / (ROAD_TILE_PROGRESS * TICKS_MULTIPLIER);
// A vehicle held up for 60 updates turns round, where it can (0x329d0)
static constexpr unsigned TRAFFIC_STALL_TICKS = 60 * 2 * TICKS_MULTIPLIER;

Vec3<float> Vehicle::laneOffset() const
{
	if (!type->isGround() || type->eatsScenery || falling || sliding ||
	    crashed || carriedByVehicle)
	{
		return {0.0f, 0.0f, 0.0f};
	}
	// The right-hand side of the heading (facing 0 is north, towards -y)
	const auto heading = facingToXY(facing);
	return Vec3<float>{-heading.y, heading.x, 0.0f} * ROAD_LANE_OFFSET;
}

bool Vehicle::heldUpWithoutRoutes(GameState &state, Vec3<float> goal) const
{
	Vec2<float> move = {goal.x - position.x, goal.y - position.y};
	if (glm::length(move) < 0.0001f)
	{
		return false;
	}
	move = glm::normalize(move);
	// The tile a vehicle is entering is the one its route goes into (UFO2P.EXE 0x32190 reads the
	// next tile of the route). A goal on a tile's edge is in the tile to the south or east of it,
	// but for a vehicle going north or west it is still in the tile it is leaving, so the goal is
	// looked at a little further along the way
	auto enteredTile = [](Vec3<float> from, Vec3<float> to)
	{
		Vec2<float> way = {to.x - from.x, to.y - from.y};
		const float length = glm::length(way);
		if (length > 0.0001f)
		{
			way /= length;
		}
		else
		{
			way = {0.0f, 0.0f};
		}
		return Vec3<int>{(int)floorf(to.x + way.x * 0.05f), (int)floorf(to.y + way.y * 0.05f),
		                 (int)floorf(to.z)};
	};
	const Vec3<int> goalTile = enteredTile(position, goal);
	bool goalIsJunction = false;
	if (city->map->tileIsValid(goalTile))
	{
		auto &scenery = city->map->getTile(goalTile)->presentScenery;
		goalIsJunction = scenery && scenery->type->tile_type == SceneryTileType::TileType::Road &&
		                 scenery->type->road_type == SceneryTileType::RoadType::Junction;
	}
	// A vehicle that is already on the junction has nothing to wait to enter. Two vehicles inside
	// one, a car leaving it and a bike crossing it, would otherwise each hold the other up for
	// ever (the goal of a vehicle leaving by a tile's edge is that edge, still in the tile)
	const Vec3<int> myTile = {(int)floorf(position.x), (int)floorf(position.y),
	                          (int)floorf(position.z)};
	if (myTile == goalTile)
	{
		goalIsJunction = false;
	}
	const float myDistance = glm::length(Vec2<float>{goal.x - position.x, goal.y - position.y});

	for (auto &pair : state.vehicles)
	{
		auto &other = pair.second;
		if (other.get() == this || other->city != city || !other->tileObject ||
		    !other->type->isGround() || other->type->eatsScenery ||
		    other->crashed || other->falling || other->sliding || other->carriedByVehicle ||
		    std::abs(other->position.z - position.z) > 1.0f)
		{
			continue;
		}
		const Vec2<float> gap = {other->position.x - position.x, other->position.y - position.y};
		const auto otherHeading = facingToXY(other->facing);
		const float sameWay = glm::dot(otherHeading, move);
		const float ahead = glm::dot(gap, move);
		const float across = std::abs(gap.x * move.y - gap.y * move.x);
		// Queueing (0x32000, 0x32190): one vehicle at a time in a lane, so a vehicle waits while
		// another going the same way is within a tile ahead of it
		if (sameWay > 0.7f && ahead > 0.0f && ahead <= 1.0f && across < 0.5f)
		{
			return true;
		}
		// Junctions (0x32190, 0x324b0): a vehicle crossing its way on the junction it is about to
		// enter, or about to enter it first, holds it back. Opposite straights don't cross.
		if (!goalIsJunction || sameWay < -0.7f)
		{
			continue;
		}
		const Vec3<int> otherTile = {(int)floorf(other->position.x),
		                             (int)floorf(other->position.y),
		                             (int)floorf(other->position.z)};
		if (otherTile == goalTile && sameWay < 0.7f)
		{
			return true;
		}
		const Vec3<int> otherGoalTile = enteredTile(other->position, other->goalPosition);
		if (otherGoalTile == goalTile && sameWay < 0.7f && other->trafficStallTicks == 0)
		{
			const float otherDistance = glm::length(Vec2<float>{
			    other->goalPosition.x - other->position.x, other->goalPosition.y - other->position.y});
			if (otherDistance < myDistance ||
			    (otherDistance == myDistance && other.get() < this))
			{
				return true;
			}
		}
	}
	return false;
}

namespace
{
// Whether a road vehicle follows the original's road routes (the Overspawn walks on its own)
bool drivesRoadRoutes(const Vehicle &v)
{
	return v.type->isGround() && !v.type->eatsScenery && !v.falling && !v.sliding &&
	       !v.crashed && !v.carriedByVehicle && v.city && v.tileObject;
}

// Whether a tile holds a road, and whether that road is a junction
bool isRoadTile(TileMap &map, Vec3<int> tile, bool *junction = nullptr)
{
	if (tile.x < 0 || !map.tileIsValid(tile))
	{
		return false;
	}
	auto &scenery = map.getTile(tile)->presentScenery;
	if (!scenery || scenery->type->tile_type != SceneryTileType::TileType::Road)
	{
		return false;
	}
	if (junction)
	{
		*junction = scenery->type->road_type == SceneryTileType::RoadType::Junction;
	}
	return true;
}

Vec3<int> tileOf(Vec3<float> pos)
{
	return {(int)floorf(pos.x), (int)floorf(pos.y), (int)floorf(pos.z)};
}

// The road tile a road vehicle at 'pos' is on. Coming up a hill it is still below the level of
// the road it has driven onto until it reaches the tile's middle.
Vec3<int> roadTileOf(TileMap &map, Vec3<float> pos)
{
	const Vec3<int> tile = tileOf(pos);
	const Vec3<int> above = tile + Vec3<int>{0, 0, 1};
	if (!isRoadTile(map, tile) && isRoadTile(map, above))
	{
		return above;
	}
	return tile;
}

bool sameColumn(Vec3<int> a, Vec3<int> b) { return a.x == b.x && a.y == b.y; }

const Vec3<int> NO_TILE = {-1, -1, -1};
} // namespace

std::vector<Vec3<int>> Vehicle::roadTilesAhead(size_t count) const
{
	std::vector<Vec3<int>> tiles;
	if (!drivesRoadRoutes(*this) || count == 0)
	{
		return tiles;
	}
	auto &map = *city->map;
	tiles.push_back(roadTileOf(map, position));
	auto add = [&tiles, count](Vec3<int> tile)
	{
		if (tiles.size() < count && !sameColumn(tile, tiles.back()))
		{
			tiles.push_back(tile);
		}
	};
	add(roadTileOf(map, goalPosition));
	for (auto &waypoint : goalWaypoints)
	{
		add(roadTileOf(map, waypoint));
	}
	if (!missions.empty())
	{
		for (auto &step : missions.front().currentPlannedPath)
		{
			add(step);
		}
	}
	return tiles;
}

int Vehicle::roadExitSide(Vec3<int> tile, int entrySide, Vec3<int> next) const
{
	const int side = next.x >= 0 ? RoadRoutes::sideOf(tile, next) : -1;
	if (side >= 0)
	{
		return side;
	}
	if (entrySide < 0)
	{
		return -1;
	}
	// Turning round on this tile, or going straight on as far as is known
	return tile == roadTurnRoundTile ? entrySide : RoadRoutes::opposite(entrySide);
}

bool Vehicle::roadTrafficRecord(RoadTrafficVehicle &r) const
{
	auto routes = RoadRoutes::get();
	if (!routes || !drivesRoadRoutes(*this))
	{
		return false;
	}
	// A vehicle standing where it was put has no side it came in by yet: it is taken to be
	// going straight the way it faces
	const Vec3<int> roadTile = roadTileOf(*city->map, position);
	int roadEntrySide = this->roadEntrySide;
	if (roadEntrySide < 0 || this->roadTile != roadTile)
	{
		const auto h = facingToXY(facing);
		const int headSide = std::abs(h.x) > std::abs(h.y) ? (h.x > 0 ? 1 : 3) : (h.y > 0 ? 2 : 0);
		roadEntrySide = RoadRoutes::opposite(headSide);
	}
	const auto ahead = roadTilesAhead(3);
	if (ahead.empty() || ahead[0] != roadTile || !isRoadTile(*city->map, roadTile))
	{
		return false;
	}
	const Vec3<int> next = ahead.size() > 1 ? ahead[1] : NO_TILE;
	const int exitSide = roadExitSide(roadTile, roadEntrySide, next);
	if (exitSide < 0)
	{
		return false;
	}
	// The route across this tile is the side in plus 4 times the side out (0xd6a00); the hill
	// routes (+16 and +32) count as the flat ones, which the original's table has no rows for
	r.active = true;
	r.onRoad = true;
	r.city = 0;
	r.tile = roadTile;
	r.route = roadEntrySide + 4 * exitSide;
	r.heading = exitSide;
	// How far along its route, 4 to a point: as for where it is drawn
	float done = 0.0f;
	const Vec3<int> goalTile = roadTileOf(*city->map, goalPosition);
	if (exitSide != roadEntrySide)
	{
		auto fromEdge = [this, roadTile](int side)
		{
			switch (side)
			{
				case 0:
					return position.y - roadTile.y;
				case 1:
					return roadTile.x + 1.0f - position.x;
				case 2:
					return roadTile.y + 1.0f - position.y;
				default:
					return position.x - roadTile.x;
			}
		};
		const float fromEntry = fromEdge(roadEntrySide);
		done = fromEntry < 0.5f ? fromEntry : 1.0f - fromEdge(exitSide);
	}
	else
	{
		const float toGoal =
		    glm::length(Vec2<float>{goalPosition.x - position.x, goalPosition.y - position.y});
		done = 1.0f - (sameColumn(goalTile, roadTile) ? toGoal + 0.5f : toGoal - 0.5f);
	}
	done = std::min(std::max(done, 0.0f), 1.0f);
	r.progress = static_cast<int>(done * RoadTraffic::routeLength(r.route) * 4.0f);
	// The next tile and the route across it
	const bool nextIsRoad = next.x >= 0 && RoadRoutes::sideOf(roadTile, next) >= 0 &&
	                        isRoadTile(*city->map, next);
	r.nextTile = nextIsRoad ? next : roadTile;
	if (nextIsRoad)
	{
		const int nextEntry = RoadRoutes::opposite(exitSide);
		const Vec3<int> after = ahead.size() > 2 ? ahead[2] : NO_TILE;
		const int afterSide = after.x >= 0 ? RoadRoutes::sideOf(next, after) : -1;
		const int nextExit = afterSide >= 0 ? afterSide : RoadRoutes::opposite(nextEntry);
		r.nextRoute = nextEntry + 4 * nextExit;
		r.nextHeading = nextExit;
	}
	else
	{
		r.nextRoute = -1;
		r.nextHeading = exitSide;
	}
	r.speed = static_cast<int>(currentSpeed + 0.5f);
	r.fullSpeed = static_cast<int>(getSpeed());
	r.aimSpeed = roadAim;
	r.held = roadHeld;
	return true;
}

bool Vehicle::heldUpByTraffic(GameState &state, Vec3<float> goal, float target)
{
	roadHeld = false;
	roadAim = static_cast<int>(target);
	if (!RoadRoutes::get())
	{
		return heldUpWithoutRoutes(state, goal);
	}
	// The vehicles that could matter are those near it; the rules look at the tiles it is on and
	// goes to
	std::vector<RoadTrafficVehicle> all;
	size_t me = 0;
	bool found = false;
	int slot = 0;
	for (auto &pair : state.vehicles)
	{
		auto &other = *pair.second;
		slot++;
		RoadTrafficVehicle record;
		if (&other == this)
		{
			if (!roadTrafficRecord(record))
			{
				return heldUpWithoutRoutes(state, goal);
			}
			record.slot = slot;
			record.aimSpeed = roadAim;
			record.held = false;
			me = all.size();
			found = true;
			all.push_back(record);
		}
		else if (other.city == city && other.tileObject && other.type->isGround() &&
		         std::abs(other.position.x - position.x) < 4.0f &&
		         std::abs(other.position.y - position.y) < 4.0f &&
		         std::abs(other.position.z - position.z) < 2.0f && other.roadTrafficRecord(record))
		{
			record.slot = slot;
			all.push_back(record);
		}
	}
	if (!found)
	{
		return false;
	}
	RoadTraffic::update(all, me,
	                    [this](Vec3<int> tile)
	                    {
		                    bool junction = false;
		                    return isRoadTile(*city->map, tile, &junction) && junction;
	                    });
	roadAim = all[me].aimSpeed;
	roadHeld = all[me].held;
	return roadHeld && roadAim == 0;
}

int Vehicle::roadSpeedLimit() const
{
	auto routes = RoadRoutes::get();
	if (!routes || roadEntrySide < 0)
	{
		return 0;
	}
	const auto ahead = roadTilesAhead(3);
	if (ahead.empty() || ahead[0] != roadTile || !isRoadTile(*city->map, roadTile))
	{
		return 0;
	}
	const Vec3<int> next = ahead.size() > 1 ? ahead[1] : NO_TILE;
	const int exitSide = roadExitSide(roadTile, roadEntrySide, next);
	if (exitSide < 0)
	{
		return 0;
	}
	// A turn here (UFO2P.EXE 0x34049, 0x3277a)
	const int here = routes->route(roadEntrySide, exitSide).turnSpeed;
	if (here > 0)
	{
		return here;
	}
	// On a straight road, it already slows for a turn on the next tile (0x340bf). At a junction
	// the original only knows whether it will turn there, and slows to 3 if so (0x34094).
	if (next.x < 0 || RoadRoutes::sideOf(roadTile, next) != exitSide)
	{
		return 0;
	}
	bool junction = false;
	if (!isRoadTile(*city->map, next, &junction))
	{
		return 0;
	}
	const int nextEntry = RoadRoutes::opposite(exitSide);
	const Vec3<int> after = ahead.size() > 2 ? ahead[2] : NO_TILE;
	const int afterSide = after.x >= 0 ? RoadRoutes::sideOf(next, after) : -1;
	const int nextExit = afterSide >= 0 ? afterSide : RoadRoutes::opposite(nextEntry);
	if (junction)
	{
		return nextExit != RoadRoutes::opposite(nextEntry) ? 3 : 0;
	}
	return routes->route(nextEntry, nextExit).turnSpeed;
}

int Vehicle::speedChange() const
{
	// The first engine fitted gives the power (UFO2P.EXE 0x77334). The weight is the vehicle's
	// and its equipment's (0x772a7), as getWeight() counts it.
	const int weight = getWeight();
	for (auto &e : equipment)
	{
		if (e->type->type == EquipmentSlotType::VehicleEngine)
		{
			const int acceleration = weight > 0 ? e->type->power / weight : 0;
			return std::min(std::max(acceleration, 1), 10);
		}
	}
	// Without an engine (UFOs), the vehicle keeps its type's acceleration
	return std::max(1, static_cast<int>(type->acceleration));
}

void Vehicle::changeSpeed(float target, unsigned ticks)
{
	// Each 36th of a second the speed moves by half the acceleration towards the speed it should
	// go at, without passing it (0x34220: by acceleration × setting / 2 a frame, while the frame
	// moves the game on by the setting in 36ths of a second)
	const float change =
	    speedChange() * static_cast<float>(ticks) / (2.0f * TICKS_MULTIPLIER);
	if (currentSpeed < target)
	{
		currentSpeed = std::min(currentSpeed + change, target);
	}
	else
	{
		currentSpeed = std::max(currentSpeed - change, target);
	}
}

// The craft a vehicle is attacking or following, if its first mission is to
static sp<Vehicle> pursuedVehicle(const Vehicle &v)
{
	if (v.missions.empty())
	{
		return nullptr;
	}
	const auto &mission = v.missions.front();
	if ((mission.type == VehicleMission::MissionType::AttackVehicle ||
	     mission.type == VehicleMission::MissionType::FollowVehicle) &&
	    mission.targetVehicle)
	{
		return mission.targetVehicle.getSp();
	}
	return nullptr;
}

float Vehicle::flyingAimSpeed(GameState &state) const
{
	const int full = static_cast<int>(getSpeed());
	int aim = 0;
	// A craft attacking or following another (+0xcf = 1, or a UFO's own target, which only its
	// mode, 6, follows: profile table 0x12d8be +0x47) keeps at its attack mode's distance for the
	// target's type (+0x02 by type). Evasive 20 tiles, defensive 12, standard 8, aggressive 4,
	// UFOs 5.
	auto target = pursuedVehicle(*this);
	if (!target && type->type == VehicleType::Type::UFO)
	{
		target = fireTarget.lock();
	}
	// Group control (0x596e3, 0x59817): several craft selected in the city view keep to the first
	// one's speed as if following it, at their attack mode's distance (its profile has the same
	// distance for every craft type). This holds only while they stay selected
	if (!target && city)
	{
		auto &selected = city->cityViewSelectedOwnedVehicles;
		if (selected.size() > 1 && selected.front().getSp().get() != this)
		{
			for (auto &v : selected)
			{
				if (v.getSp().get() == this)
				{
					target = selected.front().getSp();
					break;
				}
			}
		}
	}
	if (target && target->city == city && target->tileObject && !target->crashed)
	{
		int keep = 8;
		if (type->type == VehicleType::Type::UFO)
		{
			keep = 5;
		}
		else
		{
			switch (attackMode)
			{
				case AttackMode::Evasive:
					keep = 20;
					break;
				case AttackMode::Defensive:
					keep = 12;
					break;
				case AttackMode::Standard:
					keep = 8;
					break;
				case AttackMode::Aggressive:
					keep = 4;
					break;
			}
		}
		// The largest gap in tiles and levels (0x5ce00)
		const Vec3<int> a = position;
		const Vec3<int> b = target->position;
		const int distance =
		    std::max({std::abs(a.x - b.x), std::abs(a.y - b.y), std::abs(a.z - b.z)});
		const int margin = (keep >= 3 ? 1 : 0) + 1;
		const int targetAim = static_cast<int>(target->aimSpeed);
		if (distance > keep + keep / 2 || distance < keep - margin)
		{
			aim = full;
		}
		else if (distance > keep + margin)
		{
			aim = targetAim + 1;
		}
		else
		{
			aim = targetAim;
		}
	}
	else
	{
		// Chased by a UFO attacking it, with no target of its own: full speed. Otherwise two
		// thirds of full speed.
		bool chased = false;
		for (auto &pair : state.vehicles)
		{
			auto &other = pair.second;
			if (other.get() == this || other->city != city || !other->tileObject ||
			    other->type->type != VehicleType::Type::UFO || other->crashed)
			{
				continue;
			}
			if (pursuedVehicle(*other).get() == this || other->fireTarget.lock().get() == this)
			{
				chased = true;
				break;
			}
		}
		aim = chased ? full : full * 2 / 3;
	}
	// A damaged craft below its retreat threshold, but not crashing, goes at full speed (+0x16a,
	// set at 0x58721)
	if (health < getRetreatThreshold() && health >= type->crash_health)
	{
		aim = full;
	}
	return static_cast<float>(std::min(std::max(aim, 1), std::max(full, 1)));
}

void Vehicle::pickStepSpeed(GameState &state)
{
	// Not while crashing, and not in the aggressive mode, whose profile has no types marked
	// (0x12d928 +0x6a)
	const int full = static_cast<int>(getSpeed());
	if (ticksFiredOn > 0 && attackMode != AttackMode::Aggressive &&
	    health >= type->crash_health && full > 0)
	{
		underFireSpeed = static_cast<float>(
		    std::min(full * 2 / 3 + randBoundsInclusive(state.rng, 0, full / 3), full));
	}
	else
	{
		underFireSpeed = 0.0f;
	}
}

Vec3<float> Vehicle::roadDrawPosition(Vec3<float> pos, float &drawFacing) const
{
	drawFacing = -1.0f;
	auto routes = RoadRoutes::get();
	if (!routes || !drivesRoadRoutes(*this) || roadEntrySide < 0)
	{
		return pos + laneOffset();
	}
	// On a hill the original's routes are the straights at the same place across the tile, only
	// climbing (UFO2P.EXE 0xd6a00 entries 16 to 47), as OpenApoc's own height already does
	const Vec3<int> tile = roadTileOf(*city->map, pos);
	const Vec3<int> goalTile = roadTileOf(*city->map, goalPosition);
	const bool goalHere = sameColumn(goalTile, tile);
	if (tile != roadTile || !isRoadTile(*city->map, tile) ||
	    (!goalHere && RoadRoutes::sideOf(tile, goalTile) < 0))
	{
		return pos + laneOffset();
	}
	const auto ahead = roadTilesAhead(2);
	const int exitSide = roadExitSide(tile, roadEntrySide, ahead.size() > 1 ? ahead[1] : NO_TILE);
	if (exitSide < 0)
	{
		return pos + laneOffset();
	}
	// How far along the tile the vehicle is: it goes from the edge it came in by, through the
	// middle (where its moves begin and end) to the edge it leaves by
	float done = 0.0f;
	if (exitSide != roadEntrySide)
	{
		auto fromEdge = [&pos, &tile](int side)
		{
			switch (side)
			{
				case 0:
					return pos.y - tile.y;
				case 1:
					return tile.x + 1.0f - pos.x;
				case 2:
					return tile.y + 1.0f - pos.y;
				default:
					return pos.x - tile.x;
			}
		};
		const float fromEntry = fromEdge(roadEntrySide);
		done = fromEntry < 0.5f ? fromEntry : 1.0f - fromEdge(exitSide);
	}
	else
	{
		// Turning round: to the middle and back out
		const float toGoal =
		    glm::length(Vec2<float>{goalPosition.x - pos.x, goalPosition.y - pos.y});
		done = 1.0f - (goalHere ? toGoal + 0.5f : toGoal - 0.5f);
	}
	const auto point = routes->route(roadEntrySide, exitSide).at(done);
	drawFacing = point.facing;
	return {tile.x + point.offset.x, tile.y + point.offset.y, pos.z};
}

bool Vehicle::turnRoundInTraffic(GameState &state [[maybe_unused]])
{
	auto routes = RoadRoutes::get();
	if (!routes || !drivesRoadRoutes(*this) || roadEntrySide < 0 || missions.empty() ||
	    goalPosition.z != position.z)
	{
		return false;
	}
	// Only on a straight road, not at a junction or on a bend (0x32a58, 0x32a62), and not on a hill,
	// which has no route for turning round (0xd6a00)
	bool junction = true;
	if (!isRoadTile(*city->map, roadTile, &junction) || junction ||
	    city->map->getTile(roadTile)->presentScenery->type->isHill)
	{
		return false;
	}
	const auto ahead = roadTilesAhead(2);
	const int exitSide =
	    roadExitSide(roadTile, roadEntrySide, ahead.size() > 1 ? ahead[1] : NO_TILE);
	if (exitSide != RoadRoutes::opposite(roadEntrySide))
	{
		return false;
	}
	// It takes the turn-round route of this tile instead (0 for 8, 5 for 13, 10 for 2, 15 for 7):
	// on to the middle of the tile, or back to it if it has passed it, then out the way it came,
	// and it plans a new way from there that doesn't go on the way it was going
	roadTurnRoundTile = roadTile;
	roadAvoidFrom = roadTile;
	roadAvoidStep = RoadRoutes::neighbour(roadTile, exitSide);
	goalWaypoints.clear();
	goalPosition = city->map->getTile(roadTile)->getRestingPosition();
	missions.front().currentPlannedPath.clear();
	const Vec3<float> toGoal = (goalPosition - position) * VELOCITY_SCALE_CITY;
	if (glm::length(toGoal) > 0.0f)
	{
		velocity = glm::normalize(toGoal) * getSpeed();
		goalFacing = xyToFacing(glm::normalize(Vec2<float>{toGoal.x, toGoal.y}));
		facing = goalFacing;
	}
	else
	{
		velocity = {0.0f, 0.0f, 0.0f};
	}
	return true;
}

class GroundVehicleMover : public VehicleMover
{
  public:
	GroundVehicleMover(Vehicle &v) : VehicleMover(v) {}
	// Vehicle is considered idle whenever it's at goal in its tile, even if it has missions to do
	void updateIdle(GameState &state)
	{
		if (vehicle.ticksAutoActionAvailable > state.gameTime.getTicks())
		{
			return;
		}
		vehicle.ticksAutoActionAvailable = state.gameTime.getTicks() + TICKS_AUTO_ACTION_DELAY;

		// Do ground vehicles even do anything when idle? Do they dodge?
	}

	void update(GameState &state, unsigned int ticks) override
	{
		if (vehicle.falling)
		{
			updateFalling(state, ticks);
			return;
		}
		if (vehicle.sliding)
		{
			updateSliding(state, ticks);
			return;
		}
		if (vehicle.carriedByVehicle)
		{
			auto newPos = vehicle.carriedByVehicle->position;
			newPos.z = std::max(0.0f, newPos.z - 0.5f);
			vehicle.setPosition(newPos);
			vehicle.facing = vehicle.carriedByVehicle->facing;
			vehicle.updateSprite(state);
			return;
		}
		if (vehicle.crashed)
		{
			if (vehicle.smokeDoodad)
			{
				vehicle.smokeDoodad->update(state, ticks);
			}
			updateCrashed(state, ticks);
			return;
		}

		// A route past a gap (e.g. destroyed road) has been seen to leave a non-finite goal or
		// velocity, which then raised an error dialog every tick (#1718). Drop the route and
		// drive home instead.
		auto isFinite = [](const Vec3<float> &v)
		{ return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); };
		if (!isFinite(vehicle.goalPosition) || !isFinite(vehicle.velocity))
		{
			LogWarning("Vehicle {0} has an invalid route, returning home", vehicle.name);
			vehicle.goalWaypoints.clear();
			vehicle.goalPosition = vehicle.position;
			vehicle.velocity = {0.0f, 0.0f, 0.0f};
			vehicle.setMission(state, VehicleMission::gotoBuilding(state, vehicle));
			return;
		}

		auto ticksToMove = ticks;
		// This is amount of ticks (on average) per 1 tile travelled
		// a units travels 4 speed per second in tiles, where 4 is ticks_per_sec/tick_scale
		// so this = ticks_per_sec / (speed * ticks_per_sec / tick_scale / city_scale )
		// which simplifies to 1 / (speed / tick_scale / city_scale)
		// or to tick_scale * city_scale / speed. A road vehicle goes the original's pace.
		int ticksPerTile =
		    TICK_SCALE * VELOCITY_SCALE_CITY.x / (vehicle.getSpeed() * ROAD_VELOCITY_SCALE);

		unsigned lastTicksToMove = 0;

		// See that we're not in the air
		if (vehicle.tileObject && !vehicle.tileObject->getOwningTile()->presentScenery &&
		    !vehicle.city->map->getTile(vehicle.goalPosition)->presentScenery &&
		    (vehicle.goalWaypoints.empty() ||
		     !vehicle.city->map->getTile(vehicle.goalWaypoints.back())->presentScenery))
		{
			if (config().getBool("OpenApoc.NewFeature.CrashingGroundVehicles"))
			{
				vehicle.startFalling(state);
			}
			else
			{
				vehicle.die(state);
			}
			return;
		}

		// Flag whether we need to update banking and direction
		bool updateSprite = false;
		// Whether the road speed has been changed for this update yet
		bool speedChanged = false;
		// Move until we become idle or run out of ticks
		while (ticksToMove != lastTicksToMove)
		{
			lastTicksToMove = ticksToMove;

			// We may have left the map and need to cease to move
			auto vehicleTile = this->vehicle.tileObject;
			if (!vehicleTile)
			{
				break;
			}

			// Road traffic ahead holds it back. After the original's 60 updates it turns round on
			// a straight road and finds another way, and elsewhere waits again (0x329d0). A vehicle
			// turning round is in the other lane, so nothing on its way holds it back. Without
			// the original's routes it drives on instead.
			bool trafficRan = false;
			if (ticksToMove > 0 && vehicle.goalPosition != vehicle.position &&
			    !state.skipTurboCalculations && vehicle.roadTile != vehicle.roadTurnRoundTile)
			{
				// The speed it would go at, which the traffic rules can lower (0x31fd0)
				const float fullSpeed = vehicle.getSpeed();
				const int limit = vehicle.roadSpeedLimit();
				const float wanted =
				    limit > 0 && (float)limit < fullSpeed ? (float)limit : fullSpeed;
				trafficRan = true;
				if (!vehicle.heldUpByTraffic(state, vehicle.goalPosition, wanted))
				{
					vehicle.trafficStallTicks = 0;
				}
				else if (vehicle.trafficStallTicks < TRAFFIC_STALL_TICKS)
				{
					// It stops where it is, and later starts off again from standing (0x326ec)
					vehicle.trafficStallTicks += ticksToMove;
					vehicle.currentSpeed = 0.0f;
					break;
				}
				else if (RoadRoutes::get())
				{
					vehicle.trafficStallTicks = 0;
					vehicle.currentSpeed = 0.0f;
					if (!vehicle.turnRoundInTraffic(state))
					{
						break;
					}
					updateSprite = true;
				}
			}

			// It speeds up to its engine's speed, and on a road slows down for turns (0x34049),
			// changing speed by its acceleration (0x34220). This happens once an update.
			if (ticksToMove > 0 && vehicle.goalPosition != vehicle.position)
			{
				const float fullSpeed = vehicle.getSpeed();
				const int limit = vehicle.roadSpeedLimit();
				float target = limit > 0 && (float)limit < fullSpeed ? (float)limit : fullSpeed;
				// Traffic ahead can slow it to a crawl, short of stopping (0x32190, 0x324b0)
				if (trafficRan && vehicle.roadHeld && (float)vehicle.roadAim < target)
				{
					target = (float)vehicle.roadAim;
				}
				vehicle.aimSpeed = target;
				if (state.skipTurboCalculations)
				{
					vehicle.currentSpeed = target;
				}
				else if (!speedChanged)
				{
					vehicle.changeSpeed(target, ticks);
					speedChanged = true;
				}
				const float current = glm::length(vehicle.velocity);
				if (vehicle.currentSpeed <= 0.0f)
				{
					break;
				}
				if (current > 0.0f)
				{
					vehicle.velocity *= vehicle.currentSpeed * ROAD_VELOCITY_SCALE / current;
				}
			}

			// Advance vehicle position to goal
			if (ticksToMove > 0 && vehicle.goalPosition != vehicle.position)
			{
				updateSprite = true;
				Vec3<float> vectorToGoal = vehicle.goalPosition - vehicle.position;
				int distanceToGoal =
				    glm::length(vectorToGoal * VELOCITY_SCALE_CITY) /
				    std::max(0.00001f, glm::length(vehicle.velocity / (float)TICK_SCALE));
				// Cannot reach in one go
				if (distanceToGoal > ticksToMove)
				{
					auto newPos = vehicle.position;
					newPos += vehicle.velocity * (float)ticksToMove / VELOCITY_SCALE_CITY /
					          (float)TICK_SCALE;
					vehicle.setPosition(newPos);
					ticksToMove = 0;
				}
				else
				// Can reach in one go
				{
					vehicle.setPosition(vehicle.goalPosition);
					vehicle.velocity = {0.0f, 0.0f, 0.0f};
					ticksToMove -= distanceToGoal;
				}
			}

			// Request new goal
			if (vehicle.position == vehicle.goalPosition)
			{
				bool waypoint = false;
				if (!vehicle.goalWaypoints.empty())
				{
					vehicle.goalPosition = vehicle.goalWaypoints.front();
					vehicle.goalWaypoints.pop_front();
					waypoint = true;
				}
				else
				{
					// Need to pop before checking idle
					vehicle.popFinishedMissions(state);
					// Vehicle is considered idle if at goal even if there's more missions to do
					updateIdle(state);
					int turboTiles = state.skipTurboCalculations ? ticksToMove / ticksPerTile : 0;
					int turboTilesBefore = turboTiles;
					// Get new goal from mission
					if (!vehicle.getNewGoal(state, turboTiles))
					{
						if (!vehicle.tileObject)
						{
							return;
						}
						// It has stopped
						vehicle.currentSpeed = 0.0f;
						break;
					}
					// Turbo movement
					int turboTilesMoved = turboTilesBefore - turboTiles;
					if (turboTilesMoved > 0)
					{
						vehicle.position = vehicle.goalPosition;
						vehicle.facing = vehicle.goalFacing;
						updateSprite = true;
						ticksToMove -= ticksPerTile * turboTilesMoved;
					}
				}
				float speed = vehicle.getSpeed();
				// New position goal acquired, set velocity and angles
				if (vehicle.position != vehicle.goalPosition)
				{
					// Set up waypoint if got new position from mission
					if (!waypoint)
					{
						// If changing height
						if (vehicle.position.z != vehicle.goalPosition.z)
						{
							auto heightCurrent = vehicle.position.z - floorf(vehicle.position.z);
							auto heightGoal =
							    vehicle.goalPosition.z - floorf(vehicle.goalPosition.z);
							bool fromFlat = heightCurrent < 0.25f || heightCurrent > 0.75f;
							bool toFlat = heightGoal < 0.25f || heightGoal > 0.75f;
							// If we move from flat to flat then we're changing from into to onto
							// Change Z in the middle of the way
							if (fromFlat && toFlat)
							{
								vehicle.goalWaypoints.push_back(vehicle.goalPosition);
								// Add waypoint after midpoint at target z level
								Vec3<float> waypoint = {
								    vehicle.position.x * 0.45f + vehicle.goalPosition.x * 0.55f,
								    vehicle.position.y * 0.45f + vehicle.goalPosition.y * 0.55f,
								    vehicle.goalPosition.z};
								vehicle.goalWaypoints.push_front(waypoint);
								// Add waypoint before midpoint at current z level
								vehicle.goalPosition.x =
								    vehicle.position.x * 0.55f + vehicle.goalPosition.x * 0.45f;
								vehicle.goalPosition.y =
								    vehicle.position.y * 0.55f + vehicle.goalPosition.y * 0.45f;
								vehicle.goalPosition.z = vehicle.position.z;
							}
							else
								// If we're on flat surface then first move to midpoint then start
								// to
								// change Z
								if (fromFlat)
								{
									vehicle.goalWaypoints.push_back(vehicle.goalPosition);
									// Add midpoint waypoint at target z level
									vehicle.goalPosition.x =
									    (vehicle.position.x + vehicle.goalPosition.x) / 2.0f;
									vehicle.goalPosition.y =
									    (vehicle.position.y + vehicle.goalPosition.y) / 2.0f;
									vehicle.goalPosition.z = vehicle.position.z;
								}
								// Else if we end on flat surface first change Z then move flat
								else if (toFlat)
								{
									vehicle.goalWaypoints.push_back(vehicle.goalPosition);
									// Add midpoint waypoint at current z level
									vehicle.goalPosition.x =
									    (vehicle.position.x + vehicle.goalPosition.x) / 2.0f;
									vehicle.goalPosition.y =
									    (vehicle.position.y + vehicle.goalPosition.y) / 2.0f;
								}
							// If we're moving from nonflat to nonflat then we need no midpoint at
							// all
						}
					}

					Vec3<float> vectorToGoal =
					    (vehicle.goalPosition - vehicle.position) * VELOCITY_SCALE_CITY;
					vehicle.velocity = glm::normalize(vectorToGoal) * speed;
					Vec2<float> targetFacingVector = {vectorToGoal.x, vectorToGoal.y};
					// New facing as well?
					if (targetFacingVector.x != 0.0f || targetFacingVector.y != 0.0f)
					{
						targetFacingVector = glm::normalize(targetFacingVector);
						vehicle.goalFacing = xyToFacing(targetFacingVector);
					}
				}
				// If new position requires new facing or we acquired new facing only
				if (vehicle.facing != vehicle.goalFacing)
				{
					vehicle.facing = vehicle.goalFacing;
					updateSprite = true;
				}
			}
		}
		// Update sprite if required
		if (updateSprite)
		{
			vehicle.updateSprite(state);
		}
	}
};

// The Overspawn (UFO2P.EXE vehicle movement type 2). It walks in a straight line at street level
// to a spot in a random building that is not the aliens' own (0x70ad0, 0x3b7c0). After every
// step, and on a timer while it is blocked, it checks the tiles its body is about to fill
// (0x41580): any solid scenery there stops it, and while stopped it destroys one such tile at a
// time, which counts as an attack on the building's owner and leaves an explosion. When nothing
// is left in its way it walks on. Having reached its spot it picks another building.
class OverspawnMover : public VehicleMover
{
  public:
	OverspawnMover(Vehicle &v) : VehicleMover(v) {}

	// The street is at level 2 (level 1 is the ground block under it)
	static constexpr int STREET_LEVEL = 2;
	// Eating and turning move on half the game speed setting a frame (0x39ab0, 0x39a07), which
	// is one step every 2 of the original's ticks
	static constexpr unsigned TICKS_PER_STEP = 2 * TICKS_MULTIPLIER;
	// The eating animation has 6 frames; after the last it checks its way again (0x39b13) and
	// takes a bite if still blocked
	static constexpr unsigned EATING_FRAMES = 6;
	// The walking frame is the step's progress (0 to 0x180) / 39 (0x3102d), so a 10 frame
	// cycle each tile step
	static constexpr float WALKING_FRAMES_A_STEP = 384.0f / 39.0f;
	// Only scenery below this level is ever eaten (0x41580)
	static constexpr int MAX_EATEN_LEVEL = 10;

	// The Overspawn faces one of 8 ways, 0 north and clockwise, as the original's +0x68
	static int octant(float facing)
	{
		int index = (int)std::lround(facing / (M_PI / 4.0)) % 8;
		return index < 0 ? index + 8 : index;
	}

	void update(GameState &state, unsigned int ticks) override
	{
		if (!vehicle.tileObject || !vehicle.city)
		{
			return;
		}
		if (vehicle.crashed || vehicle.falling || vehicle.sliding || vehicle.carriedByVehicle)
		{
			vehicle.eating = false;
			vehicle.velocity = {0.0f, 0.0f, 0.0f};
			return;
		}

		auto &map = *vehicle.city->map;
		Vec2<float> position = {vehicle.position.x, vehicle.position.y};
		Vec2<float> goal = {vehicle.goalPosition.x, vehicle.goalPosition.y};
		if (!map.tileIsValid(vehicle.goalPosition) || glm::length(goal - position) < 0.05f)
		{
			if (!pickDestination(state))
			{
				vehicle.eating = false;
				vehicle.velocity = {0.0f, 0.0f, 0.0f};
				return;
			}
			goal = {vehicle.goalPosition.x, vehicle.goalPosition.y};
		}
		auto direction = glm::normalize(goal - position);

		// While eating it stands and works through the eating frames; after the last it looks
		// again and takes one bite if something is still in its way (0x39ab0, 0x41580)
		if (vehicle.eating)
		{
			vehicle.velocity = {0.0f, 0.0f, 0.0f};
			vehicle.overspawnFrameTicks += ticks;
			while (vehicle.eating && vehicle.overspawnFrameTicks >= TICKS_PER_STEP)
			{
				vehicle.overspawnFrameTicks -= TICKS_PER_STEP;
				if (++vehicle.overspawnFrame < EATING_FRAMES)
				{
					continue;
				}
				vehicle.overspawnFrame = 0;
				auto blocking = findBlockingScenery(direction);
				if (blocking)
				{
					eat(state, blocking);
				}
				else
				{
					vehicle.eating = false;
					vehicle.overspawnFrameTicks = 0;
				}
			}
			if (vehicle.eating)
			{
				return;
			}
		}

		// It turns on the spot, one eighth of a turn at a time, to face the way it walks next
		// (0x3a75c, 0x39a07, 0x41c00), and doesn't move while turning
		const int current = octant(vehicle.facing);
		const int wanted = octant(xyToFacing(direction));
		if (current != wanted)
		{
			vehicle.velocity = {0.0f, 0.0f, 0.0f};
			// It shows the first walking frame, as at the start of the original's step
			vehicle.overspawnStepProgress = 0.0f;
			vehicle.overspawnFrame = 0;
			vehicle.overspawnFrameTicks += ticks;
			int facing = current;
			while (facing != wanted && vehicle.overspawnFrameTicks >= TICKS_PER_STEP)
			{
				vehicle.overspawnFrameTicks -= TICKS_PER_STEP;
				// The shorter way round; turning right round, it goes clockwise from a higher
				// number and anticlockwise from a lower one, as the original does
				const bool clockwise = facing > wanted ? facing - wanted >= 4 : wanted - facing < 4;
				facing = clockwise ? (facing + 1) % 8 : (facing + 7) % 8;
			}
			vehicle.facing = (float)facing * (float)M_PI / 4.0f;
			vehicle.goalFacing = vehicle.facing;
			// An update that turns does nothing else (0x39a3c)
			return;
		}
		vehicle.overspawnFrameTicks = 0;
		vehicle.facing = (float)wanted * (float)M_PI / 4.0f;
		vehicle.goalFacing = vehicle.facing;

		if (findBlockingScenery(direction))
		{
			// Blocked: it starts eating, and takes its first bite after a full eating cycle
			vehicle.eating = true;
			vehicle.overspawnFrame = 0;
			vehicle.overspawnFrameTicks = 0;
			vehicle.velocity = {0.0f, 0.0f, 0.0f};
			return;
		}

		// Walk: speed / (TICK_SCALE * VELOCITY_SCALE_CITY.x) tiles a tick, as other vehicles
		const float speed = vehicle.getSpeed();
		const float step = speed * (float)ticks / (float)TICK_SCALE / VELOCITY_SCALE_CITY.x;
		const float distance = glm::length(goal - position);
		auto newPosition = step >= distance ? goal : position + direction * step;
		vehicle.velocity = Vec3<float>{direction.x, direction.y, 0.0f} * speed;
		// The original walks tile by tile, a diagonal step being one tile across each way, so
		// a step's progress is the distance along the longer axis
		const auto moved = newPosition - position;
		vehicle.overspawnStepProgress += std::max(fabsf(moved.x), fabsf(moved.y));
		vehicle.overspawnStepProgress -= floorf(vehicle.overspawnStepProgress);
		vehicle.overspawnFrame =
		    std::min(9u, (unsigned)(vehicle.overspawnStepProgress * WALKING_FRAMES_A_STEP));
		vehicle.setPosition({newPosition.x, newPosition.y, vehicle.position.z});
	}

	// The middle of the creature's three tile high body standing at street level
	static float bodyCentreZ() { return (float)STREET_LEVEL + 1.5f; }

  private:
	bool pickDestination(GameState &state)
	{
		std::vector<StateRef<Building>> buildings;
		for (auto &b : vehicle.city->buildings)
		{
			if (b->isAlive() && b->owner != state.getAliens())
			{
				buildings.push_back(b);
			}
		}
		if (buildings.empty())
		{
			return false;
		}
		auto b = pickRandom(state.rng, buildings);
		int x = randBoundsExclusive(state.rng, b->bounds.p0.x,
		                            std::max(b->bounds.p0.x + 1, b->bounds.p1.x));
		int y = randBoundsExclusive(state.rng, b->bounds.p0.y,
		                            std::max(b->bounds.p0.y + 1, b->bounds.p1.y));
		vehicle.goalPosition = {(float)x + 0.5f, (float)y + 0.5f, vehicle.position.z};
		return true;
	}

	// The lowest solid scenery in the tiles the body fills now or after its next step
	sp<Scenery> findBlockingScenery(Vec2<float> direction)
	{
		auto &map = *vehicle.city->map;
		const int bottom = (int)floorf(vehicle.position.z - 1.5f);
		std::vector<Vec2<int>> columns = {
		    {(int)floorf(vehicle.position.x), (int)floorf(vehicle.position.y)},
		    {(int)floorf(vehicle.position.x + direction.x * 0.6f),
		     (int)floorf(vehicle.position.y + direction.y * 0.6f)}};
		for (int z = bottom; z < bottom + 3 && z < MAX_EATEN_LEVEL; z++)
		{
			for (auto &column : columns)
			{
				if (!map.tileIsValid(column.x, column.y, z))
				{
					continue;
				}
				for (auto &object : map.getTile(column.x, column.y, z)->ownedObjects)
				{
					if (object->getType() != TileObject::Type::Scenery)
					{
						continue;
					}
					auto scenery = std::static_pointer_cast<TileObjectScenery>(object)->getOwner();
					if (scenery && scenery->isAlive() && !scenery->falling &&
					    scenery->type->walk_mode == SceneryTileType::WalkMode::None)
					{
						return scenery;
					}
				}
			}
		}
		return nullptr;
	}

	void eat(GameState &state, sp<Scenery> scenery)
	{
		if (scenery->building && !scenery->type->commonProperty)
		{
			scenery->updateRelationWithAttacker(state, vehicle.owner, true);
			scenery->building->underAttack(state, vehicle.owner);
		}
		// Destroying it leaves an explosion (doodad type 3) as in the original
		scenery->die(state, true);
	}
};

sp<Vehicle> Vehicle::placeOverspawn(GameState &state, StateRef<City> city,
                                    StateRef<Organisation> owner, Vec2<float> position)
{
	if (state.vehicle_types.find("VEHICLETYPE_OVERSPAWN") == state.vehicle_types.end() || !city)
	{
		LogError("Cannot place an Overspawn: no Overspawn vehicle type (extract the data again)");
		return nullptr;
	}
	auto type = StateRef<VehicleType>{&state, "VEHICLETYPE_OVERSPAWN"};

	// As in the original (0x70f00, 0x711a0), it goes down on open ground: the nearest tile,
	// searching outwards, with no building on it
	auto &map = *city->map;
	auto openGround = [&map](int x, int y)
	{
		if (!map.tileIsValid(x, y, OverspawnMover::STREET_LEVEL + 2))
		{
			return false;
		}
		for (int z = OverspawnMover::STREET_LEVEL - 1; z <= OverspawnMover::STREET_LEVEL + 2; z++)
		{
			for (auto &object : map.getTile(x, y, z)->ownedObjects)
			{
				if (object->getType() != TileObject::Type::Scenery)
				{
					continue;
				}
				auto scenery = std::static_pointer_cast<TileObjectScenery>(object)->getOwner();
				if (!scenery->isAlive())
				{
					continue;
				}
				if (scenery->building ||
				    (z >= OverspawnMover::STREET_LEVEL &&
				     scenery->type->walk_mode == SceneryTileType::WalkMode::None))
				{
					return false;
				}
			}
		}
		return true;
	};
	Vec2<int> spot = {(int)floorf(position.x), (int)floorf(position.y)};
	bool found = false;
	for (int radius = 0; radius < 20 && !found; radius++)
	{
		for (int dx = -radius; dx <= radius && !found; dx++)
		{
			for (int dy = -radius; dy <= radius && !found; dy++)
			{
				if (std::max(std::abs(dx), std::abs(dy)) != radius)
				{
					continue;
				}
				if (openGround(spot.x + dx, spot.y + dy))
				{
					spot += Vec2<int>{dx, dy};
					found = true;
				}
			}
		}
	}

	auto overspawn = city->placeVehicle(
	    state, type, owner,
	    Vec3<float>{(float)spot.x + 0.5f, (float)spot.y + 0.5f, OverspawnMover::bodyCentreZ()},
	    0.0f);
	if (overspawn)
	{
		overspawn->goalPosition = overspawn->position;
	}
	return overspawn;
}

sp<Image> Vehicle::getOverspawnImage() const
{
	// As the original draws it (UFO2P.EXE 0x411d0): the eating or walking frame for the way it
	// faces, past the last frame showing the last. The diagonal ways have only the standing
	// animation, which the extractor puts in both lists.
	static const VehicleType::Direction facings[8] = {
	    VehicleType::Direction::N,  VehicleType::Direction::NE, VehicleType::Direction::E,
	    VehicleType::Direction::SE, VehicleType::Direction::S,  VehicleType::Direction::SW,
	    VehicleType::Direction::W,  VehicleType::Direction::NW};
	int index = (int)std::lround(facing / (M_PI / 4.0)) % 8;
	if (index < 0)
	{
		index += 8;
	}
	auto &sprites = eating ? type->eat_sprites : type->walk_sprites;
	auto it = sprites.find(facings[index]);
	if (it == sprites.end() || it->second.empty())
	{
		return nullptr;
	}
	return it->second[std::min<size_t>(overspawnFrame, it->second.size() - 1)];
}

VehicleMover::VehicleMover(Vehicle &v) : vehicle(v) {}

namespace
{
float inline reduceAbsValue(float value, float by)
{
	if (value > 0)
	{
		if (value > by)
		{
			value -= by;
		}
		else
		{
			value = 0;
		}
	}
	else
	{
		if (value < -by)
		{
			value += by;
		}
		else
		{
			value = 0;
		}
	}
	return value;
}
} // namespace

void VehicleMover::updateFalling(GameState &state, unsigned int ticks)
{
	auto fallTicksRemaining = ticks;

	auto &map = *vehicle.city->map;

	if (vehicle.angularVelocity != 0)
	{
		vehicle.facing += vehicle.angularVelocity * (float)ticks;
		if (vehicle.facing < 0.0f)
		{
			vehicle.facing += M_2xPI;
		}
		if (vehicle.facing >= M_2xPI)
		{
			vehicle.facing -= M_2xPI;
		}
	}

	while (fallTicksRemaining-- > 0)
	{
		auto newPosition = vehicle.position;

		// Random doodads 2% chance if low health
		auto vehicleHealth = vehicle.getHealth();
		// Check that vehicle health is not zero or we try to divide by zero
		if (vehicleHealth != 0 && vehicle.getMaxHealth() / vehicle.getHealth() >= 3 &&
		    randBoundsExclusive(state.rng, 0, 100) < 2)
		{
			LogWarning("Doodads");
			UString doodadId = randBool(state.rng) ? "DOODAD_1_AUTOCANNON" : "DOODAD_2_AIRGUARD";
			auto doodadPos = vehicle.position;
			doodadPos.x += (float)randBoundsInclusive(state.rng, -3, 3) / 10.0f;
			doodadPos.y += (float)randBoundsInclusive(state.rng, -3, 3) / 10.0f;
			doodadPos.z += (float)randBoundsInclusive(state.rng, -3, 3) / 10.0f;
			vehicle.city->placeDoodad({&state, doodadId}, doodadPos);
			fw().soundBackend->playSample(state.city_common_sample_list->vehicleExplosion,
			                              vehicle.position, 0.25f);
		}

		vehicle.velocity.z -= FV_ACCELERATION;
		vehicle.velocity.x = reduceAbsValue(vehicle.velocity.x, FV_ACCELERATION / 8);
		vehicle.velocity.y = reduceAbsValue(vehicle.velocity.y, FV_ACCELERATION / 8);
		newPosition += vehicle.velocity / (float)TICK_SCALE / VELOCITY_SCALE_BATTLE;

		// If we fell downwards see if we went from a tile with into scenery
		if ((int)vehicle.position.z != (int)newPosition.z)
		{
			if (vehicle.tileObject && vehicle.tileObject->getOwningTile() &&
			    vehicle.tileObject->getOwningTile()->presentScenery)
			{
				auto presentScenery = vehicle.tileObject->getOwningTile()->presentScenery;
				if (presentScenery &&
				    presentScenery->type->getATVMode() == SceneryTileType::WalkMode::Into)
				{
					// We went through "Into" scenery, force landing on it
					newPosition = vehicle.position;
					newPosition.z = floorf(vehicle.position.z);
				}
			}
		}

		// Fell outside map
		if (!map.tileIsValid(newPosition))
		{
			vehicle.die(state, false, nullptr);
			return;
		}

		// Check tile we're in (or falling into)
		auto tile = map.getTile(newPosition);
		bool newTile = (Vec3<int>)newPosition != (Vec3<int>)vehicle.position;
		if (tile->presentScenery)
		{
			auto collisionDamage =
			    std::max((float)vehicle.type->health * FV_COLLISION_DAMAGE_MIN,
			             (float)std::min(FV_COLLISION_DAMAGE_LIMIT,
			                             (float)tile->presentScenery->type->constitution *
			                                 FV_COLLISION_DAMAGE_CONSTITUTION_MULTIPLIER));
			auto atvMode = tile->presentScenery->type->getATVMode();
			bool tryPlowThrough = tile->presentScenery->initialPosition.z != -1;
			if (tryPlowThrough)
			{
				switch (atvMode)
				{
					case SceneryTileType::WalkMode::Into:
					case SceneryTileType::WalkMode::Onto:
						if (newPosition.z >= tile->getRestingPosition(false, true).z)
						{
							tryPlowThrough = false;
						}
						break;
					case SceneryTileType::WalkMode::None:
						if (tile->presentScenery->type->height >= 12)
						{
							// Only try to plow through high Nones once
							tryPlowThrough = newTile;
						}
						else if (newPosition.z >= tile->getRestingPosition(false, true).z)
						{
							tryPlowThrough = false;
						}
						break;
				}
			}
			bool plowedThrough = false;
			if (tryPlowThrough)
			{
				// Crash chance depends on velocity and weight, scenery resists with constitution
				// Weight of Annihilator is >4500, Hawk >5300, Valkyrie >3300, Phoenix ~900
				// Provided:
				// - Velocity mult of 1.5 for high speed, divisor of 125 and flat value of 50
				// - Constitution of 20
				// Typical results are:
				// - Fast Hawk			: 113%/73% plow chance before/after reduction
				// - Fast Annihilator	: 104%/64% plow chance before/after reduction
				// - Fast Valkyrie		: 90%/50% plow chance before/after reduction
				// - Fast Phoenix		: 61%/21% plow chance before/after reduction
				float velocityMult =
				    (glm::length(vehicle.velocity) > FV_PLOW_CHANCE_HIGH_SPEED_THRESHOLD)
				        ? FV_PLOW_CHANCE_HIGH_SPEED_MULTIPLIER
				        : 1.0f;
				int plowThroughChance =
				    FV_PLOW_CHANCE_FLAT +
				    velocityMult * vehicle.getWeight() * FV_PLOW_CHANCE_WEIGHT_MULTIPLIER -
				    (float)tile->presentScenery->type->constitution *
				        FV_PLOW_CHANCE_CONSTITUTION_MULTIPLIER;
				plowedThrough = randBoundsExclusive(state.rng, 0, 100) < plowThroughChance;
				if (plowedThrough)
				{
					// Allow "into" to remain damaged, kill others outright
					tile->presentScenery->die(state, atvMode != SceneryTileType::WalkMode::Into);

					// "None" scenery damages our face if we plowed through it
					// Otherwise (Into/Onto) no damage as we will still get damage on landing
					// A 12.5% chance to evade damage
					if (atvMode == SceneryTileType::WalkMode::None &&
					    randBoundsExclusive(state.rng, 0,
					                        FV_COLLISION_DAMAGE_ONE_IN_CHANCE_TO_EVADE) > 0 &&
					    vehicle.applyDamage(state, collisionDamage, 0))
					{
						// Died
						return;
					}
				}
			}
			if (!plowedThrough && atvMode == SceneryTileType::WalkMode::None &&
			    tile->presentScenery->type->height >= 12)
			{
				// Didn't plow through
				bool movedToTheSide = false;
				if ((int)vehicle.position.x != (int)newPosition.x)
				{
					movedToTheSide = true;
					newPosition.x = vehicle.position.x;
					vehicle.velocity.x = 0.0f;
				}
				if ((int)vehicle.position.y != (int)newPosition.y)
				{
					movedToTheSide = true;
					newPosition.y = vehicle.position.y;
					vehicle.velocity.y = 0.0f;
				}
				// If we moved to the side of other tile into scenery then
				// cancel movement on this tick and try again with capped velocity
				if (movedToTheSide)
				{
					// "None" scenery gives half damage for bouncing off
					// A 12.5% chance to evade damage
					if (randBoundsExclusive(state.rng, 0,
					                        FV_COLLISION_DAMAGE_ONE_IN_CHANCE_TO_EVADE) > 0 &&
					    vehicle.applyDamage(state, collisionDamage / 2, 0))
					{
						// Died
						return;
					}
					// Cancel movement
					continue;
				}
				// If we moved only downwards then we land on the scenery, so force it
				newPosition.z = floorf(newPosition.z);
			}
		}
		vehicle.setPosition(newPosition);

		// See if we've landed
		tile = vehicle.tileObject->getOwningTile();
		auto presentScenery = tile->presentScenery;
		if (presentScenery)
		{
			auto atvMode = presentScenery->type->getATVMode();
			switch (atvMode)
			{
				case SceneryTileType::WalkMode::None:
				case SceneryTileType::WalkMode::Onto:
				case SceneryTileType::WalkMode::Into:
				{
					if (newPosition.z <= tile->getRestingPosition(false, true).z)
					{
						vehicle.falling = false;
					}
					break;
				}
			}
			// Landed
			if (!vehicle.falling)
			{
				// A 12.5% chance to evade damage
				auto collisionDamage =
				    std::max((float)vehicle.type->health * FV_COLLISION_DAMAGE_MIN,
				             std::min(FV_COLLISION_DAMAGE_LIMIT,
				                      (float)presentScenery->type->constitution *
				                          FV_COLLISION_DAMAGE_CONSTITUTION_MULTIPLIER));
				if (randBoundsExclusive(state.rng, 0, FV_COLLISION_DAMAGE_ONE_IN_CHANCE_TO_EVADE) >
				        0 &&
				    vehicle.applyDamage(state, collisionDamage / 2, 0))
				{
					// Died
					return;
				}
				// Move to resting position in the tile
				Vec3<float> newGoal = tile->getRestingPosition(false, true);
				vehicle.goalWaypoints.push_back(newGoal);
				newPosition.z = newGoal.z;
				// Translate Z velocity into XY velocity
				Vec2<float> vel2d = {vehicle.velocity.x, vehicle.velocity.y};
				if (vel2d.x != 0.0f || vel2d.y != 0.0f)
				{
					vel2d = glm::normalize(vel2d) * vehicle.velocity.z / 3.0f;
					vehicle.velocity.x -= vel2d.x;
					vehicle.velocity.y -= vel2d.y;
				}
				vehicle.velocity.z = 0;
				vehicle.setPosition(newPosition);
				vehicle.goalPosition = vehicle.position;
				vehicle.angularVelocity /= 2.0f;
				// Start sliding and eventually crash if:
				// - Flying vehicle
				// - Ground vehicle fell into an unpassable tile
				// - Ground vehicle fell into a tile which has different resting height and vehicle
				// height
				//   (which is something like a tunnel or terminus at base)
				// - Road vehicle landed on a road it can't drive home from, such as the
				//   Superhuman city's lower highway, a loop with no ramps (#1750): it would be
				//   stranded there, so it crashes and can be recovered
				auto strandedOnRoad = [&]()
				{
					if (vehicle.type->type != VehicleType::Type::Road || !vehicle.homeBuilding ||
					    vehicle.homeBuilding->carEntranceLocation.x < 0 ||
					    vehicle.homeBuilding->city != vehicle.city)
					{
						return false;
					}
					auto home = vehicle.homeBuilding->carEntranceLocation;
					auto path = vehicle.city->findShortestPath(
					    tile->position, home, GroundVehicleTileHelper{*vehicle.city->map, vehicle});
					return path.empty() || path.back() != home;
				};
				if (!vehicle.type->isGround() || atvMode == SceneryTileType::WalkMode::None ||
				    (vehicle.type->type == VehicleType::Type::Road &&
				     presentScenery->type->tile_type != SceneryTileType::TileType::Road) ||
				    vehicle.position.z != tile->getRestingPosition(false, true).z ||
				    strandedOnRoad())
				{
					vehicle.sliding = true;
					vehicle.goalWaypoints.clear();
				}
				// Fell into passable tile -> will move to resting position
				else
				{
					// Stop residual movement
					vehicle.velocity = {0.0f, 0.0f, 0.0f};
					vehicle.angularVelocity = 0.0f;
				}
				break;
			}
		}
	}

	vehicle.updateSprite(state);
}

void VehicleMover::updateCrashed(GameState &state, unsigned int ticks [[maybe_unused]])
{
	// Tile underneath us is dead?
	if (vehicle.tileObject && vehicle.tileObject->getOwningTile() &&
	    vehicle.tileObject->getOwningTile()->presentScenery)
	{
		vehicle.setCrashed(state, false);
		vehicle.startFalling(state);
	}
}

void VehicleMover::updateSliding(GameState &state, unsigned int ticks)
{
	// Slided off?
	auto presentScenery =
	    vehicle.tileObject ? vehicle.tileObject->getOwningTile()->presentScenery : nullptr;
	if (!presentScenery)
	{
		vehicle.sliding = false;
		vehicle.startFalling(state);
		return;
	}

	auto crashTicksRemaining = ticks;

	auto &map = *vehicle.city->map;

	if (vehicle.angularVelocity != 0)
	{
		vehicle.facing += vehicle.angularVelocity * (float)ticks;
		if (vehicle.facing < 0.0f)
		{
			vehicle.facing += M_2xPI;
		}
		if (vehicle.facing >= M_2xPI)
		{
			vehicle.facing -= M_2xPI;
		}
	}

	while (crashTicksRemaining-- > 0)
	{
		auto newPosition = vehicle.position;

		// Random doodads 2% chance if low health
		if (vehicle.getMaxHealth() / vehicle.getHealth() >= 3 &&
		    randBoundsExclusive(state.rng, 0, 100) < 2)
		{
			UString doodadId = randBool(state.rng) ? "DOODAD_1_AUTOCANNON" : "DOODAD_2_AIRGUARD";
			auto doodadPos = vehicle.position;
			doodadPos.x += (float)randBoundsInclusive(state.rng, -3, 3) / 10.0f;
			doodadPos.y += (float)randBoundsInclusive(state.rng, -3, 3) / 10.0f;
			doodadPos.z += (float)randBoundsInclusive(state.rng, -3, 3) / 10.0f;
			vehicle.city->placeDoodad({&state, doodadId}, doodadPos);
			fw().soundBackend->playSample(state.city_common_sample_list->vehicleExplosion,
			                              vehicle.position, 0.25f);
		}

		vehicle.velocity.x = reduceAbsValue(vehicle.velocity.x, FV_ACCELERATION);
		vehicle.velocity.y = reduceAbsValue(vehicle.velocity.y, FV_ACCELERATION);
		if (vehicle.velocity.x == 0.0f && vehicle.velocity.y == 0.0f)
		{
			vehicle.angularVelocity = 0.0f;
			vehicle.sliding = false;
			vehicle.crash(state, nullptr);
			vehicle.updateSprite(state);
			break;
		}

		newPosition += vehicle.velocity / (float)TICK_SCALE / VELOCITY_SCALE_BATTLE;

		// Fell outside map
		if (!map.tileIsValid(newPosition))
		{
			vehicle.die(state, false, nullptr);
			return;
		}

		// If moved do a different tile it must not have higher resting position than us and be
		// valid
		if ((Vec3<int>)newPosition != (Vec3<int>)vehicle.position)
		{
			// If no scenery in toTile that means we've slided off
			auto toTile = map.getTile(newPosition);
			if (!toTile->presentScenery)
			{
				vehicle.setPosition(newPosition);
				vehicle.updateSprite(state);
				vehicle.sliding = false;
				vehicle.startFalling(state);
				return;
			}
			// Expecting to have scenery in fromTile as checked above
			auto fromTile = map.getTile(newPosition);

			auto fromATVMode = fromTile->presentScenery->type->getATVMode();
			auto toATVMode = toTile->presentScenery->type->getATVMode();
			switch (fromATVMode)
			{
				case SceneryTileType::WalkMode::Into:
					// Bumped into something, stop
					if (toATVMode != SceneryTileType::WalkMode::Into)
					{
						// Stop moving and cancel this tick movement (will crash on next update)
						vehicle.velocity = {0.0f, 0.0f, 0.0f};
						continue;
					}
					break;
				case SceneryTileType::WalkMode::None:
				case SceneryTileType::WalkMode::Onto:
					// Went from high enough onto/none to into, falling
					if (toATVMode == SceneryTileType::WalkMode::Into &&
					    newPosition.z - floorf(newPosition.z) > 0.15f)
					{
						vehicle.setPosition(newPosition);
						vehicle.updateSprite(state);
						vehicle.sliding = false;
						vehicle.startFalling(state);
						return;
					}
					// Otherwise see that nothing blocks us
					auto upPos = newPosition;
					upPos.z += 1.0f;
					if (map.tileIsValid(upPos) && map.getTile(upPos)->presentScenery)
					{
						// Stop moving and cancel this tick movement (will crash on next update)
						vehicle.velocity = {0.0f, 0.0f, 0.0f};
						continue;
					}
					break;
			}
		}
		vehicle.setPosition(newPosition);
	}
	vehicle.updateSprite(state);
}

VehicleMover::~VehicleMover() = default;

Vehicle::~Vehicle() = default;

int Vehicle::chooseExitGate(GameState &state)
{
	if (city->portals.empty())
	{
		return -1;
	}
	if (dimensionGate < 0 || dimensionGate >= (int)city->portals.size())
	{
		dimensionGate = randBoundsInclusive(state.rng, 0, (int)city->portals.size() - 1);
	}
	return dimensionGate;
}

bool Vehicle::exitGateBlocked(GameState &state, int gate) const
{
	if (gate < 0 || gate >= (int)city->portals.size())
	{
		return false;
	}
	// The original looks for a craft on any tile this one's type would take up at the gate
	const auto at = city->portals[gate]->getPosition();
	const auto mySize = Vec3<float>(type->size.at(type->getVoxelMapFacing(0.0f)));
	for (auto &pair : state.vehicles)
	{
		auto &other = pair.second;
		if (other.get() == this || other->city != city || !other->tileObject)
		{
			continue;
		}
		const auto itsSize =
		    Vec3<float>(other->type->size.at(other->type->getVoxelMapFacing(other->facing)));
		const auto gap = glm::abs(other->position - at);
		const auto reach = (mySize + itsSize) / 2.0f;
		if (gap.x < reach.x && gap.y < reach.y && gap.z < reach.z)
		{
			return true;
		}
	}
	return false;
}

void Vehicle::leaveDimensionGate(GameState &state)
{
	// No portals to leave from. return here
	if (city->portals.empty())
	{
		return;
	}
	// The gate linked to the one it went in by, otherwise any
	int gate = chooseExitGate(state);
	dimensionGate = -1;
	auto initialPosition = city->portals[gate]->getPosition();
	auto initialFacing = 0.0f;

	LogInfo("Leaving dimension gate {0}", this->name);
	LogAssert(this->betweenDimensions == true);
	if (this->tileObject)
	{
		LogError("Trying to launch already-launched vehicle");
		return;
	}
	if (this->currentBuilding)
	{
		LogError("Vehicle leaving dimension gate from a building?");
		return;
	}
	this->position = initialPosition;
	this->goalPosition = initialPosition;
	this->facing = initialFacing;
	this->goalFacing = initialFacing;
	if (city->map)
	{
		city->map->addObjectToMap(state, shared_from_this());
	}
	if (state.current_city == city)
	{
		fw().soundBackend->playSample(state.city_common_sample_list->dimensionShiftOut, position);
		if (owner == state.getAliens())
		{
			fw().pushEvent(
			    new GameVehicleEvent(GameEventType::UfoSpotted, {&state, shared_from_this()}));
		}
	}
	this->betweenDimensions = false;
}

void Vehicle::enterDimensionGate(GameState &state)
{
	LogAssert(this->betweenDimensions == false);
	releaseChasers(state);
	carriedByVehicle.clear();
	crashed = false;
	if (this->currentBuilding)
	{
		LogError("Vehicle entering dimension gate from a building?");
		return;
	}
	if (carriedVehicle)
	{
		dropCarriedVehicle(state);
	}
	removeFromMap(state);
	if (state.current_city == city)
	{
		fw().soundBackend->playSample(state.city_common_sample_list->dimensionShiftIn, position);
	}
	this->position = {-9001, -9001, -9001};
	this->facing = 0.0f;
	this->goalFacing = 0.0f;
	this->ticksToTurn = 0;
	this->angularVelocity = 0.0f;
	this->betweenDimensions = true;
}

void Vehicle::leaveBuilding(GameState &state, Vec3<float> initialPosition, float initialFacing)
{
	LogInfo("Launching {0}", this->name);
	if (this->tileObject)
	{
		LogError("Trying to launch already-launched vehicle");
		return;
	}
	auto bld = this->currentBuilding;
	if (bld)
	{
		bld->currentVehicles.erase({&state, shared_from_this()});
		this->currentBuilding = "";
	}
	this->position = initialPosition;
	this->goalPosition = initialPosition;
	this->facing = initialFacing;
	this->goalFacing = initialFacing;
	this->currentSpeed = 0.0f;
	if (city->map)
	{
		city->map->addObjectToMap(state, shared_from_this());
	}
}

void Vehicle::enterBuilding(GameState &state, StateRef<Building> b)
{
	carriedByVehicle.clear();
	crashed = false;
	if (b->currentVehicles.find(&state) != b->currentVehicles.end())
	{
		LogError("Vehicle already in a building?");
		return;
	}
	this->currentBuilding = b;
	b->currentVehicles.insert({&state, shared_from_this()});

	if (carriedVehicle)
	{
		carriedVehicle->enterBuilding(state, b);
		carriedVehicle->processRecoveredVehicle(state);
		carriedVehicle.clear();
	}

	removeFromMap(state);

	this->position = type->isGround() ? b->carEntranceLocation : *b->landingPadLocations.begin();
	this->position += Vec3<float>{0.5f, 0.5f, 0.5f};
	this->facing = 0.0f;
	this->goalFacing = 0.0f;
	this->ticksToTurn = 0;
	this->angularVelocity = 0.0f;
	// If spent some time outside then spend a unit of fuel
	if (fuelSpentTicks > 0 && currentBuilding == homeBuilding)
	{
		fuelSpentTicks = 0;
		auto engine = getEngine();
		if (engine && engine->type->max_ammo > 0)
		{
			if (engine->ammo > 0)
			{
				engine->ammo--;
			}
		}
	}
}

void Vehicle::setupMover()
{
	if (type->eatsScenery)
	{
		this->mover.reset(new OverspawnMover(*this));
	}
	else if (type->isGround())
	{
		this->mover.reset(new GroundVehicleMover(*this));
	}
	else
	{
		this->mover.reset(new FlyingVehicleMover(*this));
	}
	animationDelay = 0;
	animationFrame = type->animation_sprites.begin();
}

/**
 * Remove all tile objects that belongs to vehicle.
 */
void Vehicle::removeFromMap(GameState &state)
{
	if (smokeDoodad)
	{
		smokeDoodad->remove(state);
		smokeDoodad = nullptr;
	}
	if (shadowObject)
	{
		shadowObject->removeFromMap();
		shadowObject = nullptr;
	}
	if (tileObject)
	{
		tileObject->removeFromMap();
		tileObject = nullptr;
	}
}

/**
 * Set the vehicle crashed (or not).
 */
void Vehicle::setCrashed(GameState &state, bool crashed)
{
	if (smokeDoodad)
	{
		smokeDoodad->remove(state);
		smokeDoodad = nullptr;
	}
	if (crashed)
	{
		const auto from = tileObject ? tileObject->getCenter() : position;
		sp<Doodad> smoke = mksp<Doodad>(from + SMOKE_DOODAD_SHIFT,
		                                StateRef<DoodadType>{&state, "DOODAD_13_SMOKE_FUME"});
		city->map->addObjectToMap(smoke);
		smokeDoodad = smoke;
	}
	this->crashed = crashed;
}

void Vehicle::processRecoveredVehicle(GameState &state)
{
	std::list<sp<VEquipment>> scrappedEquipment;
	for (auto &e : equipment)
	{
		if (!moduleInUse(e))
		{
			if (randBoundsExclusive(state.rng, 0, 100) >= FV_CHANCE_TO_RECOVER_EQUIPMENT)
			{
				scrappedEquipment.push_back(e);
			}
		}
	}
	for (auto &e : scrappedEquipment)
	{
		removeEquipment(e);
		if (state.economy.find(e->type.id) != state.economy.end())
		{
			auto &economy = state.economy[e->type.id];
			owner->balance += economy.currentPrice * FV_SCRAPPED_COST_PERCENT / 100;
		}
		if (e->ammo > 0 && e->type->ammo_type &&
		    state.economy.find(e->type->ammo_type.id) != state.economy.end())
		{
			auto &economy = state.economy[e->type->ammo_type.id];
			owner->balance += e->ammo * economy.currentPrice * FV_SCRAPPED_COST_PERCENT / 100;
		}
		if (owner == state.getPlayer())
		{
			fw().pushEvent(new GameSomethingDiedEvent(
			    GameEventType::VehicleModuleScrapped,
			    format("{0} - {1}", getFormattedVehicleNameForEventMessage(state), e->type->name),
			    position));
		}
	}
	if (randBoundsExclusive(state.rng, 0, 100) > FV_CHANCE_TO_RECOVER_VEHICLE)
	{
		while (!currentAgents.empty())
		{
			auto agent = *currentAgents.begin();
			agent->enterBuilding(state, currentBuilding);
		}
		if (currentBuilding->base)
		{
			// Base, de-equip
			for (auto &e : equipment)
			{
				e->unequipToBase(state, currentBuilding->base);
			}
		}
		else
		{
			// No base, sell
			for (auto &e : equipment)
			{
				int price = 0;
				if (state.economy.find(e->type.id) != state.economy.end())
				{
					auto &economy = state.economy[e->type.id];
					price = economy.currentPrice;
				}
				owner->balance += price * FV_SCRAPPED_COST_PERCENT / 100;
				if (e->ammo > 0)
				{
					price = 0;
					if (state.economy.find(e->type->ammo_type.id) != state.economy.end())
					{
						auto &economy = state.economy[e->type->ammo_type.id];
						price = economy.currentPrice;
					}
					owner->balance += e->ammo * price * FV_SCRAPPED_COST_PERCENT / 100;
				}
			}
		}
		int price = 0;
		if (state.economy.find(type.id) != state.economy.end())
		{
			auto &economy = state.economy[type.id];
			price = economy.currentPrice;
		}
		owner->balance += price * FV_SCRAPPED_COST_PERCENT / 100;
		if (owner == state.getPlayer())
		{
			fw().pushEvent(new GameSomethingDiedEvent(GameEventType::VehicleRecovered,
			                                          getFormattedVehicleNameForEventMessage(state),
			                                          "", position));
		}
		die(state, true);
	}
	else
	{
		if (owner == state.getPlayer())
		{
			fw().pushEvent(new GameVehicleEvent(GameEventType::VehicleRecovered,
			                                    {&state, shared_from_this()}));
		}
	}
}

void Vehicle::dropCarriedVehicle(GameState &state)
{
	carriedVehicle->crashed = false;
	carriedVehicle->startFalling(state);
	carriedVehicle->carriedByVehicle.clear();
	carriedVehicle.clear();
}

void Vehicle::provideService(GameState &state, bool otherOrg)
{
	if (!currentBuilding)
	{
		LogError("Called provideService when not in building, wtf?");
		return;
	}
	bool agentPriority = type->provideFreightAgent;
	if (agentPriority)
	{
		provideServicePassengers(state, otherOrg);
		if (type->provideFreightBio || !otherOrg)
		{
			provideServiceCargo(state, true, otherOrg);
		}
		if (type->provideFreightCargo || !otherOrg)
		{
			provideServiceCargo(state, false, otherOrg);
		}
	}
	else
	{
		if (type->provideFreightBio || !otherOrg)
		{
			provideServiceCargo(state, true, otherOrg);
		}
		if (type->provideFreightCargo || !otherOrg)
		{
			provideServiceCargo(state, false, otherOrg);
		}
		if (type->provideFreightAgent || !otherOrg)
		{
			provideServicePassengers(state, otherOrg);
		}
	}
}

void Vehicle::provideServiceCargo(GameState &state, bool bio, bool otherOrg)
{
	StateRef<Building> destination = getServiceDestination(state);
	int spaceRemaining = bio ? getMaxBio() - getBio() : getMaxCargo() - getCargo();
	for (auto &c : currentBuilding->cargo)
	{
		// No space left
		if (spaceRemaining == 0)
		{
			break;
		}
		// Cargo spent
		if (c.count == 0)
		{
			continue;
		}
		// Won't ferry other orgs
		if (c.destination->owner != owner && !otherOrg)
		{
			continue;
		}
		// Won't ferry because dislikes
		if (otherOrg &&
		    (config().getBool("OpenApoc.NewFeature.FerryChecksRelationshipWhenBuying") ||
		     c.cost == 0))
		{
			if (owner->isRelatedTo(c.destination->owner) == Organisation::Relation::Hostile)
			{
				continue;
			}
			if (c.originalOwner &&
			    owner->isRelatedTo(c.originalOwner) == Organisation::Relation::Hostile)
			{
				continue;
			}
		}
		// Won't ferry different kind of cargo
		if ((c.type == Cargo::Type::Bio) != bio)
		{
			continue;
		}
		// Won't ferry if already picked destination and doesn't match
		if (destination && c.destination != destination)
		{
			continue;
		}
		// How much can we pick up
		int maxAmount = (!config().getBool("OpenApoc.NewFeature.EnforceCargoLimits") &&
		                 this->owner == state.getPlayer())
		                    ? c.count
		                    : std::min(spaceRemaining / c.space * c.divisor, c.count);
		if (maxAmount == 0)
		{
			continue;
		}
		// Here's where we're going
		if (!destination)
		{
			destination = c.destination;
		}
		// Split cargo and load up
		auto newCargo = c;
		newCargo.count = maxAmount;
		c.count -= maxAmount;
		cargo.push_back(newCargo);
		spaceRemaining -= maxAmount * c.space / c.divisor;
	}
}

void Vehicle::provideServicePassengers(GameState &state, bool otherOrg)
{
	StateRef<Building> destination = getServiceDestination(state);
	int spaceRemaining = getMaxPassengers() - getPassengers();
	bool pickedUpPassenger = false;
	do
	{
		pickedUpPassenger = false;
		for (auto a : currentBuilding->currentAgents)
		{
			// No space left
			if (spaceRemaining == 0)
			{
				break;
			}
			// Agent doesn't want pickup
			if (a->missions.empty() ||
			    a->missions.front().type != AgentMission::MissionType::AwaitPickup)
			{
				continue;
			}
			// Won't ferry other orgs
			if (a->missions.front().targetBuilding->owner != owner && !otherOrg)
			{
				continue;
			}
			// Won't ferry because dislikes
			if (otherOrg && owner->isRelatedTo(a->owner) == Organisation::Relation::Hostile)
			{
				continue;
			}
			// Won't ferry if already picked destination and doesn't match
			if (destination && a->missions.front().targetBuilding != destination)
			{
				continue;
			}
			// Here's where we're going
			if (!destination)
			{
				destination = a->missions.front().targetBuilding;
			}
			// Load up
			a->enterVehicle(state, {&state, shared_from_this()});
			spaceRemaining--;
			pickedUpPassenger = true;
			break;
		}
	} while (pickedUpPassenger);
}

StateRef<Building> Vehicle::getServiceDestination(GameState &state)
{
	bool cargoArrived = false;
	bool bioArrived = false;
	bool recoveryArrived = false;
	bool transferArrived = false;
	std::set<StateRef<Organisation>> suppliers;
	StateRef<Building> destination;

	// Step 01: Find first cargo destination and remove arrived cargo
	for (auto it = cargo.begin(); it != cargo.end();)
	{
		if (cargoDeliverableAtCurrentBuilding(*it))
		{
			it->destination = currentBuilding;
			// Only add aliens if alien containment is available at base
			const auto vehicleContainsAlienLoot = cargoContainsAlienLoot();
			const auto alienContainmentExists =
			    currentBuilding->base ? currentBuilding->base->alienContainmentExists() : false;

			// Vehicle must be stopped from unloading alien cargo when vehicle has alien loot but
			// base has no alien containment
			const auto isVehicleAllowedToUnloadAlienCargo =
			    !(vehicleContainsAlienLoot && !alienContainmentExists);

			if (!isVehicleAllowedToUnloadAlienCargo)
			{
				fw().pushEvent(
				    new GameVehicleEvent(GameEventType::VehicleWithAlienLootInBaseWithNoContainment,
				                         {&state, shared_from_this()}));
			}
			// Only unload alien cargo when base has alien containment
			if (it->type == Cargo::Type::Bio && !isVehicleAllowedToUnloadAlienCargo)
			{
				it++;
				continue;
			}

			it->arrive(state, cargoArrived, bioArrived, recoveryArrived, transferArrived,
			           suppliers);
			it = cargo.erase(it);
		}
		else
		{
			// Only force-ferry non-loot cargoes
			if (it->count != 0 && !destination && it->originalOwner)
			{
				destination = it->destination;
			}
			it++;
		}
	}
	// Step 02: Find first agent destination and remove arrived agents
	std::list<StateRef<Agent>> agentsToRemove;
	for (auto a : currentAgents)
	{
		// Remove agents if wounded and this is their home base
		if (a->modified_stats.health < a->current_stats.health &&
		    a->homeBuilding == currentBuilding)
		{
			agentsToRemove.push_back(a);
		}
		// Skip agents that are just on this craft without a mission
		if (a->missions.empty() ||
		    a->missions.front().type != AgentMission::MissionType::AwaitPickup)
		{
			continue;
		}
		if (a->missions.front().targetBuilding == currentBuilding)
		{
			agentsToRemove.push_back(a);
			continue;
		}
		if (!destination)
		{
			destination = a->missions.front().targetBuilding;
		}
	}
	for (auto &a : agentsToRemove)
	{
		a->enterBuilding(state, currentBuilding);
	}

	// Step 03: Arrival events
	// Transfer
	if (transferArrived)
	{
		fw().pushEvent(new GameBaseEvent(GameEventType::TransferArrived, currentBuilding->base,
		                                 nullptr, false));
	}
	if (bioArrived)
	{
		fw().pushEvent(new GameBaseEvent(GameEventType::TransferArrived, currentBuilding->base,
		                                 nullptr, true));
	}
	// Loot
	if (recoveryArrived)
	{
		fw().pushEvent(new GameBaseEvent(GameEventType::RecoveryArrived, currentBuilding->base));
	}
	// Purchase
	if (cargoArrived)
	{
		for (auto &o : suppliers)
		{
			fw().pushEvent(
			    new GameBaseEvent(GameEventType::CargoArrived, currentBuilding->base, o));
		}
	}
	return destination;
}

void Vehicle::die(GameState &state, bool silent, StateRef<Vehicle> attacker)
{
	health = 0;
	releaseChasers(state);
	if (!silent)
	{
		if (this->tileObject)
		{
			auto doodad = city->placeDoodad(StateRef<DoodadType>{&state, "DOODAD_3_EXPLOSION"},
			                                this->tileObject->getCenter());
			fw().soundBackend->playSample(state.city_common_sample_list->vehicleExplosion,
			                              position);
		}
		else
		{
			LogWarning("Tileobject is nullpointer");
		}
	}
	auto id = getId(state, shared_from_this());
	if (carriedVehicle)
	{
		dropCarriedVehicle(state);
	}
	if (carriedByVehicle)
	{
		carriedByVehicle->carriedVehicle.clear();
		carriedByVehicle.clear();
	}
	// Clear projectiles
	for (auto &p : city->projectiles)
	{
		if (p->trackedVehicle && p->trackedVehicle.id == id)
		{
			p->turnRate = 0;
			p->trackedVehicle.clear();
			p->trackedObject = nullptr;
		}
	}
	// Clear targets
	for (auto &v : state.vehicles)
	{
		for (auto &m : v.second->missions)
		{
			if (m.targetVehicle.id == id)
			{
				m.targetVehicle.clear();
			}
			for (auto it = m.targets.begin(); it != m.targets.end();)
			{
				if ((*it).id == id)
				{
					it = m.targets.erase(it);
				}
				else
				{
					it++;
				}
			}
		}
	}
	removeFromMap(state);

	if (currentBuilding)
	{
		currentBuilding->currentVehicles.erase(StateRef<Vehicle>(&state, shared_from_this()));
	}

	// Copy the list before iterating since die() modifies currentAgents
	auto agentsCopy = currentAgents;
	for (auto agent : agentsCopy)
	{
		agent->die(state, true);
	}

	// The Overspawn leaves no body to recover: the original makes the Overspawn Autopsy
	// available as soon as it's destroyed, whoever destroys it (UFO2P.EXE 0x57d5b sets research
	// topic 34's available flag, which the research list accepts on its own, 0xab502).
	if (type->eatsScenery)
	{
		for (auto &u : type->researchUnlock)
		{
			u->forceComplete();
		}
	}

	// Adjust relationships
	if (attacker && !crashed)
	{
		adjustRelationshipOnDowned(state, attacker);
	}

	if (!silent && city == state.current_city)
	{
		fw().pushEvent(new GameSomethingDiedEvent(
		    GameEventType::VehicleDestroyed, getFormattedVehicleNameForEventMessage(state),
		    attacker ? attacker->getFormattedVehicleNameForEventMessage(state) : "", position));
	}
	state.vehiclesDeathNote.insert(id);
}

void Vehicle::crash(GameState &state, StateRef<Vehicle> attacker)
{
	// Dislike attacker
	if (attacker)
	{
		adjustRelationshipOnDowned(state, attacker);
	}
	// Drop carried vehicle
	if (carriedVehicle)
	{
		dropCarriedVehicle(state);
	}
	// Actually crash
	crashed = true;
	health = std::min(health, (type->crash_health > 0) ? type->crash_health : type->health / 10);
	switch (type->type)
	{
		case VehicleType::Type::UFO:
		{
			setMission(state, VehicleMission::crashLand(state, *this));
			addMission(state, VehicleMission::selfDestruct(state, *this), true);
			break;
		}
		case VehicleType::Type::Flying:
		case VehicleType::Type::ATV:
		case VehicleType::Type::Road:
		{
			bool found = false;
			for (auto &m : missions)
			{
				if (m.type == VehicleMission::MissionType::SelfDestruct)
				{
					found = true;
					break;
				}
			}
			if (!found)
			{
				setMission(state, VehicleMission::selfDestruct(state, *this));
			}
			break;
		}
	}
}

void Vehicle::startFalling(GameState &state, StateRef<Vehicle> attacker)
{
	// Dislike attacker
	if (attacker)
	{
		adjustRelationshipOnDowned(state, attacker);
	}
	// Drop carried vehicle
	if (carriedVehicle)
	{
		dropCarriedVehicle(state);
	}
	// Actually start falling
	falling = true;
	// A flying craft's velocity is at the original's pace; the fall drifts as it did before
	if (!type->isGround())
	{
		velocity /= FLYING_PACE;
	}
	if (angularVelocity == 0.0f)
	{
		float vel = getSpeed() * (float)M_PI / (float)TICK_SCALE / VELOCITY_SCALE_CITY.x / 1.5f;

		switch (randBoundsInclusive(state.rng, -1, 1))
		{
			case -1:
				angularVelocity = -vel;
				break;
			case 0:
				break;
			case 1:
				angularVelocity = vel;
				break;
		}
	}
}

void Vehicle::adjustRelationshipOnDowned(GameState &state, StateRef<Vehicle> attacker)
{
	// Give score if downing alien craft
	if (attacker->owner == state.getPlayer() && owner == state.getAliens())
	{
		state.totalScore.craftShotDownUFO += type->score;
		state.weekScore.craftShotDownUFO += type->score;
	}
	// Subtract score if x-com craft
	else if (owner == state.getPlayer())
	{
		state.totalScore.craftShotDownXCom -= type->score;
		state.weekScore.craftShotDownXCom -= type->score;
	}
	// If we're hostile to attacker - lose 5 points
	if (owner->isRelatedTo(attacker->owner) == Organisation::Relation::Hostile)
	{
		owner->adjustRelationTo(state, attacker->owner, -5.0f, true);
	}
	// If we're not hostile to attacker - lose 30 points
	else
	{
		owner->adjustRelationTo(state, attacker->owner, -30.0f, true);
	}
}

bool Vehicle::isDead() const { return health <= 0; }

bool Vehicle::canDefend() const
{
	bool hasWeapons = false;
	for (auto &e : this->equipment)
	{
		if (e->type->type == EquipmentSlotType::VehicleWeapon)
		{
			hasWeapons = true;
		}
	}
	return hasWeapons;
}

Vec3<float> Vehicle::getMuzzleLocation() const
{
	if (type->isGround())
	{
		return Vec3<float>(position.x, position.y, position.z + (float)type->height / 16.0f);
	}
	// From the craft's box, which for a large craft is off its position
	const auto centre = tileObject->getCenter();
	return Vec3<float>(centre.x, centre.y,
	                   centre.z - tileObject->getVoxelOffset().z + (float)type->height / 16.0f);
}

void Vehicle::update(GameState &state, unsigned int ticks)
{
	if (isDead() && status == VehicleStatus::Operational)
	{
		status = VehicleStatus::Destroyed;

		// Remove from building
		if (currentBuilding)
		{
			currentBuilding->currentVehicles.erase({&state, shared_from_this()});
		}
	}

	if (isDead())
	{
		return;
	}

	bool turbo = ticks > TICKS_PER_SECOND;
	bool IsIdle;

	if (stunTicksRemaining >= ticks)
	{
		stunTicksRemaining -= ticks;
		return;
	}
	else if (stunTicksRemaining > 0)
	{
		ticks -= stunTicksRemaining;
		stunTicksRemaining = 0;
	}

	if (cloakTicksAccumulated < CLOAK_TICKS_REQUIRED_VEHICLE)
	{
		cloakTicksAccumulated += ticks;
	}
	if (!hasCloak())
	{
		cloakTicksAccumulated = 0;
	}
	if (teleportTicksAccumulated < TELEPORT_TICKS_REQUIRED_VEHICLE)
	{
		teleportTicksAccumulated += ticks;
	}
	if (!hasTeleporter())
	{
		teleportTicksAccumulated = 0;
	}

	IsIdle = this->missions.empty();
	if (!IsIdle)
	{
		this->missions.front().update(state, *this, ticks);
	}

	popFinishedMissions(state);

	int maxShield = this->getMaxShield();
	if (maxShield)
	{
		this->shieldRecharge += ticks;
		if (this->shieldRecharge > TICKS_PER_SECOND)
		{
			this->shield += this->getShieldRechargeRate() * this->shieldRecharge / TICKS_PER_SECOND;
			this->shieldRecharge %= TICKS_PER_SECOND;
			if (this->shield > maxShield)
			{
				this->shield = maxShield;
			}
		}
	}

	// A craft with a teleporter jumps away when it has lost over 15% of the health it has left since
	// its last update (0x58890)
	if (recentDamage > health * 15 / 100 && health >= type->crash_health && tileObject &&
	    !crashed && !falling && !sliding && !carriedByVehicle && hasTeleporter())
	{
		jumpAway(state);
	}

	// Moving
	if (this->mover)
	{
		this->mover->update(state, ticks);
	}
	recentDamage = 0;

	// Animation and firing (not on turbo)
	auto vehicleTile = this->tileObject;
	if (vehicleTile && !turbo)
	{
		if (!this->type->animation_sprites.empty())
		{
			nextFrame(ticks);
		}

		// Vehicles that are taking off or landing don't attempt to fire
		bool attemptFire = true;
		if (!type->isGround() && !missions.empty())
		{
			if (missions.front().type == VehicleMission::MissionType::TakeOff ||
			    missions.front().type == VehicleMission::MissionType::Land)
			{
				attemptFire = false;
			}
		}
		if (attemptFire)
		{
			bool has_active_weapon = false;
			bool has_active_pd = false;
			Vec2<int> arc = {0, 0};
			Vec2<int> arcPD = {0, 0};
			for (auto &equipment : this->equipment)
			{
				if (equipment->type->type != EquipmentSlotType::VehicleWeapon)
					continue;
				equipment->update(ticks);
				if (!crashed && !falling && this->attackMode != Vehicle::AttackMode::Evasive &&
				    equipment->canFire())
				{
					has_active_weapon = true;
					if (arc.x < equipment->type->firing_arc_1)
					{
						// FIXME: Are vertical firing arcs actually working in vanilla? I think
						// not..
						arc = {equipment->type->firing_arc_1, equipment->type->firing_arc_2};
					}
					// Any point defence weapon counts, not just the last weapon in the list
					// (#1088: a defence array fitted before another weapon never fired)
					if (equipment->type->point_defence)
					{
						has_active_pd = true;
					}
					if (equipment->type->point_defence && arcPD.x < equipment->type->firing_arc_1)
					{
						// FIXME: Are vertical firing arcs actually working in vanilla? I think
						// not..
						arcPD = {equipment->type->firing_arc_1, equipment->type->firing_arc_2};
					}
				}
			}

			if (has_active_weapon)
			{
				// First fire where told to manually
				if (manualFire)
				{
					fireWeaponsManual(state, arc);
				}
				// Try firing point defense weapons
				else if (!has_active_pd || !fireWeaponsPointDefense(state, arcPD))
				{
					// Fire at building (if ordered to)
					if (!fireAtBuilding(state, arc))
					{
						// If we don't fire at buildings then try to fire at enemy (if ordered to)
						auto firingRange = getFiringRange();
						sp<TileObjectVehicle> enemy;
						// X-COM's craft keep an ordered target while it is hostile, or always in
						// the standard and aggressive modes (0x58930); otherwise the craft picks
						// its own
						// A UFO re-picks every time, even while chasing (see updateUfoChase)
						if (type->type != VehicleType::Type::UFO && !missions.empty() &&
						    missions.front().type == VehicleMission::MissionType::AttackVehicle &&
						    missions.front().targetVehicle->tileObject &&
						    (owner != state.getPlayer() ||
						     keepsOrderedTarget(
						         attackMode,
						         owner->isRelatedTo(missions.front().targetVehicle->owner) ==
						             Organisation::Relation::Hostile)) &&
						    weaponDistance(
						        tileObject->getCenter(),
						        missions.front().targetVehicle->tileObject->getCenter()) <
						        firingRange)
						{
							enemy = missions.front().targetVehicle->tileObject;
							fireTarget = missions.front().targetVehicle.getSp();
							if (enemy)
							{
								attackTargetWithAll(state, enemy);
							}
						}
						else
						{
							// No orders: pick a target as the original does (UFO2P.EXE 0x58930)
							enemy = findBestTarget(state);
							fireTarget = enemy ? wp<Vehicle>(enemy->getVehicle()) : wp<Vehicle>();
							if (enemy)
							{
								// Each ready weapon in range and arc fires at it (0x59b70)
								attackTargetWithAll(state, enemy);
							}
							// Search for closest target to face towards (if not already rotating
							// for some reason)
							if (IsIdle && this->angularVelocity == 0.0f)
							{
								// If not moving anywhere then turn to our target, or the closest
								// enemy around
								if (!enemy)
								{
									enemy = findClosestEnemy(state, tileObject, {8, 8});
								}
								if (enemy)
								{
									// Determine target position.
									const Vec3<float> enemypos = enemy->getPosition();
									const Vec2<float> facing2d = facingToXY(this->facing);
									const Vec2<float> target2d = glm::normalize(Vec2<float>{
									    enemypos.x - position.x, enemypos.y - position.y});
									const float angleXY = glm::angle(facing2d, target2d);
									// Check if target is in our firing arc.
									if (angleXY > (float)arc.x * (float)M_PI / 8.0f)
									{
										this->goalFacing = xyToFacing(target2d);
										float d = facingDistance(this->goalFacing, this->facing);
										// TODO: Should this nudge CCW/CW for animation purposes?
										if (d > 0.0f)
										{
											// Rotate CW towards goal
											this->angularVelocity =
											    std::min(this->getAngularSpeed(), d);
										}
										else
										{
											// Rotate CCW towards goal
											this->angularVelocity =
											    std::max(-this->getAngularSpeed(), d);
										}
										this->ticksToTurn = floorf(d / this->angularVelocity);
										this->updateSprite(state);
									}
								}
							}
						}
					}
				}
			}
		}
		updateUfoChase(state);
	}
	manualFire = false;
}

bool Vehicle::isArmed(const Vehicle &v)
{
	// The original counts the craft's weapons, and counts the Overspawn as armed (0x602cc)
	if (v.type->eatsScenery)
	{
		return true;
	}
	for (auto &eq : v.equipment)
	{
		if (eq->type->type == EquipmentSlotType::VehicleWeapon)
		{
			return true;
		}
	}
	return false;
}

void Vehicle::updateUfoChase(GameState &state)
{
	// The original's pursuit (UFO2P.EXE 0x58eb0) sends a flying craft after its target when the
	// craft's attack mode chases (profile table 0x12d8be +0x47) and lists the target's type
	// (+0x48 by vehicle type). Only mode 6, the UFOs', chases, and it lists every type. A craft not
	// owned by X-COM leaves an unarmed target alone (0x59134). The target is picked again every
	// update, so the chase ends when the pick changes or goes; the craft then carries on with
	// what it was doing.
	if (type->type != VehicleType::Type::UFO || type->isGround() || crashed || falling ||
	    sliding || !tileObject)
	{
		return;
	}
	auto target = fireTarget.lock();
	const bool chase = target && target->city == city && target->tileObject &&
	                   !target->crashed && !target->falling && !target->sliding &&
	                   isArmed(*target);
	if (!missions.empty() && missions.front().type == VehicleMission::MissionType::AttackVehicle)
	{
		if (!chase || missions.front().targetVehicle.get() != target.get())
		{
			// Finished, and taken off the list, on the next update
			missions.front().cancelled = true;
		}
		return;
	}
	if (!chase)
	{
		return;
	}
	// Following the craft it escorts comes first (0x591d3), as do taking off, landing, going
	// into a building and the like: the chase only takes over from moving about
	if (!missions.empty())
	{
		switch (missions.front().type)
		{
			case VehicleMission::MissionType::Patrol:
			case VehicleMission::MissionType::GotoLocation:
			case VehicleMission::MissionType::GotoBuilding:
			case VehicleMission::MissionType::InvestigateBuilding:
			case VehicleMission::MissionType::AttackBuilding:
			case VehicleMission::MissionType::GotoPortal:
				break;
			default:
				return;
		}
	}
	addMission(state, VehicleMission::attackVehicle(state, *this, {&state, target}));
}

void Vehicle::updateEachSecond(GameState &state)
{
	// Consume fuel if out in city
	if (tileObject && !crashed && !falling && !sliding)
	{
		// Only consume fuel if flying or moving (parked ground vehicles don't consume fuel)
		if (!this->isIdle() || !this->type->isGround())
		{
			fuelSpentTicks += FUEL_TICKS_PER_SECOND;
		}
		if (fuelSpentTicks > FUEL_TICKS_PER_UNIT)
		{
			fuelSpentTicks -= FUEL_TICKS_PER_UNIT;
			sp<VEquipment> engine = getEngine();
			if (engine && engine->type->max_ammo > 0)
			{
				if (engine->ammo > 0)
				{
					engine->ammo--;
				}
				// Low fuel
				if (engine->ammo == 2)
				{
					if (owner == state.getPlayer())
					{
						fw().pushEvent(new GameVehicleEvent(GameEventType::VehicleLowFuel,
						                                    {&state, shared_from_this()}));
					}
				}
				// Out of fuel, drop
				if (engine->ammo == 0)
				{
					if (config().getBool("OpenApoc.NewFeature.CrashingOutOfFuel"))
					{
						if (owner == state.getPlayer())
						{
							fw().pushEvent(new GameVehicleEvent(GameEventType::VehicleNoFuel,
							                                    {&state, shared_from_this()}));
						}
						if (type->isGround())
						{
							crash(state, nullptr);
						}
						else
						{
							startFalling(state);
						}
					}
					else
					{
						if (owner == state.getPlayer())
						{
							fw().pushEvent(new GameSomethingDiedEvent(
							    GameEventType::VehicleNoFuel,
							    getFormattedVehicleNameForEventMessage(state), "", position));
						}
						die(state, true);
					}
				}
			}
		}
	}
	// Update cargo
	updateCargo(state);
	// Automated missions
	// The Overspawn has no missions: it just keeps walking from building to building
	if (missions.empty() && !currentBuilding && owner != state.getPlayer() && !type->eatsScenery)
	{
		if (owner == state.getAliens())
		{
			if (city.id == "CITYMAP_HUMAN")
			{
				setMission(state, VehicleMission::gotoPortal(state, *this));
			}
			else // Alien city
			{
				setMission(state, VehicleMission::patrol(state, *this));
			}
		}
		else
		{
			setMission(state, VehicleMission::gotoBuilding(state, *this));
		}
	}
}

void Vehicle::updateCargo(GameState &state)
{
	if (crashed || falling)
	{
		return;
	}
	// Cannot order to ferry if aggressive and in city
	if (!currentBuilding && attackMode == AttackMode::Aggressive)
	{
		return;
	}
	// Already ferrying
	if (!missions.empty() && missions.back().type == VehicleMission::MissionType::OfferService)
	{
		return;
	}
	// See if need to ferry
	bool needFerry = false;
	for (auto &c : cargo)
	{
		// Either this is non-combat loot, or this loot belongs to this building
		// Don't keep trying to ferry combat loot to other building as we're NOT going to move
		// when we check it in getServiceDestination method!
		if (c.originalOwner || cargoDeliverableAtCurrentBuilding(c))
		{
			needFerry = true;
			break;
		}
	}
	if (!needFerry)
	{
		for (auto &a : currentAgents)
		{
			if (!a->missions.empty() &&
			    a->missions.front().type == AgentMission::MissionType::AwaitPickup)
			{
				needFerry = true;
				break;
			}
		}
	}
	if (needFerry)
	{
		setMission(state, VehicleMission::offerService(state, *this));
	}
}

void Vehicle::updateSprite(GameState &state [[maybe_unused]])
{
	// A craft turning on a step shows the original's turn pictures (0x380a5, table 0xd6b80), and
	// its shadow turns with it (0x381f0); the Space Liner, which has none, doesn't (0x3819b)
	const int slice = type->type == VehicleType::Type::Flying ? turnSlice() : -1;
	if (slice >= 0)
	{
		const auto &turn = CRAFT_TURNS[turnFrom * 8 + turnTo];
		const int picture = turn[slice];
		const auto turnBanking =
		    picture < 40 ? VehicleType::Banking::Right : VehicleType::Banking::Left;
		const auto turnDirection = picture < 40 ? TURN_DIRECTIONS_RIGHT[picture - 24]
		                                        : TURN_DIRECTIONS_LEFT[picture - 40];
		auto sprites = type->directional_sprites.find(turnBanking);
		if (sprites != type->directional_sprites.end() &&
		    sprites->second.find(turnDirection) != sprites->second.end())
		{
			banking = turnBanking;
			direction = turnDirection;
			// The shadow faces the way between the two that the turn has come to, by the
			// shorter way round (clockwise for a half turn), rounded to the nearer
			int last = 8;
			while (last > 1 && turn[last] < 0)
			{
				last--;
			}
			const int share = std::min(slice * 100 / last, 100);
			const int clockwise = (turnTo - turnFrom + 8) & 7;
			const int way = clockwise > 4 ? clockwise - 8 : clockwise;
			const int moved = std::abs(way) * share;
			const int eighths = moved / 100 + (moved % 100 > 50 ? 1 : 0);
			const int shadow = (turnFrom + (way < 0 ? -eighths : eighths) + 8) & 7;
			shadowDirection = EIGHT_DIRECTIONS[shadow];
			if (type->directional_shadow_sprites.find(shadowDirection) ==
			    type->directional_shadow_sprites.end())
			{
				shadowDirection = VehicleType::getDirectionSmall(facing);
			}
			return;
		}
	}
	// Set banking
	if (ticksToTurn > 0 && angularVelocity > 0.0f)
	{
		banking = VehicleType::Banking::Right;
	}
	else if (ticksToTurn > 0 && angularVelocity < 0.0f)
	{
		banking = VehicleType::Banking::Left;
	}
	else if ((velocity.x != 0.0f || velocity.y != 0.0f) && velocity.z > 0.0f)
	{
		banking = VehicleType::Banking::Ascending;
	}
	else if ((velocity.x != 0.0f || velocity.y != 0.0f) && velocity.z < 0.0f)
	{
		banking = VehicleType::Banking::Descending;
	}
	else
	{
		banking = VehicleType::Banking::Flat;
	}
	// UFOs don't care about banking and direction being correct
	// Otherwise ensure banking is valid
	if (type->type != VehicleType::Type::UFO)
	{
		if (type->directional_sprites.find(banking) == type->directional_sprites.end())
		{
			banking = VehicleType::Banking::Flat;
		}
	}

	// Set direction. A road vehicle on one of the original's routes faces the way the route does.
	const float drawnFacing = roadFacing >= 0.0f ? roadFacing : facing;
	switch (banking)
	{
		case VehicleType::Banking::Right:
		case VehicleType::Banking::Left:
			direction = VehicleType::getDirectionLarge(drawnFacing);
			// UFOs don't care about banking and direction being correct
			// Otherwise ensure direction is valid
			if (type->type == VehicleType::Type::UFO)
			{
				break;
			}
			if (type->directional_sprites.at(banking).find(direction) !=
			    type->directional_sprites.at(banking).end())
			{
				break;
			}
		// Fall-through since this direction is not valid
		case VehicleType::Banking::Ascending:
		case VehicleType::Banking::Descending:
		case VehicleType::Banking::Flat:
			direction = VehicleType::getDirectionSmall(drawnFacing);
			// UFOs don't care about banking and direction being correct
			// Otherwise ensure direction is valid
			if (type->type == VehicleType::Type::UFO)
			{
				break;
			}
			// If still invalid we must cancel banking (can happen for grounds)
			if (type->directional_sprites.at(banking).find(direction) !=
			    type->directional_sprites.at(banking).end())
			{
				break;
			}
			banking = VehicleType::Banking::Flat;
			break;
	}

	// Set shadow direction
	shadowDirection = direction;
	if (!type->directional_shadow_sprites.empty() &&
	    type->directional_shadow_sprites.find(shadowDirection) ==
	        type->directional_shadow_sprites.end())
	{
		switch (shadowDirection)
		{
			case VehicleType::Direction::NNE:
			case VehicleType::Direction::NEE:
			case VehicleType::Direction::SEE:
			case VehicleType::Direction::SSE:
			case VehicleType::Direction::SSW:
			case VehicleType::Direction::SWW:
			case VehicleType::Direction::NWW:
			case VehicleType::Direction::NNW:
				// If direction is from large set then try small set
				shadowDirection = VehicleType::getDirectionSmall(facing);
				if (type->directional_shadow_sprites.find(shadowDirection) !=
				    type->directional_shadow_sprites.end())
				{
					break;
				}
			// Fall-through, we have to settle for north
			default:
				shadowDirection = VehicleType::Direction::N;
				break;
		}
	}
}

sp<VEquipment> Vehicle::getEngine() const
{
	for (auto &e : equipment)
	{
		if (e->type->type == EquipmentSlotType::VehicleEngine)
		{
			return e;
		}
	}
	return nullptr;
}

bool Vehicle::hasEngine() const
{
	bool hasSlot = false;
	for (auto &s : type->equipment_layout_slots)
	{
		if (s.type == EquipmentSlotType::VehicleEngine)
		{
			hasSlot = true;
			break;
		}
	}
	if (hasSlot)
	{
		return (bool)getEngine();
	}
	else
	{
		return true;
	}
}

int Vehicle::getRetreatThreshold() const
{
	int percent = 25;
	switch (attackMode)
	{
		case AttackMode::Evasive:
			percent = 75;
			break;
		case AttackMode::Defensive:
			percent = 50;
			break;
		case AttackMode::Standard:
			percent = 25;
			break;
		case AttackMode::Aggressive:
			percent = 15;
			break;
	}
	return type->health * percent / 100;
}

void Vehicle::jumpAway(GameState &state)
{
	// As in the original game (UFO2P.EXE 0x3c620): up to 10 tries at a clear spot within 25 tiles,
	// on any level off the ground. It carries on with its orders from there.
	auto &map = tileObject->map;
	FlyingVehicleTileHelper helper{map, *this};
	for (int i = 0; i < 10; i++)
	{
		const Vec3<int> spot = {(int)position.x + randBoundsInclusive(state.rng, -25, 25),
		                        (int)position.y + randBoundsInclusive(state.rng, -25, 25),
		                        randBoundsInclusive(state.rng, 1, 9)};
		if (!map.tileIsValid(spot) || !helper.canEnterTile(nullptr, map.getTile(spot)))
		{
			continue;
		}
		setPosition(Vec3<float>(spot) + Vec3<float>{0.5f, 0.5f, 0.5f});
		goalPosition = position;
		goalWaypoints.clear();
		velocity = {0.0f, 0.0f, 0.0f};
		currentSpeed = 0.0f;
		facing = goalFacing;
		ticksToTurn = 0;
		angularVelocity = 0.0f;
		turnFrom = -1;
		turnTo = -1;
		if (!missions.empty())
		{
			missions.front().currentPlannedPath.clear();
		}
		updateSprite(state);
		if (state.city_common_sample_list && state.city_common_sample_list->teleport)
		{
			fw().soundBackend->playSample(state.city_common_sample_list->teleport, position);
		}
		return;
	}
}

void Vehicle::checkDamagedRetreat(GameState &state)
{
	// As in the original game (UFO2P.EXE 0x586c0): a hit that leaves a craft with a home base
	// below its threshold, but not crashing, sends it home with "Vehicle returning to base as
	// damaged", unless it has a target. The threshold is the type's constitution times the attack
	// mode's share (0x5db20).
	if (owner != state.getPlayer() || !homeBuilding || currentBuilding || crashed || falling ||
	    health <= type->crash_health || health >= getRetreatThreshold())
	{
		return;
	}
	if (!missions.empty())
	{
		const auto &mission = missions.front();
		if (mission.type == VehicleMission::MissionType::AttackVehicle ||
		    mission.type == VehicleMission::MissionType::AttackBuilding)
		{
			return;
		}
		// Already on its way home
		if (mission.type == VehicleMission::MissionType::GotoBuilding &&
		    mission.targetBuilding == homeBuilding)
		{
			return;
		}
	}
	fw().pushEvent(
	    new GameVehicleEvent(GameEventType::VehicleEscaping, {&state, shared_from_this()}));
	setMission(state, VehicleMission::gotoBuilding(state, *this, homeBuilding));
}

bool Vehicle::applyDamage(GameState &state, int damage, float armour)
{
	bool soundHandled = false;
	return applyDamage(state, damage, armour, soundHandled, nullptr);
}

bool Vehicle::applyDamage(GameState &state, int damage, float armour, bool &soundHandled,
                          StateRef<Vehicle> attacker)
{
	if (this->owner == state.getPlayer())
	{
		damage = (double)damage * config().getFloat("OpenApoc.Cheat.DamageReceivedMultiplier");
	}
	if (attacker && attacker->owner == state.getPlayer())
	{
		damage = (double)damage * config().getFloat("OpenApoc.Cheat.DamageInflictedMultiplier");
	}

	if (this->shield <= damage)
	{
		if (this->shield > 0)
		{
			// The shot that breaks a shield does its full damage: the original sets the shield to 0
			// before it takes it off (UFO2P.EXE 0x57b0f)
			this->shield = 0;

			// destroy the shield modules
			for (auto it = this->equipment.begin(); it != this->equipment.end();)
			{
				if ((*it)->type->type == EquipmentSlotType::VehicleGeneral &&
				    (*it)->type->shielding > 0)
				{
					it = this->equipment.erase(it);
				}
				else
				{
					++it;
				}
			}
		}

		damage -= (int)armour;
		if (damage > 0)
		{
			bool wasBelowCrashThreshold = health < type->crash_health;
			this->health -= damage;
			this->recentDamage += damage;
			if (this->health <= 0)
			{
				die(state, false, attacker);
				soundHandled = true;
				return true;
			}
			else if (!wasBelowCrashThreshold && health < type->crash_health && !crashed)
			{
				if (type->type == VehicleType::Type::UFO)
				{
					crash(state, attacker);
				}
				else
				{
					if (!falling)
					{
						startFalling(state, attacker);
					}
				}
				return false;
			}
			checkDamagedRetreat(state);
		}
	}
	else
	{
		this->shield -= damage;
		if (config().getBool("OpenApoc.NewFeature.AlternateVehicleShieldSound"))
		{
			fw().soundBackend->playSample(state.city_common_sample_list->shieldHit, position);
			soundHandled = true;
		}
	}
	return false;
}

bool Vehicle::handleCollision(GameState &state, Collision &c, bool &soundHandled)
{
	if (!this->tileObject)
	{
		LogError("It's possible multiple projectiles hit the same tile in the same tick (?)");
		return false;
	}

	auto projectile = c.projectile.get();
	if (projectile)
	{
		stunTicksRemaining += projectile->stunTicks;
		// The side is where the shot lands, not the way it was going (UFO2P.EXE 0x5ba00), in voxels:
		// 32 across a tile and 16 up a level
		const Vec3<float> offset = c.position - tileObject->getCenter();
		const int height = type->height;
		// A flyer's shape is about its middle; a ground vehicle's or a wreck's stands on it
		const int z = (int)floorf(offset.z * 16.0f + 0.01f) +
		              (crashed || type->isGround() ? 0 : height / 2);
		auto armourDirection = VehicleType::ArmourDirection::Front;
		const bool flat = (z <= 0 || z >= height - 1) && tileObject->isHitInsideRim(c.position);
		if (flat && z <= 0)
		{
			armourDirection = VehicleType::ArmourDirection::Bottom;
		}
		else if (flat)
		{
			armourDirection = VehicleType::ArmourDirection::Top;
		}
		else
		{
			static const VehicleType::ArmourDirection sides[] = {
			    VehicleType::ArmourDirection::Front, VehicleType::ArmourDirection::Right,
			    VehicleType::ArmourDirection::Rear, VehicleType::ArmourDirection::Left};
			armourDirection = sides[hitSide((int)floorf(offset.x * 32.0f + 0.01f),
			                                -(int)floorf(offset.y * 32.0f + 0.01f),
			                                eighthOf(facing))];
		}

		float armourValue = 0.0f;
		auto armour = this->type->armour.find(armourDirection);
		if (armour != this->type->armour.end())
		{
			armourValue = armour->second;
		}

		return applyDamage(state, randDamage050150(state.rng, projectile->damage), armourValue,
		                   soundHandled, projectile->firerVehicle);
	}
	return false;
}

sp<TileObjectVehicle> Vehicle::findClosestEnemy(GameState &state, sp<TileObjectVehicle> vehicleTile,
                                                Vec2<int> arc)
{
	// Find the closest enemy within the firing arc
	float closestEnemyRange = std::numeric_limits<float>::max();
	sp<TileObjectVehicle> closestEnemy;
	for (auto &pair : state.vehicles)
	{
		auto otherVehicle = pair.second;
		if (otherVehicle.get() == this)
		{
			/* Can't fire at yourself */
			continue;
		}
		if (otherVehicle->crashed || otherVehicle->falling || otherVehicle->sliding)
		{
			// Can't auto-fire at crashed vehicles
			continue;
		}
		if (otherVehicle->type->aggressiveness == 0 && this->owner == state.getPlayer())
		{
			// No auto-acquiring of non-aggressive vehicles
			continue;
		}
		if (otherVehicle->city != this->city)
		{
			/* Can't fire on things a world away */
			continue;
		}
		// Any armed craft fires at an Overspawn, whatever its owner's relations (UFO2P.EXE
		// 0x59b70)
		const bool overspawn =
		    otherVehicle->type->eatsScenery && otherVehicle->owner != this->owner;
		if (!overspawn &&
		    this->owner->isRelatedTo(otherVehicle->owner) != Organisation::Relation::Hostile)
		{
			/* Not hostile, skip */
			continue;
		}
		auto otherVehicleTile = otherVehicle->tileObject;
		if (!otherVehicleTile)
		{
			/* Not in the map, ignore */
			continue;
		}
		// Check firing arc
		if (type->type != VehicleType::Type::UFO && (arc.x < 8 || arc.y < 8))
		{
			auto facing = type->directionToVector(direction);
			auto vecToTarget = otherVehicleTile->getPosition() - position;
			float angleXY = glm::angle(glm::normalize(Vec2<float>{facing.x, facing.y}),
			                           glm::normalize(Vec2<float>{vecToTarget.x, vecToTarget.y}));
			float vecToTargetXY =
			    sqrtf(vecToTarget.x * vecToTarget.x + vecToTarget.y * vecToTarget.y);
			float angleZ = glm::angle(Vec2<float>{1.0f, 0.0f},
			                          glm::normalize(Vec2<float>{vecToTargetXY, vecToTarget.z}));
			if (angleXY > (float)arc.x * (float)M_PI / 8.0f ||
			    angleZ > (float)arc.y * (float)M_PI / 8.0f)
			{
				continue;
			}
		}
		// Finally add closest
		float distance = vehicleTile->getDistanceTo(otherVehicleTile);
		if (distance < closestEnemyRange)
		{
			closestEnemyRange = distance;
			closestEnemy = otherVehicleTile;
		}
	}
	return closestEnemy;
}

int Vehicle::targetSearchRange(AttackMode mode)
{
	// Half the table's value is in tiles: the original compares 2 x max(dx, dy) + min(dx, dy),
	// about twice the distance, with 2 x the table (0x5cdc0, 0x58b57)
	switch (mode)
	{
		case AttackMode::Evasive:
			return 5;
		case AttackMode::Defensive:
			return 8;
		case AttackMode::Standard:
			return 15;
		case AttackMode::Aggressive:
			return 40;
	}
	return 15;
}

float Vehicle::weaponDistance(Vec3<float> from, Vec3<float> to)
{
	auto gap = glm::abs((to - from) * VELOCITY_SCALE_CITY);
	return std::max({gap.x, gap.y, gap.z});
}

Vec3<float> Vehicle::leadTarget(Vec3<float> target, Vec3<float> targetVelocity, float distance,
                                int projectileSpeed)
{
	if (projectileSpeed <= 0)
	{
		return target;
	}
	int updates = (int)distance / projectileSpeed;
	// A city update is 2 x TICKS_MULTIPLIER ticks; velocity moves a vehicle
	// velocity * ticks / TICK_SCALE voxels
	float ticks = (float)(updates * 2 * TICKS_MULTIPLIER);
	return target + targetVelocity * ticks / (float)TICK_SCALE / VELOCITY_SCALE_CITY;
}

bool Vehicle::keepsOrderedTarget(AttackMode mode, bool targetHostile)
{
	return targetHostile || mode == AttackMode::Standard || mode == AttackMode::Aggressive;
}

int Vehicle::targetScore(Vec3<float> from, Vec3<float> to, bool targetsUs,
                         const std::vector<int> &theirWeaponDamage, int ourJamming)
{
	// Nearer is better, by the largest gap, a tile being 32 across and 16 high (0x58bc0)
	const int dx = (int)std::abs((to.x - from.x) * 32.0f);
	const int dy = (int)std::abs((to.y - from.y) * 32.0f);
	const int dz = (int)std::abs((to.z - from.z) * 16.0f);
	int score = -std::max({dx, dy, dz});
	// A craft attacking us comes first
	if (targetsUs)
	{
		score += 200;
	}
	// Then the most dangerous: each of its weapons, by its damage less our missile jamming
	for (int damage : theirWeaponDamage)
	{
		score += (damage - ourJamming) * 10;
	}
	return score;
}

sp<TileObjectVehicle> Vehicle::findBestTarget(GameState &state)
{
	// Evasive craft never pick a target of their own; the others look within their mode's range
	// (0x12d8be: the first byte of each mode's entry)
	if (attackMode == AttackMode::Evasive || !tileObject)
	{
		return nullptr;
	}
	const int range = targetSearchRange(attackMode);
	int ourJamming = 0;
	for (auto &eq : equipment)
	{
		if (eq->type->type == EquipmentSlotType::VehicleGeneral)
		{
			ourJamming += eq->type->missile_jamming;
		}
	}
	sp<TileObjectVehicle> best;
	int bestScore = 0;
	for (auto &pair : state.vehicles)
	{
		auto other = pair.second;
		if (other.get() == this || other->city != city || !other->tileObject)
		{
			continue;
		}
		if (other->crashed || other->falling || other->sliding)
		{
			continue;
		}
		// Kept from OpenApoc: the player's craft don't pick unarmed civilian traffic
		if (other->type->aggressiveness == 0 && owner == state.getPlayer())
		{
			continue;
		}
		// Any armed craft fires at an Overspawn, whatever its owner's relations (0x59b70)
		const bool overspawn = other->type->eatsScenery && other->owner != owner;
		if (!overspawn && owner->isRelatedTo(other->owner) != Organisation::Relation::Hostile)
		{
			continue;
		}
		// An owner that isn't hostile to X-COM passes over a Transtellar craft carrying an X-COM
		// agent (0x5c880: organisation 9, and an agent record at 0x144918 in a vehicle, +0x7d = 3,
		// that is this one, +0x7e)
		if (other->owner->providesTransportationServices &&
		    owner->isRelatedTo(state.getPlayer()) != Organisation::Relation::Hostile)
		{
			bool carriesAgent = false;
			for (auto &a : other->currentAgents)
			{
				if (a->owner == state.getPlayer())
				{
					carriesAgent = true;
					break;
				}
			}
			if (carriesAgent)
			{
				continue;
			}
		}
		const int tx = std::abs((int)other->position.x - (int)position.x);
		const int ty = std::abs((int)other->position.y - (int)position.y);
		if (2 * std::max(tx, ty) + std::min(tx, ty) > 2 * range)
		{
			continue;
		}
		bool targetsUs = false;
		if (!other->missions.empty() &&
		    other->missions.front().type == VehicleMission::MissionType::AttackVehicle &&
		    other->missions.front().targetVehicle.get() == this)
		{
			targetsUs = true;
		}
		std::vector<int> damage;
		for (auto &eq : other->equipment)
		{
			if (eq->type->type == EquipmentSlotType::VehicleWeapon)
			{
				damage.push_back(eq->type->damage);
			}
		}
		const int score = targetScore(position, other->position, targetsUs, damage, ourJamming);
		if (!best || score > bestScore)
		{
			best = other->tileObject;
			bestScore = score;
		}
	}
	return best;
}

sp<TileObjectProjectile> Vehicle::findClosestHostileMissile(GameState &state,
                                                            sp<TileObjectVehicle> vehicleTile,
                                                            Vec2<int> arc)
{
	// Find the closest missile within the firing arc
	float closestEnemyRange = std::numeric_limits<float>::max();
	sp<TileObjectProjectile> closestEnemy;
	for (auto &projectile : city->projectiles)
	{
		// Can't shoot down projectiles w/o voxelMap
		if (!projectile->voxelMapLof)
		{
			continue;
		}
#ifndef DEBUG_ALLOW_PROJECTILE_ON_PROJECTILE_FRIENDLY_FIRE
		// As in the original game (UFO2P.EXE 0x59530): point defence goes for guided missiles
		// aimed at a craft whose owner is this craft's owner or allied to it (the target's
		// relation to us at 75 or more, 0x922b0), whoever fired them. Missiles aimed at anyone
		// else, at buildings or at the ground are left alone.
		if (projectile->type != Projectile::Type::Missile || !projectile->trackedVehicle)
		{
			continue;
		}
		auto targetOwner = projectile->trackedVehicle->owner;
		if (targetOwner != owner &&
		    targetOwner->isRelatedTo(owner) != Organisation::Relation::Allied)
		{
			continue;
		}
#endif // ! DEBUG_ALLOW_PROJECTILE_ON_PROJECTILE_FRIENDLY_FIRE
       // Check firing arc
		if (type->type != VehicleType::Type::UFO && (arc.x < 8 || arc.y < 8))
		{
			auto facing = type->directionToVector(direction);
			auto vecToTarget = projectile->getPosition() - position;
			float angleXY = glm::angle(glm::normalize(Vec2<float>{facing.x, facing.y}),
			                           glm::normalize(Vec2<float>{vecToTarget.x, vecToTarget.y}));
			float vecToTargetXY =
			    sqrtf(vecToTarget.x * vecToTarget.x + vecToTarget.y * vecToTarget.y);
			float angleZ = glm::angle(Vec2<float>{1.0f, 0.0f},
			                          glm::normalize(Vec2<float>{vecToTargetXY, vecToTarget.z}));
			if (angleXY > (float)arc.x * (float)M_PI / 8.0f ||
			    angleZ > (float)arc.y * (float)M_PI / 8.0f)
			{
				continue;
			}
		}
		// Finally add closest
		float distance = vehicleTile->getDistanceTo(projectile->position);
		if (distance < closestEnemyRange)
		{
			closestEnemyRange = distance;
			closestEnemy = projectile->tileObject;
		}
	}
	return closestEnemy;
}

bool Vehicle::fireWeaponsPointDefense(GameState &state, Vec2<int> arc)
{
	// Find something to shoot at!
	sp<TileObjectProjectile> missile = findClosestHostileMissile(state, tileObject, arc);
	if (missile)
	{
		return attackTarget(state, missile);
	}
	return false;
}

bool Vehicle::fireAtBuilding(
    GameState &state,
    Vec2<int> arc [[maybe_unused]]) // TODO: this function must return target only, not fire
{
	// Attack buildings
	if (!missions.empty() && missions.front().type == VehicleMission::MissionType::AttackBuilding)
	{
		auto target = missions.front().targetBuilding;
		if (!target->buildingParts.empty())
		{
			// Each weapon slot picks its own part of the building and fires if it can (0x59b70
			// calls 0x5a5a0 for each slot)
			for (size_t i = 0; i < equipment.size(); i++)
			{
				if (!attackBuilding(state, *target))
				{
					break;
				}
			}
		}
		return true;
	}
	return false;
}

bool Vehicle::buildingAimTile(const std::set<Vec3<int>> &parts, Rect<int> bounds, Vec2<int> start,
                              Vec3<int> &tile)
{
	for (int x = start.x; x < bounds.p1.x; x++)
	{
		for (int y = start.y; y < bounds.p1.y; y++)
		{
			for (int z = 1; z < 10; z++)
			{
				if (parts.count({x, y, z}))
				{
					tile = {x, y, z};
					return true;
				}
			}
		}
	}
	for (int z = 9; z >= 0; z--)
	{
		for (int x = bounds.p0.x; x < bounds.p1.x; x++)
		{
			for (int y = bounds.p0.y; y < bounds.p1.y; y++)
			{
				if (parts.count({x, y, z}))
				{
					tile = {x, y, z};
					return true;
				}
			}
		}
	}
	return false;
}

bool Vehicle::attackBuilding(GameState &state, const Building &building)
{
	Vec2<int> start = {
	    randBoundsInclusive(state.rng, building.bounds.p0.x,
	                        std::max(building.bounds.p0.x, building.bounds.p1.x - 1)),
	    randBoundsInclusive(state.rng, building.bounds.p0.y,
	                        std::max(building.bounds.p0.y, building.bounds.p1.y - 1))};
	Vec3<int> tile;
	if (!buildingAimTile(building.buildingParts, building.bounds, start, tile))
	{
		return false;
	}
	auto target = Vec3<float>(tile) + Vec3<float>{0.5f, 0.5f, 0.5f};
	auto initialTarget = target;
	auto eq =
	    getFirstFiringWeapon(state, target, true, {0.0f, 0.0f, 0.0f}, nullptr, false, &building);
	if (!eq)
	{
		return false;
	}
	cloakTicksAccumulated = 0;
	eq->fire(state, target, initialTarget, nullptr, true);
	return true;
}

void Vehicle::fireWeaponsManual(GameState &state, Vec2<int> arc [[maybe_unused]])
{
	attackTarget(state, manualFirePosition);
}

bool Vehicle::attackTarget(GameState &state, sp<TileObjectVehicle> enemyTile)
{
	auto target = enemyTile->getVoxelCentrePosition();
	auto targetVelocity = enemyTile->getVehicle()->velocity;
	bool checkLOF = true;
	auto eq = getFirstFiringWeapon(state, target, checkLOF, targetVelocity, enemyTile);

	if (eq)
	{
		// Cancel cloak
		cloakTicksAccumulated = 0;

		// Let the enemy dodge us
		auto enemyVehicle = enemyTile->getVehicle();
		enemyVehicle->ticksAutoActionAvailable = 0;

		// Fire
		eq->fire(state, target, {&state, enemyVehicle});
		return true;
	}

	return false;
}

bool Vehicle::attackTargetWithAll(GameState &state, sp<TileObjectVehicle> enemyTile)
{
	// Every weapon that can fires in the same update (0x59b70 goes through all 3 slots); each
	// shot puts that weapon to reloading, so this ends
	bool fired = false;
	for (size_t i = 0; i < equipment.size(); i++)
	{
		if (!attackTarget(state, enemyTile))
		{
			break;
		}
		fired = true;
	}
	return fired;
}

bool Vehicle::attackTarget(GameState &state, sp<TileObjectProjectile> projectileTile)
{
	auto target = projectileTile->getPosition();
	auto initialTarget = target;
	auto targetVelocity = projectileTile->getProjectile()->velocity;
	bool checkLOF = true;
	auto eq = getFirstFiringWeapon(state, target, checkLOF, targetVelocity, nullptr, true);

	if (eq)
	{
		// Cancel cloak
		cloakTicksAccumulated = 0;

		// Fire
		eq->fire(state, target, initialTarget);
		return true;
	}

	return false;
}

bool Vehicle::attackTarget(GameState &state, Vec3<float> target)
{
	auto initialTarget = target;
	auto eq = getFirstFiringWeapon(state, target);

	if (eq)
	{
		// Cancel cloak
		cloakTicksAccumulated = 0;

		// Fire
		eq->fire(state, target, initialTarget, nullptr, true);
		return true;
	}

	return false;
}

sp<VEquipment> Vehicle::getFirstFiringWeapon(GameState &state [[maybe_unused]], Vec3<float> &target,
                                             bool checkLOF, Vec3<float> targetVelocity,
                                             sp<TileObjectVehicle> enemyTile, bool pd,
                                             const Building *targetBuilding)
{
	static const std::set<TileObject::Type> sceneryVehicleSet = {TileObject::Type::Scenery,
	                                                             TileObject::Type::Vehicle};

	sp<VEquipment> firingWeapon;

	// The original counts a weapon's wait in city updates, 2 x TICKS_MULTIPLIER ticks each
	static constexpr int RETRY_COUNT_TICKS = 2 * TICKS_MULTIPLIER;
	auto firePosition = getMuzzleLocation();
	auto distanceVoxels = this->tileObject->getDistanceTo(target);
	// At a craft, a building or a missile the original measures the largest gap and fires only
	// under the range (0x59e20, 0x5a5a0, 0x5b2c0)
	bool originalRules = enemyTile || targetBuilding || pd;
	// At a craft or a missile it leads the target
	bool leads = (enemyTile || pd) && checkLOF;
	if (originalRules)
	{
		distanceVoxels = weaponDistance(this->tileObject->getCenter(), target);
	}
	auto chosenAim = target;

	for (auto &eq : this->equipment)
	{
		// Not a weapon
		if (eq->type->type != EquipmentSlotType::VehicleWeapon)
		{
			continue;
		}
		// Not a PD weapon (if need to be)
		if (pd && !eq->type->point_defence)
		{
			continue;
		}
		// A point defence weapon only ever shoots at missiles (UFO2P.EXE 0x59cc0: a weapon with
		// the point defence flag fires at its missile target or not at all)
		if (!pd && eq->type->point_defence)
		{
			continue;
		}
		// Out of ammo or on cooldown
		if (eq->canFire() == false)
		{
			continue;
		}
		// Out of range
		if (originalRules ? distanceVoxels >= eq->getRange() : distanceVoxels > eq->getRange())
		{
			continue;
		}
		// At a craft or a missile, aim where it will be after distance / projectile speed
		// updates, along its current movement (0x59e20, 0x5b2c0). The arc is checked against
		// that point.
		auto aim = target;
		if (leads)
		{
			aim = leadTarget(target, targetVelocity, distanceVoxels, eq->type->speed);
			// At a missile the original adds only half of that (UFO2P.EXE 0x5b543): a missile
			// moves its speed in steps each update, but the aim moves on by half of it
			if (pd && !config().getBool("OpenApoc.NewFeature.PointDefenceFullLead"))
			{
				aim = target + (aim - target) / 2.0f;
			}
		}
		// Check firing arc
		if (type->type != VehicleType::Type::UFO &&
		    (eq->type->firing_arc_1 < 8 || eq->type->firing_arc_2 < 8))
		{
			Vec2<int> arc = {eq->type->firing_arc_1, eq->type->firing_arc_2};
			auto facing = type->directionToVector(direction);
			auto vecToTarget = aim - position;
			float angleXY = glm::angle(glm::normalize(Vec2<float>{facing.x, facing.y}),
			                           glm::normalize(Vec2<float>{vecToTarget.x, vecToTarget.y}));
			float vecToTargetXY =
			    sqrtf(vecToTarget.x * vecToTarget.x + vecToTarget.y * vecToTarget.y);
			float angleZ = glm::angle(
			    Vec2<float>{1.0f,
			                banking == VehicleType::Banking::Ascending
			                    ? 0.5f
			                    : (banking == VehicleType::Banking::Descending ? -0.5f : 0.0f)},
			    glm::normalize(Vec2<float>{vecToTargetXY, vecToTarget.z}));
			// Every weapon, guided ones too, fires only within its arc (UFO2P.EXE 0x5b900). At
			// a craft or a building, a weapon outside its arc waits 5 city updates before it
			// tries again.
			if (angleXY > (float)arc.x * (float)M_PI / 8.0f ||
			    angleZ > (float)arc.y * (float)M_PI / 8.0f)
			{
				if (originalRules)
				{
					eq->setReloadTime(5 * RETRY_COUNT_TICKS);
				}
				continue;
			}
		}
		firingWeapon = eq;
		chosenAim = aim;
		break;
	}

	if (!firingWeapon)
	{
		return nullptr;
	}

	int attepmpt = 1;
	auto originalTarget = target;
	if (!checkLOF)
	{
		attepmpt = 2;
	}
	else if (originalRules)
	{
		// The original checks the line of fire once, to the led point at a craft or a missile,
		// and has no fallback to the target itself (0x59e20, 0x5a5a0, 0x5b2c0)
		target = chosenAim;
	}
	else if (targetVelocity.x != 0.0f || targetVelocity.y != 0.0f || targetVelocity.z != 0.0f)
	{
		attepmpt = 0;
		// Lead the target
		auto projectileVelocity = firingWeapon->type->speed * PROJECTILE_VELOCITY_MULTIPLIER;
		float timeToImpact = distanceVoxels * (float)TICK_SCALE / projectileVelocity;
		target +=
		    Collision::getLeadingOffset(target - firePosition, projectileVelocity * timeToImpact,
		                                targetVelocity * timeToImpact);
	}
	// Check if have sight to target
	// Two attempts, at second attempt try to fire at target itself
	bool hitSomethingBad = false;
	for (int i = attepmpt; i < 2; i++)
	{
		hitSomethingBad = false;
		// Checking los as otherwise we're colliding with ground when firing at bogus voxelmaps like
		// bikes
		auto hitObject = tileObject->map.findCollision(firePosition, target, sceneryVehicleSet,
		                                               tileObject, true);
		if (hitObject)
		{
			if (hitObject.obj->getType() == TileObject::Type::Vehicle)
			{
				auto vehicle = std::static_pointer_cast<TileObjectVehicle>(hitObject.obj);
				if (owner->isRelatedTo(vehicle->getVehicle()->owner) !=
				        Organisation::Relation::Hostile &&
				    vehicle != enemyTile)
				{
					hitSomethingBad = true;
				}
			}
			else if (hitObject.obj->getType() == TileObject::Type::Scenery)
			{
				// At a building, a line that ends anywhere on it is fine (0x5a5a0 checks that
				// the hit tile is within the building's bounds)
				hitSomethingBad =
				    !targetBuilding ||
				    !targetBuilding->bounds.within(Vec2<int>{(int)floorf(hitObject.position.x),
				                                             (int)floorf(hitObject.position.y)});
			}
		}
		if (hitSomethingBad)
		{
			// Can't fire at where it will be so at least fire at where it's now
			target = originalTarget;
		}
		else
		{
			break;
		}
	}
	if (hitSomethingBad)
	{
		// A blocked line of fire waits 3 city updates at a craft or a missile (UFO2P.EXE
		// 0x5a577, 0x5b81d), 2 at a building (0x5adfc)
		if (enemyTile || pd)
		{
			firingWeapon->setReloadTime(3 * RETRY_COUNT_TICKS);
		}
		else if (targetBuilding)
		{
			firingWeapon->setReloadTime(2 * RETRY_COUNT_TICKS);
		}
		return nullptr;
	}

	return firingWeapon;
}

float Vehicle::getFiringRange() const
{
	float range = 0;
	for (auto &equipment : this->equipment)
	{
		if (equipment->type->type != EquipmentSlotType::VehicleWeapon)
			continue;

		if (range < equipment->getRange())
		{
			range = equipment->getRange();
		}
	}
	return range;
}

void Vehicle::setPosition(const Vec3<float> &pos)
{
	if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z))
	{
		LogWarning("Vehicle {0}: ignoring non-finite position", name);
		return;
	}
	this->position = pos;
	// Keep track of the side a road vehicle came onto its tile by
	const Vec3<int> tile = city && city->map && type->isGround() ? roadTileOf(*city->map, pos)
	                                                             : tileOf(pos);
	if (tile != roadTile)
	{
		// Changing level in the same place on a hill keeps the side it came in by
		if (roadTile.x < 0 || !sameColumn(tile, roadTile))
		{
			roadEntrySide = roadTile.x < 0 ? -1 : RoadRoutes::sideOf(tile, roadTile);
		}
		roadTile = tile;
		roadTurnRoundTile = {-1, -1, -1};
		if (tile != roadAvoidFrom)
		{
			roadAvoidFrom = {-1, -1, -1};
			roadAvoidStep = {-1, -1, -1};
		}
	}
	const auto drawn = roadDrawPosition(pos, roadFacing);
	if (!this->tileObject)
	{
		LogError("setPosition called on vehicle with no tile object");
	}
	else
	{
		this->tileObject->setPosition(drawn);
	}
	if (this->shadowObject)
	{
		// Under the middle of the craft's box, which for a large craft is off its position
		this->shadowObject->setPosition(this->tileObject ? this->tileObject->getCenter() : drawn);
	}
	if (this->smokeDoodad)
	{
		this->smokeDoodad->setPosition(
		    (this->tileObject ? this->tileObject->getCenter() : pos) + SMOKE_DOODAD_SHIFT);
	}
}

void Vehicle::setManualFirePosition(const Vec3<float> &pos)
{
	manualFirePosition = pos;
	manualFire = true;
}

typename decltype(Vehicle::missions)::iterator
Vehicle::addMission(GameState &state, VehicleMission mission, bool toBack)
{
	if (!hasEngine())
	{
		if (owner == state.getPlayer())
		{
			fw().pushEvent(
			    new GameVehicleEvent(GameEventType::VehicleNoEngine, {&state, shared_from_this()}));
		}
		return missions.end();
	}
	bool canPlaceInFront = false;
	switch (mission.type)
	{
		// - Can place in front
		// - Can place on crashed vehicles
		// - Can place on carrying vehicles
		case VehicleMission::MissionType::Snooze:
		case VehicleMission::MissionType::RestartNextMission:
			canPlaceInFront = true;
			break;
		// - Cannot place in front
		// - Can place on crashed vehicles
		// - Can place on carrying vehicles
		case VehicleMission::MissionType::Crash:
		case VehicleMission::MissionType::SelfDestruct:
			break;
		// - Cannot place in front
		// - Cannot place on crashed vehicles
		// - Can place on carrying vehicles
		case VehicleMission::MissionType::GotoLocation:
		case VehicleMission::MissionType::Land:
		{
			bool executingCrashMission =
			    !missions.empty() && missions.front().type == VehicleMission::MissionType::Crash;
			if ((crashed && !executingCrashMission) || sliding || falling)
			{
				return missions.end();
			}
			break;
		}
		// - Cannot place in front
		// - Cannot place on crashed vehicles
		// - Cannot place on carrying vehicles
		case VehicleMission::MissionType::GotoBuilding:
		case VehicleMission::MissionType::InvestigateBuilding:
		case VehicleMission::MissionType::FollowVehicle:
		case VehicleMission::MissionType::RecoverVehicle:
		case VehicleMission::MissionType::AttackVehicle:
		case VehicleMission::MissionType::AttackBuilding:
		case VehicleMission::MissionType::TakeOff:
		case VehicleMission::MissionType::Patrol:
		case VehicleMission::MissionType::GotoPortal:
		case VehicleMission::MissionType::InfiltrateSubvert:
		case VehicleMission::MissionType::OfferService:
		case VehicleMission::MissionType::Teleport:
		case VehicleMission::MissionType::DepartToSpace:
		case VehicleMission::MissionType::ArriveFromDimensionGate:
			if (crashed || sliding || falling || carriedVehicle)
			{
				return missions.end();
			}
			break;
	}
	if (!toBack && !canPlaceInFront && !missions.empty() &&
	    (missions.front().type == VehicleMission::MissionType::Land ||
	     missions.front().type == VehicleMission::MissionType::TakeOff))
	{
		return missions.emplace(++missions.begin(), mission);
	}
	else if (!toBack || missions.empty())
	{
		missions.emplace_front(mission);
		missions.front().start(state, *this);
		return missions.begin();
	}
	else
	{
		missions.emplace_back(mission);
		return --missions.end();
	}
}

bool Vehicle::setMission(GameState &state, VehicleMission mission)
{
	if (!hasEngine())
	{
		if (owner == state.getPlayer())
		{
			fw().pushEvent(
			    new GameVehicleEvent(GameEventType::VehicleNoEngine, {&state, shared_from_this()}));
		}
		return false;
	}

	bool forceClear = false;
	switch (mission.type)
	{
		case VehicleMission::MissionType::Crash:
			forceClear = true;
			break;
		case VehicleMission::MissionType::Snooze:
		case VehicleMission::MissionType::SelfDestruct:
			break;
		case VehicleMission::MissionType::GotoLocation:
		case VehicleMission::MissionType::GotoBuilding:
		case VehicleMission::MissionType::InvestigateBuilding:
		case VehicleMission::MissionType::FollowVehicle:
		case VehicleMission::MissionType::RecoverVehicle:
		case VehicleMission::MissionType::AttackVehicle:
		case VehicleMission::MissionType::AttackBuilding:
		case VehicleMission::MissionType::RestartNextMission:
		case VehicleMission::MissionType::TakeOff:
		case VehicleMission::MissionType::Land:
		case VehicleMission::MissionType::Patrol:
		case VehicleMission::MissionType::GotoPortal:
		case VehicleMission::MissionType::InfiltrateSubvert:
		case VehicleMission::MissionType::OfferService:
		case VehicleMission::MissionType::Teleport:
		case VehicleMission::MissionType::DepartToSpace:
		case VehicleMission::MissionType::ArriveFromDimensionGate:
			if (crashed || sliding || falling || carriedVehicle)
			{
				return false;
			}
			break;
	}
	clearMissions(state, forceClear);
	auto it = this->addMission(state, mission, true);
	if (it != missions.begin() && missions.size() > 0)
	{
		// A mission couldn't be cleared and the new mission was inserted behind it
		// need to manually start the mission at the front
		missions.front().start(state, *this);
	}
	return true;
}

bool Vehicle::clearMissions(GameState &state, bool forced)
{
	for (auto it = missions.begin(); it != missions.end();)
	{
		// A craft still in a dimension gate isn't on the map yet, so it has to come out before
		// it can do anything else
		if (((*it).type == VehicleMission::MissionType::Land ||
		     (*it).type == VehicleMission::MissionType::TakeOff ||
		     ((*it).type == VehicleMission::MissionType::ArriveFromDimensionGate && !tileObject)) &&
		    !forced)
		{
			it++;
		}
		else
		{
			// if we're removing an InvestigateBuilding mission
			// decrease the investigate count so the other investigating vehicles won't dangle
			if ((*it).type == VehicleMission::MissionType::InvestigateBuilding)
			{
				if (!(*it).isFinished(state, *this))
				{
					(*it).targetBuilding->decreasePendingInvestigatorCount(state);
				}
			}
			it = missions.erase(it);
		}
	}
	return missions.empty();
}

bool Vehicle::popFinishedMissions(GameState &state)
{
	bool popped = false;
	while (missions.size() > 0 && missions.front().isFinished(state, *this))
	{
		if (isDead())
		{
			return false;
		}
		LogInfo("Vehicle {0} mission \"{1}\" finished", name, missions.front().getName());
		missions.pop_front();
		popped = true;
		if (!missions.empty())
		{
			LogInfo("Vehicle {0} mission \"{1}\" starting", name, missions.front().getName());
			missions.front().start(state, *this);
			continue;
		}
		else
		{
			LogInfo("No next vehicle mission, going idle");
			break;
		}
	}
	return popped;
}

bool Vehicle::getNewGoal(GameState &state, int &turboTiles)
{
	bool popped = false;
	bool acquired = false;
	// Pop finished missions if present
	popped = popFinishedMissions(state);
	int debug_deadlock_preventor = 1000;
	do
	{
		debug_deadlock_preventor--;
		// Try to get new destination
		if (!missions.empty())
		{
			acquired = missions.front().getNextDestination(state, *this, goalPosition, goalFacing,
			                                               turboTiles);
		}
		// Pop finished missions if present
		popped = popFinishedMissions(state);
	} while (popped && !acquired && debug_deadlock_preventor > 0);
	if (debug_deadlock_preventor <= 0)
	{
		LogWarning("Vehicle {0} at {1}", name, position);
		for (auto &m : missions)
		{
			LogWarning("Mission {0}", m.getName());
		}
		LogError(
		    "Vehicle {0} deadlocked, please send log to developers. Vehicle will self-destruct "
		    "now...",
		    name);
		die(state);
		return false;
	}
	return acquired;
}

float Vehicle::getSpeed() const
{
	auto et = getEquipmentTypes();
	return this->type->getSpeed(et.begin(), et.end());
}
float Vehicle::getAngularSpeed() const
{
	// FIXME: Proper turning speed
	// This value was hand-made to look proper on annihilators
	constexpr float TURNING_MULT = (float)M_PI / (float)TICK_SCALE / VELOCITY_SCALE_CITY_X / 1.5f;
	// Flying craft move at the original's pace, and turn as much in a tile as they did before
	return getSpeed() * TURNING_MULT * (type->isGround() ? 1.0f : FLYING_PACE);
}

int Vehicle::getMaxConstitution() const
{
	auto et = getEquipmentTypes();
	return this->type->getMaxConstitution(et.begin(), et.end());
}

int Vehicle::getConstitution() const { return this->getHealth() + this->getShield(); }

int Vehicle::getMaxHealth() const
{
	auto et = getEquipmentTypes();
	return this->type->getMaxHealth(et.begin(), et.end());
}

int Vehicle::getHealth() const { return this->health; }

int Vehicle::getMaxShield() const
{
	auto et = getEquipmentTypes();
	return this->type->getMaxShield(et.begin(), et.end());
}

int Vehicle::getShieldRechargeRate() const
{
	int shieldRecharge = 0;

	for (auto &e : this->equipment)
	{
		if (e->type->type != EquipmentSlotType::VehicleGeneral)
			continue;
		shieldRecharge += e->type->shielding > 0 ? 1 : 0;
	}

	return shieldRecharge;
}

bool Vehicle::isCloaked() const
{
	// FIXME: Ensure vehicle cloak implemented correctly
	return cloakTicksAccumulated >= CLOAK_TICKS_REQUIRED_VEHICLE;
}

bool Vehicle::hasCloak() const
{
	for (auto &e : this->equipment)
	{
		if (e->type->type != EquipmentSlotType::VehicleGeneral)
			continue;
		if (e->type->cloaking)
		{
			return true;
		}
	}

	return false;
}

bool Vehicle::canTeleport() const
{
	return teleportTicksAccumulated >= TELEPORT_TICKS_REQUIRED_VEHICLE;
}

bool Vehicle::hasTeleporter() const
{
	// Ground can't use teleporter
	if (type->isGround())
	{
		return false;
	}
	for (auto &e : this->equipment)
	{
		if (e->type->type != EquipmentSlotType::VehicleGeneral)
			continue;
		if (e->type->teleporting)
		{
			return true;
		}
	}

	return false;
}

bool Vehicle::hasDimensionShifter() const
{
	if (type->canEnterDimensionGate)
	{
		return true;
	}
	for (auto &e : this->equipment)
	{
		if (e->type->type != EquipmentSlotType::VehicleGeneral)
			continue;
		if (e->type->dimensionShifting)
		{
			return true;
		}
	}
	return false;
}

StateRef<Building> Vehicle::nextAlienBuilding(GameState &state, StateRef<City> city)
{
	// The original goes through the alien buildings in its .bld order, which the extractor keeps
	// in the number of each building's access topic (RESEARCH_ALIEN_BUILDING_<n>). A building is
	// open once that topic is done (0x4a1e0) and done with once its mission is won, which
	// unlocks the next building's topic.
	static const UString prefix = "RESEARCH_ALIEN_BUILDING_";
	StateRef<Building> best;
	int bestIndex = std::numeric_limits<int>::max();
	for (auto &b : city->buildings)
	{
		if (!b->accessTopic || !b->accessTopic->isComplete() ||
		    b->accessTopic.id.rfind(prefix, 0) != 0)
		{
			continue;
		}
		bool won = !b->researchUnlock.empty();
		for (auto &u : b->researchUnlock)
		{
			won = won && u->isComplete();
		}
		if (won)
		{
			continue;
		}
		int index = std::atoi(b->accessTopic.id.substr(prefix.size()).c_str());
		if (index < bestIndex)
		{
			bestIndex = index;
			best = b;
		}
	}
	(void)state;
	return best;
}

uint64_t Vehicle::ticksToDimensionArrival(uint64_t now)
{
	return TICKS_PER_DAY - now % TICKS_PER_DAY;
}

void Vehicle::releaseChasers(GameState &state)
{
	StateRef<Vehicle> thisRef = {&state, shared_from_this()};
	for (auto &v : state.vehicles)
	{
		auto &o = v.second;
		if (o.get() == this || o->city != city || o->missions.empty())
		{
			continue;
		}
		auto &m = o->missions.front();
		if ((m.type != VehicleMission::MissionType::AttackVehicle &&
		     m.type != VehicleMission::MissionType::FollowVehicle) ||
		    m.targetVehicle != thisRef)
		{
			continue;
		}
		// It stops where it is
		o->clearMissions(state);
		if (o->owner != state.getPlayer() || city.id != "CITYMAP_HUMAN" || o->currentBuilding)
		{
			continue;
		}
		bool aliensLeft = false;
		for (auto &a : state.vehicles)
		{
			if (a.second.get() != this && a.second->owner == state.getAliens() &&
			    a.second->city == city && a.second->tileObject && !a.second->isDead())
			{
				aliensLeft = true;
				break;
			}
		}
		if (!aliensLeft)
		{
			o->setMission(state, VehicleMission::gotoBuilding(state, *o));
		}
	}
}

bool Vehicle::canDamageBuilding(StateRef<Building> target) const
{
	const int averageConstitution = target->getAverageConstitution();

	for (auto &eq : equipment)
	{
		if (eq->type->type == EquipmentSlotType::VehicleWeapon &&
		    (!eq->type->max_ammo || eq->ammo) && eq->type->damage * 1.5 > averageConstitution)
		{
			return true;
		}
	}
	return false;
}

bool Vehicle::isIdle() const { return this->goalWaypoints.empty(); }

std::list<sp<VEquipmentType>> Vehicle::getEquipmentTypes() const
{
	std::list<sp<VEquipmentType>> et;
	for (auto &eq : equipment)
	{
		et.push_back(eq->type);
	}
	return et;
}

int Vehicle::getShield() const { return this->shield; }

int Vehicle::getArmor() const
{
	auto et = getEquipmentTypes();
	return this->type->getArmor(et.begin(), et.end());
}

int Vehicle::getAccuracy() const
{
	auto et = getEquipmentTypes();
	return this->type->getAccuracy(et.begin(), et.end());
}

int Vehicle::getShotSpread(int inaccuracy, float speed, float topSpeed, bool targetCloaked,
                           int accuracy, bool modulesNarrowSpread)
{
	int spread = inaccuracy;
	// Slow or stopped craft aim better, fast ones worse
	if (speed < topSpeed * 3.0f / 5.0f)
	{
		spread = spread * (speed == 0.0f ? 75 : 85) / 100;
	}
	if (speed > topSpeed * 2.0f / 3.0f)
	{
		spread = spread * 115 / 100;
	}
	if (targetCloaked)
	{
		spread *= 7;
	}
	// The original stores 100 - accuracy and scales the spread by (100 - that), so its
	// modules widen the spread and a craft without one never misses (0x5bea5).
	if (modulesNarrowSpread)
	{
		spread = spread * (100 - accuracy) / 100;
	}
	else if (accuracy != 100)
	{
		spread = spread * accuracy / 100;
	}
	return std::max(0, spread);
}

int Vehicle::getShotSpread(const VEquipmentType &weapon, bool targetCloaked) const
{
	// Road vehicles and flying craft move at the original's pace, so their velocity isn't their
	// speed
	float speed = glm::length(velocity);
	if (!type->isGround())
	{
		speed = flyingSpeedOf(velocity);
	}
	else if (!type->eatsScenery)
	{
		speed /= ROAD_VELOCITY_SCALE;
	}
	return getShotSpread(100 - weapon.accuracy, speed, getSpeed(), targetCloaked,
	                     getAccuracy(),
	                     config().getBool("OpenApoc.NewFeature.TargetingModulesNarrowSpread"));
}

// FIXME: Check int/float speed conversions
int Vehicle::getTopSpeed() const
{
	auto et = getEquipmentTypes();
	return this->type->getTopSpeed(et.begin(), et.end());
}

int Vehicle::getAcceleration() const
{
	auto et = getEquipmentTypes();
	return this->type->getAcceleration(et.begin(), et.end());
}

int Vehicle::getWeight() const
{
	auto et = getEquipmentTypes();
	return this->type->getWeight(et.begin(), et.end());
}

int Vehicle::getMaxFuel() const
{
	auto et = getEquipmentTypes();
	return this->type->getMaxFuel(et.begin(), et.end());
}

int Vehicle::getFuel() const
{
	int fuel = 0;
	for (auto eq : equipment)
	{
		if (eq->type->type == EquipmentSlotType::VehicleEngine)
		{
			fuel += eq->ammo;
		}
	}
	return fuel;
}

int Vehicle::getMaxPassengers() const
{
	auto et = getEquipmentTypes();
	return this->type->getMaxPassengers(et.begin(), et.end());
}

int Vehicle::getPassengers() const { return (int)currentAgents.size(); }

int Vehicle::getMaxCargo() const
{
	auto et = getEquipmentTypes();
	return this->type->getMaxCargo(et.begin(), et.end());
}

int Vehicle::getCargo() const
{
	int cargoAmount = 0;
	for (auto &c : cargo)
	{
		if (c.type == Cargo::Type::Bio)
		{
			continue;
		}
		cargoAmount += c.count * c.space / c.divisor;
	}
	return cargoAmount;
}

int Vehicle::getMaxBio() const
{
	auto et = getEquipmentTypes();
	return this->type->getMaxBio(et.begin(), et.end());
}

int Vehicle::getBio() const
{
	int cargoAmount = 0;
	for (auto &c : cargo)
	{
		if (c.type != Cargo::Type::Bio)
		{
			continue;
		}
		cargoAmount += c.count * c.space;
	}
	return cargoAmount;
}

bool Vehicle::canAddEquipment(Vec2<int> pos, StateRef<VEquipmentType> type) const
{
	Vec2<int> slotOrigin;
	bool slotFound = false;
	// Check the slot this occupies hasn't already got something there
	for (auto &slot : this->type->equipment_layout_slots)
	{
		if (slot.bounds.within(pos))
		{
			slotOrigin = slot.bounds.p0;
			slotFound = true;
			break;
		}
	}
	// If this was not within a slot fail
	if (!slotFound)
	{
		return false;
	}
	// Check that the equipment doesn't overlap with any other and doesn't
	// go outside a slot of the correct type
	Rect<int> bounds{pos, pos + type->equipscreen_size};
	for (auto &otherEquipment : this->equipment)
	{
		// Something is already in that slot, fail
		if (otherEquipment->equippedPosition == slotOrigin)
		{
			return false;
		}
		Rect<int> otherBounds{otherEquipment->equippedPosition,
		                      otherEquipment->equippedPosition +
		                          otherEquipment->type->equipscreen_size};
		if (otherBounds.intersects(bounds))
		{
			return false;
		}
	}

	// Check that this doesn't go outside a slot of the correct type
	for (int y = 0; y < type->equipscreen_size.y; y++)
	{
		for (int x = 0; x < type->equipscreen_size.x; x++)
		{
			Vec2<int> slotPos = {x, y};
			slotPos += pos;
			bool validSlot = false;
			for (auto &slot : this->type->equipment_layout_slots)
			{
				if (slot.bounds.within(slotPos) && slot.type == type->type)
				{
					validSlot = true;
					break;
				}
			}
			if (!validSlot)
			{
				return false;
			}
		}
	}
	return true;
}

sp<VEquipment> Vehicle::addEquipment(GameState &state, Vec2<int> pos,
                                     StateRef<VEquipmentType> equipmentType)
{
	// We can't check this here, as some of the non-buyable vehicles have insane initial equipment
	// layouts
	// if (!this->canAddEquipment(pos, type))
	//{
	//	LogError("Trying to add \"{0}\" at {{{1},{2}}} on vehicle \"{3}\" failed", type.id, pos.x,
	//	         pos.y, this->name);
	//}
	Vec2<int> slotOrigin;
	bool slotFound = false;
	// Check the slot this occupies hasn't already got something there
	for (auto &slot : this->type->equipment_layout_slots)
	{
		if (slot.bounds.within(pos))
		{
			slotOrigin = slot.bounds.p0;
			slotFound = true;
			break;
		}
	}
	// If this was not within a slow fail
	if (!slotFound)
	{
		LogError("Equipping \"{0}\" on \"{1}\" at {2} failed: No valid slot", equipmentType->name,
		         this->name, pos);
		return nullptr;
	}

	switch (equipmentType->type)
	{
		case EquipmentSlotType::VehicleEngine:
		{
			auto thisRef = StateRef<Vehicle>(&state, shared_from_this());
			auto engine = mksp<VEquipment>();
			engine->type = equipmentType;
			this->equipment.emplace_back(engine);
			engine->owner = thisRef;
			engine->equippedPosition = slotOrigin;
			LogInfo("Equipped \"{0}\" with engine \"{1}\"", this->name, equipmentType->name);
			return engine;
		}
		case EquipmentSlotType::VehicleWeapon:
		{
			auto thisRef = StateRef<Vehicle>(&state, shared_from_this());
			auto weapon = mksp<VEquipment>();
			weapon->type = equipmentType;
			weapon->owner = thisRef;
			this->equipment.emplace_back(weapon);
			weapon->equippedPosition = slotOrigin;
			LogInfo("Equipped \"{0}\" with weapon \"{1}\"", this->name, equipmentType->name);
			return weapon;
		}
		case EquipmentSlotType::VehicleGeneral:
		{
			auto equipment = mksp<VEquipment>();
			equipment->type = equipmentType;
			LogInfo("Equipped \"{0}\" with general equipment \"{1}\"", this->name,
			        equipmentType->name);
			equipment->equippedPosition = slotOrigin;
			this->equipment.emplace_back(equipment);
			return equipment;
		}
		default:
			LogError("Equipment \"{0}\" for \"{1}\" at pos ({2},{3}} has invalid type",
			         equipmentType->name, this->name, pos.x, pos.y);
			return nullptr;
	}
}

sp<VEquipment> Vehicle::addEquipment(GameState &state, StateRef<VEquipmentType> equipmentType)
{
	Vec2<int> pos;
	bool slotFound = false;
	for (auto &slot : type->equipment_layout_slots)
	{
		if (canAddEquipment(slot.bounds.p0, equipmentType))
		{
			pos = slot.bounds.p0;
			slotFound = true;
			break;
		}
	}
	if (!slotFound)
	{
		return nullptr;
	}

	return addEquipment(state, pos, equipmentType);
}

void Vehicle::removeEquipment(sp<VEquipment> object)
{
	this->equipment.remove(object);
	// TODO: Any other variable values here?
	// Clamp shield
	if (this->shield > this->getMaxShield())
	{
		this->shield = this->getMaxShield();
	}
}

Vec3<int> Vehicle::getPreferredPosition(Vec3<int> position) const
{
	if (!type->isGround())
	{
		position.z = (int)altitude;
	}
	return position;
}

Vec3<int> Vehicle::getPreferredPosition(int x, int y, int z) const
{
	return {x, y, type->isGround() ? z : (int)altitude};
}

Vec3<int> Vehicle::getChaseGoal(GameState &state, Vec3<int> targetTile, bool targetIsGround) const
{
	// UFO2P.EXE 0x59287: the target's column, or up to 2 tiles off when it is over it already
	const Vec3<int> tile = tileObject->getOwningTile()->position;
	const auto &map = *city->map;
	Vec3<int> goal = targetTile;
	if (tile.x == targetTile.x && tile.y == targetTile.y)
	{
		// The original may pick the spot it is on, and picks again the next update
		for (int i = 0; i < 10 && goal.x == tile.x && goal.y == tile.y; i++)
		{
			goal.x = clamp(targetTile.x + randBoundsInclusive(state.rng, -2, 2), 0, map.size.x - 1);
			goal.y = clamp(targetTile.y + randBoundsInclusive(state.rng, -2, 2), 0, map.size.y - 1);
		}
	}
	// One level over a ground vehicle
	if (targetIsGround)
	{
		goal.z = clamp(targetTile.z + 1, 1, map.size.z - 1);
		return goal;
	}
	// Otherwise at the craft's own level, not the target's, or the nearest one where it has room,
	// looking down first (0x3c370)
	const Vec3<int> size = type->size.at(type->getVoxelMapFacing(facing));
	auto clear = [&](int z)
	{
		if (z < 1 || z >= map.size.z)
		{
			return false;
		}
		const Vec3<int> corner = {goal.x - size.x / 2, goal.y - size.y / 2, z};
		for (int x = corner.x; x < corner.x + size.x; x++)
		{
			for (int y = corner.y; y < corner.y + size.y; y++)
			{
				for (int level = z; level < z + size.z; level++)
				{
					if (!map.tileIsValid(x, y, level))
					{
						continue;
					}
					for (auto &o : map.getTile(x, y, level)->ownedObjects)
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
	};
	goal.z = std::min((int)altitude, map.size.z - 1);
	for (int i = 0; i < 10; i++)
	{
		for (int z : {(int)altitude - i, (int)altitude + i})
		{
			if (clear(z))
			{
				goal.z = z;
				return goal;
			}
		}
	}
	return goal;
}

void Vehicle::equipDefaultEquipment(GameState &state)
{
	equipment.clear();
	loot.clear();
	LogInfo("Equipping \"{0}\" with default equipment", this->type->name);
	auto alien = owner == state.getAliens();
	for (auto &pair : this->type->initial_equipment_list)
	{
		auto &pos = pair.first;
		auto &etype = pair.second;

		if (alien && state.totalScore.craftShotDownUFO < etype->scoreRequirement)
		{
			continue;
		}
		loot.push_back(etype);
		auto eq = this->addEquipment(state, pos, etype);
		eq->ammo = eq->type->max_ammo;
	}
	shield = getMaxShield();
	health = getMaxHealth();
}

void Vehicle::nextFrame(int ticks)
{
	animationDelay += ticks;
	if (animationDelay > 10)
	{
		animationDelay = 0;
		animationFrame++;
		if (animationFrame == type->animation_sprites.end())
		{
			animationFrame = type->animation_sprites.begin();
		}
	}
}

bool Vehicle::moduleInUse(sp<VEquipment> &e)
{
	if (e->type->passengers &&
	    this->getPassengers() > (this->getMaxPassengers() - e->type->passengers))
	{
		return true;
	}
	if (e->type->cargo_space && this->getCargo() > 0)
	{
		return true;
	}

	return false;
}

template <> sp<Vehicle> StateObject<Vehicle>::get(const GameState &state, const UString &id)
{
	auto it = state.vehicles.find(id);
	if (it == state.vehicles.end())
	{
		LogError("No vehicle matching ID \"{0}\"", id);
		return nullptr;
	}
	return it->second;
}

sp<Equipment> Vehicle::getEquipmentAt(const Vec2<int> &position) const
{
	Vec2<int> slotPosition = {0, 0};
	for (auto &slot : this->type->equipment_layout_slots)
	{
		if (slot.bounds.within(position))
		{
			slotPosition = slot.bounds.p0;
		}
	}
	for (auto &eq : this->equipment)
	{
		Rect<int> eqBounds{eq->equippedPosition, eq->equippedPosition + eq->type->equipscreen_size};
		if (eqBounds.within(slotPosition))
		{
			return eq;
		}
	}
	return nullptr;
}

const std::list<EquipmentLayoutSlot> &Vehicle::getSlots() const
{
	return this->type->equipment_layout_slots;
}

std::list<std::pair<Vec2<int>, sp<Equipment>>> Vehicle::getEquipment() const
{
	std::list<std::pair<Vec2<int>, sp<Equipment>>> equipmentList;

	for (auto &equipmentObject : this->equipment)
	{
		equipmentList.emplace_back(
		    std::make_pair(equipmentObject->equippedPosition, equipmentObject));
	}

	return equipmentList;
}

const UString Vehicle::getFormattedVehicleNameForEventMessage(GameState &state) const
{
	if (config().getBool("OpenApoc.NewFeature.ShowNonXCOMVehiclesPrefix") &&
	    owner != state.getPlayer())
		return format("* {0}", name);

	return name;
}

const bool Vehicle::cargoContainsAlienLoot() const
{
	for (const auto &cargoItem : cargo)
	{
		if (cargoItem.type == Cargo::Type::Bio)
		{
			return true;
		}
	}

	return false;
}

bool Vehicle::cargoDeliverableAtCurrentBuilding(const Cargo &c) const
{
	return currentBuilding &&
	       (c.destination == currentBuilding ||
	        (!c.originalOwner && currentBuilding->base && currentBuilding->owner == owner));
}

Cargo::Cargo(GameState &state, StateRef<AEquipmentType> equipment, int count, int price,
             StateRef<Organisation> originalOwner, StateRef<Building> destination)
    : Cargo(state, equipment->bioStorage ? Type::Bio : Type::Agent, equipment.id, count,
            equipment->type == AEquipmentType::Type::Ammo ? equipment->max_ammo : 1,
            equipment->store_space, price, originalOwner, destination)
{
}

Cargo::Cargo(GameState &state, StateRef<VEquipmentType> equipment, int count, int price,
             StateRef<Organisation> originalOwner, StateRef<Building> destination)
    : Cargo(state, Type::VehicleEquipment, equipment.id, count, 1, equipment->store_space, price,
            originalOwner, destination)
{
}

Cargo::Cargo(GameState &state, StateRef<VAmmoType> equipment, int count, int price,
             StateRef<Organisation> originalOwner, StateRef<Building> destination)
    : Cargo(state, Type::VehicleAmmo, equipment.id, count, 1, equipment->store_space, price,
            originalOwner, destination)
{
}

Cargo::Cargo(GameState &state, Type type, UString id, int count, int divisor, int space, int cost,
             StateRef<Organisation> originalOwner, StateRef<Building> destination)
    : type(type), id(id), count(count), divisor(divisor), space(space), cost(cost),
      originalOwner(originalOwner), destination(destination)
{
	suppressEvents = count == 0;
	expirationDate = state.gameTime.getTicks() + TICKS_CARGO_TTL;
}

bool Cargo::checkExpiryDate(GameState &state, StateRef<Building> currentBuilding)
{
	if (expirationDate == 0)
	{
		return false;
	}
	if (expirationDate < state.gameTime.getTicks())
	{
		refund(state, currentBuilding);
		return false;
	}
	if (warned)
	{
		return false;
	}
	if (expirationDate - state.gameTime.getTicks() < TICKS_CARGO_WARNING)
	{
		warned = true;
		return true;
	}
	return false;
}

void Cargo::refund(GameState &state, StateRef<Building> currentBuilding)
{
	if (cost > 0)
	{
		destination->owner->balance += cost * count / divisor;
		if (!originalOwner)
		{
			LogError("Bought cargo from nobody!? WTF?");
			return;
		}
		originalOwner->balance -= cost * count / divisor;
		if (destination->owner == state.getPlayer())
		{
			fw().pushEvent(
			    new GameBaseEvent(GameEventType::CargoExpired, destination->base, originalOwner));
		}
		switch (type)
		{
			case Type::Bio:
				if (state.economy.find(id) != state.economy.end())
				{
					LogError("Economy found for bio item!? {0}", id);
				}
				break;
			case Type::Agent:
			case Type::VehicleAmmo:
			case Type::VehicleEquipment:
				if (state.economy.find(id) != state.economy.end())
				{
					auto &economy = state.economy[id];
					economy.currentStock += count / divisor;
				}
				break;
		}
	}
	else if (currentBuilding && originalOwner == destination->owner)
	{
		destination = currentBuilding;
		if (destination->base && destination->owner == state.getPlayer())
		{
			fw().pushEvent(
			    new GameBaseEvent(GameEventType::CargoExpired, destination->base, originalOwner));
		}
		arrive(state);
	}
	// If no currentBuilding means cargo expired since base destroyed
	else if (currentBuilding)
	{
		if (destination->base && destination->owner == state.getPlayer())
		{
			fw().pushEvent(new GameBaseEvent(GameEventType::CargoExpired, destination->base));
		}
	}
	clear();
}

void Cargo::arrive(GameState &state)
{
	bool cargoArrived;
	bool bioArrived;
	bool recoveryArrived;
	bool transferArrived;
	std::set<StateRef<Organisation>> suppliers;
	arrive(state, cargoArrived, bioArrived, recoveryArrived, transferArrived, suppliers);
}

void Cargo::arrive(GameState &state, bool &cargoArrived, bool &bioArrived, bool &recoveryArrived,
                   bool &transferArrived, std::set<StateRef<Organisation>> &suppliers)
{
	if (destination->base)
	{
		switch (type)
		{
			case Type::Bio:
				destination->base->inventoryBioEquipment[id] += count;
				break;
			case Type::Agent:
				destination->base->inventoryAgentEquipment[id] += count;
				break;
			case Type::VehicleAmmo:
				destination->base->inventoryVehicleAmmo[id] += count;
				break;
			case Type::VehicleEquipment:
				destination->base->inventoryVehicleEquipment[id] += count;
				break;
		}
		// Transfer
		if (originalOwner == state.getPlayer())
		{
			if (type == Type::Bio)
			{
				bioArrived = true;
			}
			else
			{
				transferArrived = true;
			}
		}
		// Loot
		else if (!originalOwner)
		{
			recoveryArrived = true;
		}
		// Purchase
		else
		{
			cargoArrived = true;
			suppliers.insert(originalOwner);
		}
	}
	destination.clear();
	count = 0;
}

void Cargo::seize(GameState &state, StateRef<Organisation> org [[maybe_unused]])
{
	switch (type)
	{
		case Type::Bio:
			if (state.economy.find(id) != state.economy.end())
			{
				LogError("Economy found for bio item!? {0}", id);
			}
			break;
		case Type::Agent:
		case Type::VehicleAmmo:
		case Type::VehicleEquipment:
			if (state.economy.find(id) != state.economy.end())
			{
				auto &economy = state.economy[id];
				if (cost == 0)
				{
					cost = economy.currentPrice;
				}
				economy.currentStock += count / divisor;
			}
			break;
	}
	int worth = cost * count / divisor;
	// FIXME: Adjust relationship accordingly to seized cargo's worth
	LogWarning("Adjust relationship accordingly to worth: {0}", worth);
	if (destination->owner == state.getPlayer())
	{
		fw().pushEvent(
		    new GameBaseEvent(GameEventType::CargoSeized, destination->base, originalOwner));
	}
	clear();
}

void Cargo::clear() { count = 0; }

}; // namespace OpenApoc
