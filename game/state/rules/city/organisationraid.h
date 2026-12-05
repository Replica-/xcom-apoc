#pragma once

#include "game/state/stateobject.h"
#include <map>

namespace OpenApoc
{
class VehicleType;

class OrganisationRaid
{
  public:
	enum class Type
	{
		None = 0,
		Attack = 1,
		Raid = 2,
		Storm = 3,
		UnauthorizedVehicle = 4,
		Treaty = 5,
		// The original's mission 8 (UFO2P.EXE 0x930cd): the target turns against the attacker's
		// worst enemy
		Incite = 6
	};

	// The original allows 10 pending missions in the city (UFO2P.EXE 0x92340)
	static constexpr int MAX_PENDING_MISSIONS = 10;

	int nextRaidTimer = 0;

	// An illegal flyer mission sends at most 2 craft (UFO2P.EXE 0x92ef5)
	int max_attack_vehicles = 2;
	// Armed flyers, in the original's vehicle table order
	std::vector<StateRef<VehicleType>> attack_vehicle_types;
	// Not used: the original's tables are in Organisation::setRaidMissions
	std::map<Type, float> neutral_low_manpower;
	std::map<Type, float> neutral_normal;
	std::map<Type, float> neutral_high_manpower;

	std::map<Type, float> military_low_manpower;
	std::map<Type, float> military_normal;
	std::map<Type, float> military_high_manpower;
};

}; // namespace OpenApoc
