// Checks #1088 in the city: a craft with a Laser or Plasma Defence Array shoots at a hostile
// missile coming at it. Needs the fully extracted game data, so it is run by hand:
//   ./build/bin/test_point_defence <common> <gamestate> \
//       --Framework.CD=data/cd.iso --Framework.Data=data
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/vehicle.h"
#include "game/state/city/vequipment.h"
#include "game/state/gamestate.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/rules/city/vequipmenttype.h"
#include "game/state/shared/organisation.h"
#include "game/state/shared/projectile.h"
#include <cstdio>
#include <glm/geometric.hpp>
#include <glm/gtx/vector_angle.hpp>
#include <iostream>

using namespace OpenApoc;

namespace
{
int failures = 0;
void check(bool ok, const char *what)
{
	printf("  %s: %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok)
	{
		failures++;
	}
}

sp<GameState> loadState()
{
	auto state = mksp<GameState>();
	if (!state->loadGame(config().getString("common")) ||
	    !state->loadGame(config().getString("gamestate")))
	{
		return nullptr;
	}
	state->rng.seed(424242ULL);
	state->startGame();
	state->initState();
	state->fillPlayerStartingProperty();
	state->fillOrgStartingProperty();
	return state;
}

// Strips a vehicle's weapons and gives it just one
sp<VEquipment> armWith(GameState &state, sp<Vehicle> v, const UString &weapon)
{
	std::list<sp<VEquipment>> weapons;
	for (auto &e : v->equipment)
	{
		if (e->type->type == EquipmentSlotType::VehicleWeapon)
		{
			weapons.push_back(e);
		}
	}
	for (auto &e : weapons)
	{
		v->removeEquipment(e);
	}
	auto eq = v->addEquipment(state, StateRef<VEquipmentType>{&state, weapon});
	if (eq)
	{
		eq->ammo = eq->type->max_ammo;
	}
	return eq;
}

void runCase(const UString &defence, const UString &otherWeapon = "")
{
	std::cout << "Case: " << defence << (otherWeapon.empty() ? "" : " and ") << otherWeapon
	          << " against a missile\n";
	auto state = loadState();
	if (!state)
	{
		check(false, "loaded the game");
		return;
	}
	auto &city = state->current_city;
	auto hawk = city->placeVehicle(*state, {state.get(), "VEHICLETYPE_HAWK_AIR_WARRIOR"},
	                               state->getPlayer(), Vec3<float>{60.5f, 60.5f, 9.5f});
	auto ufo = city->placeVehicle(*state, {state.get(), "VEHICLETYPE_ALIEN_FAST_ATTACK_SHIP"},
	                              state->getAliens(), Vec3<float>{60.5f, 72.5f, 9.5f});
	auto pd = armWith(*state, hawk, defence);
	auto launcher = armWith(*state, ufo, "VEQUIPMENTTYPE_JUSTICE_MISSILE_LAUNCHER");
	if (!pd || !launcher)
	{
		check(false, "the craft are armed");
		return;
	}
	// A second, ordinary weapon fitted after the defence array
	if (!otherWeapon.empty())
	{
		auto other = hawk->addEquipment(*state, StateRef<VEquipmentType>{state.get(), otherWeapon});
		if (!other)
		{
			check(false, "the second weapon fits");
			return;
		}
		other->ammo = other->type->max_ammo;
	}
	printf("    defence range %.0f, can fire %d; relation %d\n", (float)pd->getRange(),
	       (int)pd->canFire(), (int)state->getPlayer()->isRelatedTo(state->getAliens()));

	StateRef<Vehicle> hawkRef{state.get(), hawk};
	const int healthBefore = hawk->getHealth();
	launcher->fire(*state, hawk->position, hawkRef);
	sp<Projectile> missile;
	for (auto &p : city->projectiles)
	{
		missile = p;
	}
	if (!missile)
	{
		check(false, "the alien craft fires a missile");
		return;
	}
	printf("    missile has a LOF voxel map: %d\n", (int)(missile->voxelMapLof != nullptr));

	// Only the one missile: the UFO's launcher is emptied
	launcher->ammo = 0;
	bool shotAt = false;
	float closest = 1e9f;
	for (int i = 0; i < 4 * 60 && !shotAt; i++)
	{
		state->update(TICKS_PER_SECOND / 60);
		for (auto &p : city->projectiles)
		{
			if (p->firerVehicle == hawkRef)
			{
				shotAt = true;
			}
		}
		if (city->projectiles.find(missile) != city->projectiles.end())
		{
			closest = std::min(closest, glm::length(missile->position - hawk->position));
		}
	}
	printf("    missile came within %.2f tiles\n", closest);
	check(shotAt, "the defence array fires at the missile");

	// Carry on until the missile is gone: shot down, it never reaches the Hawk
	for (int i = 0; i < 6 * 60 && city->projectiles.find(missile) != city->projectiles.end(); i++)
	{
		state->update(TICKS_PER_SECOND / 60);
	}
	printf("    missile gone: %d, Hawk health %d -> %d\n",
	       (int)(city->projectiles.find(missile) == city->projectiles.end()), healthBefore,
	       hawk->getHealth());
	check(hawk->getHealth() == healthBefore, "the missile doesn't hit the Hawk");
}

// As in the original (UFO2P.EXE 0x59530): a missile aimed at a craft that isn't ours or an
// ally's is left alone, even when an enemy fired it
void runNotOursCase()
{
	std::cout << "Case: a missile aimed at someone else's craft\n";
	auto state = loadState();
	if (!state)
	{
		check(false, "loaded the game");
		return;
	}
	StateRef<Organisation> other;
	for (auto &o : state->organisations)
	{
		StateRef<Organisation> org{state.get(), o.first};
		if (org != state->getPlayer() && org != state->getAliens() &&
		    org->isRelatedTo(state->getPlayer()) != Organisation::Relation::Allied)
		{
			other = org;
			break;
		}
	}
	if (!other)
	{
		check(false, "an organisation that isn't allied with X-COM");
		return;
	}
	auto &city = state->current_city;
	auto hawk = city->placeVehicle(*state, {state.get(), "VEHICLETYPE_HAWK_AIR_WARRIOR"},
	                               state->getPlayer(), Vec3<float>{60.5f, 60.5f, 9.5f});
	auto theirs = city->placeVehicle(*state, {state.get(), "VEHICLETYPE_HAWK_AIR_WARRIOR"}, other,
	                                 Vec3<float>{61.5f, 60.5f, 9.5f});
	auto ufo = city->placeVehicle(*state, {state.get(), "VEHICLETYPE_ALIEN_FAST_ATTACK_SHIP"},
	                              state->getAliens(), Vec3<float>{61.5f, 72.5f, 9.5f});
	armWith(*state, hawk, "VEQUIPMENTTYPE_LASER_DEFENSE_ARRAY");
	// Their craft is unarmed, so nothing else shoots the missile down
	std::list<sp<VEquipment>> theirWeapons;
	for (auto &e : theirs->equipment)
	{
		if (e->type->type == EquipmentSlotType::VehicleWeapon)
		{
			theirWeapons.push_back(e);
		}
	}
	for (auto &e : theirWeapons)
	{
		theirs->removeEquipment(e);
	}
	auto launcher = armWith(*state, ufo, "VEQUIPMENTTYPE_JUSTICE_MISSILE_LAUNCHER");
	StateRef<Vehicle> hawkRef{state.get(), hawk}, theirRef{state.get(), theirs};
	launcher->fire(*state, theirs->position, theirRef);
	launcher->ammo = 0;
	bool shotAt = false;
	for (int i = 0; i < 6 * 60 && !city->projectiles.empty(); i++)
	{
		state->update(TICKS_PER_SECOND / 60);
		for (auto &p : city->projectiles)
		{
			shotAt = shotAt || p->firerVehicle == hawkRef;
		}
	}
	printf("    %s is %d to X-COM\n", other.id.c_str(),
	       (int)other->isRelatedTo(state->getPlayer()));
	check(!shotAt, "the defence array leaves a missile aimed at someone else alone");
}

// As in the original (UFO2P.EXE 0x59cc0): a defence array never fires at craft
void runNoCraftCase()
{
	std::cout << "Case: a defence array next to an enemy craft\n";
	auto state = loadState();
	if (!state)
	{
		check(false, "loaded the game");
		return;
	}
	auto &city = state->current_city;
	auto hawk = city->placeVehicle(*state, {state.get(), "VEHICLETYPE_HAWK_AIR_WARRIOR"},
	                               state->getPlayer(), Vec3<float>{60.5f, 60.5f, 9.5f});
	auto ufo = city->placeVehicle(*state, {state.get(), "VEHICLETYPE_ALIEN_FAST_ATTACK_SHIP"},
	                              state->getAliens(), Vec3<float>{60.5f, 62.5f, 9.5f});
	armWith(*state, hawk, "VEQUIPMENTTYPE_LASER_DEFENSE_ARRAY");
	auto launcher = armWith(*state, ufo, "VEQUIPMENTTYPE_JUSTICE_MISSILE_LAUNCHER");
	launcher->ammo = 0;
	StateRef<Vehicle> hawkRef{state.get(), hawk};
	bool fired = false;
	for (int i = 0; i < 5 * 60 && !fired; i++)
	{
		state->update(TICKS_PER_SECOND / 60);
		for (auto &p : city->projectiles)
		{
			fired = fired || p->firerVehicle == hawkRef;
		}
	}
	check(!fired, "the defence array doesn't fire at a hostile craft 2 tiles away");
}
// As in the original (UFO2P.EXE 0x5a5a0): a craft told to attack a building fires at parts of it
void runBuildingCase()
{
	std::cout << "Case: a Hawk attacking a building\n";
	auto state = loadState();
	if (!state)
	{
		check(false, "loaded the game");
		return;
	}
	auto &city = state->current_city;
	auto hawk = city->placeVehicle(*state, {state.get(), "VEHICLETYPE_HAWK_AIR_WARRIOR"},
	                               state->getPlayer(), Vec3<float>{60.5f, 60.5f, 9.5f});
	armWith(*state, hawk, "VEQUIPMENTTYPE_LANCER_7000_LASER_GUN");
	// A building its weapon can damage (OpenApoc ends the attack otherwise)
	StateRef<Building> target;
	for (auto &b : city->buildings)
	{
		if (b->owner != state->getPlayer() && b->buildingParts.size() > 20 &&
		    b->bounds.size().x >= 3 && b->bounds.size().y >= 3 && hawk->canDamageBuilding(b))
		{
			target = b;
			break;
		}
	}
	if (!target)
	{
		check(false, "a building to attack");
		return;
	}
	auto centre = Vec3<float>{(target->bounds.p0.x + target->bounds.p1.x) / 2.0f,
	                          (target->bounds.p0.y + target->bounds.p1.y) / 2.0f, 9.5f};
	hawk->setPosition(centre);
	hawk->setMission(*state, VehicleMission::attackBuilding(*state, *hawk, target));
	StateRef<Vehicle> hawkRef{state.get(), hawk};
	const auto partsBefore = target->buildingParts.size();
	int shots = 0, onTarget = 0;
	std::set<sp<Projectile>> seen;
	for (int i = 0; i < 20 * 60; i++)
	{
		state->update(TICKS_PER_SECOND / 60);
		for (auto &p : city->projectiles)
		{
			if (p->firerVehicle == hawkRef && seen.insert(p).second)
			{
				shots++;
				auto t = p->targetPosition;
				if (t.x >= target->bounds.p0.x - 1 && t.x <= target->bounds.p1.x + 1 &&
				    t.y >= target->bounds.p0.y - 1 && t.y <= target->bounds.p1.y + 1)
				{
					onTarget++;
				}
			}
		}
	}
	printf("    %s: %d shots, %d aimed at it; parts %d -> %d\n", target.id.c_str(), shots, onTarget,
	       (int)partsBefore, (int)target->buildingParts.size());
	check(shots > 0, "the Hawk fires at the building");
	check(onTarget == shots, "every shot aims at the building");
	check(target->buildingParts.size() < partsBefore, "the building loses parts");
}
} // namespace

// How far ahead of a crossing missile the array's first shot aims, as the angle in degrees
// between the shot and the line to the missile. The missile is aimed at a second X-COM craft
// beside the Hawk.
float crossingLeadAngle()
{
	auto state = loadState();
	if (!state)
	{
		return -1.0f;
	}
	auto &city = state->current_city;
	auto hawk = city->placeVehicle(*state, {state.get(), "VEHICLETYPE_HAWK_AIR_WARRIOR"},
	                               state->getPlayer(), Vec3<float>{60.5f, 60.5f, 9.5f});
	auto other = city->placeVehicle(*state, {state.get(), "VEHICLETYPE_HAWK_AIR_WARRIOR"},
	                                state->getPlayer(), Vec3<float>{64.5f, 60.5f, 9.5f});
	auto ufo = city->placeVehicle(*state, {state.get(), "VEHICLETYPE_ALIEN_FAST_ATTACK_SHIP"},
	                              state->getAliens(), Vec3<float>{56.5f, 64.5f, 9.5f});
	auto pd = armWith(*state, hawk, "VEQUIPMENTTYPE_PLASMA_DEFENSE_ARRAY");
	armWith(*state, other, "VEQUIPMENTTYPE_LANCER_7000_LASER_GUN")->ammo = 0;
	auto launcher = armWith(*state, ufo, "VEQUIPMENTTYPE_JUSTICE_MISSILE_LAUNCHER");
	if (!pd || !launcher)
	{
		return -1.0f;
	}
	StateRef<Vehicle> hawkRef{state.get(), hawk};
	StateRef<Vehicle> otherRef{state.get(), other};
	launcher->fire(*state, other->position, otherRef);
	launcher->ammo = 0;
	sp<Projectile> missile;
	for (auto &p : city->projectiles)
	{
		missile = p;
	}
	if (!missile)
	{
		return -1.0f;
	}
	for (int i = 0; i < 4 * 60; i++)
	{
		const auto missileAt = missile->position;
		state->update(TICKS_PER_SECOND / 60);
		for (auto &p : city->projectiles)
		{
			if (p->firerVehicle == hawkRef)
			{
				auto toMissile = glm::normalize((missileAt - p->position) * VELOCITY_SCALE_CITY);
				auto shot = glm::normalize(p->velocity);
				return glm::degrees(glm::angle(toMissile, shot));
			}
		}
	}
	return -1.0f;
}

void runCrossingCase()
{
	std::cout << "Case: a missile crossing in front of the array\n";
	config().set("OpenApoc.NewFeature.PointDefenceFullLead", true);
	const float full = crossingLeadAngle();
	config().set("OpenApoc.NewFeature.PointDefenceFullLead", false);
	const float half = crossingLeadAngle();
	config().set("OpenApoc.NewFeature.PointDefenceFullLead", true);
	printf("    the shot leads by %.1f degrees with the full lead, %.1f with the original's\n",
	       full, half);
	check(full > 0.0f && half > 0.0f, "the array fires at the crossing missile both ways");
	check(half < full * 0.75f, "the original's lead aims nearer the missile");
}

int main(int argc, char **argv)
{
	config().addPositionalArgument("common", "Common gamestate to load");
	config().addPositionalArgument("gamestate", "Gamestate to load");
	if (config().parseOptions(argc, argv))
	{
		return EXIT_FAILURE;
	}
	Framework fw("OpenApoc", false);
	config().set("OpenApoc.NewFeature.SeedRng", false);

	runCase("VEQUIPMENTTYPE_LASER_DEFENSE_ARRAY");
	runCase("VEQUIPMENTTYPE_PLASMA_DEFENSE_ARRAY");
	runCase("VEQUIPMENTTYPE_LASER_DEFENSE_ARRAY", "VEQUIPMENTTYPE_LANCER_7000_LASER_GUN");
	// The original's half lead (UFO2P.EXE 0x5b543)
	config().set("OpenApoc.NewFeature.PointDefenceFullLead", false);
	runCase("VEQUIPMENTTYPE_LASER_DEFENSE_ARRAY");
	runCase("VEQUIPMENTTYPE_PLASMA_DEFENSE_ARRAY");
	config().set("OpenApoc.NewFeature.PointDefenceFullLead", true);
	runCrossingCase();
	runNotOursCase();
	runNoCraftCase();
	runBuildingCase();

	printf(failures == 0 ? "ALL CHECKS PASSED\n" : "SOME CHECKS FAILED\n");
	return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
