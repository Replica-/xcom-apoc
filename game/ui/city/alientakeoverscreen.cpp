#include "game/ui/city/alientakeoverscreen.h"
#include "forms/form.h"
#include "forms/label.h"
#include "forms/ui.h"
#include "framework/event.h"
#include "framework/framework.h"
#include "framework/keycodes.h"
#include "game/state/gamestate.h"
#include "game/state/shared/organisation.h"

namespace OpenApoc
{

AlienTakeoverScreen::AlienTakeoverScreen(sp<GameState> state, StateRef<Organisation> org,
                                         const UString &text)
    : Stage(), menuform(ui().getForm("city/alien_takeover")), state(state), organisation(org),
      text(text)
{
}

AlienTakeoverScreen::~AlienTakeoverScreen() = default;

void AlienTakeoverScreen::begin()
{
	menuform->findControlTyped<Label>("TEXT_FUNDS")->setText(state->getPlayerBalance());
	menuform->findControlTyped<Label>("TEXT_DATE")->setText(state->gameTime.getLongDateString());
	menuform->findControlTyped<Label>("TEXT_ORGANISATION")->setText(organisation->name);
	menuform->findControlTyped<Label>("TEXT_BODY")->setText(text);
}

void AlienTakeoverScreen::pause() {}

void AlienTakeoverScreen::resume() {}

void AlienTakeoverScreen::finish() {}

void AlienTakeoverScreen::eventOccurred(Event *e)
{
	menuform->eventOccured(e);

	// ENTER and ESCAPE are the OK button's hotkeys in the original
	if (e->type() == EVENT_KEY_DOWN)
	{
		switch (e->keyboard().KeyCode)
		{
			case SDLK_ESCAPE:
			case SDLK_RETURN:
			case SDLK_KP_ENTER:
				menuform->findControl("BUTTON_OK")->click();
				return;
		}
	}

	if (e->type() == EVENT_FORM_INTERACTION && e->forms().EventFlag == FormEventType::ButtonClick &&
	    e->forms().RaisedBy->Name == "BUTTON_OK")
	{
		fw().stageQueueCommand({StageCmd::Command::POP});
	}
}

void AlienTakeoverScreen::update() { menuform->update(); }

void AlienTakeoverScreen::render()
{
	fw().stageGetPrevious(this->shared_from_this())->render();
	menuform->render();
}

bool AlienTakeoverScreen::isTransition() { return false; }

}; // namespace OpenApoc
