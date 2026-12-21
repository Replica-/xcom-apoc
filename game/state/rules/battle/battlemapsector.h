#pragma once

#include "game/state/shared/organisation.h"
#include "game/state/stateobject.h"
#include "library/sp.h"
#include "library/strings.h"
#include "library/vec.h"
#include <list>
#include <map>
#include <vector>

namespace OpenApoc
{

class BattleMapSectorTiles;
class BattleMapPartType;

enum class SpawnType
{
	Player,
	Enemy,
	Civilian
};

class BattleMapSector : public StateObject<BattleMapSector>
{
  public:
	BattleMapSector() = default;
	~BattleMapSector() override = default;

	class LineOfSightBlock
	{
	  public:
		// Inclusive lower boundary
		Vec3<int> start = {0, 0, 0};
		// Exclusive upper boundary
		Vec3<int> end = {0, 0, 0};
		// The tile the original aims at when it looks at the block from afar (TACP.EXE 0x74050)
		Vec3<int> centre = {0, 0, 0};

		int ai_patrol_priority = 0;
		int ai_target_priority = 0;

		SpawnType spawn_type = SpawnType::Player;
		int spawn_priority = 0;
		bool low_priority = false;
		bool also_allow_civilians = false;
		bool spawn_large_units = false;
		bool spawn_walking_units = false;
		// Neighbouring blocks, by index: within the sector in the map data, within the battle's
		// losBlocks once the map is built (TACP.EXE 0xa4857, UFO2P.EXE 0xb1ef6)
		std::vector<int> neighbours;

		bool contains(Vec3<int> tile);
		bool contains(Vec3<float> position);

		sp<LineOfSightBlock> clone(Vec3<int> shift);
	};

	Vec3<int> size = {0, 0, 0};
	int occurrence_min = 0;
	int occurrence_max = 0;

	UString sectorTilesName;
	up<BattleMapSectorTiles> tiles;

	std::map<StateRef<AgentType>, std::list<Vec3<int>>> spawnLocations;
};

class BattleMapSectorTiles
{
  public:
	std::list<sp<BattleMapSector::LineOfSightBlock>> losBlocks;
	// Where loot spawns
	std::map<Vec3<int>, Organisation::LootPriority> loot_locations;
	// Where guardian units spawn (unlike spawn points, these are always present)
	std::map<StateRef<AgentType>, std::list<Vec3<int>>> guardianLocations;

	std::map<Vec3<int>, StateRef<BattleMapPartType>> initial_grounds;
	std::map<Vec3<int>, StateRef<BattleMapPartType>> initial_left_walls;
	std::map<Vec3<int>, StateRef<BattleMapPartType>> initial_right_walls;
	std::map<Vec3<int>, StateRef<BattleMapPartType>> initial_features;

	static UString getMapSectorPath();

	// high level api for loading map sectors
	bool loadSector(GameState &state, const UString &path);

	// high level api for saving map sectors
	bool saveSector(const UString &path, bool pack = true, bool pretty = false);
};
} // namespace OpenApoc
