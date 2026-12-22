// Standalone harness for stuck city vehicles and people (not a ctest).
// Loads a save, checks the road segment map, runs the city for a while and lists every vehicle
// and agent outside a building that has an order but hasn't moved.
//
//   test_stuck_vehicles <save> [periods of 10 minutes] [sendHome]
//
// With sendHome = 1, every X-COM craft outside a building is first ordered home.
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/city/agentmission.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/scenery.h"
#include "game/state/rules/city/scenerytiletype.h"
#include "game/state/city/vehicle.h"
#include "game/state/city/vehiclemission.h"
#include "game/state/gamestate.h"
#include "game/state/gametime.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include "game/state/tilemap/tilemap.h"
#include "game/state/tilemap/tileobject_scenery.h"
#include "game/state/tilemap/tileobject_vehicle.h"
#include "library/strings.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <glm/glm.hpp>
#include <map>

using namespace OpenApoc;

namespace
{

int checkRoadSegments(City &city)
{
	int bad = 0;
	for (size_t i = 0; i < city.roadSegments.size(); i++)
	{
		auto &seg = city.roadSegments[i];
		if (seg.tilePosition.empty())
		{
			continue;
		}
		if (seg.tilePosition.size() > 1 && seg.connections.size() != 2)
		{
			bad++;
			if (bad <= 20)
			{
				printf("  road segment %d: %d tiles from {%d,%d,%d} to {%d,%d,%d}, %d connections\n",
				       (int)i, (int)seg.tilePosition.size(), seg.tilePosition.front().x,
				       seg.tilePosition.front().y, seg.tilePosition.front().z,
				       seg.tilePosition.back().x, seg.tilePosition.back().y,
				       seg.tilePosition.back().z, (int)seg.connections.size());
			}
		}
		for (auto c : seg.connections)
		{
			if (c < 0 || c >= (int)city.roadSegments.size())
			{
				bad++;
				printf("  road segment %d: connection %d out of range\n", (int)i, c);
			}
		}
	}
	return bad;
}

UString vehicleMissionName(Vehicle &v)
{
	return v.missions.empty() ? UString("none") : v.missions.front().getName();
}

UString agentMissionName(Agent &a)
{
	return a.missions.empty() ? UString("none") : a.missions.front().getName();
}

bool vehicleOutside(const Vehicle &v)
{
	return !v.currentBuilding && !v.carriedByVehicle && !v.isDead() && v.tileObject;
}

bool agentOutside(const Agent &a)
{
	return !a.currentBuilding && !a.currentVehicle && a.city && !a.isDead();
}

} // namespace

