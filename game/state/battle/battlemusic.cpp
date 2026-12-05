#include "game/state/battle/battlemusic.h"
#include "framework/framework.h"
#include "framework/jukebox.h"
#include "framework/logger.h"
#include "framework/options.h"
#include "framework/sound.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battleunit.h"
#include "game/state/gamestate.h"
#include "game/state/shared/organisation.h"

namespace OpenApoc
{

namespace
{
// TACP.EXE 0x2a8de8: the highest random number for each mood (the roll is 0 to this, inclusive).
// 0x2a8dec: for each mood, 45 entries giving the piece for each roll.
// Only the rolls that can come up are listed. Moods 1 and 4 (groups 1 and 4) are in the tables
// too, but the battle never asks for them.
const int TensionTable[] = {1, 4, 0, 3, 2, 1, 5, 6, 7, 8}; // rolls 0-9; piece 9 never comes up
const int ActionTable[] = {0, 1, 2, 3, 4, 5, 6, 7};        // rolls 0-7
} // namespace

BattleMusic::Mood BattleMusic::moodFor(GameState &state, Battle &battle, bool actionMusic)
{
	if (!actionMusic)
	{
		return Tension;
	}
	auto player = battle.currentPlayer;
	if (!player)
	{
		player = state.getPlayer();
	}
	// 0x24030: count the units the player can see that are alive, conscious, someone else's
	// and hostile to the player (or the player hostile to them, 0x21b30 both ways).
	auto it = battle.visibleUnits.find(player);
	if (it == battle.visibleUnits.end())
	{
		return Tension;
	}
	for (auto &unit : it->second)
	{
		if (!unit || unit->owner == player || !unit->isConscious())
		{
			continue;
		}
		if (unit->owner->isRelatedTo(player) == Organisation::Relation::Hostile ||
		    player->isRelatedTo(unit->owner) == Organisation::Relation::Hostile)
		{
			return Action;
		}
	}
	return Tension;
}

int BattleMusic::pickPiece(Mood mood, Mood lastMood, int lastPiece, Xorshift128Plus<uint32_t> &rng)
{
	const int *table = mood == Action ? ActionTable : TensionTable;
	int maxRoll = mood == Action ? 7 : 9;
	int piece = table[randBoundsInclusive(rng, 0, maxRoll)];
	if (mood == lastMood)
	{
		for (int tries = 1; piece == lastPiece && tries < 100; tries++)
		{
			piece = table[randBoundsInclusive(rng, 0, maxRoll)];
		}
	}
	return piece;
}

bool BattleMusic::shouldSwitch(Mood playingMood, Mood wantedMood, float playedSeconds)
{
	if (playingMood == NoMood)
	{
		return true;
	}
	if (wantedMood == playingMood)
	{
		return false;
	}
	if (wantedMood > playingMood)
	{
		return true;
	}
	return playedSeconds > SecondsBeforeCalming;
}

int BattleMusic::trackIndex(Mood mood, int piece)
{
	return mood == Action ? TensionPieces + piece : piece;
}

int BattleMusic::Shared::pickNext()
{
	std::lock_guard<std::mutex> l(lock);
	int piece = pickPiece(wantedMood, lastMood, lastPiece, rng);
	playingMood = wantedMood;
	lastMood = wantedMood;
	lastPiece = piece;
	pieceStarted = std::chrono::steady_clock::now();
	return trackIndex(wantedMood, piece);
}

BattleMusic::BattleMusic() : shared(mksp<Shared>())
{
	auto now = std::chrono::system_clock::now().time_since_epoch();
	shared->rng.seed(std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
}

BattleMusic::~BattleMusic()
{
	// Leave the player's volume as it was
	if (fade != Fade::None)
	{
		setFadeGain(1.0f);
	}
}

float BattleMusic::fadeOutLevel(Mood mood, float seconds)
{
	int steps = (int)(seconds / BlockSeconds);
	int level = 32767 - steps * (int)mood * 2000;
	return level <= 0 ? 0.0f : (float)level / 32767.0f;
}

float BattleMusic::fadeInLevel(Mood mood, float seconds)
{
	int steps = (int)(seconds / BlockSeconds);
	int level = steps * (int)mood * 2000;
	return level >= 32767 ? 1.0f : (float)level / 32767.0f;
}

void BattleMusic::setFadeGain(float level)
{
	if (fw().soundBackend)
	{
		fw().soundBackend->setGain(SoundBackend::Gain::Music, fadeBaseGain * level);
	}
}

void BattleMusic::start(GameState &state, Battle &battle)
{
	auto &jukebox = *fw().jukebox;
	auto tracks = jukebox.getPlaylist(JukeBox::PlayList::Tactical);
	auto action = jukebox.getPlaylist(JukeBox::PlayList::Action);
	if (tracks.size() != TensionPieces || action.size() != ActionPieces)
	{
		LogWarning("Battle music needs {0} tactical and {1} action tracks, found {2} and {3}: "
		           "playing the tactical playlist instead",
		           TensionPieces, ActionPieces, tracks.size(), action.size());
		jukebox.play(JukeBox::PlayList::Tactical);
		return;
	}
	tracks.insert(tracks.end(), action.begin(), action.end());
	lastActionMusic = Options::actionMusicOption.get();
	{
		std::lock_guard<std::mutex> l(shared->lock);
		shared->wantedMood = moodFor(state, battle, lastActionMusic);
	}
	auto s = shared;
	jukebox.play(tracks, [s]() { return s->pickNext(); });
	started = true;
}

void BattleMusic::update(GameState &state, Battle &battle)
{
	if (!started)
	{
		return;
	}
	bool actionMusic = Options::actionMusicOption.get();
	Mood wanted = moodFor(state, battle, actionMusic);
	bool change;
	{
		std::lock_guard<std::mutex> l(shared->lock);
		shared->wantedMood = wanted;
		float played = std::chrono::duration<float>(std::chrono::steady_clock::now() -
		                                            shared->pieceStarted)
		                   .count();
		change = shouldSwitch(shared->playingMood, wanted, played);
		// 0xafe33: turning the option on or off starts a new piece straight away.
		if (actionMusic != lastActionMusic)
		{
			change = true;
		}
	}
	bool optionToggled = actionMusic != lastActionMusic;
	lastActionMusic = actionMusic;
	auto now = std::chrono::steady_clock::now();
	if (fade == Fade::Out)
	{
		float level = fadeOutLevel(fadeMood, std::chrono::duration<float>(now - fadeStarted).count());
		setFadeGain(level);
		if (level <= 0.0f)
		{
			// Faded out: the new piece starts, and comes up
			fw().jukebox->next();
			fade = Fade::In;
			fadeStarted = now;
		}
		return;
	}
	if (fade == Fade::In)
	{
		float level = fadeInLevel(fadeMood, std::chrono::duration<float>(now - fadeStarted).count());
		setFadeGain(level);
		if (level >= 1.0f)
		{
			fade = Fade::None;
		}
		if (!change)
		{
			return;
		}
	}
	if (change)
	{
		LogInfo("Battle music: mood {0}", (int)wanted);
		// Turning the option on or off cuts straight to a new piece (0xafe33)
		if (optionToggled || !fw().soundBackend)
		{
			fw().jukebox->next();
			return;
		}
		if (fade == Fade::None)
		{
			fadeBaseGain = fw().soundBackend->getGain(SoundBackend::Gain::Music);
		}
		fade = Fade::Out;
		fadeMood = wanted;
		fadeStarted = now;
	}
}

} // namespace OpenApoc
