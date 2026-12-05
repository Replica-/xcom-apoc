#pragma once

#include "game/ui/tileview/tileview.h"
#include "library/sp.h"
#include "library/vec.h"

namespace OpenApoc
{

class Image;
class GameState;
class Vehicle;

class CityTileView : public TileView
{
  private:
	std::vector<std::vector<sp<Image>>> selectionBrackets;
	sp<Image> alertImage;
	sp<Image> cargoImage;
	sp<Image> targetTacticalThisLevel;
	sp<Image> selectionImageFriendlySmall;
	sp<Image> selectionImageFriendlyLarge;
	sp<Image> selectionImageHostileSmall;
	sp<Image> selectionImageHostileLarge;

	int selectionFrameTicksAccumulated = 0;
	int portalImageTicksAccumulated = 0;

	sp<Palette> day_palette;
	sp<Palette> twilight_palette;
	sp<Palette> night_palette;

	int colorForward = 1;
	int colorCurrent = 0;

	std::vector<sp<Palette>> mod_day_palette;
	std::vector<sp<Palette>> mod_twilight_palette;
	std::vector<sp<Palette>> mod_night_palette;
	std::vector<sp<Palette>> mod_interpolated_palette;
	// Ingame minute when interpolated palette was calculated
	std::vector<int> interpolated_palette_minute;

  protected:
	static const int COUNTER_MAX = 50;
	int counter = 0;

  public:
	CityTileView(TileMap &map, Vec3<int> isoTileSize, Vec2<int> stratTileSize,
	             TileViewMode initialMode, Vec3<float> screenCenterTile, GameState &gameState);
	~CityTileView() override;

	void eventOccurred(Event *e) override;
	void render() override;
	// Draws the map at its own size; render() zooms it
	void renderMap();
	void update() override;

	bool DEBUG_SHOW_VEHICLE_PATH = false;
	bool DEBUG_SHOW_ROAD_PATHFINDING = false;
	bool DEBUG_SHOW_ALIEN_CREW = false;
	bool DEBUG_SHOW_ROADS = false;
	bool DEBUG_SHOW_TUBES = false;
	int DEBUG_WALK_MODE_DISPLAY = 0;
	bool DEBUG_SHOW_HILLS = false;
	bool DEBUG_STRICT_TILE_FILTER = false;
	int DEBUG_CONNECTION_FILTER = -1;
	int DEBUG_ISOLATED_LAYER = -1;
	bool DEBUG_FORCE_ALIEN_DIMENSION = false;
	bool DEBUG_SHOW_VEHICLE_TARGETS = false;

  private:
	GameState &state;
	sp<Image> selectedTileImageBack;
	sp<Image> selectedTileImageFront;
	Vec2<int> selectedTileImageOffset;
	Colour alienDetectionColour;
};
} // namespace OpenApoc
