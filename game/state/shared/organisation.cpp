#include "game/state/shared/organisation.h"
#include "framework/configfile.h"
#include "framework/framework.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/scenery.h"
#include "game/state/city/vehicle.h"
#include "game/state/city/vehiclemission.h"
#include "game/state/gameevent.h"
#include "game/state/gamestate.h"
#include "game/state/rules/aequipmenttype.h"
#include "game/state/rules/city/baselayout.h"
#include "game/state/rules/city/scenerytiletype.h"
#include "library/strings.h"
#include "library/strings_format.h"
#include <algorithm>

// Uncomment to turn off org missions
// #define DEBUG_TURN_OFF_ORG_MISSIONS

namespace OpenApoc
{

// Returns 100% +- 25%, with a max of 20
int Organisation::getGuardCount(GameState &state) const
{
	// UFO2P.EXE 0xaf803, 0xaf906: the roll is on the percentage, rounded down after
	return std::min(20, average_guards * randBoundsInclusive(state.rng, 75, 125) / 100);
}

int Organisation::getEquipmentLevel(const GameState &state) const
{
	// UFO2P.EXE 0xb5430: 3 is added for a taken over organisation (byte +0x11) and the sum is
	// held within the table's twelve rows
	int lastLevel = 1;
	for (auto &es : state.equipment_sets)
	{
		if (es.second->type == EquipmentSet::Type::Human)
		{
			lastLevel = std::max(lastLevel, es.second->min_score);
		}
	}
	return std::min(tech_level + (takenOver ? 3 : 0), lastLevel);
}

StateRef<Building> Organisation::pickRandomBuilding(GameState &state, StateRef<City> city) const
{
	std::list<StateRef<Building>> ownedBuildingsList;
	for (const auto &b : buildings)
	{
		if (b->city == city)
		{
			ownedBuildingsList.push_back(b);
		}
	}
	return (ownedBuildingsList.empty()) ? nullptr : pickRandom(state.rng, ownedBuildingsList);
}

void Organisation::takeOver(GameState &state, bool forced)
{
	// As in the original game (UFO2P.EXE 0x6fe10): rand(0..100) < infiltration - 100, so an org
	// can only be taken over once its infiltration is past 100
	if (!forced && randBoundsInclusive(state.rng, 0, 100) >= infiltrationValue - 100)
	{
		return;
	}
	takenOver = true;
	militarized = true;
	infiltrationValue = 200;
	StateRef<Organisation> org = {&state, id};
	establishRelation(state.getPlayer(), -100.0f);
	state.getPlayer()->establishRelation(org, -100.0f);
	establishRelation(state.getAliens(), 100.0f);
	state.getAliens()->establishRelation(org, 100.0f);
	for (auto &pair : state.organisations)
	{
		if (pair.second->id == id || !pair.second->takenOver)
		{
			continue;
		}
		establishRelation({&state, pair.first}, 90.0f);
		pair.second->establishRelation(org, 90.0f);
	}
	auto event = new GameOrganisationEvent(GameEventType::AlienTakeover, {&state, id});
	fw().pushEvent(event);
}

Organisation::PurchaseResult
Organisation::canPurchaseFrom(GameState &state, const StateRef<Building> &buyer, bool vehicle) const
{
	// Step 01: Check if org likes buyer
	if (isRelatedTo(buyer->owner) == Relation::Hostile)
	{
		return PurchaseResult::OrgHostile;
	}
	// Step 02: Check if org has buildings in buyer's city
	if (!getPurchaseBuilding(state, buyer))
	{
		return PurchaseResult::OrgHasNoBuildings;
	}
	// Step 03: Checks for cargo delivery
	if (!vehicle)
	{
		// Step 03.01: Find out who provides transportation services
		std::list<StateRef<Organisation>> ferryCompanies;
		for (auto &o : state.organisations)
		{
			if (o.second->providesTransportationServices)
			{
				ferryCompanies.emplace_back(&state, o.first);
			}
		}
		// Step 03.02: Check if a ferry provider exists that likes us both
		if (config().getBool("OpenApoc.NewFeature.FerryChecksRelationshipWhenBuying"))
		{
			// Clear those that don't like either
			for (auto it = ferryCompanies.begin(); it != ferryCompanies.end();)
			{
				if ((*it)->isRelatedTo({&state, id}) == Relation::Hostile ||
				    (*it)->isRelatedTo(buyer->owner) == Relation::Hostile)
				{
					it = ferryCompanies.erase(it);
				}
				else
				{
					it++;
				}
			}
			if (ferryCompanies.empty())
			{
				return PurchaseResult::TranportHostile;
			}
		}
		// Step 03.03: Check if ferry provider has free ferries
		if (config().getBool("OpenApoc.NewFeature.CallExistingFerry"))
		{
			bool ferryFound = false;
			for (auto &o : ferryCompanies)
			{
				for (auto &v : state.vehicles)
				{
					if (v.second->owner != o || !v.second->type->provideFreightCargo ||
					    !v.second->missions.empty())
					{
						continue;
					}
					ferryFound = true;
					break;
				}
			}
			if (!ferryFound)
			{
				return PurchaseResult::NoTransportAvailable;
			}
		}
	}
	return PurchaseResult::OK;
}

StateRef<Building> Organisation::getPurchaseBuilding(GameState &state,
                                                     const StateRef<Building> &buyer) const
{
	std::list<StateRef<Building>> purchaseBuildings;
	for (auto &b : buildings)
	{
		if (b->city == buyer->city && b != buyer && b->isAlive())
		{
			purchaseBuildings.push_back(b);
		}
	}
	if (purchaseBuildings.empty())
	{
		return nullptr;
	}
	else
	{
		// Prioritize building with cargo already bound to this buyer
		for (auto &b : purchaseBuildings)
		{
			for (auto &c : b->cargo)
			{
				if (c.destination == buyer)
				{
					return b;
				}
			}
		}
		return pickRandom(state.rng, purchaseBuildings);
	}
}

void Organisation::purchase(GameState &state, const StateRef<Building> &buyer,
                            StateRef<VEquipmentType> vehicleEquipment, int count)
{
	int price = 0;
	if (state.economy.find(vehicleEquipment.id) == state.economy.end())
	{
		LogError("Economy not found for {0}: How are we buying it then!?", vehicleEquipment.id);
	}
	else
	{
		auto &economy = state.economy[vehicleEquipment.id];
		price = economy.currentPrice;
		if (buyer->owner == state.getPlayer())
		{
			economy.currentStock -= count;
			if (economy.currentStock < 0)
			{
				LogInfo("Economy went into negative stock for {0}: Was it because we used economy "
				        "to transfer?",
				        vehicleEquipment.id);
			}
		}
	}

	// Expecting to be able to purchase
	auto building = buyer->owner->id == id ? buyer : getPurchaseBuilding(state, buyer);
	building->cargo.emplace_back(state, vehicleEquipment, count, price,
	                             StateRef<Organisation>{&state, id}, buyer);
	LogWarning("PURCHASE: {0} bought {1}x{2} at {3} to {4} ", buyer->owner.id, count,
	           vehicleEquipment.id, building.id, buyer.id);
	auto owner = buyer->owner;
	owner->balance -= count * price;
}

void Organisation::purchase(GameState &state, const StateRef<Building> &buyer,
                            StateRef<VAmmoType> vehicleAmmo, int count)
{
	int price = 0;
	if (state.economy.find(vehicleAmmo.id) == state.economy.end())
	{
		LogError("Economy not found for {0}: How are we buying it then!?", vehicleAmmo.id);
	}
	else
	{
		auto &economy = state.economy[vehicleAmmo.id];
		price = economy.currentPrice;
		if (buyer->owner == state.getPlayer())
		{
			economy.currentStock -= count;
			if (economy.currentStock < 0)
			{
				LogInfo("Economy went into negative stock for {0}: Was it because we used economy "
				        "to transfer?",
				        vehicleAmmo.id);
			}
		}
	}

	// Expecting to be able to purchase
	auto building = buyer->owner->id == id ? buyer : getPurchaseBuilding(state, buyer);
	building->cargo.emplace_back(state, vehicleAmmo, count, price,
	                             StateRef<Organisation>{&state, id}, buyer);
	LogWarning("PURCHASE: {0} bought {1}x{2} at {3} to {4} ", buyer->owner.id, count,
	           vehicleAmmo.id, building.id, buyer.id);
	auto owner = buyer->owner;
	owner->balance -= count * price;
}

void Organisation::purchase(GameState &state, const StateRef<Building> &buyer,
                            StateRef<AEquipmentType> agentEquipment, int count)
{
	int price = 0;
	if (state.economy.find(agentEquipment.id) == state.economy.end())
	{
		LogError("Economy not found for {0}: How are we buying it then!?", agentEquipment.id);
	}
	else
	{
		auto &economy = state.economy[agentEquipment.id];
		price = economy.currentPrice;
		if (buyer->owner == state.getPlayer())
		{
			economy.currentStock -= count;
			if (economy.currentStock < 0)
			{
				LogInfo("Economy went into negative stock for {0}: Was it because we used economy "
				        "to transfer?",
				        agentEquipment.id);
			}
		}
	}

	// Expecting to be able to purchase
	auto building = buyer->owner->id == id ? buyer : getPurchaseBuilding(state, buyer);
	building->cargo.emplace_back(
	    state, agentEquipment,
	    count * (agentEquipment->type == AEquipmentType::Type::Ammo ? agentEquipment->max_ammo : 1),
	    price, StateRef<Organisation>{&state, id}, buyer);
	LogWarning("PURCHASE: {0} bought {1}x{2} at {3} to {4} ", buyer->owner.id, count,
	           agentEquipment.id, building.id, buyer.id);
	auto owner = buyer->owner;
	owner->balance -= count * price;
}

void Organisation::purchase(GameState &state, const StateRef<Building> &buyer,
                            StateRef<VehicleType> vehicleType, int count)
{
	int price = 0;
	if (state.economy.find(vehicleType.id) == state.economy.end())
	{
		LogError("Economy not found for {0}: How are we buying it then!?", vehicleType.id);
	}
	else
	{
		auto &economy = state.economy[vehicleType.id];
		price = economy.currentPrice;
		if (buyer->owner == state.getPlayer())
		{
			economy.currentStock -= count;
			if (economy.currentStock < 0)
			{
				LogError("Economy went into negative stock for {0}: How the hell?", vehicleType.id);
			}
		}
	}
	// Expecting to be able to purchase
	auto building = buyer->owner->id == id ? buyer : getPurchaseBuilding(state, buyer);
	for (int i = 0; i < count; i++)
	{
		auto v = building->city->placeVehicle(state, vehicleType, buyer->owner, building);
		v->homeBuilding = buyer;
		v->setMission(state, VehicleMission::gotoBuilding(state, *v));
	}
	LogWarning("PURCHASE: {0} bought {1}x{2} at {3} to {4} ", buyer->owner.id, count,
	           vehicleType.id, building.id, buyer.id);
	auto owner = buyer->owner;
	owner->balance -= count * price;
}

// As in the original game (UFO2P.EXE 0x636d0, called with 9 and 3): the sum of three rolls of
// 0-9, less (4 - difficulty) * 9 / 4, rerolled until it is 0-9. Higher difficulties pick from
// the right of the mission tables, where the more hostile missions are.
int Organisation::rollRaidMissionColumn(GameState &state)
{
	const int bias = (4 - std::clamp(state.difficulty, 0, 4)) * 9 / 4;
	while (true)
	{
		int column = -bias;
		for (int roll = 0; roll < 3; roll++)
		{
			column += randBoundsInclusive(state.rng, 0, 9);
		}
		if (column >= 0 && column <= 9)
		{
			return column;
		}
	}
}

void Organisation::setRaidMissions(GameState &state, StateRef<City> city)
{
	OrganisationRaid &rules = state.organisation_raid_rules;

	std::list<StateRef<Building>> ownedBuildingsList;
	for (const auto &b : buildings)
	{
		if (b->city == city)
		{
			ownedBuildingsList.push_back(b);
		}
	}

	if (ownedBuildingsList.empty())
	{
		return;
	}

	// As in the original game (UFO2P.EXE 0x92550): the missions come from a table, a row for each
	// manpower band and ten columns. Militarized organisations use 0x1277a8, the rest 0x1277c6.
	using RT = OrganisationRaid::Type;
	static const RT militaryMissions[3][10] = {
	    {RT::Treaty, RT::Incite, RT::Treaty, RT::Incite, RT::Treaty, RT::Incite, RT::Attack,
	     RT::Raid, RT::UnauthorizedVehicle, RT::Raid},
	    {RT::Treaty, RT::Incite, RT::Attack, RT::UnauthorizedVehicle, RT::Treaty, RT::Attack,
	     RT::Attack, RT::Raid, RT::Raid, RT::Storm},
	    {RT::Incite, RT::Treaty, RT::Attack, RT::UnauthorizedVehicle, RT::Raid, RT::Raid, RT::Raid,
	     RT::Storm, RT::UnauthorizedVehicle, RT::UnauthorizedVehicle}};
	static const RT otherMissions[3][10] = {
	    {RT::Treaty, RT::Treaty, RT::Treaty, RT::Treaty, RT::Incite, RT::Incite, RT::Treaty,
	     RT::Incite, RT::Treaty, RT::Raid},
	    {RT::Treaty, RT::Treaty, RT::Incite, RT::Treaty, RT::Incite, RT::Treaty, RT::Incite,
	     RT::Incite, RT::Incite, RT::Raid},
	    {RT::Treaty, RT::Incite, RT::Treaty, RT::Treaty, RT::Treaty, RT::Incite, RT::Incite,
	     RT::Attack, RT::Attack, RT::Raid}};

	for (const auto &org : state.organisations)
	{
		const StateRef<Organisation> otherOrg{&state, org.first};
		// The original never sends missions against the aliens (0x92680)
		if (otherOrg == state.getAliens())
		{
			continue;
		}
		if (isRelatedTo(otherOrg) == Relation::Hostile)
		{
			// every time (for every hostile org) pick a new building
			const auto sourceBuilding = pickRandom(state.rng, ownedBuildingsList);
			if (!sourceBuilding)
			{
				continue;
			}

			// The original has 10 mission slots for the whole city (0x92340)
			int pending = 0;
			for (const auto &o : state.organisations)
			{
				auto it = o.second->raid_missions.find(city);
				if (it != o.second->raid_missions.end())
				{
					pending += static_cast<int>(it->second.size());
				}
			}

			if (pending < OrganisationRaid::MAX_PENDING_MISSIONS &&
			    std::max(1.0f, long_term_relations[otherOrg] - current_relations[otherOrg]) >
			        randBoundsInclusive(state.rng, 0, rules.nextRaidTimer))
			{
				rules.nextRaidTimer = 80 - 2 * state.difficulty;

				const StateRef<Building> targetBuilding = otherOrg->pickRandomBuilding(state, city);
				if (!targetBuilding)
				{
					continue;
				}

				const uint64_t missionTime =
				    state.gameTime.getTicks() + randBoundsInclusive(state.rng, 50, 1250) *
				                                    static_cast<uint64_t>(TICKS_PER_MINUTE);

				// calculate manpower available and probability of raid success
				const float targetGuards = otherOrg->average_guards * otherOrg->average_guards *
				                           targetBuilding->currentWorkforce;

				// make sure it's not 0 (in case of X-Com)
				const float guardRatio = average_guards * average_guards *
				                         sourceBuilding->currentWorkforce /
				                         std::max(1.0f, targetGuards);

				// Row (0x92797): weaker than the target, up to twice as strong, or stronger.
				// Megapol never uses the strongest row.
				int row = 0;
				if (guardRatio >= 1)
				{
					row = guardRatio > 2 && id != "ORG_MEGAPOL" ? 2 : 1;
				}
				const RT mission = (militarized ? militaryMissions
				                                : otherMissions)[row][rollRaidMissionColumn(state)];

				if (mission != OrganisationRaid::Type::None)
				{
					raid_missions[city].emplace_back(missionTime, mission, targetBuilding);
				}
			}
			else
			{
				// timer didn't trigger, increase the chance
				rules.nextRaidTimer--;
			}
		}
	}
}

void Organisation::updateMissions(GameState &state)
{
	if (state.getPlayer().id == id)
	{
		return;
	}
	StateRef<Organisation> currentOrg{&state, id};
	auto &raidMissions = raid_missions[state.current_city];
	auto it = raidMissions.begin();
	while (it != raidMissions.end())
	{
		if (it->time < state.gameTime.getTicks())
		{
			// Raid missions are one-time only, erase if triggered
			it->execute(state, state.current_city, currentOrg);
			it = raidMissions.erase(it);
		}
		else
		{
			++it;
		}
	}
#ifdef DEBUG_TURN_OFF_ORG_MISSIONS
	return;
#endif
	for (auto &m : recurring_missions[state.current_city])
	{
		if (m.time < state.gameTime.getTicks())
		{
			m.execute(state, state.current_city, currentOrg);
		}
	}
	// Find all idle rescue-capable craft
	std::vector<StateRef<Vehicle>> rescueTransports;
	for (auto &v : state.vehicles)
	{
		if (v.second->owner.id == id && v.second->missions.empty() &&
		    v.second->type->canRescueCrashed)
		{
			rescueTransports.emplace_back(&state, v.first);
		}
	}
	if (rescueTransports.empty())
	{
		return;
	}
	// Victims already claimed by a RecoverVehicle mission, so two rescuers already dispatched
	// (or dispatched earlier in this loop) never chase the same target
	std::set<UString> claimedVictims;
	for (auto &r : state.vehicles)
	{
		for (auto &m : r.second->missions)
		{
			if (m.type == VehicleMission::MissionType::RecoverVehicle)
			{
				claimedVictims.insert(m.targetVehicle.id);
			}
		}
	}
	// Dispatch every idle rescue craft this call, instead of just the first one
	for (auto &rescueTransport : rescueTransports)
	{
		StateRef<Vehicle> target;
		// Rescue owned
		for (auto &v : state.vehicles)
		{
			if (v.second->city == rescueTransport->city && v.second->owner.id == id &&
			    claimedVictims.find(v.first) == claimedVictims.end() &&
			    VehicleMission::canRecoverVehicle(state, *rescueTransport, *v.second))
			{
				target = {&state, v.first};
				break;
			}
		}
		// Rescue allies but not aliens
		if (!target)
		{
			for (auto &v : state.vehicles)
			{
				if (v.second->city == rescueTransport->city &&
				    v.second->owner != state.getAliens() && v.second->owner.id != id &&
				    isRelatedTo(v.second->owner) == Relation::Allied &&
				    claimedVictims.find(v.first) == claimedVictims.end() &&
				    VehicleMission::canRecoverVehicle(state, *rescueTransport, *v.second))
				{
					target = {&state, v.first};
					break;
				}
			}
		}
		if (target)
		{
			rescueTransport->setMission(
			    state, VehicleMission::recoverVehicle(state, *rescueTransport, target));
			rescueTransport->addMission(
			    state, VehicleMission::gotoBuilding(state, *rescueTransport), true);
			claimedVictims.insert(target.id);
		}
	}
}

namespace
{
// An agent waiting to be hired by X-COM
bool isApplicant(GameState &state, const Agent &a)
{
	return a.owner != state.getPlayer() &&
	       a.owner->hirableAgentTypes.find(a.type) != a.owner->hirableAgentTypes.end();
}

// How many more agents of this role X-COM's staff and applicants together can grow by: the
// original (UFO2P.EXE 0x784a0) allows 100 soldiers and 50 of each kind of scientist
int roomForStaff(GameState &state, AgentType::Role role)
{
	int limit = role == AgentType::Role::Soldier ? 100 : 50;
	int count = 0;
	for (auto &a : state.agents)
	{
		if (a.second->type->role == role && !a.second->isDead() &&
		    (a.second->owner == state.getPlayer() || isApplicant(state, *a.second)))
		{
			count++;
		}
	}
	return std::max(0, limit - count);
}
} // namespace

void Organisation::updateLeavingApplicants(GameState &state)
{
	// As in the original game (UFO2P.EXE 0x7a5d0): each day, for each role, rand(0..n/3+1) of the
	// n applicants give up, the longest waiting first
	for (auto role : {AgentType::Role::Soldier, AgentType::Role::Physicist,
	                  AgentType::Role::BioChemist, AgentType::Role::Engineer})
	{
		std::vector<std::pair<UString, sp<Agent>>> applicants;
		for (auto &a : state.agents)
		{
			if (a.second->type->role == role && !a.second->isDead() &&
			    isApplicant(state, *a.second))
			{
				applicants.emplace_back(a.first, a.second);
			}
		}
		// Agent IDs count up (AGENT_9, AGENT_10), so the shortest and then lowest ID has waited
		// longest
		std::sort(applicants.begin(), applicants.end(),
		          [](const auto &x, const auto &y)
		          {
			          return x.first.size() != y.first.size() ? x.first.size() < y.first.size()
			                                                  : x.first < y.first;
		          });
		int leaving = randBoundsInclusive(state.rng, 0, (int)applicants.size() / 3 + 1);
		for (int i = 0; i < leaving && i < (int)applicants.size(); i++)
		{
			applicants[i].second->die(state, true);
			applicants[i].second->handleDeath(state);
		}
	}
}

void Organisation::updateHirableAgents(GameState &state)
{
	if (hirableAgentTypes.empty())
	{
		return;
	}
	StateRef<Building> hireeLocation;
	if (state.getCivilian().id == this->id)
	{
		std::vector<StateRef<Building>> buildingsWithoutBases;
		for (auto &b : state.cities["CITYMAP_HUMAN"]->buildings)
		{
			if (!b->base_layout)
				buildingsWithoutBases.emplace_back(b);
		}
		if (buildingsWithoutBases.empty())
		{
			LogError("Cannot spawn new hirable agent - No building without base?");
		}
		hireeLocation = pickRandom(state.rng, buildingsWithoutBases);
	}
	else
	{
		if (buildings.empty())
		{
			LogDebug("Organization {0} has no buildings. No agents generated.", this->name);
			return;
		}
		hireeLocation = pickRandom(state.rng, buildings);
	}
	// Applicants leave in updateLeavingApplicants()
	for (auto &entry : hirableAgentTypes)
	{
		// As in the original game (UFO2P.EXE 0x7a5d0), relations don't change how many recruits
		// come forward: each day brings rand(0..3) new humans of each role (1.5 on average) and
		// rand(0..1) hybrids and androids (0.5). Hybrids and androids, the agents not available at
		// the game start, only come while the Mutant Alliance or S.E.L.F. is at least neutral
		// (relation 0 or more) to X-COM. The daily average is shared out between all the
		// organisations that offer the type, one roll per possible recruit.
		int newAgentsCount{0};
		bool special = !entry.first->availableAtTheGameStart;
		if (!special || this->getRelationTo(state.getPlayer()) >= 0.0f)
		{
			int rolls = 0;
			for (auto &o : state.organisations)
			{
				// Organisations without buildings have nowhere to offer recruits
				if (o.second->buildings.empty() && o.first != state.getCivilian().id)
				{
					continue;
				}
				auto it = o.second->hirableAgentTypes.find(entry.first);
				if (it != o.second->hirableAgentTypes.end())
				{
					rolls += it->second.second;
				}
			}
			// Chance per roll, out of 1000
			int chance = rolls > 0 ? (special ? 500 : 1500) / rolls : 0;
			for (int i = 0; i < entry.second.second; i++)
			{
				if (randBoundsExclusive(state.rng, 0, 1000) < chance)
				{
					newAgentsCount++;
				}
			}
		}
		// The original keeps X-COM's staff and applicants of each role within a limit
		newAgentsCount = std::min(newAgentsCount, roomForStaff(state, entry.first->role));
		for (int i = 0; i < newAgentsCount; i++)
		{
			auto a = state.agent_generator.createAgent(state, {&state, id}, entry.first);
			// Strip them of default equipment
			while (!a->equipment.empty())
			{
				a->removeEquipment(state, a->equipment.front());
			}
			a->homeBuilding = hireeLocation;
			a->city = hireeLocation->city;
			a->enterBuilding(state, hireeLocation);
		}
	}
}

void Organisation::updateInfiltration(GameState &state)
{
	StateRef<Organisation> org = {&state, id};
	if (org == state.getPlayer() || org == state.getAliens())
	{
		return;
	}

	if (org->takenOver)
	{
		org->infiltrationValue = 200;
		return;
	}

	// As in the original game (UFO2P.EXE 0x6fd20, hourly): the aliens in the org's buildings add
	// to its infiltration, divided by 42 - difficulty, and it falls by 1 every other hour
	int divizor = 42 - state.difficulty;

	// Calculate infiltration modifier
	int infiltrationModifier = 0;
	for (auto &b : buildings)
	{
		int infiltrationBuilding = 0;
		for (auto alien : b->current_crew)
		{
			infiltrationBuilding += alien.second * alien.first->infiltrationSpeed;
		}
		infiltrationBuilding *= b->function->infiltrationSpeed * org->infiltrationSpeed;
		infiltrationModifier += infiltrationBuilding;
	}
	infiltrationModifier /= divizor;
	if (state.gameTime.getHours() % 2)
	{
		infiltrationModifier--;
	}
	org->infiltrationValue = clamp(org->infiltrationValue + infiltrationModifier, 0, 200);
}

float Organisation::updateRelations(StateRef<Organisation> &playerOrg)
{
	float playerRelationshipDelta = 0.0;
	for (auto &pair : current_relations)
	{
		float &previous_value = previous_relations[pair.first];

		if (pair.first == playerOrg)
		{
			playerRelationshipDelta = pair.second - previous_value;
		}
		previous_value = pair.second;
	}
	return playerRelationshipDelta;
}

void Organisation::updateDailyInfiltrationHistory()
{
	// The original keeps 55 days besides the current value (UFO2P.EXE 0x6fdd0)
	infiltrationHistory.push_front(this->infiltrationValue);
	while (infiltrationHistory.size() > INFILTRATION_HISTORY_DAYS)
	{
		infiltrationHistory.pop_back();
	}
}

void Organisation::updateTakeOver(GameState &state, unsigned int ticks)
{
	ticksTakeOverAttemptAccumulated += ticks;
	while (ticksTakeOverAttemptAccumulated >= TICKS_PER_TAKEOVER_ATTEMPT)
	{
		ticksTakeOverAttemptAccumulated -= TICKS_PER_TAKEOVER_ATTEMPT;
		takeOver(state);
	}
}

void Organisation::updateVehicleAgentPark(GameState &state)
{
	// Check that org owns a building
	bool found = false;
	for (auto &b : buildings)
	{
		if (b->city.id != "CITYMAP_HUMAN")
		{
			continue;
		}
		found = true;
		break;
	}
	if (!found)
	{
		return;
	}

	// if (agentPark > 0)
	//{
	//	int countAgents = 0;
	//	for (auto &a : state.agents)
	//	{
	//		if (a.second->owner.id == id)
	//		{
	//			countAgents++;
	//		}
	//	}
	//	std::list<sp<Building>> buildingsRandomizer;
	//	for (auto &b : state.cities["CITYMAP_HUMAN"]->buildings)
	//	{
	//		if (b->owner.id != id)
	//		{
	//			continue;
	//		}
	//		buildingsRandomizer.push_back(b.getSp());
	//	}
	//	sp<Building> building = pickRandom(state.rng, buildingsRandomizer);
	//	while (countAgents < agentPark)
	//	{
	//		auto agent = state.agent_generator.createAgent(state, {&state, id},
	//		                                               {&state, "AGENTTYPE_BUILDING_SECURITY"});
	//		agent->homeBuilding = {&state, building};
	//		agent->city = agent->homeBuilding->city;
	//		agent->enterBuilding(state, agent->homeBuilding);

	//		countAgents++;
	//	}
	//}

	for (auto &entry : vehiclePark)
	{
		int countVehicles = 0;
		for (auto &v : state.vehicles)
		{
			if (v.second->owner.id == id && v.second->type == entry.first)
			{
				countVehicles++;
			}
		}
		bool spaceLiner = false;
		for (auto m : recurring_missions[{&state, "CITYMAP_HUMAN"}])
		{
			if (m.pattern.target == MissionPattern::Target::ArriveFromSpace ||
			    m.pattern.target == MissionPattern::Target::DepartToSpace)
			{
				if (m.pattern.allowedTypes.find(entry.first) != m.pattern.allowedTypes.end())
				{
					spaceLiner = true;
					break;
				}
			}
		}
		while (countVehicles < entry.second)
		{
			// FIXME: Check if org has funds before buying vehicle

			std::list<StateRef<Building>> buildingsRandomizer;

			if (spaceLiner)
			{
				buildingsRandomizer = state.cities["CITYMAP_HUMAN"]->spaceports;
			}
			else
			{
				for (auto &b : buildings)
				{
					if (b->city.id != "CITYMAP_HUMAN")
					{
						continue;
					}
					// Aim for at least 8 vehicles per building
					for (auto i = 0; i <= std::max(0, 8 - (int)b->currentVehicles.size()); i++)
					{
						buildingsRandomizer.emplace_back(b);
					}
				}
			}

			StateRef<Building> building = pickRandom(state.rng, buildingsRandomizer);

			auto v = building->city->placeVehicle(state, entry.first, {&state, id}, building);
			v->homeBuilding = {&state, building};

			countVehicles++;
		}
	}
}

int Organisation::buyCombatVehicles(GameState &state)
{
	if (vehicleShoppingList.empty())
	{
		return 0;
	}
	std::list<StateRef<Building>> homes;
	for (auto &b : buildings)
	{
		if (b->city.id != "CITYMAP_HUMAN")
		{
			continue;
		}
		// Aim for at least 8 vehicles per building, as with the rest of the vehicle park
		for (auto i = 0; i <= std::max(0, 8 - (int)b->currentVehicles.size()); i++)
		{
			homes.emplace_back(b);
		}
	}
	if (homes.empty())
	{
		return 0;
	}

	// Every organisation it is hostile to (bar the aliens and the civilians) raises the share
	int percent = vehicleBudgetPercent;
	for (auto &o : state.organisations)
	{
		if (o.first == id || o.first == state.getAliens().id || o.first == state.getCivilian().id)
		{
			continue;
		}
		if (getRelationTo({&state, o.first}) <= VEHICLE_BUY_ENEMY_RELATION)
		{
			percent += VEHICLE_BUY_PERCENT_PER_ENEMY;
		}
	}
	if (balance <= 0 || percent <= 0)
	{
		return 0;
	}
	int64_t budget = (int64_t)balance * percent / 100;
	const int64_t startingBudget = budget;

	// The limit counts only the craft in stock at home: the original keeps a count per type
	// that a launch takes one from and a return puts one back (0x170ec0; 0x5c616, 0x5f583), so
	// craft out in the city don't count
	std::map<StateRef<VehicleType>, int> owned;
	for (auto &v : state.vehicles)
	{
		if (v.second->owner.id == id && v.second->currentBuilding)
		{
			owned[v.second->type]++;
		}
	}

	for (int pick = 0; pick < VEHICLE_BUY_PICKS; pick++)
	{
		auto type =
		    vehicleShoppingList[randBoundsExclusive(state.rng, 0, (int)vehicleShoppingList.size())];
		auto limit = vehicleBuyLimit.find(type);
		if (limit == vehicleBuyLimit.end() || owned[type] >= limit->second)
		{
			continue;
		}
		int price = 0;
		auto economy = state.economy.find(type.id);
		if (economy != state.economy.end())
		{
			price = economy->second.currentPrice > 0 ? economy->second.currentPrice
			                                         : economy->second.basePrice;
		}
		if (budget < price)
		{
			continue;
		}
		budget -= price;
		owned[type]++;

		StateRef<Building> building = pickRandom(state.rng, homes);
		auto v = building->city->placeVehicle(state, type, {&state, id}, building);
		v->homeBuilding = {&state, building};
	}

	const int spent = (int)(startingBudget - budget);
	balance -= spent;
	return spent;
}

float Organisation::getRelationTo(const StateRef<Organisation> &other) const
{
	if (other == this)
	{
		// Assume maximum relations
		return 100.0f;
	}
	float x;

	auto it = this->current_relations.find(other);
	if (it == this->current_relations.end())
	{
		x = 0;
	}
	else
	{
		x = it->second;
	}
	return x;
}

void Organisation::adjustRelationTo(GameState &state, StateRef<Organisation> other, float value,
                                    bool applyReputationRipple)
{
	StateRef<Organisation> thisOrg{&state, id};
	current_relations[other] = clamp(current_relations[other] + value, -100.0f, 100.0f);

	// The ripple never runs mid-battle (relations should not visibly flip while a fight is in
	// progress), and only when the caller opts in - most adjustRelationTo() calls are narrative
	// nudges that should not cascade into every other org's standing.
	if (applyReputationRipple && !state.current_battle)
	{
		// Ally ripple: every other org (bar X-COM, which only ever follows the mirror below)
		// reacts to this change in proportion to how much it likes us, with extra damping if it
		// dislikes us. The ripple uses the raw requested delta, not the amount actually applied
		// after clamping.
		StateRef<Organisation> playerOrg = state.getPlayer();
		for (auto &pair : state.organisations)
		{
			StateRef<Organisation> k{&state, pair.first};
			if (k == thisOrg || k == other || k == playerOrg)
			{
				continue;
			}
			float allyFactor = pair.second->getRelationTo(thisOrg) / 2.0f;
			if (allyFactor < 0.0f)
			{
				allyFactor /= 2.0f;
			}
			float ripple = (allyFactor * value) / 100.0f;
			float rippled = pair.second->getRelationTo(other) + ripple;
			// The original silently drops the ripple if it would cross a boundary, rather than
			// clamping it to the boundary.
			if (rippled > -100.0f && rippled < 100.0f)
			{
				pair.second->current_relations[other] = rippled;
			}
		}
	}

	// X-COM and the Aliens are always at war, and X-COM's relation to everyone else always
	// mirrors what that org thinks of X-COM. This runs unconditionally, even mid-battle.
	StateRef<Organisation> playerOrg = state.getPlayer();
	StateRef<Organisation> alienOrg = state.getAliens();
	if (thisOrg == playerOrg || other == playerOrg)
	{
		playerOrg->current_relations[alienOrg] = -100.0f;
		alienOrg->current_relations[playerOrg] = -100.0f;
		for (auto &pair : state.organisations)
		{
			StateRef<Organisation> k{&state, pair.first};
			if (k == playerOrg)
			{
				continue;
			}
			playerOrg->current_relations[k] = pair.second->getRelationTo(playerOrg);
		}
	}
}

void Organisation::establishRelation(StateRef<Organisation> other, float relation)
{
	current_relations[other] = relation;
	long_term_relations[other] = relation;
}

Organisation::Relation Organisation::isRelatedTo(const StateRef<Organisation> &other) const
{
	return getRelationBand(this->getRelationTo(other));
}

Organisation::Relation Organisation::isLongTermRelatedTo(const StateRef<Organisation> &other) const
{
	if (other == this)
	{
		return Relation::Allied;
	}
	auto it = long_term_relations.find(other);
	return getRelationBand(it == long_term_relations.end() ? getRelationTo(other) : it->second);
}

UString Organisation::getRelationText(const StateRef<Organisation> &other) const
{
	// As in the original game (UFO2P.EXE 0x93c60): the text names the long-term relation, with
	// "formerly" when the current relation has left that band
	const bool former = isRelatedTo(other) != isLongTermRelatedTo(other);
	UString text;
	switch (isLongTermRelatedTo(other))
	{
		case Relation::Allied:
			text = former ? tr("{0}: formerly allied with: {1}") : tr("{0}: allied with: {1}");
			break;
		case Relation::Friendly:
			text = former ? tr("{0}: formerly friendly with: {1}") : tr("{0}: friendly with: {1}");
			break;
		case Relation::Neutral:
			text =
			    former ? tr("{0}: formerly neutral towards: {1}") : tr("{0}: neutral towards: {1}");
			break;
		case Relation::Unfriendly:
			text = former ? tr("{0}: formerly unfriendly towards: {1}")
			              : tr("{0}: unfriendly towards: {1}");
			break;
		case Relation::Hostile:
			text =
			    former ? tr("{0}: formerly hostile towards: {1}") : tr("{0}: hostile towards: {1}");
			break;
	}
	return format(text, name, other->name);
}

Organisation::Relation Organisation::getRelationBand(float x)
{
	// As in the original game (UFO2P.EXE 0x940e0): allied above 74, friendly above 24, neutral
	// above -25, unfriendly above -50, hostile at -50 or below
	if (x <= -50)
	{
		return Relation::Hostile;
	}
	else if (x <= -25)
	{
		return Relation::Unfriendly;
	}
	else if (x < 25)
	{
		return Relation::Neutral;
	}
	else if (x < 75)
	{
		return Relation::Friendly;
	}
	else
	{
		return Relation::Allied;
	}
}

bool Organisation::isPositiveTo(const StateRef<Organisation> &other) const
{
	float x = this->getRelationTo(other);
	return x >= 0;
}

bool Organisation::isNegativeTo(const StateRef<Organisation> &other) const
{
	float x = this->getRelationTo(other);
	return x < 0;
}

/**
 * Calculate the cost of a bribe
 * @param state - GameState
 * @param other - other organisation
 * @return - minimum sum of the bribe
 */
int Organisation::costOfBribeBy(GameState &state, const StateRef<Organisation> &other) const
{
	// As in the original game (UFO2P.EXE 0x9789b). An organisation that can't be bribed asks
	// for one more than the briber has (0x9793c).
	if (!canBeBribed(state))
	{
		return other->balance + 1;
	}
	const int improvement = bribeImprovementFor(other);
	if (improvement == 0)
	{
		return 0;
	}
	const int wealth = clamp(std::abs(balance), 1000, 400000) / 10;
	return improvement * (state.difficulty + 1) * wealth / 100 + state.difficulty * 3000 + 5000;
}

int Organisation::bribeImprovementFor(const StateRef<Organisation> &other) const
{
	const float x = getRelationTo(other);
	const Relation band = getRelationBand(x);
	if (band == Relation::Allied)
	{
		return 0;
	}
	int improvement = 5;
	while (getRelationBand(x + improvement) == band)
	{
		improvement += 5;
	}
	return improvement;
}

bool Organisation::canBeBribed(GameState &state) const
{
	// Not once taken over, nor while allied with the aliens (0x922b0 against 75)
	return !takenOver && getRelationTo(state.getAliens()) < 75.0f;
}

void Organisation::cancelMissionsAgainst(const StateRef<Organisation> &other)
{
	// The original's missions name a building (codes 1-7) or an organisation (8-10); a mission
	// here always names a building, owned by the target
	for (auto &city : raid_missions)
	{
		city.second.remove_if([&other](const RaidMission &mission)
		                      { return mission.target && mission.target->owner == other; });
	}
}

/**
 * Calculate the diplomatic rift offer amount
 * @param state - GameState
 * @param other - other organisation
 * @return - sum offered
 */
int Organisation::diplomaticRiftOffer(GameState &state, const StateRef<Organisation> &other) const
{
	float relationship = this->getRelationTo(other);

	// Organization won't offer this if relationship is good already
	if (relationship > 25)
	{
		return 0;
	}

	const int difficultyMod = state.difficulty + 1;
	const int randomValue = randBoundsInclusive(state.rng, 0, (difficultyMod + 1) * 2000);

	// As in the original game (UFO2P.EXE 0x97218)
	const int wealth = clamp(std::abs(balance), 1000, 400000) / 10;
	return std::max(-static_cast<int>(relationship) / 2, 1) * difficultyMod * wealth / 100 +
	       difficultyMod * 1000 + randomValue;
}

/**
 * The organisation is bribed by other org
 * @param state - GameState
 * @param other - other organisation
 * @param bribe - sum of the bribe
 * @return - true/false if success/fail
 */
bool Organisation::bribedBy(GameState &state, StateRef<Organisation> other, int bribe)
{
	if (bribe <= 0 || other->balance < bribe || !canBeBribed(state) ||
	    bribe < costOfBribeBy(state, other))
	{
		return false;
	}
	const int improvement = bribeImprovementFor(other);
	if (improvement == 0)
	{
		return false;
	}

	// As in the original game (UFO2P.EXE 0x97d83): the organisation's relation rises, at most to
	// 100, and the briber's relation to it is raised to match if it was lower
	StateRef<Organisation> currentOrg{&state, id};
	const float newValue = std::min(getRelationTo(other) + improvement, 100.0f);
	current_relations[other] = newValue;
	if (other->getRelationTo(currentOrg) < newValue)
	{
		other->current_relations[currentOrg] = newValue;
	}

	balance += bribe;
	other->balance -= bribe;
	cancelMissionsAgainst(other);
	return true;
}

/**
 * The organisation accepts the payment it asked for in a diplomatic rift
 * @param other - other organisation
 * @param bribe - sum paid by other org
 */
void Organisation::signTreatyWith(GameState &state, StateRef<Organisation> other, int bribe)
{
	if (bribe <= 0)
	{
		return;
	}

	// As in the original game (UFO2P.EXE 0x976b0): a negative relation goes to 0, otherwise it
	// rises by 25. The rift is only offered below 25, so this stays under 50. Only this
	// organisation's relation changes; the long-term one was re-based when it asked.
	const float myRelation = getRelationTo(other);
	current_relations[other] = myRelation < 0 ? 0.0f : myRelation + 25.0f;

	balance += bribe;
	other->balance -= bribe;
	cancelMissionsAgainst(other);
}

template <>
sp<Organisation> StateObject<Organisation>::get(const GameState &state, const UString &id)
{
	auto it = state.organisations.find(id);
	if (it == state.organisations.end())
	{
		LogError("No organisation matching ID \"{0}\"", id);
		return nullptr;
	}
	return it->second;
}

template <> const UString &StateObject<Organisation>::getPrefix()
{
	static UString prefix = "ORG_";
	return prefix;
}
template <> const UString &StateObject<Organisation>::getTypeName()
{
	static UString name = "Organisation";
	return name;
}
Organisation::RaidMission::RaidMission(uint64_t when, OrganisationRaid::Type type,
                                       StateRef<Building> building)
    : time(when), type(type), target(building)
{
}

void Organisation::RaidMission::execute(GameState &state, StateRef<City> city,
                                        StateRef<Organisation> owner)
{
	switch (type)
	{
		case OrganisationRaid::Type::Attack:
		{
			// The original skips an attack on an X-COM building (UFO2P.EXE 0x929fe)
			if (target->owner == state.player)
			{
				break;
			}
			target->owner->adjustRelationTo(state, owner, -5.0f);
			owner->adjustRelationTo(state, target->owner, +2.0f);
			fw().pushEvent(
			    new GameBuildingEvent(GameEventType::OrganisationAttackBuilding, target, owner));
		}
		break;
		case OrganisationRaid::Type::Raid:
		{
			if (target->owner == state.player && target->base)
			{
				// Destroy base if its empty
				if (target->currentAgents.empty())
				{
					target->base->die(state, false);
				}
				else
				{
					fw().pushEvent(
					    new GameDefenseEvent(GameEventType::DefendTheBase, target->base, owner));
				}
			}
			else
			{
				target->owner->adjustRelationTo(state, owner, -15.0f);
				owner->adjustRelationTo(state, target->owner, +7.0f);
				fw().pushEvent(
				    new GameBuildingEvent(GameEventType::OrganisationRaidBuilding, target, owner));
			}
		}
		break;
		case OrganisationRaid::Type::Storm:
		{
			if (target->owner == state.player && target->base)
			{
				// Destroy base if its empty
				if (target->currentAgents.empty())
				{
					target->base->die(state, false);
				}
				else
				{
					fw().pushEvent(
					    new GameDefenseEvent(GameEventType::DefendTheBase, target->base, owner));
				}
			}
			else
			{
				target->owner->adjustRelationTo(state, owner, -25.0f);
				owner->adjustRelationTo(state, target->owner, +12.0f);
				fw().pushEvent(
				    new GameBuildingEvent(GameEventType::OrganisationStormBuilding, target, owner));
			}
		}
		break;
		case OrganisationRaid::Type::UnauthorizedVehicle:
		{
			// As in the original game (UFO2P.EXE 0x92ef5): two passes, each sending one craft of
			// the first armed flyer type the organisation has more than one of
			std::map<StateRef<VehicleType>, std::vector<StateRef<Vehicle>>> availableVehicles;
			for (auto &b : owner->buildings)
			{
				if (b->city != city)
				{
					continue;
				}
				for (auto &v : b->currentVehicles)
				{
					if (v->owner == owner)
					{
						availableVehicles[v->type].push_back(v);
					}
				}
			}

			StateRef<Vehicle> firstVehicleSent;
			StateRef<VehicleType> lastTypeSent;
			for (int pass = 0; pass < state.organisation_raid_rules.max_attack_vehicles; pass++)
			{
				lastTypeSent.clear();
				for (auto &type : state.organisation_raid_rules.attack_vehicle_types)
				{
					auto it = availableVehicles.find(type);
					if (it == availableVehicles.end() || it->second.size() <= 1)
					{
						continue;
					}
					auto v = pickRandom(state.rng, it->second);
					it->second.erase(std::find(it->second.begin(), it->second.end(), v));
					if (!firstVehicleSent)
					{
						firstVehicleSent = v;
					}
					lastTypeSent = type;

					v->altitude = Vehicle::Altitude::High;
					v->setMission(state, VehicleMission::attackBuilding(state, *v, target));
					v->addMission(state, VehicleMission::snooze(state, *v, 10 * TICKS_PER_SECOND),
					              true);
					v->addMission(
					    state, VehicleMission::gotoBuilding(state, *v, v->currentBuilding), true);
					break;
				}
			}

			// The original gives no message when the last pass sent a police hovercar (0x93080)
			if (firstVehicleSent &&
			    !(lastTypeSent && lastTypeSent.id == "VEHICLETYPE_POLICE_HOVERCAR"))
			{
				fw().pushEvent(
				    new GameVehicleEvent(GameEventType::UnauthorizedVehicle, firstVehicleSent));
			}
		}
		break;
		case OrganisationRaid::Type::Treaty:
		{
			if (target->owner != state.player && target->owner != state.aliens)
			{
				target->owner->adjustRelationTo(state, owner,
				                                -50.0f - target->owner->getRelationTo(owner));
				owner->adjustRelationTo(state, target->owner,
				                        -50.0f - owner->getRelationTo(target->owner));
				fw().pushEvent(
				    new GameBuildingEvent(GameEventType::OrganisationTreatySigned, target, owner));
			}
		}
		break;
		case OrganisationRaid::Type::Incite:
		{
			// As in the original game (UFO2P.EXE 0x930cd): the target's relation to the
			// organisation the attacker likes least (the aliens if none is lower) drops by 25, if
			// the target likes the attacker more than it
			StateRef<Organisation> worst = state.getAliens();
			for (auto &o : state.organisations)
			{
				StateRef<Organisation> other{&state, o.first};
				if (other == state.getCivilian())
				{
					continue;
				}
				if (owner->getRelationTo(other) < owner->getRelationTo(worst))
				{
					worst = other;
				}
			}
			auto victim = target->owner;
			if (worst != owner && victim && victim != worst &&
			    victim->getRelationTo(owner) > victim->getRelationTo(worst))
			{
				victim->adjustRelationTo(state, worst, -25.0f);
			}
		}
		break;
		default: // skip if None or Unknown
			break;
	}
	return;
}

Organisation::MissionPattern::MissionPattern(uint64_t minIntervalRepeat, uint64_t maxIntervalRepeat,
                                             unsigned minAmount, unsigned maxAmount,
                                             std::set<StateRef<VehicleType>> allowedTypes,
                                             Target target, std::set<Relation> relation)
    : minIntervalRepeat(minIntervalRepeat), maxIntervalRepeat(maxIntervalRepeat),
      minAmount(minAmount), maxAmount(maxAmount), allowedTypes(allowedTypes), target(target),
      relation(relation)
{
}

void Organisation::RecurringMission::execute(GameState &state, StateRef<City> city,
                                             StateRef<Organisation> owner)
{
	time = state.gameTime.getTicks() +
	       randBoundsInclusive(state.rng, pattern.minIntervalRepeat, pattern.maxIntervalRepeat);

	int count = randBoundsInclusive(state.rng, pattern.minAmount, pattern.maxAmount);
	// Special case
	if (pattern.target == Organisation::MissionPattern::Target::ArriveFromSpace)
	{
		if (city->spaceports.empty())
		{
			LogError("No spaceports in city!?");
			return;
		}
		// Make list of functional spaceports
		std::list<StateRef<Building>> spaceports;
		std::list<sp<Vehicle>> linerList;
		for (auto &b : city->spaceports)
		{
			if (b->isAlive())
			{
				bool intactPad = false;
				for (auto &p : b->landingPadLocations)
				{
					auto scenery = city->map->getTile(p)->presentScenery;
					if (scenery && scenery->type->isLandingPad)
					{
						intactPad = true;
						break;
					}
				}
				if (intactPad)
				{
					spaceports.push_back(b);
				}
				for (auto &v : b->currentVehicles)
				{
					if (pattern.allowedTypes.find(v->type) != pattern.allowedTypes.end())
					{
						linerList.push_back(v);
					}
				}
			}
		}
		if (spaceports.empty())
		{
			return;
		}
		/* FIXME:
		 *  This limits the total number of space liners that can be
		 *  sent from space. This should be removed when the proper economy
		 *  is working as this would limit the amount of raw materials that
		 *  come into the city.
		 */
		if (linerList.size() > maxLiners)
		{
			return;
		}
		auto linerType = pickRandom(state.rng, pattern.allowedTypes);
		auto liner = city->placeVehicle(state, linerType, owner,
		                                VehicleMission::getRandomMapEdgeCoordinates(state, city));

		auto building = pickRandom(state.rng, spaceports);
		liner->homeBuilding = building;
		liner->setMission(state, VehicleMission::gotoBuilding(state, *liner));
		return;
	}
	// Compile list of matching buildings with vehicles
	std::map<sp<Building>, std::list<StateRef<Vehicle>>> availableVehicles;
	for (auto &b : owner->buildings)
	{
		if (b->city != city)
		{
			continue;
		}

		for (auto &v : b->currentVehicles)
		{
			if (v->owner == owner &&
			    pattern.allowedTypes.find(v->type) != pattern.allowedTypes.end())
			{
				availableVehicles[b].push_back(v);
			}
		}
	}
	if (availableVehicles.empty())
	{
		// None available to take mission
		return;
	}
	std::list<sp<Building>> buildingsRandomizer;
	// Try pick one that has enough vehicles
	int maxSeenCount = 0;
	for (auto &e : availableVehicles)
	{
		if ((int)e.second.size() >= count)
		{
			buildingsRandomizer.push_back(e.first);
		}
		else if (maxSeenCount < (int)e.second.size())
		{
			maxSeenCount = (int)e.second.size();
		}
	}
	// Pick one with highest count
	if (buildingsRandomizer.empty())
	{
		count = maxSeenCount;
		for (auto &e : availableVehicles)
		{
			if ((int)e.second.size() == maxSeenCount)
			{
				buildingsRandomizer.push_back(e.first);
			}
		}
	}
	auto sourceBuilding = pickRandom(state.rng, buildingsRandomizer);

	// Special case
	if (pattern.target == Organisation::MissionPattern::Target::DepartToSpace)
	{
		auto v = availableVehicles[sourceBuilding].front();
		availableVehicles[sourceBuilding].pop_front();
		v->setMission(state, VehicleMission::departToSpace(state, *v));
		return;
	}

	// Pick destination building
	buildingsRandomizer.clear();
	for (auto &b : city->buildings)
	{
		if (b.getSp() == sourceBuilding)
		{
			continue;
		}
		// Check if building fits
		switch (pattern.target)
		{
			case Organisation::MissionPattern::Target::Owned:
				if (b->owner == owner)
				{
					break;
				}
				continue;
			case Organisation::MissionPattern::Target::OwnedOrOther:
			case Organisation::MissionPattern::Target::Other:
				if (b->owner == owner)
				{
					if (pattern.target == Organisation::MissionPattern::Target::OwnedOrOther)
					{
						break;
					}
					else
					{
						continue;
					}
				}
				if (pattern.relation.empty())
				{
					break;
				}
				if (pattern.relation.find(owner->isRelatedTo(b->owner)) != pattern.relation.end())
				{
					break;
				}
				continue;
			case Organisation::MissionPattern::Target::ArriveFromSpace:
			case Organisation::MissionPattern::Target::DepartToSpace:
				LogError("Impossible to arrive/depart at this point?");
				return;
		}
		buildingsRandomizer.push_back(b.getSp());
	}
	if (buildingsRandomizer.empty())
	{
		return;
	}

	auto destBuilding = pickRandom(state.rng, buildingsRandomizer);

	// Do it
	while (count-- > 0)
	{
		auto v = availableVehicles[sourceBuilding].front();
		availableVehicles[sourceBuilding].pop_front();
		v->setMission(state,
		              VehicleMission::gotoBuilding(state, *v, {&state, destBuilding}, false));
		// Come back if we are going to another org
		if (destBuilding->owner != owner)
		{
			v->addMission(state, VehicleMission::snooze(state, *v, 10 * TICKS_PER_SECOND), true);
			v->addMission(state, VehicleMission::gotoBuilding(state, *v, {&state, sourceBuilding}),
			              true);
		}
	}
	return;
}

Organisation::RecurringMission::RecurringMission(uint64_t next, uint64_t minIntervalRepeat,
                                                 uint64_t maxIntervalRepeat, unsigned minAmount,
                                                 unsigned maxAmount,
                                                 std::set<StateRef<VehicleType>> allowedTypes,
                                                 MissionPattern::Target target,
                                                 std::set<Relation> relation)
    : time(next)
{
	pattern = {minIntervalRepeat, maxIntervalRepeat, minAmount, maxAmount, allowedTypes, target,
	           relation};
}
}; // namespace OpenApoc
