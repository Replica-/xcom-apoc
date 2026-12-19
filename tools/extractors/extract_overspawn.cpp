#include "framework/data.h"
#include "framework/framework.h"
#include "framework/image.h"
#include "game/state/gamestate.h"
#include "game/state/rules/city/ufopaedia.h"
#include "library/strings_format.h"
#include "library/voxel.h"
#include "tools/extractors/common/animation.h"
#include "tools/extractors/common/ufo2p.h"
#include "tools/extractors/extractors.h"
#include <cstring>

namespace OpenApoc
{

// The Overspawn is vehicle entry 33 in UFO2P.EXE. Unlike the other vehicles it is drawn like a
// battle unit: each frame is made of a shadow, a body and a lower body part (OVER-S, OVER-A and
// OVER-B), listed in OVER-.UF. OVER-.AD picks an animation in OVER-.UA for each state and facing
// (8 columns, 0 north and clockwise). The original's draw routine (0x411d0) uses state 3 to walk
// (10 frames) and state 5 to eat through scenery (6 frames), which have only the four straight
// facings. A diagonal facing always shows state 0, 8 frames for each of the 8 facings, which
// otherwise stands still. States 1, 2 and 4 aren't used in the city.
namespace
{
const UString OVERSPAWN_ID = "VEHICLETYPE_OVERSPAWN";
const UString OVERSPAWN_RAW = "overspawn/overspawn.raw";
// Every frame is drawn on a canvas of this size (entries image_position_3/4 of the vehicle)
const Vec2<int> OVERSPAWN_FRAME_SIZE = {168, 144};

const std::vector<VehicleType::Direction> FACINGS = {
    VehicleType::Direction::N, VehicleType::Direction::E, VehicleType::Direction::S,
    VehicleType::Direction::W};
const std::vector<VehicleType::Direction> DIAGONALS = {
    VehicleType::Direction::NE, VehicleType::Direction::SE, VehicleType::Direction::SW,
    VehicleType::Direction::NW};
// OVER-.AD columns for N, E, S, W, and for NE, SE, SW, NW
const int AD_COLUMNS[4] = {0, 2, 4, 6};
const int AD_DIAGONAL_COLUMNS[4] = {1, 3, 5, 7};
const int AD_STATE_STAND = 0;
const int AD_STATE_WALK = 3;
const int AD_STATE_EAT = 5;
// The eating frames run 0 to 5 whatever the animation, also for a diagonal facing's standing one
const int EATING_FRAMES = 6;

std::vector<char> readFile(const UString &path)
{
	auto file = fw().data->fs.open(path);
	if (!file)
	{
		LogError("Failed to open \"{0}\"", path);
		return {};
	}
	std::vector<char> data(file.size());
	file.read(data.data(), data.size());
	return data;
}

template <typename T> T readEntry(const std::vector<char> &data, size_t index)
{
	T entry;
	memset(&entry, 0, sizeof(entry));
	if ((index + 1) * sizeof(T) <= data.size())
	{
		memcpy(&entry, data.data() + index * sizeof(T), sizeof(T));
	}
	return entry;
}

// The OVER-.UF frames of each animation, in the order they are written to the RAW file:
// walking N, E, S, W, then eating N, E, S, W, then standing NE, SE, SW, NW
std::vector<std::vector<int>> overspawnAnimations()
{
	auto ad = readFile("xcom3/ufodata/over-.ad");
	auto ua = readFile("xcom3/ufodata/over-.ua");
	std::vector<std::vector<int>> animations;
	auto add = [&](int state, int column)
	{
		auto animation = readEntry<AnimationDataAD>(ad, state * 8 + column).offset;
		auto entry = readEntry<AnimationDataUA>(ua, animation);
		std::vector<int> frames;
		for (int i = 0; i < entry.frame_count; i++)
		{
			int frame = entry.offset + i;
			// The first frame of the walk south shows the creature lying down; the original
			// draws the next one instead (0x412c0)
			if (state == AD_STATE_WALK && column == 4 && i == 0 && entry.frame_count > 1)
			{
				frame++;
			}
			frames.push_back(frame);
		}
		animations.push_back(frames);
	};
	for (int state : {AD_STATE_WALK, AD_STATE_EAT})
	{
		for (int column : AD_COLUMNS)
		{
			add(state, column);
		}
	}
	for (int column : AD_DIAGONAL_COLUMNS)
	{
		add(AD_STATE_STAND, column);
	}
	return animations;
}
} // namespace

std::vector<uint8_t> InitialGameStateExtractor::extractOverspawnSprites() const
{
	auto uf = readFile("xcom3/ufodata/over-.uf");
	auto bodies = fw().data->loadImageSet("PCK:xcom3/ufodata/over-a.pck:xcom3/ufodata/over-a.tab");
	auto legs = fw().data->loadImageSet("PCK:xcom3/ufodata/over-b.pck:xcom3/ufodata/over-b.tab");
	if (uf.empty() || !bodies || !legs)
	{
		LogError("Missing Overspawn graphics");
		return {};
	}

	const size_t frameSize = OVERSPAWN_FRAME_SIZE.x * OVERSPAWN_FRAME_SIZE.y;
	std::vector<uint8_t> raw;
	for (auto &animation : overspawnAnimations())
	{
		for (int frame : animation)
		{
			std::vector<uint8_t> canvas(frameSize, 0);
			auto data = readEntry<AnimationDataUF>(uf, frame);
			for (int j = 0; j < 7; j++)
			{
				int part = data.draw_order[j];
				// Part 0 is the shadow, which is left out; parts 1 and 2 are the body and the
				// lower body
				sp<ImageSet> set = part == 1 ? bodies : (part == 2 ? legs : nullptr);
				if (!set || data.parts[part].frame_idx < 0 ||
				    data.parts[part].frame_idx >= (int)set->images.size())
				{
					continue;
				}
				auto image = std::dynamic_pointer_cast<PaletteImage>(
				    set->images[data.parts[part].frame_idx]);
				if (!image)
				{
					continue;
				}
				PaletteImageLock lock(image, ImageLockUse::Read);
				for (unsigned y = 0; y < image->size.y; y++)
				{
					for (unsigned x = 0; x < image->size.x; x++)
					{
						auto index = lock.get({x, y});
						int cx = (int)x + data.parts[part].x_offset;
						int cy = (int)y + data.parts[part].y_offset;
						if (index == 0 || cx < 0 || cy < 0 || cx >= OVERSPAWN_FRAME_SIZE.x ||
						    cy >= OVERSPAWN_FRAME_SIZE.y)
						{
							continue;
						}
						canvas[cy * OVERSPAWN_FRAME_SIZE.x + cx] = index;
					}
				}
			}
			raw.insert(raw.end(), canvas.begin(), canvas.end());
		}
	}
	return raw;
}

void InitialGameStateExtractor::extractOverspawn(GameState &state) const
{
	auto &data = this->ufo2p;
	if (!data.overspawn_data || data.overspawn_data->count() == 0)
	{
		LogError("No Overspawn vehicle data");
		return;
	}
	auto v = data.overspawn_data->get(0);

	auto vehicle = mksp<VehicleType>();
	state.vehicle_types[OVERSPAWN_ID] = vehicle;
	vehicle->name = "Overspawn";
	vehicle->manufacturer = {&state, data.getOrgId(v.manufacturer)};
	// Walks along the ground like an all-terrain vehicle, through anything in its way
	vehicle->type = VehicleType::Type::ATV;
	vehicle->eatsScenery = true;
	vehicle->mapIconType = VehicleType::MapIconType::LargeCircle;
	vehicle->ufopaedia_entry = {&state, "PAEDIAENTRY_OVERSPAWN_AUTOPSY"};
	// Destroying it makes the Overspawn Autopsy available (UFO2P.EXE 0x57d5b); see Vehicle::die
	vehicle->researchUnlock.push_back({&state, "RESEARCH_UNLOCK_OVERSPAWN_AUTOPSY"});
	// The frame's anchor is the creature's feet; the vehicle's position is the middle of its
	// three tile high body, 24 pixels higher
	vehicle->image_offset = {(float)v.image_position_1, (float)v.image_position_2 - 24.0f};

	int index = 0;
	auto animations = overspawnAnimations();
	for (size_t a = 0; a < animations.size(); a++)
	{
		std::vector<sp<Image>> frames;
		for (size_t f = 0; f < animations[a].size(); f++)
		{
			frames.push_back(fw().data->loadImage(format("RAW:{0}:{1}:{2}:{3}", OVERSPAWN_RAW,
			                                             OVERSPAWN_FRAME_SIZE.x,
			                                             OVERSPAWN_FRAME_SIZE.y, index++),
			                                      true));
		}
		if (a < 4)
		{
			vehicle->walk_sprites[FACINGS[a]] = frames;
		}
		else if (a < 8)
		{
			vehicle->eat_sprites[FACINGS[a - 4]] = frames;
		}
		else
		{
			// A diagonal facing walks and eats with its standing animation, eating only
			// through its first 6 frames
			auto facing = DIAGONALS[a - 8];
			vehicle->walk_sprites[facing] = frames;
			frames.resize(std::min<size_t>(frames.size(), EATING_FRAMES));
			vehicle->eat_sprites[facing] = frames;
		}
	}
	// Every direction shows the nearest of its eight facings standing still
	using D = VehicleType::Direction;
	const std::map<D, D> closestFacing = {
	    {D::N, D::N}, {D::NNE, D::N}, {D::NE, D::NE}, {D::NEE, D::E},
	    {D::E, D::E}, {D::SEE, D::E}, {D::SE, D::SE}, {D::SSE, D::S},
	    {D::S, D::S}, {D::SSW, D::S}, {D::SW, D::SW}, {D::SWW, D::W},
	    {D::W, D::W}, {D::NWW, D::W}, {D::NW, D::NW}, {D::NNW, D::N}};
	for (auto &pair : closestFacing)
	{
		auto &walk = vehicle->walk_sprites[pair.second];
		if (!walk.empty())
		{
			vehicle->directional_sprites[VehicleType::Banking::Flat][pair.first] = walk.front();
		}
	}

	vehicle->acceleration = v.acceleration;
	vehicle->top_speed = v.top_speed;
	vehicle->health = v.constitution;
	vehicle->crash_health = v.crash_constitution;
	vehicle->weight = v.weight;
	vehicle->canEnterDimensionGate = false;
	vehicle->armour[VehicleType::ArmourDirection::Rear] = v.armour_rear;
	vehicle->armour[VehicleType::ArmourDirection::Top] = v.armour_top;
	vehicle->armour[VehicleType::ArmourDirection::Left] = v.armour_left;
	vehicle->armour[VehicleType::ArmourDirection::Right] = v.armour_right;
	vehicle->armour[VehicleType::ArmourDirection::Bottom] = v.armour_bottom;
	vehicle->armour[VehicleType::ArmourDirection::Front] = v.armour_front;
	vehicle->passengers = v.passenger_capacity;
	vehicle->aggressiveness = v.aggressiveness;
	vehicle->score = v.score;
	// The first vehicle icons are three troop icons and then this one
	vehicle->icon = fw().data->loadImage(
	    "PCK:xcom3/ufodata/vs_icon.pck:xcom3/ufodata/vs_icon.tab:3:xcom3/ufodata/pal_01.dat");

	// Collision: one tile wide, three tiles high, a column of loftemps 120 (a thin upright
	// shape) the creature's height, centred in the three tiles
	vehicle->height = v.loftemps_height;
	const auto size = Vec3<int>{v.size_x, v.size_y, v.size_z};
	const int freeSpace = v.size_z * 16 - v.loftemps_height;
	const int bottom = (freeSpace + 1) / 2;
	const int top = v.size_z * 16 - freeSpace / 2;
	for (float facing : {0.0f, (float)M_PI / 2.0f, (float)M_PI, (float)M_PI * 1.5f})
	{
		// As for the other vehicles using 120: 117 is its sideways version
		const bool sideways = facing == (float)M_PI / 2.0f || facing == (float)M_PI * 1.5f;
		const int index = sideways ? 117 : 120;
		vehicle->size[facing] = size;
		auto &maps = vehicle->voxelMaps[facing];
		auto &mapsLOS = vehicle->voxelMapsLOS[facing];
		maps.resize(size.x * size.y * size.z);
		mapsLOS.resize(size.x * size.y * size.z);
		for (int z = 0; z < size.z; z++)
		{
			maps[z] = mksp<VoxelMap>(Vec3<int>{32, 32, 16});
			mapsLOS[z] = mksp<VoxelMap>(Vec3<int>{32, 32, 16});
			for (int i = 0; i < 16; i++)
			{
				const int height = z * 16 + i;
				if (height < bottom || height >= top)
				{
					continue;
				}
				maps[z]->setSlice(
				    i, fw().data->loadVoxelSlice(format(
				           "LOFTEMPS:xcom3/ufodata/loftemps.dat:xcom3/ufodata/loftemps.tab:{0}",
				           index)));
				mapsLOS[z]->setSlice(
				    i, fw().data->loadVoxelSlice(
				           "LOFTEMPS:xcom3/ufodata/loftemps.dat:xcom3/ufodata/loftemps.tab:109"));
			}
		}
	}
}

} // namespace OpenApoc