int main(int argc, char **argv)
{
	config().addPositionalArgument("save", "Save to load");
	config().addPositionalArgument("hours", "Periods of 10 minutes to run");
	config().addPositionalArgument("sendHome", "1 to order X-COM craft home first");
	config().addPositionalArgument("trace", "Name of a vehicle whose orders to print for 5 seconds");
	if (config().parseOptions(argc, argv))
	{
		return EXIT_FAILURE;
	}
	auto traceName = config().getString("trace");
	auto savePath = config().getString("save");
	int hours = config().getString("hours").empty()
	                ? 2
	                : Strings::toInteger(config().getString("hours"));
	bool sendHome = config().getString("sendHome") == "1";

	setvbuf(stdout, nullptr, _IONBF, 0);
	Framework fw("OpenApoc", false);
	auto state = mksp<GameState>();
	if (savePath == "new")
	{
		// A new game from the mod's data, for when no save reproduces a problem. The seed is the
		// last positional-free setting: OPENAPOC_SEED in the environment, or 424242
		auto common = config().getString("Framework.Data") + "/mods/base/data/submods/"
		                                                     "org.openapoc.base/difficulty0";
		auto gamestate = config().getString("Framework.Data") + "/mods/base/base_gamestate";
		if (!state->loadGame(common) || !state->loadGame(gamestate))
		{
			printf("Failed to start a new game from %s\n", gamestate.c_str());
			return EXIT_FAILURE;
		}
		state->startGame();
		// After startGame, which seeds from the clock when the SeedRng feature is on
		const char *seed = std::getenv("OPENAPOC_SEED");
		state->rng.seed(seed ? std::strtoull(seed, nullptr, 10) : 424242ULL);
	}
	else if (!state->loadGame(savePath))
	{
		printf("Failed to load %s\n", savePath.c_str());
		return EXIT_FAILURE;
	}
	state->initState();
	if (savePath == "new")
	{
		// Sets the current city and gives the player a base with its craft
		state->fillPlayerStartingProperty();
	}

	int failures = 0;
	for (auto &c : state->cities)
	{
		int bad = checkRoadSegments(*c.second);
		printf("%s: %d road segments, %d bad\n", c.first.c_str(),
		       (int)c.second->roadSegments.size(), bad);
		failures += bad;
		// Build the map again from this city's roads, as a new game does, then put it back
		auto savedSegments = c.second->roadSegments;
		auto savedTileMap = c.second->tileToRoadSegmentMap;
		c.second->fillRoadSegmentMap(*state);
		int rebuiltBad = checkRoadSegments(*c.second);
		printf("%s rebuilt: %d road segments, %d bad\n", c.first.c_str(),
		       (int)c.second->roadSegments.size(), rebuiltBad);
		failures += rebuiltBad;
		c.second->roadSegments = savedSegments;
		c.second->tileToRoadSegmentMap = savedTileMap;
		fflush(stdout);
	}

	if (traceName == "offsets")
	{
		// How far each road car is drawn from where it logically is (the middle of the road).
		// On a straight road that is the lane, 4.5/32 of a tile; only curves take it further.
		int samples = 0, far = 0;
		std::map<int, int> histogram;
		for (unsigned t = 0; t < TICKS_PER_SECOND * 30; t++)
		{
			state->update(1);
			if (t % 4)
			{
				continue;
			}
			for (auto &v : state->vehicles)
			{
				auto &veh = *v.second;
				if (veh.city != state->current_city || !veh.tileObject || veh.currentBuilding ||
				    veh.type->type != VehicleType::Type::Road)
				{
					continue;
				}
				auto drawn = veh.tileObject->getPosition();
				float d = glm::length(Vec2<float>{drawn.x - veh.position.x, drawn.y - veh.position.y});
				samples++;
				histogram[(int)(d * 20)]++;
				if (d > 0.3f && far++ < 40)
				{
					auto tile = state->current_city->map->getTile(veh.position);
					auto s = tile->presentScenery;
					printf("far %.2f: %s at {%.2f,%.2f,%.2f} drawn {%.2f,%.2f} goal {%.2f,%.2f} "
					       "facing %.2f road facing %.2f entry %d road tile {%d,%d,%d} %s\n",
					       d, veh.name.c_str(), veh.position.x, veh.position.y, veh.position.z,
					       drawn.x, drawn.y, veh.goalPosition.x, veh.goalPosition.y, veh.facing,
					       veh.roadFacing, veh.roadEntrySide, veh.roadTile.x, veh.roadTile.y,
					       veh.roadTile.z, s ? s->type.id.c_str() : "no scenery");
				}
			}
		}
		printf("%d samples, %d further than 0.3 of a tile\n", samples, far);
		for (auto &h : histogram)
		{
			printf("  %.2f-%.2f: %d\n", h.first / 20.0f, (h.first + 1) / 20.0f, h.second);
		}
		return EXIT_SUCCESS;
	}
	if (!traceName.empty())
	{
		sp<Vehicle> traced;
		for (auto &v : state->vehicles)
		{
			if (v.second->name == traceName)
			{
				traced = v.second;
			}
		}
		if (!traced)
		{
			printf("No vehicle named %s\n", traceName.c_str());
			return EXIT_FAILURE;
		}
		for (auto &m : traced->missions)
		{
			if (m.targetBuilding)
			{
				for (auto &pad : m.targetBuilding->landingPadLocations)
				{
					auto tile = state->current_city->map->getTile(pad);
					printf("pad of %s at {%d,%d,%d}: %s\n", m.targetBuilding.id.c_str(), pad.x,
					       pad.y, pad.z,
					       tile->presentScenery
					           ? (tile->presentScenery->type->isLandingPad ? "pad" : "not a pad")
					           : "nothing");
					for (int dz = 1; dz <= 3; dz++)
					{
						auto above = state->current_city->map->getTile(pad + Vec3<int>{0, 0, dz});
						for (auto &obj : above->ownedObjects)
						{
							if (obj->getType() == TileObject::Type::Scenery)
							{
								auto s = std::static_pointer_cast<TileObjectScenery>(obj)
								             ->scenery.lock();
								printf("    +%d: %s%s%s\n", dz, s->type.id.c_str(),
								       s->falling ? " falling" : "", s->destroyed ? " destroyed" : "");
							}
						}
					}
				}
				break;
			}
		}
		UString last;
		for (unsigned t = 0; t < TICKS_PER_SECOND * 5; t++)
		{
			state->update(1);
			char buf[128];
			snprintf(buf, sizeof(buf), "{%.2f,%.2f,%.2f}", traced->position.x,
			         traced->position.y, traced->position.z);
			UString now = buf;
			for (auto &m : traced->missions)
			{
				now += " | " + m.getName();
				if (m.type == VehicleMission::MissionType::GotoLocation)
				{
					now += " path " + Strings::fromInteger((int)m.currentPlannedPath.size());
				}
			}
			// Snooze counts down every tick, so leave its count out of the comparison
			auto key = now.substr(now.find(" | ") == UString::npos ? now.size() : now.find(" | "));
			if (!traced->missions.empty() &&
			    traced->missions.front().type == VehicleMission::MissionType::Snooze)
			{
				key = "snoozing";
			}
			if (key != last)
			{
				printf("tick %u: %s\n", t, now.c_str());
				last = key;
			}
		}
		return EXIT_SUCCESS;
	}

	auto player = state->getPlayer();
	if (sendHome)
	{
		for (auto &v : state->vehicles)
		{
			if (v.second->owner == player && vehicleOutside(*v.second) && !v.second->crashed &&
			    v.second->city == state->current_city)
			{
				v.second->setMission(*state, VehicleMission::gotoBuilding(*state, *v.second));
				printf("ordered %s home from {%.1f,%.1f,%.1f}\n", v.second->name.c_str(),
				       v.second->position.x, v.second->position.y, v.second->position.z);
			}
		}
	}

	auto describeAgent = [&](const UString &id, Agent &a)
	{
		UString listedIn;
		for (auto &b : state->buildings)
		{
			if (b.second->currentAgents.find({state.get(), id}) != b.second->currentAgents.end())
			{
				listedIn += b.first + " ";
			}
		}
		printf("  %s %s (%s): building %s, vehicle %s, listed in %s, at {%.2f,%.2f,%.2f}, "
		       "mission %s (%d)\n",
		       id.c_str(), a.name.c_str(), a.owner.id.c_str(),
		       a.currentBuilding ? a.currentBuilding.id.c_str() : "-",
		       a.currentVehicle ? a.currentVehicle.id.c_str() : "-",
		       listedIn.empty() ? "-" : listedIn.c_str(), a.position.x, a.position.y, a.position.z,
		       agentMissionName(a).c_str(), (int)a.missions.size());
	};
	std::list<UString> agentsOutsideAtStart;
	for (auto &a : state->agents)
	{
		if (agentOutside(*a.second) || (a.second->owner == state->getPlayer() && !a.second->missions.empty()))
		{
			agentsOutsideAtStart.push_back(a.first);
			describeAgent(a.first, *a.second);
		}
	}

	std::map<UString, Vec3<float>> vehicleStart, agentStart;
	std::map<UString, int> vehicleStillHours, agentStillHours;
	for (int h = 0; h < hours; h++)
	{
		vehicleStart.clear();
		agentStart.clear();
		for (auto &v : state->vehicles)
		{
			if (vehicleOutside(*v.second) && v.second->city == state->current_city)
			{
				vehicleStart[v.first] = v.second->position;
			}
		}
		for (auto &a : state->agents)
		{
			if (agentOutside(*a.second) && a.second->city == state->current_city)
			{
				agentStart[a.first] = a.second->position;
			}
		}
		auto started = std::chrono::steady_clock::now();
		unsigned turboSteps = 0, ticks = 0;
		auto periodEnd = state->gameTime.getTicks() + TICKS_PER_HOUR / 6;
		while (state->gameTime.getTicks() < periodEnd)
		{
			// Fast-forward as the game's ultra speed does when nothing is fighting
			if (state->canTurbo() &&
			    periodEnd - state->gameTime.getTicks() >= TICKS_PER_SECOND * 5 * 60)
			{
				state->updateTurbo();
				turboSteps++;
			}
			else
			{
				state->update(1);
				ticks++;
			}
		}
		printf("  (%.1fs, %u fast-forward steps, %u single ticks)\n",
		       std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count(),
		       turboSteps, ticks);
		int stillV = 0, stillA = 0;
		for (auto &v : state->vehicles)
		{
			auto it = vehicleStart.find(v.first);
			if (it == vehicleStart.end() || !vehicleOutside(*v.second) ||
			    v.second->city != state->current_city)
			{
				vehicleStillHours.erase(v.first);
				continue;
			}
			if (glm::length(v.second->position - it->second) < 0.5f && !v.second->crashed &&
			    !v.second->missions.empty())
			{
				vehicleStillHours[v.first]++;
				stillV++;
			}
			else
			{
				vehicleStillHours.erase(v.first);
			}
		}
		for (auto &a : state->agents)
		{
			auto it = agentStart.find(a.first);
			if (it == agentStart.end() || !agentOutside(*a.second) ||
			    a.second->city != state->current_city)
			{
				agentStillHours.erase(a.first);
				continue;
			}
			if (glm::length(a.second->position - it->second) < 0.5f && !a.second->missions.empty())
			{
				agentStillHours[a.first]++;
				stillA++;
			}
			else
			{
				agentStillHours.erase(a.first);
			}
		}
		printf("%d min: %d vehicles and %d people outside with orders haven't moved (of %d and %d "
		       "outside at the start of the period)\n",
		       (h + 1) * 10, stillV, stillA, (int)vehicleStart.size(), (int)agentStart.size());
		fflush(stdout);
	}

	printf("People outside at the start, now:\n");
	for (auto &id : agentsOutsideAtStart)
	{
		auto it = state->agents.find(id);
		if (it == state->agents.end())
		{
			printf("  %s gone\n", id.c_str());
			continue;
		}
		describeAgent(id, *it->second);
	}

	int stuck = 0;
	for (auto &e : vehicleStillHours)
	{
		if (e.second < 3 && hours >= 3)
		{
			continue;
		}
		auto &v = *state->vehicles[e.first];
		stuck++;
		printf("STUCK vehicle %s (%s, %s) at {%.2f,%.2f,%.2f} for %d0 min, mission %s\n",
		       v.name.c_str(), v.type.id.c_str(), v.owner.id.c_str(), v.position.x, v.position.y,
		       v.position.z, e.second, vehicleMissionName(v).c_str());
		for (auto &m : v.missions)
		{
			printf("    mission %s, target building %s, target {%d,%d,%d}, path %d steps\n",
			       m.getName().c_str(), m.targetBuilding ? m.targetBuilding.id.c_str() : "-",
			       m.targetLocation.x, m.targetLocation.y, m.targetLocation.z,
			       (int)m.currentPlannedPath.size());
		}
		if (v.tileObject)
		{
			auto tilePos = v.tileObject->getOwningTile()->position;
			printf("    owning tile {%d,%d,%d}\n", tilePos.x, tilePos.y, tilePos.z);
			for (auto &obj : v.tileObject->getOwningTile()->intersectingObjects)
			{
				if (obj->getType() != TileObject::Type::Vehicle)
				{
					continue;
				}
				auto other = std::static_pointer_cast<TileObjectVehicle>(obj)->getVehicle();
				if (other.get() == &v)
				{
					continue;
				}
				printf("    shares its tile with %s (%s) at {%.2f,%.2f,%.2f}, building %s, "
				       "crashed %d, %d missions: %s\n",
				       other->name.c_str(), other->owner.id.c_str(), other->position.x,
				       other->position.y, other->position.z,
				       other->currentBuilding ? other->currentBuilding.id.c_str() : "-",
				       (int)other->crashed, (int)other->missions.size(),
				       vehicleMissionName(*other).c_str());
			}
		}
		printf("    home %s, passengers %d, cargo %d, goal {%.2f,%.2f,%.2f}\n",
		       v.homeBuilding ? v.homeBuilding.id.c_str() : "-", v.getPassengers(),
		       (int)v.cargo.size(), v.goalPosition.x, v.goalPosition.y, v.goalPosition.z);
		if (v.type->isGround())
		{
			printf("    facing %.2f, stalled %u ticks, held up by traffic: %s, waypoints %d, "
			       "avoids from {%d,%d,%d}\n",
			       v.facing, v.trafficStallTicks,
			       v.heldUpByTraffic(*state, v.goalPosition, v.getSpeed()) ? "yes" : "no",
			       (int)v.goalWaypoints.size(), v.roadAvoidFrom.x, v.roadAvoidFrom.y,
			       v.roadAvoidFrom.z);
		}
	}
	for (auto &e : agentStillHours)
	{
		if (e.second < 3 && hours >= 3)
		{
			continue;
		}
		auto &a = *state->agents[e.first];
		stuck++;
		printf("STUCK agent %s at {%.2f,%.2f,%.2f} for %d0 min, mission %s\n", a.name.c_str(),
		       a.position.x, a.position.y, a.position.z, e.second, agentMissionName(a).c_str());
	}
	printf("RESULT bad_road_segments=%d stuck=%d\n", failures, stuck);
	return failures + stuck ? EXIT_FAILURE : EXIT_SUCCESS;
}
