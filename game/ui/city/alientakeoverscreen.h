#pragma once

#include "framework/stage.h"
#include "game/state/stateobject.h"
#include "library/sp.h"
#include "library/strings.h"

namespace OpenApoc
{

class GameState;
class Form;
class Organisation;

// The original's "ALIEN TAKEOVER" announcement (UFO2P.EXE 0x6fe10)
class AlienTakeoverScreen : public Stage
{
  private:
	sp<Form> menuform;
	sp<GameState> state;
	StateRef<Organisation> organisation;
	UString text;

  public:
	AlienTakeoverScreen(sp<GameState> state, StateRef<Organisation> org, const UString &text);
	~AlienTakeoverScreen() override;
	void begin() override;
	void pause() override;
	void resume() override;
	void finish() override;
	void eventOccurred(Event *e) override;
	void update() override;
	void render() override;
	bool isTransition() override;
};
}; // namespace OpenApoc
