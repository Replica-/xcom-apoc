#include "framework/data.h"
#include "framework/framework.h"
#include "game/state/gamestate.h"
#include "game/state/rules/city/ufopaedia.h"
#include "library/strings_format.h"
#include "tools/extractors/common/ufo2p.h"
#include "tools/extractors/extractors.h"

#define ORG_XCOM 0
#define ORG_ALIENS 1
#define ORG_MEGAPOL 3
#define ORG_TRANSTELLAR 9
#define ORG_PSYKE 20
#define ORG_DIABLO 21
#define ORG_OSIRON 22
#define ORG_CIVILIAN 27

namespace OpenApoc
{

void InitialGameStateExtractor::extractOrganisations(GameState &state) const
{
	auto &data = this->ufo2p;
	LogInfo("Number of org strings: {0}", data.organisation_names->readStrings.size());
	LogInfo("Number of orgs: {0}", (unsigned)data.organisation_data->count());

	// Organisations

	for (unsigned i = 0; i < data.organisation_data->count(); i++)
	{
		auto o = mksp<Organisation>();

		auto odata = data.organisation_data->get(i);
		auto rdata = data.organisation_starting_relationships_data->get(i);

		UString id = data.getOrgId(i);

		o->name = data.organisation_names->get(i);
		o->id = id;

		auto ped = format("{0}{1}", UfopaediaEntry::getPrefix(),
		                  canon_string(data.organisation_names->get(i)));
		o->ufopaedia_entry = {&state, ped};

		o->balance = odata.starting_funds;
		o->income = odata.starting_funding;
		o->tech_level = odata.starting_tech_level + 1;
		o->average_guards = odata.average_guards;
		o->rebuildingRate = odata.rebuilding_rate;

		// "Civilian" organisation has no loot entry and icon
		if (i == ORG_CIVILIAN)
		{
			for (int k = 0; k < 3; k++)
			{
				Organisation::LootPriority priority;
				switch (k)
				{
					case 0:
						priority = Organisation::LootPriority::A;
						break;
					case 1:
						priority = Organisation::LootPriority::B;
						break;
					case 2:
						priority = Organisation::LootPriority::C;
						break;
				}
				for (int j = 0; j < 5; j++)
				{
					o->loot[priority].push_back(nullptr);
				}
			}
		}
		else
		{
			o->icon = fw().data->loadImage(format("PCK:xcom3/ufodata/vs_icon.pck:xcom3/ufodata/"
			                                      "vs_icon.tab:{0}:xcom3/ufodata/pal_01.dat",
			                                      91 + i));

			auto ldata = data.organisation_raid_loot_data->get(i);

			for (int k = 0; k < 3; k++)
			{
				Organisation::LootPriority priority;
				switch (k)
				{
					case 0:
						priority = Organisation::LootPriority::A;
						break;
					case 1:
						priority = Organisation::LootPriority::B;
						break;
					case 2:
						priority = Organisation::LootPriority::C;
						break;
				}
				for (int j = 0; j < 5; j++)
				{
					if (ldata.loot_idx[k][j] == 0)
					{
						o->loot[priority].push_back(nullptr);
					}
					else
					{
						o->loot[priority].emplace_back(
						    &state, format("{0}{1}", AEquipmentType::getPrefix(),
						                   canon_string(data.agent_equipment_names->get(
						                       ldata.loot_idx[k][j]))));
					}
				}
			}
		}

		// infiltration
		auto idata = data.infiltration_speed_org->get(i);
		o->infiltrationSpeed = idata.speed;

		// relationship
		for (int j = 0; j < 28; j++)
		{
			StateRef<Organisation> o2 = {&state, data.getOrgId(j)};

			o->current_relations[o2] = (float)rdata.relationships[j];
			o->long_term_relations[o2] = (float)rdata.relationships[j];
		}

		// Following organizations use special table when determining raids
		if (i == ORG_MEGAPOL || i == ORG_PSYKE || i == ORG_DIABLO || i == ORG_OSIRON)
		{
			o->militarized = true;
		}

		// Done in common xml patch
		/*if (i == ORG_CIVILIAN)
		{
		    o->hirableAgentTypes[{&state, "AGENTTYPE_X-COM_QUANTUM_PHYSICIST"}] = {0,2};
		    o->hirableAgentTypes[{&state, "AGENTTYPE_X-COM_BIOCHEMIST"}] = { 0,2 };
		    o->hirableAgentTypes[{&state, "AGENTTYPE_X-COM_MECHANIC"}] = { 0,1 };
		}*/

		// Since we have 33% of agents going every day
		// And about 15 max agent pool spotted in vanilla
		// We should have average of 5 agents coming in every day
		// That would be average of 3 soldiers 1 android 1 hybrid and 5 each non-combat
		// That would be 4x 0-1 soldiers from some orgs and 0-2 from gravball, 0-2 from mutant/self,
		// and 10x 0-1 from orgs for bio,phys and engi (or more if there's less suitable orgs)

		// Park

		if (i != ORG_CIVILIAN && i != ORG_XCOM && i != ORG_ALIENS)
		{
			// Everyone except Player, Aliens and Civilians can initiate diplomacy/raids
			o->initiatesDiplomacy = true;

			auto vdata = data.vehicle_park->get(i);

			// Give all orgs some service vehicles
			o->vehiclePark[{&state, "VEHICLETYPE_CONSTRUCTION_VEHICLE"}] = 3;
			o->vehiclePark[{&state, "VEHICLETYPE_RESCUE_TRANSPORT"}] = 3;
			o->vehiclePark[{&state, "VEHICLETYPE_CIVILIAN_CAR"}] = 3;
			o->vehiclePark[{&state, "VEHICLETYPE_BLAZER_TURBO_BIKE"}] = 3;

			// Transtellar runs the city's transport, so it keeps a fleet of taxis and liners
			if (i == ORG_TRANSTELLAR)
			{
				o->providesTransportationServices = true;
				o->vehiclePark[{&state, "VEHICLETYPE_AIRTAXI"}] = 10;
				o->vehiclePark[{&state, "VEHICLETYPE_AIRTRANS"}] = 10;
				o->vehiclePark[{&state, "VEHICLETYPE_AUTOTAXI"}] = 10;
				o->vehiclePark[{&state, "VEHICLETYPE_AUTOTRANS"}] = 10;
				o->vehiclePark[{&state, "VEHICLETYPE_SPACE_LINER"}] = 6;
			}

			// Combat vehicles are bought each day (UFO2P.EXE 0x967e0). The value in this table is
			// the share of its money the organisation spends (0x127804), not a fleet size.
			o->vehicleBudgetPercent = vdata.vehiclePark;
			// Shopping lists at 0x127874, 20 entries each: the game picks with random(19), which
			// is 0 to 19 inclusive (0x5cd00), so all 20 count
			static const std::vector<std::pair<UString, int>> normalList = {
			    {"VEHICLETYPE_PHOENIX_HOVERCAR", 7},
			    {"VEHICLETYPE_HOVERBIKE", 3},
			    {"VEHICLETYPE_VALKYRIE_INTERCEPTOR", 5},
			    {"VEHICLETYPE_HAWK_AIR_WARRIOR", 5}};
			static const std::vector<std::pair<UString, int>> megapolList = {
			    {"VEHICLETYPE_POLICE_HOVERCAR", 6},      {"VEHICLETYPE_GRIFFON_AFV", 1},
			    {"VEHICLETYPE_POLICE_CAR", 5},           {"VEHICLETYPE_GRIFFON_AFV", 2},
			    {"VEHICLETYPE_VALKYRIE_INTERCEPTOR", 3}, {"VEHICLETYPE_HAWK_AIR_WARRIOR", 3}};
			// How many of each type an organisation may own (0x127914)
			static const std::map<UString, int> buyLimit = {
			    {"VEHICLETYPE_POLICE_HOVERCAR", 15},  {"VEHICLETYPE_PHOENIX_HOVERCAR", 7},
			    {"VEHICLETYPE_HOVERBIKE", 4},         {"VEHICLETYPE_VALKYRIE_INTERCEPTOR", 4},
			    {"VEHICLETYPE_HAWK_AIR_WARRIOR", 2},  {"VEHICLETYPE_POLICE_CAR", 15},
			    {"VEHICLETYPE_STORMDOG", 4},          {"VEHICLETYPE_WOLFHOUND_APC", 2},
			    {"VEHICLETYPE_BLAZER_TURBO_BIKE", 2}, {"VEHICLETYPE_GRIFFON_AFV", 1}};
			for (auto &entry : i == ORG_MEGAPOL ? megapolList : normalList)
			{
				for (int k = 0; k < entry.second; k++)
				{
					o->vehicleShoppingList.emplace_back(&state, entry.first);
				}
				o->vehicleBuyLimit[{&state, entry.first}] = buyLimit.at(entry.first);
			}

			// Missions
			// Minute shortcut
			uint64_t m = (uint64_t)TICKS_PER_MINUTE;
			// Second shortcut
			uint64_t s = (uint64_t)TICKS_PER_SECOND;
			// Relation sets
			std::set<Organisation::Relation> Allied = {Organisation::Relation::Allied};
			std::set<Organisation::Relation> NeutralPlus = {Organisation::Relation::Allied,
			                                                Organisation::Relation::Friendly,
			                                                Organisation::Relation::Neutral};
			std::set<Organisation::Relation> UnfriendlyMinus = {Organisation::Relation::Unfriendly,
			                                                    Organisation::Relation::Hostile};

			auto &missions = o->recurring_missions[{&state, "CITYMAP_HUMAN"}];
			// Agents
			/*missions.emplace_back(m, 7 * m, 13 * m, 1, 1, std::set<StateRef<VehicleType>>{{}},
			                         Organisation::MissionPattern::Target::Other);*/
			switch (vdata.vehiclePark)
			{
				// Government
				case 0:
					missions.emplace_back(
					    0, 3 * m, 7 * m, 1, 1,
					    std::set<StateRef<VehicleType>>{{&state, "VEHICLETYPE_RESCUE_TRANSPORT"}},
					    Organisation::MissionPattern::Target::OwnedOrOther);
					missions.emplace_back(0, 3 * m, 7 * m, 1, 1,
					                      std::set<StateRef<VehicleType>>{
					                          {&state, "VEHICLETYPE_CONSTRUCTION_VEHICLE"}},
					                      Organisation::MissionPattern::Target::OwnedOrOther);
					missions.emplace_back(
					    0, 2 * m, 4 * m, 1, 1,
					    std::set<StateRef<VehicleType>>{{&state, "VEHICLETYPE_CIVILIAN_CAR"},
					                                    {&state, "VEHICLETYPE_BLAZER_TURBO_BIKE"}},
					    Organisation::MissionPattern::Target::OwnedOrOther);
					break;
				// Transtellar
				case 3:
					missions.emplace_back(
					    50 * s, 2 * m, 6 * m, 1, 1,
					    std::set<StateRef<VehicleType>>{{&state, "VEHICLETYPE_SPACE_LINER"}},
					    Organisation::MissionPattern::Target::DepartToSpace);
					missions.emplace_back(
					    22 * s, 2 * m, 6 * m, 1, 1,
					    std::set<StateRef<VehicleType>>{{&state, "VEHICLETYPE_SPACE_LINER"}},
					    Organisation::MissionPattern::Target::ArriveFromSpace);
					missions.emplace_back(
					    0, 5 * m, 11 * m, 1, 1,
					    std::set<StateRef<VehicleType>>{{&state, "VEHICLETYPE_AUTOTRANS"}},
					    Organisation::MissionPattern::Target::Other, NeutralPlus);
					missions.emplace_back(
					    0, 5 * m, 11 * m, 1, 3,
					    std::set<StateRef<VehicleType>>{{&state, "VEHICLETYPE_AIRRANS"}},
					    Organisation::MissionPattern::Target::Other, NeutralPlus);
					break;
				// Most orgs
				case 2:
				case 4:
				case 5:
				case 6:
				case 10:
				case 20:
					missions.emplace_back(
					    0, 15 * m, 25 * m, 1, 1,
					    std::set<StateRef<VehicleType>>{{&state, "VEHICLETYPE_CIVILIAN_CAR"},
					                                    {&state, "VEHICLETYPE_BLAZER_TURBO_BIKE"}},
					    Organisation::MissionPattern::Target::OwnedOrOther, Allied);
					break;
				// Sirius
				case 30:
					missions.emplace_back(
					    0, 7 * m, 13 * m, 1, 1,
					    std::set<StateRef<VehicleType>>{{&state, "VEHICLETYPE_CIVILIAN_CAR"},
					                                    {&state, "VEHICLETYPE_BLAZER_TURBO_BIKE"}},
					    Organisation::MissionPattern::Target::OwnedOrOther);
					break;
				// Crime
				case 60:
					missions.emplace_back(
					    5 * m, 11 * m, 19 * m, 1, 1,
					    std::set<StateRef<VehicleType>>{{&state, "VEHICLETYPE_CIVILIAN_CAR"},
					                                    {&state, "VEHICLETYPE_BLAZER_TURBO_BIKE"}},
					    Organisation::MissionPattern::Target::OwnedOrOther);
					break;
				// Police
				case 55:
					missions.emplace_back(
					    0, 20 * s, 40 * s, 1, 1,
					    std::set<StateRef<VehicleType>>{{&state, "VEHICLETYPE_POLICE_CAR"}},
					    Organisation::MissionPattern::Target::Owned);
					missions.emplace_back(
					    5 * m, 13 * m, 17 * m, 3, 5,
					    std::set<StateRef<VehicleType>>{{&state, "VEHICLETYPE_POLICE_CAR"}},
					    Organisation::MissionPattern::Target::Owned);
					missions.emplace_back(
					    3 * m, 30 * m, 90 * m, 3, 5,
					    std::set<StateRef<VehicleType>>{{&state, "VEHICLETYPE_POLICE_CAR"}},
					    Organisation::MissionPattern::Target::Other, UnfriendlyMinus);
					break;
			}
		}
		state.organisations[id] = o;
	}
	state.player = {&state, "ORG_X-COM"};
	state.aliens = {&state, "ORG_ALIEN"};
	state.civilian = {&state, "ORG_CIVILIAN"};
	state.government = {&state, "ORG_GOVERNMENT"};

	// Chance to trigger one of the Raid missions is based on organisation's manpower
	state.organisation_raid_rules.neutral_low_manpower = {{OrganisationRaid::Type::None, 70.0f},
	                                                      {OrganisationRaid::Type::Treaty, 20.0f},
	                                                      {OrganisationRaid::Type::Attack, 10.0f}};
	state.organisation_raid_rules.neutral_normal = {{OrganisationRaid::Type::None, 70.0f},
	                                                {OrganisationRaid::Type::Treaty, 20.0f},
	                                                {OrganisationRaid::Type::Raid, 10.0f}};
	state.organisation_raid_rules.neutral_high_manpower = {{OrganisationRaid::Type::None, 70.0f},
	                                                       {OrganisationRaid::Type::Treaty, 10.0f},
	                                                       {OrganisationRaid::Type::Attack, 10.0f},
	                                                       {OrganisationRaid::Type::Raid, 10.0f}};

	state.organisation_raid_rules.military_low_manpower = {
	    {OrganisationRaid::Type::None, 40.0f},
	    {OrganisationRaid::Type::Treaty, 20.0f},
	    {OrganisationRaid::Type::Attack, 10.0f},
	    {OrganisationRaid::Type::Raid, 20.0f},
	    {OrganisationRaid::Type::UnauthorizedVehicle, 10.0f}};
	state.organisation_raid_rules.military_normal = {
	    {OrganisationRaid::Type::None, 20.0f},
	    {OrganisationRaid::Type::Treaty, 10.0f},
	    {OrganisationRaid::Type::Attack, 30.0f},
	    {OrganisationRaid::Type::Raid, 20.0f},
	    {OrganisationRaid::Type::Storm, 10.0f},
	    {OrganisationRaid::Type::UnauthorizedVehicle, 10.0f}};
	state.organisation_raid_rules.military_high_manpower = {
	    {OrganisationRaid::Type::None, 10.0f},
	    {OrganisationRaid::Type::Treaty, 10.0f},
	    {OrganisationRaid::Type::Attack, 10.0f},
	    {OrganisationRaid::Type::Raid, 30.0f},
	    {OrganisationRaid::Type::Storm, 10.0f},
	    {OrganisationRaid::Type::UnauthorizedVehicle, 30.0f}};

	// The armed flyers (aggressiveness above 0) in the original's table order (UFO2P.EXE 0x92f0c)
	state.organisation_raid_rules.attack_vehicle_types = {
	    {&state, "VEHICLETYPE_POLICE_HOVERCAR"},
	    {&state, "VEHICLETYPE_PHOENIX_HOVERCAR"},
	    {&state, "VEHICLETYPE_HOVERBIKE"},
	    {&state, "VEHICLETYPE_VALKYRIE_INTERCEPTOR"},
	    {&state, "VEHICLETYPE_HAWK_AIR_WARRIOR"}};
}

} // namespace OpenApoc
