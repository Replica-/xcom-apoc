// The end of the game, from the first visit to the alien dimension to the victory: each alien
// building is researched, raided and its objective destroyed in turn. Needs the full game data,
// so it is run by hand: test_campaign_end <common gamestate> <gamestate>
#include "framework/configfile.h"
#include "framework/framework.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battlemappart.h"
#include "game/state/battle/battleunit.h"
#include "game/state/battle/battleunitmission.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/facility.h"
#include "game/state/city/research.h"
#include "game/state/city/vehicle.h"
#include "game/state/city/vehiclemission.h"
#include "game/state/gameevent.h"
#include "game/state/gamestate.h"
#include "game/state/rules/agenttype.h"
#include "game/state/rules/battle/battlemapparttype.h"
#include "game/state/rules/battle/damage.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/rules/aequipmenttype.h"
#include "game/state/shared/aequipment.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include "game/state/tilemap/collision.h"
#include "game/state/tilemap/tile.h"
#include "game/state/tilemap/tilemap.h"
#include "game/state/tilemap/tileobject_battlemappart.h"
#include "game/state/tilemap/tileobject_battleunit.h"
#include "game/state/tilemap/tileobject_shadow.h"
#include <cstdio>
#include <glm/glm.hpp>
#include <map>
#include <vector>
#include <list>

using namespace OpenApoc;

