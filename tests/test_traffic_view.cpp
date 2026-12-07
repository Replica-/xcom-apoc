// Standalone harness (not a ctest): renders the city view in a hidden window and saves
// screenshots of road traffic, to check where cars are drawn on the road.
//
//   OPENAPOC_HIDDEN_WINDOW=1 test_traffic_view <save> [shots] [seconds between]
//
// Each shot centres the camera on a different car on a straight road, lets the city run for the
// given game seconds, and writes screenshotNNN.png to the working folder. It also prints each
// car's tile, drawn position and facing.
#include "forms/ui.h"
#include "framework/configfile.h"
#include "framework/event.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "framework/renderer.h"
#include "framework/stage.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/scenery.h"
#include "game/state/city/vehicle.h"
#include "game/state/city/vehiclemission.h"
#include "game/state/gamestate.h"
#include "game/state/gametime.h"
#include "game/state/rules/city/scenerytiletype.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/tilemap/tilemap.h"
#include "game/state/tilemap/tileobject_vehicle.h"
#include "game/ui/tileview/cityview.h"
#include "library/strings.h"
#include <SDL.h>
#include <SDL_main.h>
#include <cstdio>

using namespace OpenApoc;

namespace
{

class ShotStage : public Stage
{
	sp<GameState> state;
	sp<CityView> view;
	int shots;
	int ticksBetween;
	int frame = 0;
	int shot = 0;
	int ticksRun = 0;
	bool centred = false;
	std::set<UString> used;

	void centreOnCar()
	{
		auto &map = *state->current_city->map;
		for (auto &v : state->vehicles)
		{
			auto &veh = *v.second;
			if (veh.city != state->current_city || !veh.tileObject || veh.currentBuilding ||
			    veh.type->type != VehicleType::Type::Road || used.count(v.first))
			{
				continue;
			}
			auto tile = map.getTile(veh.position);
			if (!tile->presentScenery ||
			    tile->presentScenery->type->tile_type != SceneryTileType::TileType::Road)
			{
				continue;
			}
			// Open sky above and around, so nothing hides the car
			bool open = true;
			auto p = tile->position;
			for (int dz = 1; dz <= 3 && open; dz++)
			{
				for (int dx = -1; dx <= 1 && open; dx++)
				{
					for (int dy = -1; dy <= 1 && open; dy++)
					{
						Vec3<int> q = {p.x + dx, p.y + dy, p.z + dz};
						if (map.tileIsValid(q) && map.getTile(q)->presentScenery)
						{
							open = false;
						}
					}
				}
			}
			if (!open)
			{
				continue;
			}
			used.insert(v.first);
			if (getenv("TURN"))
			{
				placeTurningCraft(p);
				return;
			}
			if (getenv("BIG_UFO") && !bigUfo)
			{
				placeCrashedUfos(p);
				return;
			}
			view->setScreenCenterTile(veh.position);
			printf("shot %d: centred on %s at {%.2f,%.2f,%.2f}\n", shot, veh.name.c_str(),
			       veh.position.x, veh.position.y, veh.position.z);
			return;
		}
	}

