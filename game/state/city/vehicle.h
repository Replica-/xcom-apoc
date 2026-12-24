#pragma once

#include "game/state/city/vehiclemission.h"
#include "game/state/gametime.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/shared/equipment.h"
#include "game/state/stateobject.h"
#include "library/rect.h"
#include "library/sp.h"
#include "library/strings.h"
#include "library/vec.h"
#include <list>
#include <set>
#include <vector>

// Uncomment to allow projectiles to shoot down friendly projectiles
// #define DEBUG_ALLOW_PROJECTILE_ON_PROJECTILE_FRIENDLY_FIRE

namespace OpenApoc
{
// Smoke slightly over vehicle.
static const Vec3<float> SMOKE_DOODAD_SHIFT{0.0f, 0.0f, 0.25f};

static const unsigned CLOAK_TICKS_REQUIRED_VEHICLE = TICKS_PER_SECOND * 3 / 2;
static const unsigned TELEPORT_TICKS_REQUIRED_VEHICLE = TICKS_PER_SECOND * 30;
static const unsigned TICKS_AUTO_ACTION_DELAY = TICKS_PER_SECOND / 4;
static const unsigned TICKS_CARGO_TTL = 6 * TICKS_PER_HOUR;
static const unsigned TICKS_CARGO_WARNING = TICKS_PER_HOUR;

// Falling vehicle params

static const float FV_ACCELERATION = 0.16666667f;
// How much max damage can colliding with scenery deal to us
static const float FV_COLLISION_DAMAGE_LIMIT = 10.0f;
// Minimal collision damage as percentage of health
static const float FV_COLLISION_DAMAGE_MIN = 1.0f / 100.0f;
// How much is constitution multiplied by to figure out collision damage to us
static const float FV_COLLISION_DAMAGE_CONSTITUTION_MULTIPLIER = 0.5f;
// Flat chance (in percent) to plow through scenery
static const float FV_PLOW_CHANCE_FLAT = 50.0f;
// Vehicle weight multiplied by this and by speed multiplier below
// is added to percent chance of plowing through
static const float FV_PLOW_CHANCE_WEIGHT_MULTIPLIER = 1.0f / 125.0f;
// If velocity > this then a multiplier is applied to above chance
static const float FV_PLOW_CHANCE_HIGH_SPEED_THRESHOLD = 15.0f;
// If velocity > threshold then this multiplier is applied to weight-based chance
static const float FV_PLOW_CHANCE_HIGH_SPEED_MULTIPLIER = 1.5f;
// How many percent per constitution is plow through chance decreased by
static const float FV_PLOW_CHANCE_CONSTITUTION_MULTIPLIER = 2.0f;
// How much 1 of X is the damage evasion chance (i.e. 8 means 1/8th or 12.5%)
static const int FV_COLLISION_DAMAGE_ONE_IN_CHANCE_TO_EVADE = 8;
// How much X in 100 is the chance for recovered vehicle to arrive intact (otherwise scrapped)
static const int FV_CHANCE_TO_RECOVER_VEHICLE = 100;
// How much X in 100 is chance to recover every equipment part (otherwise scrapped)
static const int FV_CHANCE_TO_RECOVER_EQUIPMENT = 90;
// How much percent is "scrapped" sold for
static const int FV_SCRAPPED_COST_PERCENT = 25;
// How much ticks is accumulated per second of engine usage
static const int FUEL_TICKS_PER_SECOND = 144;
// How much ticks is required to spend one unit of fuel
static const int FUEL_TICKS_PER_UNIT = 40000;
// Correction factor for turning slowdown mechanic, purely found by data analysis, could not
// establish any logical conclusion
static const float TURNING_SLOW_DOWN_CORRECTION = 38.893f;

class Image;
class TileObjectVehicle;
class TileObjectShadow;
class Vehicle;
class AEquipmentType;
class Organisation;
class VehicleMission;
class Building;
class GameState;
struct RoadTrafficVehicle;
class ResearchTopic;
class TileObjectProjectile;
class VEquipment;
class VEquipmentType;
class VAmmoType;
class City;
class Doodad;
class TileMap;
class Agent;
class Collision;

class Cargo
{
  public:
	enum class Type
	{
		Agent,
		Bio,
		VehicleAmmo,
		VehicleEquipment
	};

