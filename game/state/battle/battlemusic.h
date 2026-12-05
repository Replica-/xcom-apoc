#pragma once

#include "library/sp.h"
#include "library/xorshift.h"
#include <chrono>
#include <cstdint>
#include <mutex>

namespace OpenApoc
{

class Battle;
class GameState;

// The original game's battle music (TACP.EXE 0xafdf0, called from the battle loop).
//
// The battle sets a mood (0x24030): action (3) while the player can see a conscious unit that is
// hostile to them, either way round, otherwise tension (2). Each mood plays its own group of
// pieces: tension the ten pieces of /MUSIC/GROUP_2 (OpenApoc's "tactical" playlist), action the
// eight of /MUSIC/GROUP_3 (the "action" playlist). With the Action music option off, the mood
// never rises above tension.
//
// The music moves up to a higher mood at once, but only drops to a lower one after the piece has
// played for a while (0x2a8eb4 > 50 blocks read). When a piece ends, the next one is picked for
// the mood at that moment. The pieces are picked from a table per mood (0x2a8dec), never the
// same piece twice in a row within one mood.
class BattleMusic
{
  public:
	enum Mood
	{
		NoMood = -1,
		Tension = 2,
		Action = 3,
	};

	// Number of pieces in each group, as in the playlists.
	static const int TensionPieces = 10;
	static const int ActionPieces = 8;

	// How long a piece plays before the music may drop to a lower mood. The original reads the
	// music in 48 KB blocks (22050 Hz, 16-bit stereo, so 0.557 s each), four at once when a
	// piece starts, and allows the drop once 51 blocks have been read: 47 blocks after the start.
	static constexpr float SecondsBeforeCalming = 47.0f * 0xC000 / (22050.0f * 4.0f);

	// The mood the battle asks for now (0x24030).
	static Mood moodFor(GameState &state, Battle &battle, bool actionMusic);

	// The original's choice of piece for a mood (0x2a8de8 counts, 0x2a8dec table). It avoids the
	// last piece when the mood is the same as last time, trying up to 100 times.
	// Returns the piece's number within its group.
	static int pickPiece(Mood mood, Mood lastMood, int lastPiece, Xorshift128Plus<uint32_t> &rng);

	// Whether the music should change from playingMood to wantedMood, after the current piece
	// has played for playedSeconds.
	static bool shouldSwitch(Mood playingMood, Mood wantedMood, float playedSeconds);

	// Index of a piece in the combined track list (tension pieces, then action pieces).
	static int trackIndex(Mood mood, int piece);

	// The fade on a change of mood (0xb1400, 0xb12e0): the volume moves mood x 2000 of 32767 a
	// step, one step for each 48 KB block of music read (about 0.56 s), down to nothing, then
	// the new piece starts and comes up the same way.
	static constexpr float BlockSeconds = 0xC000 / (22050.0f * 4.0f);
	// The share of the volume left after fading out for so long, and reached after fading in
	static float fadeOutLevel(Mood mood, float seconds);
	static float fadeInLevel(Mood mood, float seconds);

	BattleMusic();
	~BattleMusic();

	// Starts the battle music through the jukebox.
	void start(GameState &state, Battle &battle);
	// Called every frame while the battle is shown.
	void update(GameState &state, Battle &battle);

  private:
	// Shared with the jukebox's picker, which runs on the music thread when a piece ends.
	struct Shared
	{
		std::mutex lock;
		Mood wantedMood = Tension;
		Mood playingMood = NoMood;
		Mood lastMood = NoMood;
		int lastPiece = -1;
		std::chrono::steady_clock::time_point pieceStarted;
		Xorshift128Plus<uint32_t> rng;

		// Picks the next piece for the wanted mood and returns its track index.
		int pickNext();
	};
	sp<Shared> shared;
	bool started = false;
	bool lastActionMusic = true;

	enum class Fade
	{
		None,
		Out,
		In
	};
	Fade fade = Fade::None;
	Mood fadeMood = Tension;
	std::chrono::steady_clock::time_point fadeStarted;
	// The player's music volume, put back after the fade
	float fadeBaseGain = 1.0f;
	void setFadeGain(float level);
};

} // namespace OpenApoc
