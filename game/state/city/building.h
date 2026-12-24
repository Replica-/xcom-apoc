#pragma once

#include "game/state/gametime.h"
#include "game/state/stateobject.h"
#include "library/rect.h"
#include "library/vec.h"
#include <list>
#include <set>

namespace OpenApoc
{

// In vanilla (UFO2P.EXE 0x6f9b0), 5 buildings were checked every 5 minutes, so each building was
// checked once every (number of buildings) minutes. The city maps CITYMAP1-5.BLD, one per
// difficulty, have 68, 78, 84, 96 and 109 buildings. We keep those periods but decouple them from
// the amount of buildings
static const unsigned int TICKS_PER_DETECTION_ATTEMPT[5] = {
    68 * TICKS_PER_MINUTE, 78 * TICKS_PER_MINUTE, 84 * TICKS_PER_MINUTE, 96 * TICKS_PER_MINUTE,
    109 * TICKS_PER_MINUTE};
static const unsigned int TICKS_DETECTION_TIMEOUT = 6 * TICKS_PER_HOUR;
// How frequently building attack events are emitted
static const unsigned int TICKS_ATTACK_EVENT_TIMEOUT = TICKS_PER_HOUR;

class BuildingDef;
class Agent;
class Organisation;
class Vehicle;
class AgentType;
class Base;
class BattleMap;
class BaseLayout;
class City;
class Cargo;
class UfopaediaEntry;
class ResearchTopic;

class BuildingFunction : public StateObject<BuildingFunction>
{
  public:
	UString name;
	int baseCost = 0;
	int baseIncome = 0;
	int workersPerTile = 0;
	int agentSpawnType = 0;
	int investmentValue = 0;
	int prestige = 0;
	int infiltrationSpeed = 0;
	int detectionWeight = 0;
	// How many civilians a battle in one has, in percent (UFO2P.EXE 0xaf064). For an alien
	// building, 0 if it has no Alien Greys
	int civilianPercent = 100;
	bool spawnsUfos = false;
	StateRef<UfopaediaEntry> ufopaedia_entry;
};

class Building : public StateObject<Building>, public std::enable_shared_from_this<Building>
{
  public:
	UString name;
	StateRef<City> city;
	StateRef<BuildingFunction> function;
	StateRef<Organisation> owner;
	Rect<int> bounds;
	StateRef<BaseLayout> base_layout;
	StateRef<Base> base;
	StateRef<BattleMap> battle_map;
	std::map<StateRef<AgentType>, int> preset_crew;
	std::map<StateRef<AgentType>, int> current_crew;

	std::set<StateRef<Vehicle>> currentVehicles;
	std::set<StateRef<Agent>> currentAgents;
	std::list<Cargo> cargo;

	// Building economy data
	bool isPurchesable = false;
	int purchasePrice = 0;
	int maintenanceCosts = 0;
	int maximumWorkforce = 0;
	int currentWorkforce = 0;
	int incomePerCapita = 0;
	int currentWage = 0;
	int investment = 0;
	int prestige = 0;

	uint64_t timeOfLastAttackEvent = 0;
	unsigned ticksDetectionTimeOut = 0;
	unsigned ticksDetectionAttemptAccumulated = 0;
	bool detected = false;
	int pendingInvestigatorCount = 0;
	// Unlocks when successful at raiding this
	std::list<StateRef<ResearchTopic>> researchUnlock;
	// Access to building
	StateRef<ResearchTopic> accessTopic;
	// Victory when successful at raiding this
	bool victory = false;
	// Initial alien building
	bool initialInfiltration = false;

	// may fire a 'commence investigation' event
	void decreasePendingInvestigatorCount(GameState &state);
	bool hasAliens() const;
	void updateDetection(GameState &state, unsigned int ticks);
	void updateCargo(GameState &state);
	void detect(GameState &state, bool forced = false);
	void alienGrowth(GameState &state);
	void alienMovement(GameState &state);
	void initBuilding(GameState &state);
	unsigned countActiveTiles() const;
	void updateWorkforce();
	int calculateIncome() const;

	void underAttack(GameState &state, StateRef<Organisation> attacker);

	void collapse(GameState &state);
	void buildingPartChange(GameState &state, Vec3<int> part, bool intact);
	int getAverageConstitution() const;
	// The value of all its parts when intact: how big it is (+0xc)
	int getFullValue() const;
	// Civilians a battle in it gets, for the units already in the battle: X-COM's, aliens and
	// guards (UFO2P.EXE 0xaf130)
	int getCivilianCount(const GameState &state, int units) const;
	// One of them: how well off they are goes by the building (0xaf181)
	StateRef<AgentType> pickCivilianType(GameState &state) const;
	// Alien Greys, which only the Food Chamber has (0xaebea)
	int getGreyCount(GameState &state, int units) const;
	bool isAlive() const;
	bool occupied() const;

	// Following members are not serialized, but rather are set in City::initCity method

	Vec3<int> crewQuarters = {-1, -1, -1};
	Vec3<int> carEntranceLocation = {-1, -1, -1};
	std::set<Vec3<int>> landingPadLocations;
	std::set<Vec3<int>> buildingParts;
};

}; // namespace OpenApoc