	// Item type (Agent equipment, bio-containment item or vehicle equipment
	Type type = Type::Agent;
	// Item id
	UString id;
	// Amount of items
	int count = 0;
	// For agent ammo this is equal to max ammo
	int divisor = 0;
	// Space one item takes
	int space = 0;
	// Cost of one item
	int cost = 0;
	// Original owner
	StateRef<Organisation> originalOwner;
	// Destination building
	StateRef<Building> destination;
	// Time when cargo expires and is refunded
	uint64_t expirationDate = 0;
	// Warned player that cargo is about to expire
	bool warned = false;
	// Do not make events about this cargo, set if this is items left on floor
	bool suppressEvents = false;

	Cargo() = default;
	Cargo(GameState &state, StateRef<AEquipmentType> equipment, int count, int price,
	      StateRef<Organisation> originalOwner, StateRef<Building> destination);
	Cargo(GameState &state, StateRef<VEquipmentType> equipment, int count, int price,
	      StateRef<Organisation> originalOwner, StateRef<Building> destination);
	Cargo(GameState &state, StateRef<VAmmoType> equipment, int count, int price,
	      StateRef<Organisation> originalOwner, StateRef<Building> destination);
	Cargo(GameState &state, Type type, UString id, int count, int divisor, int space, int cost,
	      StateRef<Organisation> originalOwner, StateRef<Building> destination);

