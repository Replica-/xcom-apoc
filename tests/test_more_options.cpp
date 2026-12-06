// Headless check of the More Options screen: its tabs, the size of its rows and controls, and
// the UI scale buttons. Runs without a window, so it also runs without audio.
#include "forms/form.h"
#include "forms/graphicbutton.h"
#include "forms/label.h"
#include "forms/listbox.h"
#include "framework/configfile.h"
#include "framework/event.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "framework/options.h"
#include "game/state/gamestate.h"
#include "game/ui/general/moreoptions.h"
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

void click(MoreOptions &screen, const UString &id)
{
	FormsEvent e;
	e.forms().RaisedBy = screen.getForm()->findControl(id);
	e.forms().EventFlag = FormEventType::ButtonClick;
	screen.eventOccurred(&e);
}

// Every control must sit inside its parent (list rows are placed by their list box, so they
// are left to the row width check)
void checkBounds(const sp<Control> &control, int &outside)
{
	for (const auto &child : control->Controls)
	{
		if (child->Location.x < 0 || child->Location.y < 0 ||
		    child->Location.x + child->Size.x > control->Size.x ||
		    child->Location.y + child->Size.y > control->Size.y)
		{
			std::cout << "    " << child->Name.c_str() << " at " << child->Location.x << ","
			          << child->Location.y << " size " << child->Size.x << "x" << child->Size.y
			          << " is outside " << control->Name.c_str() << " (" << control->Size.x << "x"
			          << control->Size.y << ")\n";
			outside++;
		}
		if (!std::dynamic_pointer_cast<ListBox>(child))
		{
			checkBounds(child, outside);
		}
	}
}

const std::list<std::pair<UString, UString>> tabs = {{"TAB_BATTLE", "PAGE_BATTLE"},
                                                     {"TAB_CITY", "PAGE_CITY"},
                                                     {"TAB_INTERFACE", "PAGE_INTERFACE"},
                                                     {"TAB_TWEAKS", "PAGE_TWEAKS"},
                                                     {"TAB_GENERAL", "PAGE_GENERAL"}};

bool onlyPageVisible(const sp<Form> &form, const UString &page)
{
	for (const auto &tab : tabs)
	{
		if (form->findControl(tab.second)->isVisible() != (tab.second == page))
		{
			return false;
		}
	}
	return true;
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

	auto state = mksp<GameState>();
	if (!check(state->loadGame(config().getString("common")) &&
	               state->loadGame(config().getString("gamestate")),
	           "game state loads"))
	{
		return EXIT_FAILURE;
	}
	state->startGame();
	state->initState();

	const int savedScale = Options::screenUIScaleOption.get();
	Options::screenUIScaleOption.set(120);

	auto screen = mksp<MoreOptions>(state);
	screen->begin();
	auto form = screen->getForm();

	std::cout << "Layout\n";
	check(form->Size.x == 920 && form->Size.y == 560, "the screen is 920x560");
	int outside = 0;
	checkBounds(form, outside);
	check(outside == 0, "every control fits inside its parent");

	std::cout << "Lists\n";
	const std::list<std::pair<UString, size_t>> lists = {{"BATTLE_NOTIFICATIONS_LIST", 10},
	                                                     {"CITY_NOTIFICATIONS_LIST", 19},
	                                                     {"INTERFACE_NOTIFICATIONS_LIST", 13},
	                                                     {"TWEAKS_NOTIFICATIONS_LIST", 5}};
	for (const auto &list : lists)
	{
		auto listBox = form->findControlTyped<ListBox>(list.first);
		check(listBox && listBox->Controls.size() == list.second,
		      list.first + " has " + std::to_string(list.second) + " rows");
		bool rowsFit = listBox != nullptr;
		if (listBox)
		{
			for (const auto &row : listBox->Controls)
			{
				rowsFit = rowsFit && row->Size.x == listBox->Size.x;
				for (const auto &part : row->Controls)
				{
					rowsFit = rowsFit && part->Location.x + part->Size.x <= row->Size.x;
				}
			}
		}
		check(rowsFit, list.first + " rows span the list and their labels fit");
	}

	std::cout << "Tabs\n";
	check(onlyPageVisible(form, "PAGE_BATTLE"), "the Battlescape tab is shown first");
	for (const auto &tab : tabs)
	{
		click(*screen, tab.first);
		const auto button = form->findControl(tab.first);
		const auto marker = form->findControl("TAB_MARKER");
		check(onlyPageVisible(form, tab.second) && marker->Location.x == button->Location.x,
		      tab.first + " shows only " + tab.second + " and moves the marker under it");
	}
	screen->finish();
	screen->begin();
	check(onlyPageVisible(form, "PAGE_GENERAL"), "the last tab is kept when the screen reopens");

	std::cout << "Number options\n";
	{
		const int savedRepair = config().getInt("OpenApoc.Mod.MaxTileRepair");
		sp<TextEdit> edit;
		for (const auto &row :
		     form->findControlTyped<ListBox>("TWEAKS_NOTIFICATIONS_LIST")->Controls)
		{
			if (*row->getData<UString>() == "OpenApoc.Mod.MaxTileRepair")
			{
				for (const auto &child : row->Controls)
				{
					if (auto e = std::dynamic_pointer_cast<TextEdit>(child))
					{
						edit = e;
					}
				}
			}
		}
		if (check(edit != nullptr, "the tile repair row holds a text box"))
		{
			edit->setText(std::to_string(savedRepair == 7 ? 8 : 7));
			screen->finish();
			check(config().getInt("OpenApoc.Mod.MaxTileRepair") == (savedRepair == 7 ? 8 : 7),
			      "a number typed in the row is saved");
			config().set("OpenApoc.Mod.MaxTileRepair", savedRepair);
			screen->begin();
		}
	}

	std::cout << "UI scale\n";
	const auto value = form->findControlTyped<Label>("UISCALE_VALUE");
	check(value->getText() == "120%", "the default UI scale shows as 120%");
	click(*screen, "UISCALE_UP");
	check(Options::screenUIScaleOption.get() == 130 && value->getText() == "130%",
	      "Larger raises it to 130%");
	click(*screen, "UISCALE_DOWN");
	click(*screen, "UISCALE_DOWN");
	check(Options::screenUIScaleOption.get() == 110 && value->getText() == "110%",
	      "Smaller twice lowers it to 110%");
	Options::screenUIScaleOption.set(300);
	click(*screen, "UISCALE_UP");
	check(Options::screenUIScaleOption.get() == 300, "it stops at 300%");
	Options::screenUIScaleOption.set(50);
	click(*screen, "UISCALE_DOWN");
	check(Options::screenUIScaleOption.get() == 50, "it stops at 50%");

	Options::screenUIScaleOption.set(savedScale);

	std::cout << (failures == 0 ? "ALL CHECKS PASSED\n" : "SOME CHECKS FAILED\n");
	return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
