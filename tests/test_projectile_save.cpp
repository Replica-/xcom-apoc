// Headless recreation of #1307 and #1106 (no window, no audio): a save made while shots are in
// flight in the alien dimension crashed on loading, or on the first update after it. The saves
// attached to those issues predate the 2026 save format, so this builds the situation afresh:
// an X-COM craft and UFOs firing at each other in the alien city, saved and loaded mid-fight, and
// the same with the firer of shots in flight destroyed, or gone through a gate to the other city,
// before saving.
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/city/city.h"
#include "game/state/city/vehicle.h"
#include "game/state/city/vehiclemission.h"
#include "game/state/gamestate.h"
#include "game/state/gametime.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/shared/projectile.h"
#include "game/state/tilemap/tilemap.h"
#include <iostream>

using namespace OpenApoc;

namespace
{
int failures = 0;

bool check(bool cond, const std::string &what)
{
	std::cout << (cond ? "  PASS: " : "  FAIL: ") << what << "\n";
	if (!cond)
	{
		failures++;
	}
	return cond;
}

UString commonName, gamestateName;

sp<GameState> freshState()
{
	auto state = mksp<GameState>();
	if (!state->loadGame(commonName) || !state->loadGame(gamestateName))
	{
		return nullptr;
	}
	state->startGame();
	state->initState();
	return state;
}

// What the game does to load a save (SaveManager::loadGame), then a minute of the city
bool loadAndRun(const UString &path, const UString &cityId)
{
	auto loaded = mksp<GameState>();
	if (!loaded->loadGame(path))
	{
		return false;
	}
	loaded->initState();
	loaded->current_city = {loaded.get(), cityId};
	for (int i = 0; i < 8 * 60; i++)
	{
		loaded->update(TICKS_PER_SECOND / 8);
	}
	return true;
}

struct Fight
{
	sp<GameState> state;
	StateRef<City> alienCity;
	sp<Vehicle> craft;
	std::vector<sp<Vehicle>> ufos;
};

// A Hawk and three UFOs a few tiles apart in the alien city, all attacking
Fight startFight()
{
	Fight f;
	f.state = freshState();
	if (!f.state)
	{
		return f;
	}
	auto &state = *f.state;
	f.alienCity = {&state, "CITYMAP_ALIEN"};
	state.current_city = f.alienCity;
	f.craft = f.alienCity->placeVehicle(state, {&state, "VEHICLETYPE_HAWK_AIR_WARRIOR"},
	                                    state.getPlayer(), Vec3<float>{60.5f, 60.5f, 6.5f});
	for (auto &type : {"VEHICLETYPE_ALIEN_FAST_ATTACK_SHIP", "VEHICLETYPE_ALIEN_DESTROYER",
	                   "VEHICLETYPE_ALIEN_ASSAULT_SHIP"})
	{
		auto ufo =
		    f.alienCity->placeVehicle(state, {&state, type}, state.getAliens(),
		                              Vec3<float>{64.5f + 2.0f * f.ufos.size(), 58.5f, 7.5f});
		if (ufo)
		{
			ufo->setMission(state, VehicleMission::attackVehicle(state, *ufo, {&state, f.craft}));
			f.ufos.push_back(ufo);
		}
	}
	if (f.craft && !f.ufos.empty())
	{
		f.craft->setMission(state,
		                    VehicleMission::attackVehicle(state, *f.craft, {&state, f.ufos[0]}));
	}
	return f;
}

// Runs the city until at least the given number of shots are in flight
bool runUntilShots(Fight &f, size_t shots)
{
	for (int i = 0; i < 8 * 120; i++)
	{
		f.state->update(TICKS_PER_SECOND / 8);
		if (f.alienCity->projectiles.size() >= shots)
		{
			return true;
		}
	}
	return false;
}
} // namespace

int main(int argc, char **argv)
{
	config().addPositionalArgument("common", "Common gamestate to load");
	config().addPositionalArgument("gamestate", "Gamestate to load");
	config().addPositionalArgument("savedir", "Folder to write the test saves to");
	if (config().parseOptions(argc, argv))
	{
		return EXIT_FAILURE;
	}
	commonName = config().getString("common");
	gamestateName = config().getString("gamestate");
	UString saveDir = config().getString("savedir");
	if (saveDir.empty())
	{
		saveDir = ".";
	}
	Framework fw("OpenApoc", false);

	std::cout << "Shots in flight in the alien dimension (#1307)\n";
	{
		auto f = startFight();
		if (!check(f.craft && f.ufos.size() == 3, "a Hawk and 3 UFOs in the alien city"))
		{
			return EXIT_FAILURE;
		}
		const bool fired = runUntilShots(f, 3);
		check(fired, "they fire at each other (" + std::to_string(f.alienCity->projectiles.size()) +
		                 " shots in flight)");
		auto path = saveDir + "/projectiles_alien.save";
		const bool saved = f.state->saveGame(path);
		check(saved, "the game saves mid-fight");
		check(loadAndRun(path, "CITYMAP_ALIEN"),
		      "the save loads and the alien city runs on for a minute");
		// Again from the human city, as the player would be when loading from the menu
		check(loadAndRun(path, "CITYMAP_HUMAN"), "and the same from the human city");
	}

	std::cout << "The firer destroyed with its shots in flight (#1106)\n";
	{
		auto f = startFight();
		if (f.craft && runUntilShots(f, 2))
		{
			// Destroy every UFO that has a shot in flight
			std::set<sp<Vehicle>> firers;
			for (auto &p : f.alienCity->projectiles)
			{
				if (p->firerVehicle && p->firerVehicle->owner == f.state->getAliens())
				{
					firers.insert(p->firerVehicle.getSp());
				}
			}
			for (auto &v : firers)
			{
				v->die(*f.state, true);
			}
			f.state->cleanUpDeathNote();
			auto path = saveDir + "/projectiles_dead_firer.save";
			check(!firers.empty() && f.state->saveGame(path),
			      "with " + std::to_string(firers.size()) +
			          " firing UFOs destroyed, the game saves (" +
			          std::to_string(f.alienCity->projectiles.size()) + " shots left)");
			check(loadAndRun(path, "CITYMAP_ALIEN"), "the save loads and runs on");
		}
		else
		{
			check(false, "the fight starts and shots fly");
		}
	}

	std::cout << "The craft gone to the other city with shots in flight\n";
	{
		auto f = startFight();
		if (f.craft && runUntilShots(f, 2))
		{
			// Move it the way a gate does at the storage level (see test_city_dimension_gate)
			StateRef<City> human{f.state.get(), "CITYMAP_HUMAN"};
			f.craft->removeFromMap(*f.state);
			f.craft->city = human;
			human->map->addObjectToMap(*f.state, f.craft);
			for (int i = 0; i < 8; i++)
			{
				f.state->update(TICKS_PER_SECOND / 8);
			}
			auto path = saveDir + "/projectiles_craft_left.save";
			check(f.state->saveGame(path), "the game saves (" +
			                                   std::to_string(f.alienCity->projectiles.size()) +
			                                   " shots in flight in the alien city)");
			check(loadAndRun(path, "CITYMAP_ALIEN"), "the save loads and the alien city runs on");
			check(loadAndRun(path, "CITYMAP_HUMAN"), "and the human city runs on");
		}
		else
		{
			check(false, "the fight starts and shots fly");
		}
	}

	std::cout << (failures ? "SOME CHECKS FAILED\n" : "ALL CHECKS PASSED\n");
	return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