	// Check expiry date, expire if past expiration date, return true if expires soon
	bool checkExpiryDate(GameState &state, StateRef<Building> currentBuilding);
	// Refund cargo to destination org
	void refund(GameState &state, StateRef<Building> currentBuilding);
	// Put cargo into base
	void arrive(GameState &state);
	// Put cargo into base
	void arrive(GameState &state, bool &cargoArrived, bool &bioArrived, bool &recoveryArrived,
	            bool &transferArrived, std::set<StateRef<Organisation>> &suppliers);
	// Seize cargo
	void seize(GameState &state, StateRef<Organisation> org);
	// Clear cargo (set count to zero, will be removed)
	void clear();
};

class VehicleMover
{
  public:
	Vehicle &vehicle;
	VehicleMover(Vehicle &vehicle);
	virtual void update(GameState &state, unsigned int ticks) = 0;
	void updateFalling(GameState &state, unsigned int ticks);
	void updateSliding(GameState &state, unsigned int ticks);
	void updateCrashed(GameState &state, unsigned int ticks);
	virtual ~VehicleMover();
};

class Vehicle : public StateObject<Vehicle>,
                public std::enable_shared_from_this<Vehicle>,
                public EquippableObject
{
  public:
	~Vehicle() override;
	Vehicle() = default;

	enum class AttackMode
	{
		Aggressive,
		Standard,
		Defensive,
		Evasive
	};
	AttackMode attackMode = AttackMode::Standard;

	enum class Altitude
	{
		Highest = 12,
		High = 9,
		Standard = 6,
		Low = 3
	};
	Altitude altitude = Altitude::Standard;

	enum class VehicleStatus
	{
		Operational,
		Destroyed
	};
	VehicleStatus status = VehicleStatus::Operational;

	// Adjusts position by altitude preference
	Vec3<int> getPreferredPosition(Vec3<int> position) const;
	Vec3<int> getPreferredPosition(int x, int y, int z = 0) const;
	// Where a craft going after another flies to
	Vec3<int> getChaseGoal(GameState &state, Vec3<int> targetTile, bool targetIsGround) const;

	void equipDefaultEquipment(GameState &state);

	StateRef<VehicleType> type;
	StateRef<Organisation> owner;
	UString name;
	std::list<VehicleMission> missions;
	std::list<sp<VEquipment>> equipment;
	std::list<StateRef<VEquipmentType>> loot;
	StateRef<City> city;
	Vec3<float> position = {0, 0, 0};
	Vec3<float> goalPosition = {0, 0, 0};
	std::list<Vec3<float>> goalWaypoints;
	Vec3<float> velocity = {0, 0, 0};
	float facing = 0.0f;
	float goalFacing = 0.0f;
	float angularVelocity = 0.0f;
	unsigned int ticksToTurn = 0;
	// Current banking, updated every time vehicle changes facing
	VehicleType::Banking banking = VehicleType::Banking::Flat;
	// Current vehicle direction, updated every time vehicle changes facing
	VehicleType::Direction direction = VehicleType::Direction::N;
	// Current shadow direction, updated every time vehicle changes facing
	VehicleType::Direction shadowDirection = VehicleType::Direction::N;
	int health = 0;
	int shield = 0;
	unsigned int shieldRecharge = 0;
	int stunTicksRemaining = 0;
	bool crashed = false;
	bool falling = false;
	bool sliding = false;
	int fuelSpentTicks = 0;
	// Cloak, increases each turn, set to 0 when firing or no cloaking device on vehicle
	// Vehicle is cloaked when this is >= CLOAK_TICKS_REQUIRED_VEHICLE
	unsigned int cloakTicksAccumulated = 0;

	unsigned int teleportTicksAccumulated = 0;

	uint64_t ticksAutoActionAvailable = 0;
	// How long a road vehicle has been held up by traffic (not saved)
	unsigned trafficStallTicks = 0;
	// Whether road traffic ahead holds this road vehicle back from moving towards 'goal', as in
	// the original game (UFO2P.EXE 0x32000, 0x32190, 0x324b0)
	// 'target' is the speed it would go at otherwise. It runs the original's rules (roadtraffic.h)
	// and sets roadAim and roadHeld; returns true if the vehicle has to stop. Without the
	// original's routes it keeps to a simpler rule of its own
	bool heldUpByTraffic(GameState &state, Vec3<float> goal, float target);
	// The speed the traffic rules leave the vehicle to go at (the original's +0x102) and whether
	// they hold it up (+0x104), as of its last update (not saved)
	int roadAim = 0;
	bool roadHeld = false;
	// The original's record of the vehicle for the traffic rules; false if it isn't on a road
	// route
	bool roadTrafficRecord(RoadTrafficVehicle &record) const;
	// The simpler rule used without the original's routes
	bool heldUpWithoutRoutes(GameState &state, Vec3<float> goal) const;
	// Where a road vehicle is drawn: in the right-hand lane of its heading (UFO2P.EXE 0xd50a0)
	Vec3<float> laneOffset() const;

	// The original's road routes (UFO2P.EXE 0xd6a00; none of this is saved). The tile the vehicle
	// is on, the side it came onto it by, and the tile it is turning round on, if any.
	Vec3<int> roadTile = {-1, -1, -1};
	int roadEntrySide = -1;
	Vec3<int> roadTurnRoundTile = {-1, -1, -1};
	// The facing the vehicle is drawn with on a road route, or below 0 when it has none
	float roadFacing = -1.0f;
	// After turning round, the first path planned from 'roadAvoidFrom' must not go to
	// 'roadAvoidStep' first (the original plans its new way facing back, 0x329d0)
	Vec3<int> roadAvoidFrom = {-1, -1, -1};
	Vec3<int> roadAvoidStep = {-1, -1, -1};
	// The tiles a road vehicle will drive through, starting with the one it is on; empty if it
	// isn't a road vehicle on the move
	std::vector<Vec3<int>> roadTilesAhead(size_t count) const;
	// The side a road vehicle leaves 'tile' by, given the tile after it ('next', or {-1,-1,-1}
	// when unknown) and the side it came onto it by
	int roadExitSide(Vec3<int> tile, int entrySide, Vec3<int> next) const;
	// The original's speed limit for the vehicle's road route here or on the next tile (0x34049),
	// or 0 for none
	int roadSpeedLimit() const;
	// A road vehicle's or flying craft's current speed, in getSpeed()'s units (not saved). It
	// speeds up and slows down towards the speed it should go at, as in the original (0x34220 on
	// roads, 0x39bb3 in the air), and is 0 when the vehicle stands.
	float currentSpeed = 0.0f;
	// The speed the vehicle should go at now (+0x102), which currentSpeed moves towards (not
	// saved). Craft chasing this one match it.
	float aimSpeed = 0.0f;
	// The speed a flying craft that was fired on picked for its current step, or 0 (0x3d638)
	float underFireSpeed = 0.0f;
	// Ticks left of the mark a shot fired at this vehicle leaves: 35 updates (0x5a319, counted
	// down at 0x57870; not saved)
	unsigned ticksFiredOn = 0;
	// Health lost since its last update (+0x162; not saved)
	int recentDamage = 0;
	// The craft this one last picked to fire at with no orders (+0x158, 0x58930; not saved).
	// UFOs keep their distance from it, and the craft counts as chased.
	wp<Vehicle> fireTarget;
	// The turn a flying craft makes on its current step (not saved): the direction it last moved
	// across in and the one this step goes in, in eighths of a turn clockwise from north, or -1
	// for a step that goes only up or down; and where the step started. The original faces a
	// craft the step's way at once (UFO2P.EXE 0x3a762) and shows the turn in banked pictures over
	// the first part of the step (0x3a6d0, 0x380a5, table 0xd6b80), slowing it on a sharp turn
	// (0x39cda).
	int turnFrom = -1;
	int turnTo = -1;
	Vec3<float> stepStart = {0.0f, 0.0f, 0.0f};
	// The part of the step's turn the craft is in (the step's progress in 40ths of 384, as the
	// original counts it), or -1 when it shows no turn picture
	int turnSlice() const;
	// The speed a craft is held to on this part of its turn: the turn's slowdown over its weight,
	// at least 1 (0x39cda), or 0 for none
	float turnSpeedCap() const;
	// The speed a flying craft should go at (0x596a0): by the distance to the craft it is
	// attacking or following, full speed when chased or retreating, otherwise two thirds of full
	float flyingAimSpeed(GameState &state) const;
	// For a new step: a craft fired on recently, unless aggressive, picks two thirds of full speed
	// plus up to another third (0x3d5b9)
	void pickStepSpeed(GameState &state);
	// How much a vehicle's speed changes in 2 updates: its engine's power over its weight, 1 to 10
	// (0x773aa), or its type's without an engine; the same for speeding up and slowing down
	int speedChange() const;
	// Moves currentSpeed towards 'target' as the original does over 'ticks'
	void changeSpeed(float target, unsigned ticks);
	// Where the vehicle is drawn when it is at 'pos', and with which facing (below 0 to keep its
	// own): along the original's route across a flat road tile, or in its lane otherwise
	Vec3<float> roadDrawPosition(Vec3<float> pos, float &drawFacing) const;
	// Turns a road vehicle that has been held up too long round on the spot, as the original
	// does on a straight road (0x329d0); false if it can't here
	bool turnRoundInTraffic(GameState &state);

	StateRef<Building> homeBuilding;
	// Building the vehicle is currently stored inside, nullptr if it's in the city
	StateRef<Building> currentBuilding;
	// Agents currently residing in vehicle
	std::set<StateRef<Agent>> currentAgents;
	// Cargo loaded on vehicle
	std::list<Cargo> cargo;

	StateRef<Vehicle> carriedVehicle;
	StateRef<Vehicle> carriedByVehicle;

	// How Many Tiles have already been repaired this night by this perticular vehicle
	int tilesRepaired = 0;

	sp<TileObjectVehicle> tileObject;
	sp<TileObjectShadow> shadowObject;

	// If the vehicle is currently traveling through a dimension gate
	bool betweenDimensions = false;
	// The gate a craft between dimensions entered by: it comes out of the gate with the same
	// number in the other city, as the original links them (UFO2P.EXE 0x3ac90, 0x6ee50). -1 for
	// any gate.
	int dimensionGate = -1;

	/* leave the building and put vehicle into the city */
	void leaveDimensionGate(GameState &state);
	// Picks the gate this craft will come out of, if it hasn't one yet: the one linked to the
	// gate it went in by, or a random one (UFO2P.EXE 0x6d694)
	int chooseExitGate(GameState &state);
	// Whether another craft is where this one would come out of the gate (0x6d9c0, 0x5e3c0)
	bool exitGateBlocked(GameState &state, int gate) const;
	/* 'enter' the vehicle into a building*/
	void enterDimensionGate(GameState &state);
	/* leave the building and put vehicle into the city */
	void leaveBuilding(GameState &state, Vec3<float> initialPosition, float initialFacing = 0.0f);
	/* 'enter' the vehicle into a building*/
	void enterBuilding(GameState &state, StateRef<Building> b);
	/* Sets up the 'mover' after state serialize in */
	void setupMover();
	// Remove all tile objects that belongs to vehicle.
	void removeFromMap(GameState &state);
	// Set the vehicle crashed (or not).
	void setCrashed(GameState &state, bool crashed = true);

	void processRecoveredVehicle(GameState &state);
	void dropCarriedVehicle(GameState &state);

	// Provide cargo or passenger service. Loads cargo or passengers or bio.
	// If otherOrg true - provides service to other orgs but only if type provides freight
	// If otherOrg false - provides service only to own org and ignores type flag
	void provideService(GameState &state, bool otherOrg);
	void provideServiceCargo(GameState &state, bool bio, bool otherOrg);
	void provideServicePassengers(GameState &state, bool otherOrg);
	// Get destination for current cargo or passengers, nullptr if none
	// Also offloads arrived cargo or passengers
	StateRef<Building> getServiceDestination(GameState &state);

	void die(GameState &state, bool silent = false, StateRef<Vehicle> attacker = nullptr);
	void crash(GameState &state, StateRef<Vehicle> attacker);
	void startFalling(GameState &state, StateRef<Vehicle> attacker = nullptr);
	void adjustRelationshipOnDowned(GameState &state, StateRef<Vehicle> attacker);
	bool isDead() const;
	bool canDefend() const;

	bool canAddEquipment(Vec2<int> pos, StateRef<VEquipmentType> type) const;
	sp<VEquipment> addEquipment(GameState &state, Vec2<int> pos,
	                            StateRef<VEquipmentType> equipmentType);
	sp<VEquipment> addEquipment(GameState &state, StateRef<VEquipmentType> equipmentType);
	void removeEquipment(sp<VEquipment> object);

	// The share of its type's constitution below which an X-COM craft with no target heads home
	// (UFO2P.EXE table 0x12d950): 75% evasive, 50% defensive, 25% standard, 15% aggressive
	int getRetreatThreshold() const;
	// Sends a damaged X-COM craft home, as the original does when it is hit (0x586c0)
	void checkDamagedRetreat(GameState &state);

	bool applyDamage(GameState &state, int damage, float armour);
	bool applyDamage(GameState &state, int damage, float armour, bool &soundHandled,
	                 StateRef<Vehicle> attacker = nullptr);
	bool handleCollision(GameState &state, Collision &c, bool &soundHandled);
	sp<TileObjectVehicle> findClosestEnemy(GameState &state, sp<TileObjectVehicle> vehicleTile,
	                                       Vec2<int> arc = {8, 8});
	// The craft a craft picks to attack when it has no orders (UFO2P.EXE 0x58930)
	sp<TileObjectVehicle> findBestTarget(GameState &state);
	// Whether a craft counts as armed: it has a weapon, or is the Overspawn (UFO2P.EXE 0x602a0)
	static bool isArmed(const Vehicle &v);
	// Teleports to a random spot near by, as a hard hit makes a craft with a teleporter do
	void jumpAway(GameState &state);
	// A UFO flies after the craft it picked to fire at, if that craft is armed (0x58eb0)
	void updateUfoChase(GameState &state);
	// The search radius of each attack mode, in tiles (0x12d94c), and a target's score
	static int targetSearchRange(AttackMode mode);
	static int targetScore(Vec3<float> from, Vec3<float> to, bool targetsUs,
	                       const std::vector<int> &theirWeaponDamage, int ourJamming);
	// The original's weapon distance to a craft: the largest of the x, y and z gaps, in voxels
	// (32 a tile across, 16 a level) (UFO2P.EXE 0x59e20). A weapon fires only under its range.
	static float weaponDistance(Vec3<float> from, Vec3<float> to);
	// Where a shot at a craft aims: the target moves on for distance / projectile speed city
	// updates, rounded down (0x59e20). Velocity is in OpenApoc's units.
	static Vec3<float> leadTarget(Vec3<float> target, Vec3<float> targetVelocity, float distance,
	                              int projectileSpeed);
	// Whether a craft keeps an attack order on this target (0x58930): always in the standard and
	// aggressive modes, otherwise only while the target is hostile
	static bool keepsOrderedTarget(AttackMode mode, bool targetHostile);
	sp<TileObjectProjectile> findClosestHostileMissile(GameState &state,
	                                                   sp<TileObjectVehicle> vehicleTile,
	                                                   Vec2<int> arc = {8, 8});
	bool fireWeaponsPointDefense(GameState &state, Vec2<int> arc = {8, 8});

	bool fireAtBuilding(GameState &state, Vec2<int> arc = {8, 8});
	void fireWeaponsManual(GameState &state, Vec2<int> arc = {8, 8});
	bool attackTarget(GameState &state, sp<TileObjectVehicle> enemyTile);
	// Fires every ready weapon that can reach the craft
	bool attackTargetWithAll(GameState &state, sp<TileObjectVehicle> enemyTile);
	bool attackTarget(GameState &state, sp<TileObjectProjectile> enemyTile);
	bool attackTarget(GameState &state, Vec3<float> target);
	sp<VEquipment> getFirstFiringWeapon(GameState &state, Vec3<float> &target,
	                                    bool checkLOF = false,
	                                    Vec3<float> targetVelocity = {0.0f, 0.0f, 0.0f},
	                                    sp<TileObjectVehicle> enemyTile = nullptr, bool pd = false,
	                                    const Building *targetBuilding = nullptr);
	// The tile a shot at a building aims at (UFO2P.EXE 0x5a5a0): from a random column of the
	// building onwards, the lowest part on levels 1 to 9; failing that, the highest part
	// anywhere in it, scanning from its corner
	static bool buildingAimTile(const std::set<Vec3<int>> &parts, Rect<int> bounds, Vec2<int> start,
	                            Vec3<int> &tile);
	// Fire one ready weapon at a part of a building; false if none fired
	bool attackBuilding(GameState &state, const Building &building);
	float getFiringRange() const;

	Vec3<float> getMuzzleLocation() const;

	const Vec3<float> &getPosition() const { return this->position; }

	//'Constitution' is the sum of health and shield
	int getMaxConstitution() const;
	int getConstitution() const;

	int getMaxHealth() const;
	int getHealth() const;

	int getMaxShield() const;
	int getShield() const;
	int getShieldRechargeRate() const;

	bool isCloaked() const;
	bool hasCloak() const;
	bool canTeleport() const;
	bool hasTeleporter() const;
	bool hasDimensionShifter() const;
	// The alien building a craft arriving in the alien city heads for (UFO2P.EXE 0x6eef0): the
	// first, in the city's building order, whose research is done and whose mission isn't won
	static StateRef<Building> nextAlienBuilding(GameState &state, StateRef<City> city);
	// Ticks until a craft between dimensions comes out: the original runs each city's day in
	// turn, so it arrives at the start of the next day
	static uint64_t ticksToDimensionArrival(uint64_t now);
	// When a craft dies or leaves the city, craft chasing it stop; X-COM's go home if no alien
	// craft is left in the human city (0x581d0)
	void releaseChasers(GameState &state);
	bool canDamageBuilding(StateRef<Building> target) const;
	bool isIdle() const;

	bool wasAlreadyAtTgtBuilding;

	// This is the 'sum' of all armors?
	int getArmor() const;
	int getAccuracy() const;
	// The spread of a shot (UFO2P.EXE 0x5bda0), for City::accuracyAlgorithmCity. inaccuracy is
	// the weapon's (100 - its accuracy), accuracy the craft's from its targeting modules.
	static int getShotSpread(int inaccuracy, float speed, float topSpeed, bool targetCloaked,
	                         int accuracy, bool modulesNarrowSpread);
	int getShotSpread(const VEquipmentType &weapon, bool targetCloaked) const;
	int getTopSpeed() const;
	int getAcceleration() const;
	int getWeight() const;
	int getMaxFuel() const;
	int getFuel() const;
	int getMaxPassengers() const;
	int getPassengers() const;
	int getMaxCargo() const;
	int getCargo() const;
	int getMaxBio() const;
	int getBio() const;
	float getSpeed() const;
	float getAngularSpeed() const;

	void nextFrame(int ticks);

	bool moduleInUse(sp<VEquipment> &e);

	void setPosition(const Vec3<float> &pos);

	void setManualFirePosition(const Vec3<float> &pos);

	// Adds mission to list of missions, returns iterator to mission if successful, missions.end()
	// otherwise
	typename decltype(missions)::iterator addMission(GameState &state, VehicleMission mission,
	                                                 bool toBack = false);
	// Replaces all missions with provided mission, returns true if successful
	bool setMission(GameState &state, VehicleMission mission);
	bool clearMissions(GameState &state, bool forced = false);

	// Pops all finished missions, returns true if popped
	bool popFinishedMissions(GameState &state);
	// Get new goal for vehicle position or facing
	bool getNewGoal(GameState &state, int &turboTiles);

	void update(GameState &state, unsigned int ticks);
	void updateEachSecond(GameState &state);
	void updateCargo(GameState &state);
	void updateSprite(GameState &state);

	sp<VEquipment> getEngine() const;
	// Returns true if vehicle does not require an engine
	bool hasEngine() const;

	sp<Equipment> getEquipmentAt(const Vec2<int> &position) const override;
	const std::list<EquipmentLayoutSlot> &getSlots() const override;
	std::list<std::pair<Vec2<int>, sp<Equipment>>> getEquipment() const override;

	const UString getFormattedVehicleNameForEventMessage(GameState &state) const;

	const bool cargoContainsAlienLoot() const;
	bool cargoDeliverableAtCurrentBuilding(const Cargo &c) const;

	// Following members are not serialized, but rather setup during game

	up<VehicleMover> mover;
	sp<Doodad> smokeDoodad;
	std::list<sp<Image>>::iterator animationFrame;
	int animationDelay = 0;
	// The Overspawn: whether it is eating through scenery, its animation frame, the ticks
	// gathered towards its next eating frame or turn, and how far it is through its current
	// tile step (0 to 1), which picks its walking frame
	bool eating = false;
	unsigned int overspawnFrame = 0;
	unsigned int overspawnFrameTicks = 0;
	float overspawnStepProgress = 0.0f;
	// The Overspawn's current image
	sp<Image> getOverspawnImage() const;
	// Puts an Overspawn on the street below this point
	static sp<Vehicle> placeOverspawn(GameState &state, StateRef<City> city,
	                                  StateRef<Organisation> owner, Vec2<float> position);

	// Following members are not serialized, but rather are set in initCity method

	sp<std::vector<sp<Image>>> strategyImages;

	// Following members are not serialized, since there is no need

  private:
	Vec3<float> manualFirePosition = {0.0f, 0.0f, 0.0f};
	bool manualFire = false;
	std::list<sp<VEquipmentType>> getEquipmentTypes() const;
};

}; // namespace OpenApoc
