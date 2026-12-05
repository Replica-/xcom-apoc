#include "game/ui/city/infiltrationscreen.h"
#include "forms/form.h"
#include "forms/graphic.h"
#include "forms/label.h"
#include "forms/listbox.h"
#include "forms/ui.h"
#include "framework/event.h"
#include "framework/framework.h"
#include "framework/keycodes.h"
#include "game/state/gamestate.h"
#include "game/state/shared/organisation.h"
#include "game/ui/components/controlgenerator.h"
#include "library/line.h"
#include <algorithm>
#include <array>

namespace OpenApoc
{

// As in the original game (UFO2P.EXE 0x99db0): the graph shows the current value and the 55
// daily values before it (0x6fdd0 shifts them each day), oldest on the left, 6 pixels apart. The
// original plots them at screen x = 21 + 6 * (55 - day) and y = 347 - 1.5 * value, so a value of
// about 185 reaches the top. It joins them with curves (0x46840) that run from the midpoint of
// one pair of days to the next, bending towards the day between them.
constexpr int num_steps = Organisation::INFILTRATION_HISTORY_DAYS + 1;
constexpr float step_width = 6.0f;
constexpr float value_scale = 1.5f;
// The graph control sits at (22, 69) on the 640x480 screen
constexpr float graph_left = 21.0f - 22.0f;
constexpr float graph_bottom = 347.0f - 69.0f;

static void drawOrgLine(sp<RGBImage> image, const Organisation &org, const Colour &colour,
                        int steps)
{
	// Days before the game started count as 0
	auto values = std::vector<float>(steps, 0.0f);
	values[0] = static_cast<float>(org.infiltrationValue);
	int day = 1;
	for (const auto value : org.infiltrationHistory)
	{
		if (day >= steps)
		{
			break;
		}
		values[day++] = static_cast<float>(value);
	}

	// Points left to right: oldest first
	std::vector<Vec2<float>> points;
	for (int i = steps - 1; i >= 0; i--)
	{
		points.push_back({graph_left + step_width * static_cast<float>(steps - 1 - i),
		                  graph_bottom - value_scale * values[i]});
	}

	auto image_lock = RGBImageLock(image);
	auto plot = [&](Vec2<float> from, Vec2<float> to)
	{
		const auto line = LineSegment<int, false>(Vec3<int>{(int)from.x, (int)from.y, 0},
		                                          Vec3<int>{(int)to.x, (int)to.y, 0});
		for (auto point : line)
		{
			// The original clips the curves to the graph
			if (point.x < 0 || point.y < 0 || point.x >= (int)image->size.x ||
			    point.y >= (int)image->size.y)
			{
				continue;
			}
			image_lock.set(Vec2<unsigned int>{(unsigned int)point.x, (unsigned int)point.y},
			               colour);
		}
	};

	// Straight from the first day to the first midpoint, curves between midpoints, then straight
	// to the last day
	auto midpoint = [&](size_t i) { return (points[i] + points[i + 1]) * 0.5f; };
	plot(points.front(), midpoint(0));
	constexpr int samples = 6;
	for (size_t i = 1; i + 1 < points.size(); i++)
	{
		const auto start = midpoint(i - 1);
		const auto control = points[i];
		const auto end = midpoint(i);
		auto previous = start;
		for (int s = 1; s <= samples; s++)
		{
			const float t = static_cast<float>(s) / samples;
			const auto next =
			    start * ((1 - t) * (1 - t)) + control * (2 * (1 - t) * t) + end * (t * t);
			plot(previous, next);
			previous = next;
		}
	}
	plot(midpoint(points.size() - 2), points.back());
}

constexpr std::array<Colour, 10> line_colors = {
    Colour{195, 47, 47},  Colour{235, 79, 27}, Colour{243, 171, 87}, Colour{232, 247, 139},
    Colour{235, 213, 25}, Colour{24, 231, 24}, Colour{55, 145, 72},  Colour{5, 101, 255},
    Colour{54, 74, 200},  Colour{143, 15, 178}};

InfiltrationScreen::InfiltrationScreen(sp<GameState> state)
    : Stage(), menuform(ui().getForm("city/infiltration")), state(state)
{
	auto orgBox = menuform->findControlTyped<ListBox>(format("ORG_SELECT_BOX"));
	orgBox->addCallback(FormEventType::MouseClick,
	                    [this](FormsEvent *e)
	                    {
		                    auto list = std::static_pointer_cast<ListBox>(e->forms().RaisedBy);
		                    auto org = list->getSelectedData<Organisation>();
		                    add_orgs(*org);
		                    updateOrgControl(org);
	                    });

	for (int i = 0; i < 10; i++)
	{
		shown_org_names[i] = menuform->findControlTyped<Label>(format("ORG_NAME_{0}", i)).get();
		shown_orgs[i] = nullptr;
	}
	graph = menuform->findControlTyped<Graphic>("GRAPH");
}

InfiltrationScreen::~InfiltrationScreen() = default;

void InfiltrationScreen::begin()
{
	menuform->findControlTyped<Label>("TEXT_FUNDS")->setText(state->getPlayerBalance());
	this->reset_shown_orgs();
	this->updateOrgs();
	this->update_view();
	this->update();
}

void InfiltrationScreen::pause() {}

void InfiltrationScreen::resume() {}

void InfiltrationScreen::finish() {}

void InfiltrationScreen::eventOccurred(Event *e)
{
	menuform->eventOccured(e);

	if (e->type() == EVENT_KEY_DOWN)
	{
		if (e->keyboard().KeyCode == SDLK_ESCAPE || e->keyboard().KeyCode == SDLK_RETURN ||
		    e->keyboard().KeyCode == SDLK_KP_ENTER)
		{
			menuform->findControl("BUTTON_QUIT")->click();
			return;
		}
	}

	if (e->type() == EVENT_FORM_INTERACTION && e->forms().EventFlag == FormEventType::ButtonClick)
	{
		if (e->forms().RaisedBy->Name == "BUTTON_QUIT")
		{
			fw().stageQueueCommand({StageCmd::Command::POP});
			return;
		}
		if (e->forms().RaisedBy->Name == "BUTTON_TOPTEN")
		{
			this->reset_shown_orgs();
			updateOrgs();
			return;
		}
	}
}

void InfiltrationScreen::updateOrgs()
{
	// OG organisation order
	std::vector<std::string> organisationOrder = {
	    "ORG_GOVERNMENT",    "ORG_MEGAPOL",          "ORG_CULT_OF_SIRIUS",  "ORG_MARSEC",
	    "ORG_SUPERDYNAMICS", "ORG_GENERAL_METRO",    "ORG_CYBERWEB",        "ORG_TRANSTELLAR",
	    "ORG_SOLMINE",       "ORG_SENSOVISION",      "ORG_LIFETREE",        "ORG_NUTRIVEND",
	    "ORG_EVONET",        "ORG_SANCTUARY_CLINIC", "ORG_NANOTECH",        "ORG_ENERGEN",
	    "ORG_SYNTHEMESH",    "ORG_GRAVBALL_LEAGUE",  "ORG_PSYKE",           "ORG_DIABLO",
	    "ORG_OSIRON",        "ORG_S_E_L_F_",         "ORG_MUTANT_ALLIANCE", "ORG_EXTROPIANS",
	    "ORG_TECHNOCRATS",
	};

	// Populate orgs
	auto orgBox = menuform->findControlTyped<ListBox>(format("ORG_SELECT_BOX"));
	orgBox->clear();

	for (const auto &orgId : organisationOrder)
	{
		auto orgIt = state->organisations.find(orgId);
		if (orgIt != state->organisations.end())
		{
			auto org = orgIt->second;
			org->infiltrationSelected = false;

			auto control = ControlGenerator::createLargeOrganisationControl(*state, org);
			orgBox->replaceItem(control);
		}
	}
	for (auto &o : selectedOrgs)
	{
		auto orgPos = state->organisations.find(o->id);
		if (orgPos != state->organisations.end())
		{
			auto org = orgPos->second;
			org->infiltrationSelected = true;

			auto control = ControlGenerator::createLargeOrganisationControl(*state, org);
			orgBox->replaceItem(control);
		}
	}
}

void InfiltrationScreen::updateOrgControl(sp<Organisation> org)
{
	auto orgBox = menuform->findControlTyped<ListBox>(format("ORG_SELECT_BOX"));

	auto control = ControlGenerator::createLargeOrganisationControl(*state, org);
	orgBox->replaceItem(control);
}

void InfiltrationScreen::add_orgs(Organisation &org)
{
	auto it = std::find(selectedOrgs.begin(), selectedOrgs.end(), &org);
	if (it != selectedOrgs.end())
	{
		org.infiltrationSelected = false;
		for (int i = 0; i < 10; i++)
		{
			if (shown_orgs[i] == &org)
			{
				shown_orgs[i] = nullptr;
				break;
			}
		}
		selectedOrgs.erase(it);
	}
	else if (selectedOrgs.size() < 10)
	{
		for (int i = 0; i < 10; i++)
		{
			if (shown_orgs[i] == nullptr)
			{
				shown_orgs[i] = &org;
				selectedOrgs.push_back(&org);
				break;
			}
		}
		org.infiltrationSelected = true;
	}

	this->update_view();
}

void InfiltrationScreen::reset_shown_orgs()
{
	std::vector<const Organisation *> orgs;

	for (const auto &org : state->organisations)
	{
		if (org.second->id == "ORG_ALIEN" || org.second->id == "ORG_X-COM")
			continue;
		if (org.second->infiltrationValue == 0 || org.second->infiltrationValue == 200)
			continue;
		orgs.push_back(org.second.get());
	}

	auto infiltration_comparer = [](const Organisation *org1, const Organisation *org2)
	{ return org1->infiltrationValue > org2->infiltrationValue; };
	std::sort(orgs.begin(), orgs.end(), infiltration_comparer);

	shown_orgs.fill(nullptr);
	selectedOrgs.clear();

	for (int i = 0; i < 10; i++)
	{
		if (i >= orgs.size())
		{
			break;
		}
		shown_orgs[i] = orgs[i];
		selectedOrgs.push_back(orgs[i]);
	}

	this->update_view();
}

void InfiltrationScreen::update_view()
{
	auto newGraphImage = mksp<RGBImage>(graph->Size);

	for (int i = 0; i < 10; i++)
	{
		if (shown_orgs[i])
		{
			shown_org_names[i]->setText(shown_orgs[i]->name);
			drawOrgLine(newGraphImage, *shown_orgs[i], line_colors[i], num_steps);
		}
		else
		{
			shown_org_names[i]->setText("");
		}
	}

	graph->setImage(newGraphImage);
}

void InfiltrationScreen::update() { menuform->update(); }

void InfiltrationScreen::render()
{
	fw().stageGetPrevious(this->shared_from_this())->render();
	menuform->render();
}

bool InfiltrationScreen::isTransition() { return false; }

}; // namespace OpenApoc
