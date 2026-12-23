#pragma once

#include "game/state/gametime.h"
#include "game/state/rules/city/organisationraid.h"
#include "game/state/stateobject.h"
#include "library/strings.h"
#include <list>
#include <map>
#include <set>
#include <vector>

namespace OpenApoc
{

// The original game (UFO2P.EXE 0x6fe10) checks one org slot every 5 minutes, cycling through
// slots 2 to 61 of which only 2 to 26 are organisations, so each org is checked every 300 minutes
// We randomize accumulated ticks instead and check every 300 minutes, which gives the same
// frequency regardless of how many orgs there are
static const unsigned TICKS_PER_TAKEOVER_ATTEMPT = TICKS_PER_MINUTE * 300;

class Vehicle;
class VehicleType;
class Building;
class AgentType;
class VEquipmentType;
class City;
class AEquipmentType;
class VAmmoType;
class GameState;
class VehicleType;
class UfopaediaEntry;
class Image;

class Organisation : public StateObject<Organisation>
{
  public:
	enum class PurchaseResult
	{
		OK,
		TranportHostile,
		NoTransportAvailable,
		OrgHostile,
		OrgHasNoBuildings,
	};
	enum class Relation
	{
		Allied = 0,
		Friendly = 1,
		Neutral = 2,
		Unfriendly = 3,
		Hostile = 4
	};
	enum class LootPriority
	{
		A,
		B,
		C
	};
	class MissionPattern
	{
	  public:
		enum class Target
		{
			Owned,
			OwnedOrOther,
			Other,
			ArriveFromSpace,
			DepartToSpace,
		};
		uint64_t minIntervalRepeat = 0;
		uint64_t maxIntervalRepeat = 0;
		unsigned minAmount = 0;
		unsigned maxAmount = 0;
		std::set<StateRef<VehicleType>> allowedTypes;
		Target target = Target::Owned;
		std::set<Relation> relation;

		MissionPattern() = default;
		MissionPattern(uint64_t minIntervalRepeat, uint64_t maxIntervalRepeat, unsigned minAmount,
		               unsigned maxAmount, std::set<StateRef<VehicleType>> allowedTypes,
		               Target target, std::set<Relation> relation = {});
	};
	class RecurringMission
	{
	  public:
		uint64_t time = 0;
		MissionPattern pattern;
		int maxLiners = 16;

		void execute(GameState &state, StateRef<City> city, StateRef<Organisation> owner);

		RecurringMission() = default;
		RecurringMission(uint64_t next, uint64_t minIntervalRepeat, uint64_t maxIntervalRepeat,
		                 unsigned minAmount, unsigned maxAmount,
		                 std::set<StateRef<VehicleType>> allowedTypes,
		                 MissionPattern::Target target, std::set<Relation> relation = {});
	};
	class RaidMission
	{
	  public:
		uint64_t time = 0;
		OrganisationRaid::Type type;
		StateRef<Building> target;

		RaidMission() = default;
		RaidMission(uint64_t when, OrganisationRaid::Type type, StateRef<Building> building);
		void execute(GameState &state, StateRef<City> city, StateRef<Organisation> owner);
	};

	UString id;
	UString name;
	int balance = 0;
	int income = 0;
	unsigned int rebuildingRate = 0;
	int infiltrationValue = 0;
	// Daily values, newest first; the original keeps 55 (UFO2P.EXE 0x6fdd0)
	static constexpr size_t INFILTRATION_HISTORY_DAYS = 55;
	std::list<int> infiltrationHistory;
	// Modified for all infiltration attempts at this org
	int infiltrationSpeed = 0;
	unsigned int ticksTakeOverAttemptAccumulated = 0;
	bool takenOver = false;
	bool militarized = false;
	bool initiatesDiplomacy = false;
	bool providesTransportationServices = false;
	bool infiltrationSelected = false;

	sp<Image> icon;

	int tech_level = 1;
	int average_guards = 1;
	// What guard types can spawn, supports duplicates to provide variable probability
	std::list<StateRef<AgentType>> guard_types_reinforcements;
	std::list<StateRef<AgentType>> guard_types_human;
	std::list<StateRef<AgentType>> guard_types_alien;

	std::map<LootPriority, std::vector<StateRef<AEquipmentType>>> loot;

	StateRef<UfopaediaEntry> ufopaedia_entry;

	std::map<StateRef<City>, std::list<RaidMission>> raid_missions;
	std::map<StateRef<City>, std::list<RecurringMission>> recurring_missions;
	std::map<StateRef<VehicleType>, int> vehiclePark;
	// Combat vehicles are bought, not topped up (UFO2P.EXE 0x967e0): each hour the organisation
	// spends this share of its money, plus 2% for every organisation it is hostile to, on picks
	// from its shopping list, each one bought if it is under its limit and still affordable.
	static constexpr int VEHICLE_BUY_PICKS = 50;
	static constexpr int VEHICLE_BUY_PERCENT_PER_ENEMY = 2;
	static constexpr float VEHICLE_BUY_ENEMY_RELATION = -50.0f;
	int vehicleBudgetPercent = 0;
	std::vector<StateRef<VehicleType>> vehicleShoppingList;
	std::map<StateRef<VehicleType>, int> vehicleBuyLimit;
	// Hirable agent types, min and max growth per day
	std::map<StateRef<AgentType>, std::pair<int, int>> hirableAgentTypes;