namespace
{
int failures = 0;
const char *CANNON = "AEQUIPMENTTYPE_DEVASTATOR_CANNON";
bool check(bool ok, const UString &what)
{
	printf("  %s: %s\n", ok ? "PASS" : "FAIL", what.c_str());
	if (!ok)
	{
		failures++;
	}
	return ok;
}

StateRef<ResearchTopic> topic(GameState &state, const UString &id)
{
	return {&state, id};
}

// Whether a lab could start on the topic now
bool open(GameState &state, const StateRef<ResearchTopic> &t)
{
	return t->dependencies.satisfied({&state, state.player_bases.begin()->first});
}

// Researches a topic and whatever it needs first, each only once it is open. A hidden topic
// stands for something that happens in the game and can't be researched
bool research(GameState &state, StateRef<ResearchTopic> t)
{
	if (t->isComplete())
	{
		return true;
	}
	if (t->hidden)
	{
		printf("    still waiting for %s\n", t.id.c_str());
		return false;
	}
	for (auto &group : t->dependencies.research)
	{
		for (auto &d : group.topics)
		{
			if (!research(state, {&state, d.id}))
			{
				return false;
			}
		}
	}
	if (!open(state, t))
	{
		printf("    %s isn't open\n", t.id.c_str());
		return false;
	}
	t->forceComplete();
	return true;
}

// A craft that can pass the dimension gates, from shooting down and recovering the UFOs whose
// parts it takes
void checkCraft(GameState &state)
{
	printf("== a craft for the alien dimension\n");
	auto craft = topic(state, "RESEARCH_BIO-TRANSPORT");
	check(!open(state, craft), "it can't be researched at the start");
	for (auto &id : {"VEHICLETYPE_ALIEN_TRANSPORTER", "VEHICLETYPE_ALIEN_FAST_ATTACK_SHIP"})
	{
		// What recovering one unlocks (Battle::exitBattle)
		for (auto &u : state.vehicle_types[id]->researchUnlock)
		{
			u->forceComplete();
		}
	}
	check(research(state, craft), "after recovering two kinds of UFO its research can be done");
	check(open(state, topic(state, "MANUFACTURE_BIO-TRANSPORT")), "it can then be built");
	check(state.vehicle_types["VEHICLETYPE_BIOTRANS"]->canEnterDimensionGate,
	      "and passes the dimension gates");
}

// The craft is built in an advanced workshop at the base, as a player has to, and the soldiers
// get aboard
StateRef<Vehicle> buildCraft(const sp<GameState> &state)
{
	StateRef<Base> base{state.get(), state->player_bases.begin()->first};
	StateRef<FacilityType> workshop{state.get(), "FACILITYTYPE_ADVANCED_WORKSHOP"};
	StateRef<Lab> lab;
	auto tryBuild = [&]()
	{
		for (int x = 0; x < Base::SIZE && !lab; x++)
		{
			for (int y = 0; y < Base::SIZE && !lab; y++)
			{
				if (base->canBuildFacility(workshop, {x, y}, true) == Base::BuildError::NoError)
				{
					base->buildFacility(*state, workshop, {x, y}, true);
					lab = base->facilities.back()->lab;
				}
			}
		}
	};
	tryBuild();
	// The starting base is full, so something has to be pulled down, as a player would have to.
	// Living quarters are kept for the people in them
	for (bool removed = true; !lab && removed;)
	{
		removed = false;
		for (auto &f : base->facilities)
		{
			if (f->type->capacityType != FacilityType::Capacity::Quarters &&
			    base->canDestroyFacility(*state, f->pos) == Base::BuildError::NoError)
			{
				printf("    pulling down %s\n", f->type.id.c_str());
				base->destroyFacility(*state, f->pos);
				removed = true;
				break;
			}
		}
		tryBuild();
	}
	if (!check(!!lab, "the base has room for an advanced workshop"))
	{
		return {};
	}
	int engineers = 0;
	for (auto &a : state->agents)
	{
		auto &agent = a.second;
		if (agent->owner == state->getPlayer() && agent->type->role == AgentType::Role::Engineer &&
		    !agent->isAssignedToLab() && agent->homeBuilding == base->building)
		{
			agent->lab_assigned = lab;
			lab->assigned_agents.push_back({state.get(), a.first});
			engineers++;
		}
	}
	Lab::setResearch(lab, {state.get(), "MANUFACTURE_BIO-TRANSPORT"}, state);
	Lab::setQuantity(lab, 1);
	int hours = 0;
	while (lab->current_project && hours < 24 * 365)
	{
		Lab::update(TICKS_PER_HOUR, lab, state);
		hours++;
	}
	StateRef<Vehicle> craft;
	for (auto &v : state->vehicles)
	{
		if (v.second->type.id == "VEHICLETYPE_BIOTRANS" && v.second->owner == state->getPlayer())
		{
			craft = {state.get(), v.first};
		}
	}
	if (!check(!!craft, format("{0} engineers build it in {1} days", engineers, hours / 24)))
	{
		return {};
	}
	std::list<StateRef<Agent>> soldiers;
	for (auto &a : state->agents)
	{
		auto &agent = a.second;
		if (agent->owner == state->getPlayer() && agent->type->role == AgentType::Role::Soldier &&
		    agent->currentBuilding == craft->currentBuilding)
		{
			soldiers.emplace_back(state.get(), a.first);
		}
	}
	for (auto &a : soldiers)
	{
		if ((int)craft->currentAgents.size() < craft->getMaxPassengers())
		{
			a->enterVehicle(*state, craft);
			// A weapon that can break an alien building (the objective's parts stop anything of
			// 82 or less) without a blast that would take the squad with it
			for (auto slot : {EquipmentSlotType::RightHand, EquipmentSlotType::LeftHand})
			{
				if (auto item = a->getFirstItemInSlot(slot))
				{
					a->removeEquipment(*state, item);
				}
			}
			a->addEquipmentByType(*state, {state.get(), CANNON}, EquipmentSlotType::RightHand,
			                      false);
		}
	}
	// By now a player would have researched it
	for (auto &t : state->agent_equipment[CANNON]->research_dependency.topics)
	{
		StateRef<ResearchTopic>{state.get(), t.id}->forceComplete();
	}
	check(!craft->currentAgents.empty(),
	      format("{0} soldiers get aboard", (int)craft->currentAgents.size()));
	return craft;
}

// Runs the city until the craft has got where it was sent. A craft that went through a gate comes
// out at the start of the next day, as in the original
template <typename F> bool flyUntil(GameState &state, StateRef<Vehicle> craft, F arrived)
{
	// The first tick after a battle puts the clock back to where it was
	state.update(1);
	const auto start = state.gameTime.getTicks();
	while (state.gameTime.getTicks() - start < 3ull * TICKS_PER_DAY)
	{
		if (craft->isDead())
		{
			return false;
		}
		// The alien city's craft shoot at it on the way. That fight isn't what's tested here, so
		// it is kept in repair
		craft->health = craft->type->health;
		if (arrived())
		{
			return true;
		}
		// Bigger steps while there's nothing to move
		state.update(craft->tileObject ? TICKS_PER_SECOND : TICKS_PER_MINUTE);
	}
	return false;
}

// Takes reinforcements off the map, as the defenders were
void clearReinforcements(GameState &state)
{
	for (auto &u : state.current_battle->units)
	{
		auto &unit = u.second;
		if (unit->owner != state.getPlayer() && !unit->agent->type->missionObjective &&
		    !unit->retreated && !unit->isDead())
		{
			unit->retreated = true;
			unit->removeFromSquad(*state.current_battle);
			if (unit->shadowObject)
			{
				unit->shadowObject->removeFromMap();
			}
			if (unit->tileObject)
			{
				unit->tileObject->removeFromMap();
			}
		}
	}
}

// Whether a shot from a point at a tile hits a part of the objective, which may be another one in
// the way. Aimed as the player's shots are: at the tile's ground, or level with the gun
bool clearShot(BattleUnit &unit, Vec3<float> from, Vec3<int> tile, bool atGround)
{
	const float height = atGround ? 0.25f : from.z - (int)from.z;
	const Vec3<float> aim = {tile.x + 0.5f, tile.y + 0.5f, tile.z + height};
	// A shot that misses everything at its target flies on
	const Vec3<float> to = aim + glm::normalize(aim - from) * 1.5f;
	auto hit = unit.tileObject->map.findCollision(
	    from, to,
	    {TileObject::Type::Ground, TileObject::Type::LeftWall, TileObject::Type::RightWall,
	     TileObject::Type::Feature, TileObject::Type::Unit},
	    unit.tileObject);
	if (!hit)
	{
		return false;
	}
	if (hit.obj->getType() == TileObject::Type::Unit)
	{
		return std::static_pointer_cast<TileObjectBattleUnit>(hit.obj)
		    ->getUnit()
		    ->agent->type->missionObjective;
	}
	auto part = std::static_pointer_cast<TileObjectBattleMapPart>(hit.obj)->getOwner();
	return part->type->missionObjective && !part->destroyed;
}

// The squad walks to the objective and shoots it apart with what it carries. The fights on the
// way aren't what's tested, so the squad is kept loaded and too tough to kill
void assault(GameState &state, const std::list<sp<BattleUnit>> &objectiveUnits)
{
	auto battle = state.current_battle;
	std::list<sp<BattleUnit>> squad;
	for (auto &u : battle->units)
	{
		if (u.second->owner == state.getPlayer() && !u.second->retreated && u.second->tileObject)
		{
			squad.push_back(u.second);
		}
	}
	// Where the parts and units still to destroy are
	auto targets = [&]()
	{
		std::vector<Vec3<int>> result;
		for (auto &mp : battle->map_parts)
		{
			if (mp->type->missionObjective && !mp->destroyed && mp->tileObject && !mp->falling)
			{
				result.push_back(mp->position);
			}
		}
		for (auto &u : objectiveUnits)
		{
			if (!u->isDead() && u->tileObject)
			{
				result.push_back(u->position);
			}
		}
		return result;
	};
	const auto first = targets();
	// The parts blow up when they are destroyed, so the squad stays out of the blast
	int power = 0;
	float safe = 0.0f;
	for (auto &mp : battle->map_parts)
	{
		if (mp->type->missionObjective && mp->type->explosion_power > 0)
		{
			power = std::max(power, mp->type->explosion_power);
			safe = std::max(safe, (float)mp->type->explosion_power /
			                          std::max(1, mp->type->explosion_depletion_rate));
		}
	}
	safe = std::min(safe + 1.0f, 12.0f);
	printf("    the parts explode with %d, %.0f tiles is safe\n", power, safe);
	auto isSafe = [&](Vec3<float> from)
	{
		for (auto &t : targets())
		{
			if (glm::distance(from, Vec3<float>{t.x + 0.5f, t.y + 0.5f, t.z}) < safe)
			{
				return false;
			}
		}
		return true;
	};
	int seconds = 0;
	int walked = 0;
	int shots = 0;
	int lastShot = 0;
	std::map<sp<BattleUnit>, int> waiting;
	for (; seconds < 40 * 60 && !battle->tryDisableBuilding(); seconds++)
	{
		clearReinforcements(state);
		// Some rooms are too small to keep that far from every part
		if (seconds - lastShot >= 60 && safe > 1.0f)
		{
			safe -= 1.0f;
			lastShot = seconds;
			printf("    no shot from there, so the squad goes within %.0f tiles\n", safe);
		}
		const auto standing = targets();
		for (auto &unit : squad)
		{
			if (!unit->isConscious())
			{
				continue;
			}
			unit->agent->modified_stats.health = 2000;
			unit->stunDamage = 0;
			unit->agent->modified_stats.morale = 100;
			auto gun = unit->agent->getFirstItemInSlot(EquipmentSlotType::RightHand);
			if (gun)
			{
				gun->ammo = gun->getPayloadType()->max_ammo;
			}
			if (standing.empty() || !unit->tileObject)
			{
				continue;
			}
			const bool stillThere =
			    std::find(standing.begin(), standing.end(), unit->targetTile) != standing.end();
			if (unit->isAttacking() && stillThere && ++waiting[unit] < 20)
			{
				continue;
			}
			unit->stopAttacking();
			// The nearest target there is a clear shot at, or else the nearest to walk to
			Vec3<int> nearest = standing.front();
			Vec3<int> shot = {-1, -1, -1};
			bool shotAtGround = true;
			float nearestDistance = 1.0e9f, shotDistance = 1.0e9f;
			const bool standsSafely = isSafe(unit->position);
			for (auto &t : standing)
			{
				const Vec3<float> centre = {t.x + 0.5f, t.y + 0.5f, t.z + 0.5f};
				const float d = glm::length((centre - unit->position) * VELOCITY_SCALE_BATTLE);
				if (d < nearestDistance)
				{
					nearestDistance = d;
					nearest = t;
				}
				if (d >= shotDistance || !standsSafely)
				{
					continue;
				}
				for (bool ground : {true, false})
				{
					if (d < shotDistance && clearShot(*unit, unit->getMuzzleLocation(), t, ground))
					{
						shotDistance = d;
						shot = t;
						shotAtGround = ground;
					}
				}
			}
			if (shot.x >= 0 && waiting[unit] < 20 &&
			    unit->startAttacking(state, shot, WeaponStatus::FiringRightHand, shotAtGround))
			{
				shots++;
				lastShot = seconds;
				unit->cancelMissions(state);
				continue;
			}
			// Nothing in sight, or the shots aren't getting there: move up
			if (unit->missions.empty() || waiting[unit] >= 20)
			{
				waiting[unit] = 0;
				walked++;
				// Somewhere to stand near it, out of the blast and with a clear shot
				Vec3<int> near = nearest;
				auto &map = unit->tileObject->map;
				for (int tries = 0; tries < 2000; tries++)
				{
					const Vec3<int> spot = {
					    nearest.x + randBoundsInclusive(state.rng, -16, 16),
					    nearest.y + randBoundsInclusive(state.rng, -16, 16),
					    randBoundsInclusive(state.rng, 0, std::min(nearest.z + 2,
					                                               battle->size.z - 1))};
					if (spot.x < 0 || spot.y < 0 || spot.x >= battle->size.x ||
					    spot.y >= battle->size.y || !map.getTile(spot)->getCanStand())
					{
						continue;
					}
					const Vec3<float> stand = {spot.x + 0.5f, spot.y + 0.5f, (float)spot.z};
					const Vec3<float> muzzle = stand + Vec3<float>{0.0f, 0.0f, 0.7f};
					if (isSafe(stand) && (clearShot(*unit, muzzle, nearest, true) ||
					                      clearShot(*unit, muzzle, nearest, false)))
					{
						near = spot;
						break;
					}
				}
				unit->setMission(state, BattleUnitMission::gotoLocation(*unit, near));
			}
		}
		// In steps no longer than the game's own: in long ones a fast shot outruns the time its
		// firer is safe from it, and hits them
		for (unsigned i = 0; i < TICKS_PER_SECOND / 4; i++)
		{
			state.update(4);
		}
		if (battle->buildingDisabled)
		{
			break;
		}
	}
	const auto rest = targets();
	int standingSquad = 0;
	for (auto &unit : squad)
	{
		standingSquad += unit->isConscious() ? 1 : 0;
	}
	printf("    %d of the squad still up\n", standingSquad);
	check(rest.empty(), format("{0} soldiers destroy it all in {1} seconds of battle ({2} left of "
	                           "{3}, {4} moves, {5} times opening fire)",
	                           (int)squad.size(), seconds, (int)rest.size(), (int)first.size(),
	                           walked, shots));
	for (int i = 0; i < 3 && i < (int)rest.size(); i++)
	{
		printf("    left at %d %d %d\n", rest[i].x, rest[i].y, rest[i].z);
	}
}

bool raid(GameState &state, StateRef<Vehicle> craft, StateRef<Building> building, bool fight)
{
	std::list<StateRef<Agent>> agents;
	for (auto &a : craft->currentAgents)
	{
		agents.push_back(a);
	}
	Battle::beginBattle(state, false, building->owner, agents, nullptr, nullptr, nullptr, craft,
	                    building);
	if (!check(!!state.current_battle, "a raid starts"))
	{
		return false;
	}
	auto battle = state.current_battle;
	check(battle->isAlienBuildingObjective(), "it is a raid on an alien building");
	battle->setMode(Battle::Mode::RealTime);
	Battle::enterBattle(state);
	int closed = 0;
	for (int side = 1; side <= 8; side *= 2)
	{
		closed += (battle->closedEntranceSides & side) ? 1 : 0;
	}
	// The 2x2 main chamber sits in a corner of the 3x3 map
	check(closed == (building->victory ? 0 : 2),
	      format("{0} of the map's sides are closed to X-COM", closed));
	const auto unitsBefore = battle->units.size();
	battle->spawnReinforcements(state);
	check(battle->reinforcementsInterval > 0 && battle->units.size() == unitsBefore + 1,
	      format("one alien arrives as reinforcement, every {0} seconds",
	             battle->reinforcementsInterval / TICKS_PER_SECOND));
	for (int i = 0; i < 60; i++)
	{
		for (auto &u : battle->units)
		{
			auto &unit = u.second;
			if (unit->owner != state.getPlayer() && unit->falling && unit->tileObject)
			{
				unit->tileObject->removeFromMap();
			}
		}
		battle->spawnReinforcements(state);
	}
	int alive = 0, squadless = 0;
	for (auto &u : battle->units)
	{
		auto &unit = u.second;
		if (unit->owner != state.getPlayer() && !unit->isDead() && !unit->retreated)
		{
			alive++;
			squadless += unit->squadNumber < 0 ? 1 : 0;
		}
	}
	check(squadless == 0,
	      format("however many arrive, every alien has a squad ({0} aliens)", alive));
	// The defenders are taken off, so that only the objective is left to do. The Spawning
	// Chamber's objective is units (the Queenspawn and its eggs), which are killed below
	std::list<sp<BattleUnit>> objectiveUnits;
	for (auto &u : battle->units)
	{
		auto &unit = u.second;
		if (unit->owner == state.getPlayer())
		{
			continue;
		}
		if (unit->agent->type->missionObjective)
		{
			objectiveUnits.push_back(unit);
			continue;
		}
		unit->retreated = true;
		unit->removeFromSquad(*battle);
		if (unit->shadowObject)
		{
			unit->shadowObject->removeFromMap();
		}
		if (unit->tileObject)
		{
			unit->tileObject->removeFromMap();
		}
	}

	int parts = 0;
	for (auto &mp : battle->map_parts)
	{
		if (mp->type->missionObjective && !mp->destroyed)
		{
			parts++;
		}
	}
	check(parts > 0 || !objectiveUnits.empty(),
	      format("the map has its objective ({0} parts, {1} units)", parts,
	             (int)objectiveUnits.size()));
	check(battle->getOutcome(state) == 0, "the objective keeps the battle going");
	if (fight)
	{
		assault(state, objectiveUnits);
	}
	else
	{
		// Another run fights for this one
		for (auto &mp : std::list<sp<BattleMapPart>>(battle->map_parts.begin(),
		                                             battle->map_parts.end()))
		{
			if (mp->type->missionObjective && !mp->destroyed)
			{
				mp->die(state);
			}
		}
		for (auto &u : objectiveUnits)
		{
			u->die(state);
		}
	}
	clearReinforcements(state);
	battle->checkMissionEnd(state, false);
	const bool won = check(battle->playerWon && battle->missionEndTimer > 0, "the raid is won");
	if (!won)
	{
		printf("    outcome %d, objective gone %d, won %d, timer %u\n", battle->getOutcome(state),
		       (int)battle->tryDisableBuilding(), (int)battle->playerWon,
		       (unsigned)battle->missionEndTimer);
		for (auto &u : battle->units)
		{
			auto &unit = u.second;
			if (!unit->isDead() && (unit->owner != state.getPlayer()) && !unit->retreated)
			{
				printf("    up: %s %s\n", u.first.c_str(), unit->agent->type.id.c_str());
			}
		}
	}
	Battle::finishBattle(state);
	Battle::exitBattle(state);
	return won;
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
	config().set("OpenApoc.NewFeature.SeedRng", false);

	auto state = mksp<GameState>();
	if (!state->loadGame(config().getString("common")) ||
	    !state->loadGame(config().getString("gamestate")))
	{
		return EXIT_FAILURE;
	}
	state->rng.seed(424242ULL);
	state->startGame();
	state->initState();
	state->fillPlayerStartingProperty();
	state->fillOrgStartingProperty();
	StateRef<City> alienCity{state.get(), "CITYMAP_ALIEN"};
	checkCraft(*state);
	auto craft = buildCraft(state);
	if (!craft)
	{
		return EXIT_FAILURE;
	}

	auto dimension = topic(*state, "RESEARCH_THE_ALIEN_DIMENSION");
	auto first = topic(*state, "RESEARCH_ALIEN_BUILDING_0");
	check(!open(*state, dimension) && !open(*state, first),
	      "nothing about the alien dimension can be researched at the start");
	check(!Vehicle::nextAlienBuilding(*state, alienCity), "no alien building is known");
	// Going there for the first time
	auto humanCity = state->current_city;
	state->setCurrentCity(alienCity);
	state->setCurrentCity(humanCity);
	check(open(*state, dimension), "a visit opens the research on the alien dimension");
	dimension->forceComplete();

	UString last;
	// Runs can share the work: only buildings FIRST_BUILDING to LAST_BUILDING are fought over
	const int firstFought = getenv("FIRST_BUILDING") ? atoi(getenv("FIRST_BUILDING")) : 0;
	const int lastFought = getenv("LAST_BUILDING") ? atoi(getenv("LAST_BUILDING")) : 9;
	for (int i = 0; i < 10; i++)
	{
		auto research = topic(*state, format("RESEARCH_ALIEN_BUILDING_{0}", i));
		printf("== building %d\n", i);
		if (!check(open(*state, research), "its research is open"))
		{
			break;
		}
		if (i < 9)
		{
			check(!open(*state, topic(*state, format("RESEARCH_ALIEN_BUILDING_{0}", i + 1))),
			      "the next one's isn't yet");
		}
		printf("    %d man hours\n", research->man_hours);
		research->forceComplete();
		auto building = Vehicle::nextAlienBuilding(*state, alienCity);
		if (!check(building && building->accessTopic == research, "craft head for it"))
		{
			break;
		}
		printf("    %s\n", building->name.c_str());
		last = building->function.id;
		state->eventFromBattle = GameEventType::MissionCompletedBuildingAlien;
		if (craft->city != alienCity)
		{
			craft->setMission(*state, VehicleMission::gotoPortal(*state, *craft));
			if (!check(flyUntil(*state, craft, [&]() { return craft->city == alienCity; }),
			           "the craft goes through a dimension gate"))
			{
				break;
			}
		}
		// Only the city on screen runs, so the player has to look at the alien one
		if (state->current_city != alienCity)
		{
			state->setCurrentCity(alienCity);
		}
		craft->setMission(*state, VehicleMission::gotoBuilding(*state, *craft, building));
		if (!check(flyUntil(*state, craft, [&]() { return craft->currentBuilding == building; }),
		           "and lands at the building"))
		{
			printf("    dead %d, at %.1f %.1f %.1f\n", (int)craft->isDead(), craft->position.x,
			       craft->position.y, craft->position.z);
			for (auto &m : craft->missions)
			{
				printf("    mission %s\n", m.getName().c_str());
			}
			break;
		}
		if (!raid(*state, craft, building, i >= firstFought && i <= lastFought))
		{
			break;
		}
		const bool victory = state->eventFromBattle == GameEventType::GameWon;
		check(victory == (i == 9), i == 9 ? "the game is won" : "the game goes on");
	}
	check(last == "BUILDINGFUNCTION_DIMENSION_GATE_GENERATOR",
	      "the last building is the Dimension Gate Generator");
	printf("%d failures\n", failures);
	return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
