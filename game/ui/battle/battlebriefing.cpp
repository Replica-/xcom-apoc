#include "game/ui/battle/battlebriefing.h"
#include "forms/form.h"
#include "forms/graphic.h"
#include "forms/graphicbutton.h"
#include "forms/label.h"
#include "forms/ui.h"
#include "framework/data.h"
#include "framework/event.h"
#include "framework/framework.h"
#include "framework/keycodes.h"
#include "framework/logger.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/gamestate.h"
#include "game/ui/battle/battleprestart.h"
#include "game/ui/tileview/battleview.h"

namespace OpenApoc
{

namespace
{
// The original's mission types, which index its briefing texts and pictures (TACP.EXE 0x1ed348)
enum : int
{
	BRIEFING_ALIEN_SEARCH = 0,
	BRIEFING_RAID = 1,
	BRIEFING_ALIENS_ATTACK_BASE = 2,
	BRIEFING_ALIENS_ATTACK_LAST_BASE = 3,
	BRIEFING_UFO = 20,
	BRIEFING_TROOPS_ATTACK_BASE = 21,
	BRIEFING_TROOPS_ATTACK_LAST_BASE = 22,
	BRIEFING_COUNT = 23
};

// Alien buildings by function (types 5 to 14)
static const std::map<UString, int> alienFunctionMap = {
    {"Incubator Chamber", 5},    {"Spawning Chamber", 6},
    {"Food Chamber", 7},         {"Megapod Chamber", 8},
    {"Sleeping Chamber", 9},     {"Organic Factory", 10},
    {"Alien Farm", 11},          {"Control Chamber", 12},
    {"Maintenance Factory", 13}, {"Dimension Gate Generator", 14},
};

// The picture for each mission type (TACP.EXE 0xb2040)
static const std::vector<UString> briefingImages = {
    "xcom3/tacdata/brief.pcx",    "xcom3/tacdata/brief2.pcx",  "xcom3/tacdata/brief4.pcx",
    "xcom3/tacdata/brief4.pcx",   "xcom3/tacdata/brief5.pcx",  "xcom3/tacdata/alienm6.pcx",
    "xcom3/tacdata/alienm10.pcx", "xcom3/tacdata/alienm4.pcx", "xcom3/tacdata/alienm1.pcx",
    "xcom3/tacdata/alienm9.pcx",  "xcom3/tacdata/alienm8.pcx", "xcom3/tacdata/alienm3.pcx",
    "xcom3/tacdata/alienm2.pcx",  "xcom3/tacdata/alienm7.pcx", "xcom3/tacdata/alienm5.pcx",
    "xcom3/tacdata/alienm4.pcx",  "xcom3/tacdata/alienm5.pcx", "xcom3/tacdata/alienm4.pcx",
    "xcom3/tacdata/alienm5.pcx",  "xcom3/tacdata/brief2.pcx",  "xcom3/tacdata/brief3.pcx",
    "xcom3/tacdata/brief4.pcx",   "xcom3/tacdata/brief4.pcx",
};

// The briefing texts are read from the player's own TACP.EXE: a list of nul-terminated strings
// (at 0x292db4 in memory, file offset 0x2e0523 in the Steam executable), one per mission type
static const size_t BRIEFING_TEXT_FILE_OFFSET = 0x2e0523;

UString getOriginalBriefing(int index)
{
	static std::vector<UString> texts;
	static bool loaded = false;
	if (!loaded)
	{
		loaded = true;
		auto file = fw().data->fs.open("xcom3/tacexe/tacp.exe");
		if (!file)
		{
			LogWarning("Briefing texts: can't open tacp.exe");
			return "";
		}
		auto data = file.readAll();
		const size_t size = file.size();
		size_t offset = BRIEFING_TEXT_FILE_OFFSET;
		std::vector<UString> found;
		for (int i = 0; i < BRIEFING_COUNT && offset < size; i++)
		{
			std::string text;
			while (offset < size && data[offset] != 0)
			{
				const unsigned char c = (unsigned char)data[offset++];
				text += c < 0x80 ? (char)c : '?';
			}
			offset++;
			found.emplace_back(text);
		}
		// Entries 4 and 15 to 18 are the same unused placeholder; if they aren't, this is an
		// executable with other offsets
		bool valid = found.size() == BRIEFING_COUNT && !found[4].empty();
		for (int i = 15; valid && i <= 18; i++)
		{
			valid = found[i] == found[4];
		}
		if (!valid)
		{
			LogWarning("Briefing texts: tacp.exe isn't the expected version");
			return "";
		}
		texts = std::move(found);
	}
	return index >= 0 && index < (int)texts.size() ? texts[index] : "";
}
} // namespace

BattleBriefing::BattleBriefing(sp<GameState> state, StateRef<Organisation> targetOrg,
                               UString location, bool isBuilding, bool isRaid,
                               std::shared_future<void> gameStateTask)
    : Stage(), menuform(ui().getForm("battle/briefing")), loading_task(std::move(gameStateTask)),
      state(state)
{

	menuform->findControlTyped<Label>("TEXT_DATE")
	    ->setText(format("{0}      {1}", state->gameTime.getLongDateString(),
	                     state->gameTime.getShortTimeString()));

	// As in the original game: the briefing screen (TACP.EXE 0xb2b20) shows text and a picture
	// chosen by the mission type (0x1ed348), from the lists at 0x292db4 and 0xb2040
	int briefingIndex = BRIEFING_UFO;
	if (isBuilding)
	{
		auto building = StateRef<Building>(&*state, location);
		if (building->base && building->owner == state->getPlayer())
		{
			const bool lastBase = state->player_bases.size() == 1;
			if (targetOrg == state->getAliens())
			{
				briefingIndex =
				    lastBase ? BRIEFING_ALIENS_ATTACK_LAST_BASE : BRIEFING_ALIENS_ATTACK_BASE;
			}
			else
			{
				briefingIndex =
				    lastBase ? BRIEFING_TROOPS_ATTACK_LAST_BASE : BRIEFING_TROOPS_ATTACK_BASE;
			}
		}
		else if (building->owner == state->getAliens())
		{
			auto it = alienFunctionMap.find(building->function->name);
			briefingIndex = it != alienFunctionMap.end() ? it->second : BRIEFING_ALIEN_SEARCH;
		}
		else
		{
			briefingIndex = isRaid ? BRIEFING_RAID : BRIEFING_ALIEN_SEARCH;
		}
	}
	menuform->findControlTyped<Graphic>("BRIEFING_IMAGE")
	    ->setImage(fw().data->loadImage(briefingImages[briefingIndex]));
	menuform->findControlTyped<Label>("TEXT_BRIEFING")->setText(getOriginalBriefing(briefingIndex));
	// The titles at TACP.EXE 0x2927b2: base attacks have their own
	const bool baseAttack = briefingIndex == BRIEFING_ALIENS_ATTACK_BASE ||
	                        briefingIndex == BRIEFING_ALIENS_ATTACK_LAST_BASE ||
	                        briefingIndex == BRIEFING_TROOPS_ATTACK_BASE ||
	                        briefingIndex == BRIEFING_TROOPS_ATTACK_LAST_BASE;
	menuform->findControlTyped<Label>("TEXT_TITLE")
	    ->setText(baseAttack ? tr("BASE ATTACK") : tr("MISSION BRIEFING"));

	menuform->findControlTyped<GraphicButton>("BUTTON_REAL_TIME")->setVisible(false);
	menuform->findControlTyped<GraphicButton>("BUTTON_TURN_BASED")->setVisible(false);

	menuform->findControlTyped<GraphicButton>("BUTTON_REAL_TIME")
	    ->addCallback(FormEventType::ButtonClick,
	                  [this](Event *)
	                  {
		                  this->state->current_battle->setMode(Battle::Mode::RealTime);
		                  fw().stageQueueCommand(
		                      {StageCmd::Command::REPLACEALL, mksp<BattlePreStart>(this->state)});
	                  });

	menuform->findControlTyped<GraphicButton>("BUTTON_TURN_BASED")
	    ->addCallback(FormEventType::ButtonClick,
	                  [this](Event *)
	                  {
		                  this->state->current_battle->setMode(Battle::Mode::TurnBased);
		                  fw().stageQueueCommand(
		                      {StageCmd::Command::REPLACEALL, mksp<BattlePreStart>(this->state)});
	                  });
}

void BattleBriefing::begin() {}

void BattleBriefing::pause() {}

void BattleBriefing::resume() {}

void BattleBriefing::finish() {}

void BattleBriefing::eventOccurred(Event *e)
{
	menuform->eventOccured(e);
	if (e->type() == EVENT_KEY_DOWN)
	{
		if (e->keyboard().KeyCode == SDLK_RETURN || e->keyboard().KeyCode == SDLK_KP_ENTER)
		{
			menuform->findControl("BUTTON_REAL_TIME")->click();
			return;
		}
		if (e->keyboard().KeyCode == SDLK_SPACE)
		{
			menuform->findControl("BUTTON_TURN_BASED")->click();
			return;
		}
	}
}

void BattleBriefing::update()
{
	menuform->update();

	auto status = this->loading_task.wait_for(std::chrono::seconds(0));
	switch (status)
	{
		case std::future_status::ready:
		{
			menuform->findControlTyped<GraphicButton>("BUTTON_REAL_TIME")->setVisible(true);
			menuform->findControlTyped<GraphicButton>("BUTTON_TURN_BASED")->setVisible(true);
		}
			return;
		default:
			// Not yet finished
			return;
	}
}

void BattleBriefing::render()
{
	menuform->render();
	// FIXME: Draw "loading" in the bottom ?
}

bool BattleBriefing::isTransition() { return false; }

}; // namespace OpenApoc
