#pragma once

#include "library/sp.h"
#include "library/strings.h"
#include <functional>
#include <vector>

namespace OpenApoc
{

class Framework;

class JukeBox
{
  public:
	enum class PlayMode
	{
		Once,
		Loop,
		Shuffle
	};
	enum class PlayList
	{
		None,
		City,
		Tactical,
		Action,
		Alien
	};
	virtual ~JukeBox() = default;
	virtual void play(PlayList list, PlayMode mode = PlayMode::Shuffle) = 0;
	virtual void play(const std::vector<UString> &tracks, PlayMode mode = PlayMode::Shuffle) = 0;
	// Plays tracks chosen one at a time: pickNext returns the index (into tracks) of the next
	// track to play whenever one is needed. It may be called from the music thread.
	virtual void play(const std::vector<UString> &tracks, std::function<int()> pickNext) = 0;
	// Starts the next track now (from pickNext, or the playlist), cutting off the current one.
	virtual void next() = 0;
	virtual void stop() = 0;
	virtual void loadPlaylists() = 0;
	// The entries of a loaded playlist, in file order.
	virtual std::vector<UString> getPlaylist(PlayList list) const = 0;
};

up<JukeBox> createJukebox(Framework &fw);

} // namespace OpenApoc