	Organisation() = default;

	void setRaidMissions(GameState &state, StateRef<City> city);
	// The column of the original's raid mission tables (UFO2P.EXE 0x636d0)
	static int rollRaidMissionColumn(GameState &state);
	void updateMissions(GameState &state);
	void updateHirableAgents(GameState &state);
	// Each day some applicants for X-COM jobs give up waiting, as in the original game
	static void updateLeavingApplicants(GameState &state);
	void updateInfiltration(GameState &state);
	void updateTakeOver(GameState &state, unsigned int ticks);
	void updateVehicleAgentPark(GameState &state);
	// Returns how much was spent
	int buyCombatVehicles(GameState &state);
	void updateDailyInfiltrationHistory();
	float updateRelations(StateRef<Organisation> &playerOrg);

	int getGuardCount(GameState &state) const;
	// The human equipment set level its units are armed from: tech_level, three higher once the
	// aliens have taken it over, up to the last set
	int getEquipmentLevel(const GameState &state) const;
	StateRef<Building> pickRandomBuilding(GameState &state, StateRef<City> city) const;

	void takeOver(GameState &state, bool forced = false);

	PurchaseResult canPurchaseFrom(GameState &state, const StateRef<Building> &buyer,
	                               bool vehicle) const;
	StateRef<Building> getPurchaseBuilding(GameState &state, const StateRef<Building> &buyer) const;
	void purchase(GameState &state, const StateRef<Building> &buyer,
	              StateRef<VEquipmentType> vehicleEquipment, int count);
	void purchase(GameState &state, const StateRef<Building> &buyer,
	              StateRef<VAmmoType> vehicleAmmo, int count);
	void purchase(GameState &state, const StateRef<Building> &buyer,
	              StateRef<AEquipmentType> agentEquipment, int count);
	void purchase(GameState &state, const StateRef<Building> &buyer,
	              StateRef<VehicleType> vehicleType, int count);

	Relation isRelatedTo(const StateRef<Organisation> &other) const;
	// The band of the long-term relation, which the original's relation text names
	Relation isLongTermRelatedTo(const StateRef<Organisation> &other) const;
	static Relation getRelationBand(float relation);
	// "Megapol: formerly friendly with: X-COM", as the original words it
	UString getRelationText(const StateRef<Organisation> &other) const;
	bool isPositiveTo(const StateRef<Organisation> &other) const;
	bool isNegativeTo(const StateRef<Organisation> &other) const;
	// How much a cash settlement raises the relation to 'other': the smallest multiple of 5 that
	// reaches the next band, or 0 if allied (UFO2P.EXE 0x97859)
	int bribeImprovementFor(const StateRef<Organisation> &other) const;
	// Whether the organisation can be bribed at all (UFO2P.EXE 0x97917)
	bool canBeBribed(GameState &state) const;
	// Calculate the cost of a bribe.
	int costOfBribeBy(GameState &state, const StateRef<Organisation> &other) const;
	int diplomaticRiftOffer(GameState &state, const StateRef<Organisation> &other) const;
	// The organisation is bribed by other org.
	bool bribedBy(GameState &state, StateRef<Organisation> other, int bribe);
	// The organisation accepts the payment it asked for in a diplomatic rift
	void signTreatyWith(GameState &state, StateRef<Organisation> other, int bribe);
	// Drops this organisation's pending missions against 'other' (UFO2P.EXE 0x970f0)
	void cancelMissionsAgainst(const StateRef<Organisation> &other);
	float getRelationTo(const StateRef<Organisation> &other) const;
	void adjustRelationTo(GameState &state, StateRef<Organisation> other, float value,
	                      bool applyReputationRipple = false);
	// Snaps both current and long-term relation to 'other' to the same value. Used only by the
	// rare narrative-scale events (alien takeover, treaty/merger) that should re-baseline the
	// long-term relation, as opposed to the many small day-to-day adjustRelationTo() nudges.
	void establishRelation(StateRef<Organisation> other, float relation);
	std::map<StateRef<Organisation>, float> current_relations;
	// Long-term "established" relation, only moved by establishRelation(). Read by the raid
	// heuristic (how far has 'current' fallen below what's established) as a drift signal.
	std::map<StateRef<Organisation>, float> long_term_relations;
	// Snapshot of current_relations as of the last updateRelations() call. Used solely to compute
	// the day-over-day relationship delta for diplomacy triggers; kept separate from
	// long_term_relations now that the latter is event-gated rather than refreshed daily.
	std::map<StateRef<Organisation>, float> previous_relations;

	// Following members are not serialized, but rather are set in initCity method

	std::vector<StateRef<Building>> buildings;
	int lastClickedBuilding;
};

}; // namespace OpenApoc