	// With BIG_UFO=c, a crashed Alien Battleship (2 by 2 by 2) and a crashed scout beside it on
	// open flat ground, to see whether a large craft rests on the ground as a small one does; with
	// any other value, both flying a level above it. The battleship's box corners are marked
	sp<Vehicle> bigUfo;
	Vec3<int> bigTile;
	void placeCrashedUfos(Vec3<int> tile)
	{
		auto &city = *state->current_city;
		auto place = [&](const char *id, Vec3<int> at)
		{
			auto v = city.placeVehicle(*state, {state.get(), id}, state->getAliens(),
			                           Vec3<float>(at) + Vec3<float>{0.5f, 0.5f, 0.5f});
			v->crashed = getenv("BIG_UFO")[0] == 'c';
			v->missions.clear();
			return v;
		};
		// Open flat ground: every tile from 3 west to 2 east and 1 north to 2 south has something
		// under it, the same height of it, and nothing above it for 4 levels
		auto &map = *city.map;
		auto groundAt = [&](int x, int y, int z)
		{
			auto t = map.getTile(x, y, z - 1);
			return t->presentScenery && !map.getTile(x, y, z)->presentScenery &&
			       t->presentScenery->type->tile_type == SceneryTileType::TileType::General;
		};
		bool found = false;
		for (int z = 1; z < map.size.z - 5 && !found; z++)
		{
			for (int y = 2; y < map.size.y - 3 && !found; y++)
			{
				for (int x = 4; x < map.size.x - 3 && !found; x++)
				{
					bool ok = true;
					for (int dx = -3; dx <= 2 && ok; dx++)
					{
						for (int dy = -1; dy <= 2 && ok; dy++)
						{
							ok = groundAt(x + dx, y + dy, z);
							for (int dz = 0; dz < 4 && ok; dz++)
							{
								ok = !map.getTile(x + dx, y + dy, z + dz)->presentScenery;
							}
						}
					}
					if (ok)
					{
						tile = {x, y, z};
						found = true;
					}
				}
			}
		}
		if (!found)
		{
			printf("no open flat ground found\n");
		}
		if (getenv("BIG_UFO")[0] != 'c')
		{
			tile.z++;
		}
		bigTile = tile;
		bigUfo = place("VEHICLETYPE_ALIEN_BATTLESHIP", tile);
		place("VEHICLETYPE_ALIEN_SCOUT", tile + Vec3<int>{-2, 0, 0});
		view->setScreenCenterTile(Vec3<float>(tile) + Vec3<float>{1.0f, 1.0f, 0.0f});
		auto c = bigUfo->tileObject->getCenter();
		printf("battleship at {%.2f,%.2f,%.2f} box centre {%.2f,%.2f,%.2f} tile {%d,%d,%d}\n",
		       bigUfo->position.x, bigUfo->position.y, bigUfo->position.z, c.x, c.y, c.z, tile.x,
		       tile.y, tile.z);
	}

	// With TURN set, a Valkyrie Interceptor 4 levels above the road, facing north and sent east,
	// to see its turn pictures; the camera follows it
	sp<Vehicle> turningCraft;
	void placeTurningCraft(Vec3<int> tile)
	{
		if (!turningCraft)
		{
			auto &city = *state->current_city;
			tile.z += 4;
			turningCraft = city.placeVehicle(
			    *state, {state.get(), "VEHICLETYPE_VALKYRIE_INTERCEPTOR"}, state->getPlayer(),
			    Vec3<float>(tile) + Vec3<float>{0.5f, 0.5f, 0.5f}, 0.0f);
			turningCraft->setMission(*state, VehicleMission::gotoLocation(
			                                     *state, *turningCraft, tile + Vec3<int>{6, 0, 0}));
		}
		view->setScreenCenterTile(turningCraft->position);
	}

	void listCars()
	{
		if (turningCraft)
		{
			auto &c = *turningCraft;
			printf("  valkyrie at {%.2f,%.2f,%.2f} facing %.2f turn %d->%d slice %d banking %d "
			       "direction %d speed %.1f\n",
			       c.position.x, c.position.y, c.position.z, c.facing, c.turnFrom, c.turnTo,
			       c.turnSlice(), (int)c.banking, (int)c.direction, c.currentSpeed);
		}
		for (auto &v : state->vehicles)
		{
			auto &veh = *v.second;
			if (!used.count(v.first) || !veh.tileObject)
			{
				continue;
			}
			auto drawn = veh.tileObject->getPosition();
			auto screen = view->tileToOffsetScreenCoords(drawn);
			printf("  %s at {%.2f,%.2f,%.2f} drawn {%.2f,%.2f,%.2f} screen {%.0f,%.0f} facing "
			       "%.2f road facing %.2f entry side %d image offset {%d,%d}\n",
			       veh.name.c_str(), veh.position.x, veh.position.y, veh.position.z, drawn.x,
			       drawn.y, drawn.z, screen.x, screen.y, veh.facing, veh.roadFacing,
			       veh.roadEntrySide, (int)veh.type->image_offset.x, (int)veh.type->image_offset.y);
		}
	}

