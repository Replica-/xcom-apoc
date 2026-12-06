#include "game/ui/general/moreoptions.h"
#include "forms/checkbox.h"
#include "forms/form.h"
#include "forms/graphicbutton.h"
#include "forms/label.h"
#include "forms/listbox.h"
#include "forms/textedit.h"
#include "forms/ui.h"
#include "framework/configfile.h"
#include "framework/data.h"
#include "framework/event.h"
#include "framework/framework.h"
#include "framework/keycodes.h"
#include "framework/options.h"
#include "game/state/gamestate.h"
#include <algorithm>
#include <functional>
#include <iomanip>
#include <regex>
#include <sstream>

namespace OpenApoc
{
namespace
{
// Options shown on each tab of the More Options screen
static const std::list<std::pair<UString, UString>> battlescapeList = {
    {"OpenApoc.NewFeature", "InstantExplosionDamage"},
    {"OpenApoc.NewFeature", "UFODamageModel"},
    {"OpenApoc.NewFeature", "NoInstantThrows"},
    {"OpenApoc.NewFeature", "GravliftLineOfFire"},
    {"OpenApoc.NewFeature", "PayloadExplosion"},
    {"OpenApoc.NewFeature", "AllowForceFiringParallel"},
    {"OpenApoc.NewFeature", "RunAndKneel"},
    {"OpenApoc.NewFeature", "AutoReload"},
    {"OpenApoc.NewFeature", "LoadSameAmmo"},
    {"OpenApoc.NewFeature", "AIUsesWholeInventory"},
};

static const std::list<std::pair<UString, UString>> cityscapeList = {
    {"OpenApoc.NewFeature", "FerryChecksRelationshipWhenBuying"},
    {"OpenApoc.NewFeature", "AllowManualCityTeleporters"},
    {"OpenApoc.NewFeature", "AllowManualCargoFerry"},
    {"OpenApoc.NewFeature", "AllowSoldierTaxiUse"},
    {"OpenApoc.NewFeature", "AllowAttackingOwnedVehicles"},
    {"OpenApoc.NewFeature", "CallExistingFerry"},
    {"OpenApoc.NewFeature", "StoreDroppedEquipment"},
    {"OpenApoc.NewFeature", "EnforceCargoLimits"},
    {"OpenApoc.NewFeature", "AllowNearbyVehicleLootPickup"},
    {"OpenApoc.NewFeature", "AllowBuildingLootDeposit"},
    {"OpenApoc.NewFeature", "ArmoredRoads"},
    {"OpenApoc.NewFeature", "CrashingGroundVehicles"},
    {"OpenApoc.NewFeature", "CollapseRaidedBuilding"},
    {"OpenApoc.NewFeature", "ScrambleOnUnintentionalHit"},
    {"OpenApoc.NewFeature", "CrashingDimensionGate"},
    {"OpenApoc.NewFeature", "CrashingOutOfFuel"},
    {"OpenApoc.NewFeature", "ATVUFOMission"},
    {"OpenApoc.NewFeature", "TargetingModulesNarrowSpread"},
    {"OpenApoc.NewFeature", "PointDefenceFullLead"},
};

static const std::list<std::pair<UString, UString>> interfaceList = {
    {"OpenApoc.NewFeature", "OpenApocCityControls"},
    {"OpenApoc.NewFeature", "BattlescapeVertScroll"},
    {"OpenApoc.NewFeature", "SingleSquadSelect"},
    {"OpenApoc.NewFeature", "DisplayUnitPaths"},
    {"OpenApoc.NewFeature", "IsoOnlyFollow"},
    {"OpenApoc.NewFeature", "SkipTurboMovement"},
    {"OpenApoc.NewFeature", "MarketOnRight"},
    {"OpenApoc.NewFeature", "LeftClickIconEquip"},
    {"OpenApoc.NewFeature", "ShowCurrentDimensionVehicles"},
    {"OpenApoc.NewFeature", "ShowNonXCOMVehiclesPrefix"},
    {"OpenApoc.NewFeature", "formatAsCurrency"},
    {"OpenApoc.NewFeature", "GravliftSounds"},
    {"OpenApoc.NewFeature", "AlternateVehicleShieldSound"},
};

static const std::list<std::pair<UString, UString>> tweaksList = {
    {"OpenApoc.Mod", "MaxTileRepair"},     {"OpenApoc.Mod", "SceneryRepairCostFactor"},
    {"OpenApoc.Mod", "RaidHostileAction"}, {"OpenApoc.Mod", "StunHostileAction"},
    {"OpenApoc.Mod", "InvulnerableRoads"},
};

// Each option list and the list box that shows it
static const std::list<std::pair<UString, const std::list<std::pair<UString, UString>> *>>
    optionPages = {{"BATTLE_NOTIFICATIONS_LIST", &battlescapeList},
                   {"CITY_NOTIFICATIONS_LIST", &cityscapeList},
                   {"INTERFACE_NOTIFICATIONS_LIST", &interfaceList},
                   {"TWEAKS_NOTIFICATIONS_LIST", &tweaksList}};

// Tab buttons and the page each one shows
static const std::list<std::pair<UString, UString>> tabPages = {{"TAB_BATTLE", "PAGE_BATTLE"},
                                                                {"TAB_CITY", "PAGE_CITY"},
                                                                {"TAB_INTERFACE", "PAGE_INTERFACE"},
                                                                {"TAB_TWEAKS", "PAGE_TWEAKS"},
                                                                {"TAB_GENERAL", "PAGE_GENERAL"}};

// Vanilla mode: the value each option must have to behave like the original game.
// Every option listed here defaults to the opposite value in OpenApoc, so turning vanilla mode
// off restores the OpenApoc defaults by inverting these values.
// Options whose original behaviour is unknown, or that only affect presentation or tuning
// (GravliftSounds, AlternateVehicleShieldSound, ScrambleOnUnintentionalHit, SkipTurboMovement,
// formatAsCurrency, IsoOnlyFollow, SeedRng, DebugCommandsVisible and the OpenApoc.Mod values),
// are left as they are.
static const std::list<std::pair<UString, bool>> vanillaList = {
    // Battlescape
    {"OpenApoc.NewFeature.InstantExplosionDamage", false},
    {"OpenApoc.NewFeature.NoInstantThrows", false},
    {"OpenApoc.NewFeature.GravliftLineOfFire", false},
    {"OpenApoc.NewFeature.PayloadExplosion", false},
    {"OpenApoc.NewFeature.DisplayUnitPaths", false},
    {"OpenApoc.NewFeature.AllowForceFiringParallel", false},
    {"OpenApoc.NewFeature.RunAndKneel", false},
    {"OpenApoc.NewFeature.AutoReload", false},
    {"OpenApoc.NewFeature.LoadSameAmmo", false},
    {"OpenApoc.NewFeature.AIUsesWholeInventory", false},
    {"OpenApoc.NewFeature.BattlescapeVertScroll", false},
    // Cityscape
    {"OpenApoc.NewFeature.FerryChecksRelationshipWhenBuying", false},
    {"OpenApoc.NewFeature.AllowManualCityTeleporters", false},
    {"OpenApoc.NewFeature.AllowManualCargoFerry", false},
    {"OpenApoc.NewFeature.AllowSoldierTaxiUse", false},
    {"OpenApoc.NewFeature.AllowAttackingOwnedVehicles", false},
    {"OpenApoc.NewFeature.CallExistingFerry", false},
    {"OpenApoc.NewFeature.StoreDroppedEquipment", false},
    {"OpenApoc.NewFeature.EnforceCargoLimits", true},
    {"OpenApoc.NewFeature.AllowNearbyVehicleLootPickup", false},
    {"OpenApoc.NewFeature.AllowBuildingLootDeposit", false},
    {"OpenApoc.NewFeature.ArmoredRoads", false},
    {"OpenApoc.NewFeature.CrashingGroundVehicles", false},
    {"OpenApoc.NewFeature.OpenApocCityControls", false},
    {"OpenApoc.NewFeature.MarketOnRight", false},
    {"OpenApoc.NewFeature.CrashingDimensionGate", false},
    {"OpenApoc.NewFeature.CrashingOutOfFuel", false},
    {"OpenApoc.NewFeature.ATVUFOMission", false},
    {"OpenApoc.NewFeature.TargetingModulesNarrowSpread", false},
    {"OpenApoc.NewFeature.PointDefenceFullLead", false},
    {"OpenApoc.NewFeature.ShowCurrentDimensionVehicles", false},
    {"OpenApoc.NewFeature.ShowNonXCOMVehiclesPrefix", false},
    // General
    {"OpenApoc.NewFeature.AdditionalUnitIcons", false},
    {"OpenApoc.NewFeature.AdvancedInventoryControls", false},
    {"OpenApoc.NewFeature.EnableAgentTemplates", false},
};

static bool isVanillaMode()
{
	for (const auto &option : vanillaList)
	{
		if (config().getBool(option.first) != option.second)
		{
			return false;
		}
	}
	return true;
}

static void setVanillaMode(bool vanilla)
{
	for (const auto &option : vanillaList)
	{
		config().set(option.first, vanilla ? option.second : !option.second);
	}
}

// By default, cityscape and battlescape options list treat all options as boolean values
// But we have some exceptions with different value types that needs to be properly checked
static const auto INT_NOTIFICATIONS_LIST = {"OpenApoc.Mod.MaxTileRepair"};
static const auto FLOAT_NOTIFICATIONS_LIST = {"OpenApoc.Mod.SceneryRepairCostFactor"};

static const std::regex NUMERIC_CHARS_REGEX("[^0-9.]");
sp<BitmapFont> font = nullptr;

static const float NUMERIC_OPTION_MAX_LIMIT = 100.0;
static const float NUMERIC_OPTION_MIN_LIMIT = 0;

static const int UI_SCALE_MIN = 50;
static const int UI_SCALE_MAX = 300;
static const int UI_SCALE_STEP = 10;

} // namespace
MoreOptions::MoreOptions(sp<GameState> state)
    : Stage(), menuform(ui().getForm("moreoptions")), state(state)
{
}
MoreOptions::~MoreOptions() {}

UString MoreOptions::getOptionFullName(const UString &optionSection,
                                       const UString &optionName) const
{
	const UString fullName = optionSection + "." + optionName;
	return fullName;
}

bool MoreOptions::getIfOptionInt(const UString &optionFullName) const
{
	const auto isOptionInt = std::find(INT_NOTIFICATIONS_LIST.begin(), INT_NOTIFICATIONS_LIST.end(),
	                                   optionFullName) != INT_NOTIFICATIONS_LIST.end();

	return isOptionInt;
}

bool MoreOptions::getIfOptionInt(const UString &optionSection, const UString &optionName) const
{
	const auto optionFullName = getOptionFullName(optionSection, optionName);
	const auto isOptionInt = getIfOptionInt(optionFullName);

	return isOptionInt;
}

bool MoreOptions::getIfOptionFloat(const UString &optionFullName) const
{
	const auto isOptionFloat =
	    std::find(FLOAT_NOTIFICATIONS_LIST.begin(), FLOAT_NOTIFICATIONS_LIST.end(),
	              optionFullName) != FLOAT_NOTIFICATIONS_LIST.end();

	return isOptionFloat;
}

bool MoreOptions::getIfOptionFloat(const UString &optionSection, const UString &optionName) const
{
	const auto optionFullName = getOptionFullName(optionSection, optionName);
	const auto isOptionFloat = getIfOptionFloat(optionFullName);

	return isOptionFloat;
}

void MoreOptions::saveLists()
{
	for (const auto &page : optionPages)
	{
		const auto listbox = menuform->findControlTyped<ListBox>(page.first);
		for (const auto &control : listbox->Controls)
		{
			const auto name = control->getData<UString>();
			// Number options are a row holding a text box
			sp<TextEdit> numberEdit;
			for (const auto &child : control->Controls)
			{
				if (auto edit = std::dynamic_pointer_cast<TextEdit>(child))
				{
					numberEdit = edit;
				}
			}

			const auto isOptionInt = getIfOptionInt(*name);

			if (isOptionInt)
			{
				// Using default value if getInt fails
				auto value = config().getInt(*name);

				try
				{
					value = std::stoi(numberEdit ? numberEdit->getText() : UString());

					if (value > NUMERIC_OPTION_MAX_LIMIT)
						value = (int)NUMERIC_OPTION_MAX_LIMIT;
					else if (value < NUMERIC_OPTION_MIN_LIMIT)
						value = (int)NUMERIC_OPTION_MIN_LIMIT;
				}
				catch (const std::exception &)
				{
				}

				config().set(*name, value);
				continue;
			}

			const auto isOptionFloat = getIfOptionFloat(*name);

			if (isOptionFloat)
			{
				// Using default value if getFloat fails
				auto value = config().getFloat(*name);

				try
				{
					value = std::stof(numberEdit ? numberEdit->getText() : UString());

					if (value > NUMERIC_OPTION_MAX_LIMIT)
						value = NUMERIC_OPTION_MAX_LIMIT;
					else if (value < NUMERIC_OPTION_MIN_LIMIT)
						value = NUMERIC_OPTION_MIN_LIMIT;
				}
				catch (const std::exception &)
				{
				}

				config().set(*name, value);
				continue;
			}

			config().set(*name, std::dynamic_pointer_cast<CheckBox>(control)->isChecked());
		}
	}
}

void MoreOptions::loadLists()
{
	saveLists();

	std::list<std::pair<std::list<std::pair<UString, UString>>, sp<ListBox>>>
	    notificationControlPairList = {};

	for (const auto &page : optionPages)
	{
		const auto listControl = menuform->findControlTyped<ListBox>(page.first);
		listControl->clear();

		notificationControlPairList.push_back({*page.second, listControl});
	}

	font = ui().getFont("smalfont");

	// This text edit list will be used to remove focus from a text edit when another one is clicked
	std::list<sp<TextEdit>> textEditList = {};

	for (const auto &notificationControlPair : notificationControlPairList)
	{
		const auto &notificationList = notificationControlPair.first;
		const auto &listControl = notificationControlPair.second;

		for (const auto &notification : notificationList)
		{
			const auto fullName = getOptionFullName(notification.first, notification.second);

			const auto isOptionInt = getIfOptionInt(fullName);

			if (isOptionInt)
			{
				const auto configValue = config().getInt(fullName);
				const auto labelText = std::to_string(configValue);

				const auto textEdit = createTextEditForNumericOptions(
				    notification.first, notification.second, listControl, labelText);

				const auto buttonUpCallback = [this, textEdit, fullName](const Event *)
				{
					try
					{
						auto value =
						    std::stoi(std::dynamic_pointer_cast<TextEdit>(textEdit)->getText());

						if (value >= NUMERIC_OPTION_MAX_LIMIT)
							return;

						value += 1;

						const auto labelText = std::to_string(value);
						textEdit->setText(labelText);
					}
					catch (const std::exception &)
					{
					}
				};

				const auto buttonDownCallback = [this, textEdit, fullName](const Event *)
				{
					try
					{
						auto value =
						    std::stoi(std::dynamic_pointer_cast<TextEdit>(textEdit)->getText());

						if (value <= NUMERIC_OPTION_MIN_LIMIT)
							return;

						value -= 1;

						const auto labelText = std::to_string(value);
						textEdit->setText(labelText);
					}
					catch (const std::exception &)
					{
					}
				};

				// The row holds the text box, its arrows and its name side by side: a control
				// only draws its children inside its own size
				const auto row = mksp<Control>();
				row->Size = {listControl->Size.x, listControl->ItemSize};
				row->setData(mksp<UString>(fullName));
				textEdit->setParent(row);

				addButtonsToNumericOption(row, listControl, buttonUpCallback, buttonDownCallback);

				addChildLabelToControl(row, notification.first, notification.second, listControl,
				                       65);

				listControl->addItem(row);
				textEditList.push_back(textEdit);

				continue;
			}

			const auto isOptionFloat = getIfOptionFloat(fullName);

			if (isOptionFloat)
			{
				const auto configValue = config().getFloat(fullName);

				std::stringstream stream;
				stream << std::fixed << std::setprecision(1) << configValue;
				const auto labelText = stream.str();

				const auto textEdit = createTextEditForNumericOptions(
				    notification.first, notification.second, listControl, labelText);

				const auto buttonUpCallback = [this, textEdit, fullName](const Event *)
				{
					try
					{
						auto value =
						    std::stof(std::dynamic_pointer_cast<TextEdit>(textEdit)->getText());

						if (value >= NUMERIC_OPTION_MAX_LIMIT)
							return;

						value += (float)0.1;

						std::stringstream stream;
						stream << std::fixed << std::setprecision(1) << value;
						const auto labelText = stream.str();

						textEdit->setText(labelText);
					}
					catch (const std::exception &)
					{
					}
				};

				const auto buttonDownCallback = [this, textEdit, fullName](const Event *)
				{
					try
					{
						auto value =
						    std::stof(std::dynamic_pointer_cast<TextEdit>(textEdit)->getText());

						if (value <= NUMERIC_OPTION_MIN_LIMIT)
							return;

						value -= (float)0.1;

						std::stringstream stream;
						stream << std::fixed << std::setprecision(1) << value;
						const auto labelText = stream.str();

						textEdit->setText(labelText);
					}
					catch (const std::exception &)
					{
					}
				};

				// The row holds the text box, its arrows and its name side by side: a control
				// only draws its children inside its own size
				const auto row = mksp<Control>();
				row->Size = {listControl->Size.x, listControl->ItemSize};
				row->setData(mksp<UString>(fullName));
				textEdit->setParent(row);

				addButtonsToNumericOption(row, listControl, buttonUpCallback, buttonDownCallback);

				addChildLabelToControl(row, notification.first, notification.second, listControl,
				                       65);

				listControl->addItem(row);
				textEditList.push_back(textEdit);

				continue;
			}

			const auto checkBox = mksp<CheckBox>(fw().data->loadImage("BUTTON_CHECKBOX_TRUE"),
			                                     fw().data->loadImage("BUTTON_CHECKBOX_FALSE"));
			checkBox->setChecked(config().getBool(fullName));

			configureOptionControlAndAddToControlListBox(checkBox, notification.first,
			                                             notification.second, listControl, 24);
		}
	}

	addFocusControlCallbackToNumberTextEdit(textEditList);
}

void MoreOptions::configureOptionControlAndAddToControlListBox(const sp<Control> &control,
                                                               const UString &optionSection,
                                                               const UString &optionName,
                                                               const sp<ListBox> &listControl,
                                                               const int &labelLocationHeight)
{
	const auto optionFullName = getOptionFullName(optionSection, optionName);

	control->Size = {listControl->Size.x, listControl->ItemSize};
	control->setData(mksp<UString>(optionFullName));
	addChildLabelToControl(control, optionSection, optionName, listControl, labelLocationHeight);
	listControl->addItem(control);
}

sp<TextEdit> MoreOptions::createTextEditForNumericOptions(const UString &optionSection,
                                                          const UString &optionName,
                                                          const sp<ListBox> &listControl,
                                                          const UString &labelText) const
{
	const auto optionFullName = getOptionFullName(optionSection, optionName);

	// Create textEdit
	const auto textEdit = mksp<TextEdit>(config().describe(optionSection, optionName), font);

	textEdit->setText(labelText);

	textEdit->Size = {25, listControl->ItemSize};
	textEdit->setData(mksp<UString>(optionFullName));

	// Add common callbacks

	// Validating if text changed and removing any non-numeric value if it was added
	textEdit->addCallback(FormEventType::TextChanged,
	                      [textEdit](Event *e)
	                      {
		                      try
		                      {
			                      const auto textValue = textEdit->getText();

			                      if (textValue.length() == 0)
			                      {
				                      return;
			                      }

			                      const char *lastChar = &textValue[textValue.length() - 1];

			                      std::cmatch results;

			                      if (std::regex_search(lastChar, results, NUMERIC_CHARS_REGEX))
			                      {
				                      textEdit->setText(
				                          textValue.substr(0, textValue.length() - 1));
				                      return;
			                      }
		                      }
		                      catch (const std::exception &)
		                      {
			                      textEdit->setText(std::to_string(0));
		                      }
	                      });

	// Callbacks to validate if textEdit content is a numeric value, update with config values
	// otherwise
	textEdit->addCallback(FormEventType::TextEditCancel,
	                      [textEdit](Event *e)
	                      {
		                      try
		                      {
			                      const auto textValue = textEdit->getText();
			                      std::stof(textValue);
		                      }
		                      catch (const std::exception &)
		                      {
			                      textEdit->setText(std::to_string(0));
		                      }
	                      });

	textEdit->addCallback(FormEventType::TextEditFinish,
	                      [textEdit](Event *e)
	                      {
		                      try
		                      {
			                      const auto textValue = textEdit->getText();
			                      std::stof(textValue);
		                      }
		                      catch (const std::exception &)
		                      {
			                      textEdit->setText(std::to_string(0));
		                      }
	                      });

	return textEdit;
}

void MoreOptions::addButtonsToNumericOption(
    const sp<Control> &control, const sp<ListBox> &listControl,
    const std::function<void(FormsEvent *e)> &buttonUpClickCallback,
    const std::function<void(FormsEvent *e)> &buttonDownClickCallback)
{
	const auto buttonUp = control->createChild<GraphicButton>(
	    fw().data->loadImage(
	        "PCK:xcom3/ufodata/icons.pck:xcom3/ufodata/icons.tab:13:ui/menuopt.pal"),
	    fw().data->loadImage(
	        "PCK:xcom3/ufodata/icons.pck:xcom3/ufodata/icons.tab:14:ui/menuopt.pal"));

	buttonUp->Size = {20, listControl->ItemSize};
	buttonUp->Location = {27, 0};

	buttonUp->addCallback(FormEventType::ButtonClick, buttonUpClickCallback);

	const auto buttonDown = control->createChild<GraphicButton>(
	    fw().data->loadImage(
	        "PCK:xcom3/ufodata/icons.pck:xcom3/ufodata/icons.tab:15:ui/menuopt.pal"),
	    fw().data->loadImage(
	        "PCK:xcom3/ufodata/icons.pck:xcom3/ufodata/icons.tab:16:ui/menuopt.pal"));

	buttonDown->Size = {20, listControl->ItemSize};
	buttonDown->Location = {45, 0};

	buttonDown->addCallback(FormEventType::ButtonClick, buttonDownClickCallback);
}

void MoreOptions::addChildLabelToControl(const sp<Control> &control, const UString &optionSection,
                                         const UString &optionName, const sp<ListBox> &listControl,
                                         const int &labelLocationHeight)
{
	const auto chidlLabel =
	    control->createChild<Label>(config().describe(optionSection, optionName), font);
	chidlLabel->Size = {listControl->Size.x - labelLocationHeight, listControl->ItemSize};
	chidlLabel->Location = {labelLocationHeight, 0};
	chidlLabel->ToolTipText = config().describe(optionSection, optionName);
	chidlLabel->ToolTipFont = font;
}

void MoreOptions::addFocusControlCallbackToNumberTextEdit(
    const std::list<sp<TextEdit>> &textEditList)
{
	for (const auto &textEdit : textEditList)
	{
		textEdit->addCallback(FormEventType::MouseClick,
		                      [textEditList, textEdit](Event *e)
		                      {
			                      for (auto &textEditItem : textEditList)
			                      {
				                      // When the user clicks on a text edit, every other text edit
				                      // with focus will lose it
				                      // That way, only the last clicked text edit will have focus
				                      if (textEditItem != textEdit && textEditItem->isFocused())
				                      {
					                      // TODO: find a way to remove focus
				                      }
			                      }
		                      });
	}
}

bool MoreOptions::isTransition() { return false; }

void MoreOptions::begin()
{
	menuform->findControlTyped<Label>("TEXT_FUNDS")->setText(state->getPlayerBalance());
	loadLists();
	loadGeneralToggles();
	setTab(currentTab);
}

void MoreOptions::setTab(const UString &tab)
{
	currentTab = tab;
	for (const auto &tabPage : tabPages)
	{
		const bool active = tabPage.first == tab;
		menuform->findControl(tabPage.second)->setVisible(active);
		if (active)
		{
			const auto button = menuform->findControl(tabPage.first);
			const auto marker = menuform->findControl("TAB_MARKER");
			marker->Location.x = button->Location.x;
			marker->Size.x = button->Size.x;
			marker->setDirty();
		}
	}
}

void MoreOptions::loadGeneralToggles()
{
	menuform->findControlTyped<CheckBox>("VANILLA_TOGGLE")->setChecked(isVanillaMode());
	// Left side
	menuform->findControlTyped<CheckBox>("DEBUGVIS_TOGGLE")
	    ->setChecked(config().getBool("OpenApoc.NewFeature.DebugCommandsVisible"));
	menuform->findControlTyped<CheckBox>("SCROLLSOUND_TOGGLE")
	    ->setChecked(config().getBool("OpenApoc.NewFeature.NoScrollSounds"));
	menuform->findControlTyped<CheckBox>("MOREICONS_TOGGLE")
	    ->setChecked(config().getBool("OpenApoc.NewFeature.AdditionalUnitIcons"));
	menuform->findControlTyped<CheckBox>("ADVINVENTORY_TOGGLE")
	    ->setChecked(config().getBool("OpenApoc.NewFeature.AdvancedInventoryControls"));
	menuform->findControlTyped<CheckBox>("TEMPLATES_TOGGLE")
	    ->setChecked(config().getBool("OpenApoc.NewFeature.EnableAgentTemplates"));
	menuform->findControlTyped<CheckBox>("SEEDRNG_TOGGLE")
	    ->setChecked(config().getBool("OpenApoc.NewFeature.SeedRng"));
	// Right side
	menuform->findControlTyped<CheckBox>("MOUSEGRAB_TOGGLE")
	    ->setChecked(config().getBool("Framework.MouseCapture"));
	changeUIScale(0);
}

void MoreOptions::changeUIScale(int step)
{
	const int value = std::clamp(Options::screenUIScaleOption.get() + step * UI_SCALE_STEP,
	                             UI_SCALE_MIN, UI_SCALE_MAX);
	Options::screenUIScaleOption.set(value);
	menuform->findControlTyped<Label>("UISCALE_VALUE")
	    ->setText(UString(std::to_string(value)) + "%");
}

void MoreOptions::pause() {}

void MoreOptions::resume() {}

void MoreOptions::finish()
{
	saveGeneralToggles();
	fw().setMouseGrab();
	saveLists();
}

void MoreOptions::applyVanillaToggle(bool vanilla)
{
	// Keep any edits made on this screen first
	saveGeneralToggles();
	saveLists();
	// setChecked() also raises this event, so ignore it when nothing would change
	if (vanilla == isVanillaMode())
	{
		return;
	}
	setVanillaMode(vanilla);
	loadLists();
	loadGeneralToggles();
}

void MoreOptions::saveGeneralToggles()
{
	config().set("OpenApoc.NewFeature.DebugCommandsVisible",
	             menuform->findControlTyped<CheckBox>("DEBUGVIS_TOGGLE")->isChecked());
	config().set("OpenApoc.NewFeature.NoScrollSounds",
	             menuform->findControlTyped<CheckBox>("SCROLLSOUND_TOGGLE")->isChecked());
	config().set("OpenApoc.NewFeature.AdditionalUnitIcons",
	             menuform->findControlTyped<CheckBox>("MOREICONS_TOGGLE")->isChecked());
	config().set("OpenApoc.NewFeature.AdvancedInventoryControls",
	             menuform->findControlTyped<CheckBox>("ADVINVENTORY_TOGGLE")->isChecked());
	config().set("OpenApoc.NewFeature.EnableAgentTemplates",
	             menuform->findControlTyped<CheckBox>("TEMPLATES_TOGGLE")->isChecked());
	config().set("OpenApoc.NewFeature.SeedRng",
	             menuform->findControlTyped<CheckBox>("SEEDRNG_TOGGLE")->isChecked());
	config().set("Framework.MouseCapture",
	             menuform->findControlTyped<CheckBox>("MOUSEGRAB_TOGGLE")->isChecked());
}

void MoreOptions::eventOccurred(Event *e)
{
	menuform->eventOccured(e);

	if (e->type() == EVENT_KEY_DOWN)
	{
		if (e->keyboard().KeyCode == SDLK_ESCAPE || e->keyboard().KeyCode == SDLK_RETURN ||
		    e->keyboard().KeyCode == SDLK_KP_ENTER)
		{
			menuform->findControl("BUTTON_OK")->click();
			return;
		}
	}
	if (e->type() == EVENT_FORM_INTERACTION && e->forms().EventFlag == FormEventType::ButtonClick)
	{
		if (e->forms().RaisedBy->Name == "BUTTON_OK")
		{
			fw().stageQueueCommand({StageCmd::Command::POP});
			return;
		}
		for (const auto &tabPage : tabPages)
		{
			if (e->forms().RaisedBy->Name == tabPage.first)
			{
				setTab(tabPage.first);
				return;
			}
		}
		if (e->forms().RaisedBy->Name == "UISCALE_DOWN")
		{
			changeUIScale(-1);
			return;
		}
		if (e->forms().RaisedBy->Name == "UISCALE_UP")
		{
			changeUIScale(1);
			return;
		}
	}
	if (e->type() == EVENT_FORM_INTERACTION &&
	    e->forms().EventFlag == FormEventType::CheckBoxChange &&
	    e->forms().RaisedBy->Name == "VANILLA_TOGGLE")
	{
		applyVanillaToggle(std::dynamic_pointer_cast<CheckBox>(e->forms().RaisedBy)->isChecked());
	}
}

void MoreOptions::update() { menuform->update(); }

void MoreOptions::render()
{
	fw().stageGetPrevious(this->shared_from_this())->render();
	menuform->render();
}
} // namespace OpenApoc
