// Checks the battle music against the original game (TACP.EXE 0xafdf0, 0x24030):
// - the tactical and action playlists are the original's /MUSIC/GROUP_2 and GROUP_3 pieces, in
//   the original's order (its sector table at 0x2a8ba8);
// - pieces are picked from the original's tables, never twice in a row within a mood;
// - the music moves up at once and drops only after a piece has played a while;
// - the mood in a real UFO battle: action while the player sees a conscious hostile unit.
// Run with the extracted game data:
//   ./build/bin/test_battle_music <common> <gamestate> \
//       --Framework.CD=data/cd.iso --Framework.Data=data
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/jukebox.h"
#include "framework/logger.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battlemusic.h"
#include "game/state/battle/battleunit.h"
#include "game/state/city/city.h"
#include "game/state/city/vehicle.h"
#include "game/state/gamestate.h"
#include "game/state/rules/agenttype.h"
#include "game/state/rules/battle/battlemap.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include "library/strings.h"
#include <cmath>
#include <cstdio>
#include <list>

using namespace OpenApoc;

namespace
{
int failures = 0;
void check(bool ok, const char *what)
{
	printf("  %s: %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok)
	{
		failures++;
	}
}

// TACP.EXE 0x2a8ba8: the CD sector of each piece, 16 per group. The music file starts at sector 25.
const int Group2Sectors[] = {52641, 57890, 63818, 69421, 75242,
                             81042, 86280, 91438, 96097, 101211};
const int Group3Sectors[] = {106732, 113047, 114339, 115841, 117133, 118422, 119716, 121050};

void checkPlaylist(const std::vector<UString> &list, const int *sectors, int count,
                   const char *what)
{
	printf("    %d entries\n", (int)list.size());
	bool ok = (int)list.size() == count;
	for (int i = 0; ok && i < count; i++)
	{
		auto parts = split(list[i], ":");
		ok = parts.size() == 4 && Strings::toInteger(parts[2]) / 2048 + 25 == sectors[i];
	}
	check(ok, what);
}

void checkPicking()
{
	Xorshift128Plus<uint32_t> rng(1234);
	int tension[10] = {}, action[8] = {};
	bool repeated = false;
	int last = -1;
	for (int i = 0; i < 20000; i++)
	{
		int p = BattleMusic::pickPiece(BattleMusic::Tension, BattleMusic::Tension, last, rng);
		repeated = repeated || p == last;
		tension[p]++;
		last = p;
	}
	check(!repeated, "a tension piece is never picked twice in a row");
	check(tension[9] == 0, "UNSETTLE (group 2 piece 9) never comes up, as in the original's table");
	// Piece 1 (EVILNEAR) has two of the ten table entries
	check(tension[1] > tension[0] * 3 / 2, "EVILNEAR comes up about twice as often");
	last = -1;
	repeated = false;
	for (int i = 0; i < 20000; i++)
	{
		int p = BattleMusic::pickPiece(BattleMusic::Action, BattleMusic::Action, last, rng);
		repeated = repeated || p == last;
		action[p]++;
		last = p;
	}
	bool all = true;
	for (int n : action)
	{
		all = all && n > 0;
	}
	check(!repeated && all, "every action piece comes up, never twice in a row");
	// A new mood doesn't avoid the last piece of the old one
	bool same = false;
	for (int i = 0; i < 200 && !same; i++)
	{
		same = BattleMusic::pickPiece(BattleMusic::Action, BattleMusic::Tension, 0, rng) == 0;
	}
	check(same, "after a mood change the same piece number may come up");
	check(BattleMusic::trackIndex(BattleMusic::Action, 2) == 12 &&
	          BattleMusic::trackIndex(BattleMusic::Tension, 2) == 2,
	      "action pieces come after the ten tension pieces");
}

void checkSwitching()
{
	using BM = BattleMusic;
	check(BM::shouldSwitch(BM::NoMood, BM::Tension, 0.0f), "music starts when nothing plays");
	check(BM::shouldSwitch(BM::Tension, BM::Action, 0.1f), "tension moves up to action at once");
	check(!BM::shouldSwitch(BM::Action, BM::Action, 100.0f), "the same mood keeps its piece");
	check(!BM::shouldSwitch(BM::Action, BM::Tension, 20.0f),
	      "action doesn't drop to tension in the first 20 seconds");
	check(BM::shouldSwitch(BM::Action, BM::Tension, 30.0f), "action drops to tension after 30 s");
	check(BM::SecondsBeforeCalming > 26.0f && BM::SecondsBeforeCalming < 26.5f,
	      "the wait is 47 blocks of 48 KB (26.2 s)");

	// The fade: mood x 2000 of 32767 a 48 KB block (0xb1400, 0xb12e0)
	const float b = BM::BlockSeconds;
	check(b > 0.55f && b < 0.56f, "a fade step is one 48 KB block, 0.56 s");
	check(BM::fadeOutLevel(BM::Action, 0.0f) == 1.0f, "a fade starts at full volume");
	check(std::abs(BM::fadeOutLevel(BM::Action, b * 1.01f) - (32767 - 6000) / 32767.0f) < 1e-5f,
	      "into action it drops 6000 a step");
	check(BM::fadeOutLevel(BM::Action, b * 5.01f) > 0.0f &&
	          BM::fadeOutLevel(BM::Action, b * 6.01f) == 0.0f,
	      "and is silent after 6 steps (3.3 s)");
	check(BM::fadeOutLevel(BM::Tension, b * 8.01f) > 0.0f &&
	          BM::fadeOutLevel(BM::Tension, b * 9.01f) == 0.0f,
	      "into tension it drops 4000 a step, silent after 9 steps (5 s)");
	check(BM::fadeInLevel(BM::Tension, 0.0f) == 0.0f &&
	          BM::fadeInLevel(BM::Tension, b * 9.01f) == 1.0f,
	      "the new piece comes up at the same rate");
}

sp<GameState> loadState()
{
	auto state = mksp<GameState>();
	if (!state->loadGame(config().getString("common")) ||
	    !state->loadGame(config().getString("gamestate")))
	{
		return nullptr;
	}
	state->rng.seed(424242ULL);
	state->startGame();
	state->initState();
	state->fillPlayerStartingProperty();
	state->fillOrgStartingProperty();
	return state;
}

void checkMood()
{
	auto state = loadState();
	if (!state)
	{
		check(false, "loaded the game");
		return;
	}
	UString ufoType;
	for (auto &t : state->vehicle_types)
	{
		if (t.second->battle_map)
		{
			ufoType = t.first;
			break;
		}
	}
	auto ufo = state->current_city->placeVehicle(*state, {state.get(), ufoType},
	                                             state->getAliens(), Vec3<float>{50.5f, 50.5f, 2.5f});
	std::list<StateRef<Agent>> playerAgents;
	for (auto &a : state->agents)
	{
		if (a.second->type->role == AgentType::Role::Soldier &&
		    a.second->owner == state->getPlayer())
		{
			playerAgents.emplace_back(state.get(), a.first);
		}
	}
	StateRef<Vehicle> playerCraft;
	for (auto &v : state->vehicles)
	{
		if (v.second->owner == state->getPlayer())
		{
			playerCraft = {state.get(), v.first};
			break;
		}
	}
	Battle::beginBattle(*state, false, state->getAliens(), playerAgents, nullptr, playerCraft,
	                    {state.get(), ufo});
	if (!state->current_battle)
	{
		check(false, "the UFO battle starts");
		return;
	}
	auto battle = state->current_battle;
	Battle::enterBattle(*state);
	auto player = battle->currentPlayer;

	sp<BattleUnit> alien;
	for (auto &u : battle->units)
	{
		if (u.second->owner == state->getAliens() && u.second->isConscious())
		{
			alien = u.second;
			break;
		}
	}
	if (!alien)
	{
		check(false, "the UFO has a conscious alien");
		return;
	}
	auto &seen = battle->visibleUnits[player];
	seen.clear();
	check(BattleMusic::moodFor(*state, *battle, true) == BattleMusic::Tension,
	      "tension while no enemy is in sight");
	seen.insert({state.get(), alien->id});
	check(BattleMusic::moodFor(*state, *battle, true) == BattleMusic::Action,
	      "action while the player sees a conscious alien");
	check(BattleMusic::moodFor(*state, *battle, false) == BattleMusic::Tension,
	      "with the Action music option off, tension even with an alien in sight");
	auto stun = alien->stunDamage;
	alien->stunDamage = alien->agent->getHealth();
	check(BattleMusic::moodFor(*state, *battle, true) == BattleMusic::Tension,
	      "a stunned alien in sight doesn't count");
	alien->stunDamage = stun;
	// A seen unit the player isn't hostile to doesn't count
	sp<BattleUnit> own;
	for (auto &u : battle->units)
	{
		if (u.second->owner == player && u.second->isConscious())
		{
			own = u.second;
			break;
		}
	}
	seen.clear();
	if (own)
	{
		seen.insert({state.get(), own->id});
	}
	check(BattleMusic::moodFor(*state, *battle, true) == BattleMusic::Tension,
	      "the player's own units in sight don't count");
}
} // namespace

int main(int argc, char **argv)
{
	config().addPositionalArgument("common", "Common gamestate to load");
	config().addPositionalArgument("gamestate", "Gamestate to load");
	if (config().parseOptions(argc, argv))
	{
		return EXIT_FAILURE;
	}
	Framework fw("OpenApoc", false);
	config().set("OpenApoc.NewFeature.SeedRng", false);

	// As at boot (game/ui/boot.cpp): the playlists are in the base mod's data
	fw.setupModDataPaths();
	fw.jukebox->loadPlaylists();
	checkPlaylist(fw.jukebox->getPlaylist(JukeBox::PlayList::Tactical), Group2Sectors, 10,
	              "the tactical playlist is the original's group 2, in order");
	checkPlaylist(fw.jukebox->getPlaylist(JukeBox::PlayList::Action), Group3Sectors, 8,
	              "the action playlist is the original's group 3, in order");
	checkPicking();
	checkSwitching();
	checkMood();

	printf(failures == 0 ? "ALL CHECKS PASSED\n" : "SOME CHECKS FAILED\n");
	return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