  public:
	ShotStage(sp<GameState> state, int shots, int ticksBetween)
	    : state(state), view(mksp<CityView>(state)), shots(shots), ticksBetween(ticksBetween)
	{
	}
	void begin() override { view->begin(); }
	void pause() override {}
	void resume() override {}
	void finish() override {}
	void eventOccurred(Event *e) override {}
	bool isTransition() override { return false; }
	void update() override
	{
		frame++;
		view->update();
		// Let the first frames settle, then centre, run the city, and shoot
		if (frame < 10)
		{
			return;
		}
		if (!centred)
		{
			centreOnCar();
			centred = true;
			ticksRun = 0;
			return;
		}
		if (ticksRun < ticksBetween)
		{
			state->update(TICKS_MULTIPLIER);
			ticksRun += TICKS_MULTIPLIER;
			return;
		}
		// Hold the city still for a few frames: the screenshot is read back at the next frame
		if (ticksRun == ticksBetween)
		{
			listCars();
			auto e = new KeyboardEvent(EVENT_KEY_DOWN);
			e->keyboard().KeyCode = SDLK_PRINTSCREEN;
			fw().pushEvent(e);
		}
		ticksRun++;
		if (ticksRun < ticksBetween + 4)
		{
			return;
		}
		shot++;
		centred = false;
		if (shot >= shots)
		{
			fw().shutdownFramework();
		}
	}
	void render() override
	{
		view->render();
		// Mark every car near the camera: red where it is drawn, blue where it logically is,
		// yellow at the centre of its road tile
		auto &r = *fw().renderer;
		if (bigUfo)
		{
			// Magenta at the corners of the battleship's box, as OpenApoc places it for hits
			auto c = bigUfo->tileObject->getCenter();
			for (float dx = -1; dx <= 1; dx += 2)
			{
				for (float dy = -1; dy <= 1; dy += 2)
				{
					for (float dz = -1; dz <= 1; dz += 2)
					{
						auto s = view->tileToOffsetScreenCoords(c + Vec3<float>{dx, dy, dz});
						r.drawFilledRect(s - Vec2<float>{1.5f, 1.5f}, {3.0f, 3.0f},
						                 {255, 0, 255, 255});
					}
				}
			}
		}
		for (auto &v : state->vehicles)
		{
			auto &veh = *v.second;
			if (veh.city != state->current_city || !veh.tileObject || veh.currentBuilding ||
			    veh.type->type != VehicleType::Type::Road)
			{
				continue;
			}
			auto mark = [&](Vec3<float> p, Colour c)
			{
				auto s = view->tileToOffsetScreenCoords(p);
				r.drawFilledRect(s - Vec2<float>{1.5f, 1.5f}, {3.0f, 3.0f}, c);
			};
			auto tile = Vec3<float>{floorf(veh.position.x) + 0.5f, floorf(veh.position.y) + 0.5f,
			                        veh.position.z};
			mark(tile, {255, 255, 0, 255});
			mark(veh.position, {0, 128, 255, 255});
			mark(veh.tileObject->getPosition(), {255, 0, 0, 255});
		}
	}
};

} // namespace

int main(int argc, char **argv)
{
	config().addPositionalArgument("save", "Save to load");
	config().addPositionalArgument("shots", "Number of screenshots");
	config().addPositionalArgument("ticks", "Game ticks to run before each shot");
	if (config().parseOptions(argc, argv))
	{
		return EXIT_FAILURE;
	}
	auto savePath = config().getString("save");
	int shots =
	    config().getString("shots").empty() ? 4 : Strings::toInteger(config().getString("shots"));
	int ticks = config().getString("ticks").empty()
	                ? TICKS_PER_SECOND
	                : Strings::toInteger(config().getString("ticks"));
	{
		up<Framework> fw(new Framework(UString(argv[0]), true));
		auto state = mksp<GameState>();
		if (!state->loadGame(savePath))
		{
			printf("Failed to load %s\n", savePath.c_str());
			return EXIT_FAILURE;
		}
		state->initState();
		fw->run(mksp<ShotStage>(state, shots, ticks));
		UI::unload();
	}
	return 0;
}
