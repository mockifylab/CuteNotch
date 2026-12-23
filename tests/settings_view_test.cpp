// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "settings/settings_view.h"
#include "ui/label.h"
#include "ui/switch.h"
#include "ui/test_input.h"
#include "ui/view.h"
#include "ui/window.h"

using namespace cutefish;

namespace {

constexpr uint64_t kFrameNs = 1000000000;
// The page's own clock, which is the band's beat: the picture in the banner and the island on
// the top edge are wound forward at the same rate.
constexpr double kBeat = 1.0 / 30.0;

// Every view under a view, the view itself first, in the order they were added.
std::vector<ui::View *> allOf(ui::View *parent)
{
    std::vector<ui::View *> found {parent};
    for (const auto &child : parent->children())
        for (ui::View *one : allOf(child.get()))
            found.push_back(one);
    return found;
}

// The switch the page made for one of the island's settings, found by the name it was
// given. Rows are placed by the page itself, so a test asks for one rather than guessing
// where it landed.
ui::Switch *toggleFor(ui::View *page, const std::string &name)
{
    for (ui::View *child : allOf(page)) {
        auto *toggle = dynamic_cast<ui::Switch *>(child);
        if (toggle && toggle->name() == name)
            return toggle;
    }
    return nullptr;
}

// Any view the page holds, by the name it carries, looked for all the way down: the
// switcher keeps its own buttons, and those keep their words.
ui::View *named(ui::View *parent, const std::string &name)
{
    for (ui::View *one : allOf(parent)) {
        if (one != parent && one->name() == name)
            return one;
    }
    return nullptr;
}

// One of the switcher's buttons, which is the word it is drawn with.
ui::Label *tabNamed(ui::View *page, const std::string &word)
{
    for (ui::View *one : allOf(page)) {
        auto *mark = dynamic_cast<ui::Label *>(one);
        if (mark && mark->text() == word)
            return mark;
    }
    return nullptr;
}

// Where a view sits in the window, which is what a pointer has to be aimed at: the page's
// rows are placed by the page itself, and the switcher's buttons inside the switcher, so a
// view's place is the sum of the places of everything holding it.
ui::PointF placedAt(const ui::View *view)
{
    double x = 0;
    double y = 0;
    for (const ui::View *one = view; one; one = one->parent()) {
        x += one->geometry().x;
        y += one->geometry().y;
    }
    return {x, y};
}

ui::PointF centreInWindow(const ui::View *view)
{
    const ui::RectF box = view->geometry();
    const ui::PointF at = placedAt(view);
    return {at.x + box.width / 2.0, at.y + box.height / 2.0};
}

// A page on a window of its own, laid out as it would be on the desktop, so the pointer
// has something to be aimed at.
class SettingsViewTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        m_window.resize({isle::SettingsView::kWidth, isle::SettingsView::kHeight});
        auto page = std::make_unique<isle::SettingsView>();
        m_page = page.get();
        m_page->setState(isle::IslandState());
        m_window.setContentView(std::move(page));
        m_window.show();
        // The first paint is where the page measures its rows, so nothing can be clicked
        // before it has happened.
        m_window.grab(kFrameNs);
    }

    ui::Window m_window;
    isle::SettingsView *m_page = nullptr;
};

TEST_F(SettingsViewTest, ShowsWhatItIsTold)
{
    isle::IslandState state;
    state.enabled = false;
    state.indicator = false;
    state.eyes = false;
    state.concave = false;
    m_page->setState(state);

    auto *shown = toggleFor(m_page, "enabled");
    auto *mark = toggleFor(m_page, "indicator");
    auto *eyes = toggleFor(m_page, "eyes");
    auto *ears = toggleFor(m_page, "concave");
    ASSERT_NE(shown, nullptr);
    ASSERT_NE(mark, nullptr);
    ASSERT_NE(eyes, nullptr);
    ASSERT_NE(ears, nullptr);
    EXPECT_FALSE(shown->isChecked());
    EXPECT_FALSE(mark->isChecked());
    EXPECT_FALSE(eyes->isChecked());
    EXPECT_FALSE(ears->isChecked());
    auto *aboutWord = tabNamed(m_page, "About");
    ASSERT_NE(aboutWord, nullptr);
    EXPECT_EQ(aboutWord->text(), "About");
}

TEST_F(SettingsViewTest, TabMovesThePage)
{
    ASSERT_EQ(m_page->section(), isle::Section::Island);
    auto *about = tabNamed(m_page, "About");
    ASSERT_NE(about, nullptr);
    ui::TestInput::click(m_window, centreInWindow(about));
    EXPECT_EQ(m_page->section(), isle::Section::About);

    auto *modules = tabNamed(m_page, "Modules");
    ASSERT_NE(modules, nullptr);
    ui::TestInput::click(m_window, centreInWindow(modules));
    EXPECT_EQ(m_page->section(), isle::Section::Modules);
}

TEST_F(SettingsViewTest, SwitchSaysWhichSettingItMoved)
{
    std::vector<std::pair<std::string, bool>> said;
    m_page->onSwitch = [&said](std::string name, bool value) {
        said.emplace_back(name, value);
    };

    auto *shown = toggleFor(m_page, "enabled");
    ASSERT_NE(shown, nullptr);
    ASSERT_TRUE(shown->isChecked());
    ui::TestInput::click(m_window, centreInWindow(shown));

    ASSERT_EQ(said.size(), 1u);
    EXPECT_EQ(said.front().first, "enabled");
    EXPECT_FALSE(said.front().second);
    EXPECT_FALSE(shown->isChecked());
}

// The page never keeps a value of its own: a write the island refused comes back as the
// state it still holds, and the row is drawn from there. This is what stops a switch from
// lying about what the notch is doing.
TEST_F(SettingsViewTest, RefusedWriteRollsTheSwitchBack)
{
    std::vector<std::pair<std::string, bool>> said;
    m_page->onSwitch = [&said](std::string name, bool value) {
        said.emplace_back(name, value);
    };

    auto *shown = toggleFor(m_page, "enabled");
    ASSERT_NE(shown, nullptr);
    ui::TestInput::click(m_window, centreInWindow(shown));
    ASSERT_FALSE(shown->isChecked());

    m_page->setState(isle::IslandState());
    EXPECT_TRUE(toggleFor(m_page, "enabled")->isChecked());
    EXPECT_EQ(said.size(), 1u);
}

// The corner is the one shape the page offers, and it is offered one step at a time. The
// page keeps no number of its own, so the test answers the way the window does: what the
// island says back is what the row is drawn from.
TEST_F(SettingsViewTest, StepperMovesTheCornerOneStep)
{
    std::vector<std::pair<std::string, int>> said;
    isle::IslandState state;
    state.cornerRadius = 20;
    m_page->setState(state);
    m_page->onNumber = [&said, this, state](std::string name, int value) mutable {
        said.emplace_back(name, value);
        state.cornerRadius = value;
        m_page->setState(state);
    };

    auto *more = named(m_page, "cornerRadius-more");
    auto *less = named(m_page, "cornerRadius-less");
    ASSERT_NE(more, nullptr);
    ASSERT_NE(less, nullptr);

    ui::TestInput::click(m_window, centreInWindow(more));
    ui::TestInput::click(m_window, centreInWindow(less));
    ui::TestInput::click(m_window, centreInWindow(less));
    ASSERT_EQ(said.size(), 3u);
    EXPECT_EQ(said[0], (std::make_pair("cornerRadius", 21)));
    EXPECT_EQ(said[1], (std::make_pair("cornerRadius", 20)));
    EXPECT_EQ(said[2], (std::make_pair("cornerRadius", 19)));

    auto *reading = dynamic_cast<ui::Label *>(named(m_page, "Corner radius reading"));
    ASSERT_NE(reading, nullptr);
    EXPECT_EQ(reading->text(), "19 px");
}

// At a bound there is no step left that way, so the button that would take it is disabled
// rather than left to sit there and do nothing.
TEST_F(SettingsViewTest, StepperStopsWhereTheNotchStops)
{
    std::vector<std::pair<std::string, int>> said;
    m_page->onNumber = [&said](std::string name, int value) {
        said.emplace_back(name, value);
    };

    isle::IslandState state;
    state.cornerRadius = 8;
    m_page->setState(state);
    auto *less = named(m_page, "cornerRadius-less");
    auto *more = named(m_page, "cornerRadius-more");
    ASSERT_NE(less, nullptr);
    ASSERT_NE(more, nullptr);
    EXPECT_FALSE(less->isEnabled());
    EXPECT_TRUE(more->isEnabled());

    ui::TestInput::click(m_window, centreInWindow(less));
    EXPECT_TRUE(said.empty());
}

// The band is the menu bar's height, which the page reads out and never sets: no control
// on it answers for anything, and the row only says what the island is drawn to.
TEST_F(SettingsViewTest, BandHeightIsOnlyRead)
{
    std::vector<std::pair<std::string, bool>> switches;
    std::vector<std::pair<std::string, int>> numbers;
    m_page->onSwitch = [&switches](std::string name, bool value) {
        switches.emplace_back(name, value);
    };
    m_page->onNumber = [&numbers](std::string name, int value) {
        numbers.emplace_back(name, value);
    };

    EXPECT_EQ(toggleFor(m_page, "height"), nullptr);
    EXPECT_EQ(named(m_page, "height"), nullptr);

    isle::IslandState state;
    state.height = 28;
    m_page->setState(state);
    auto *band = dynamic_cast<ui::Label *>(named(m_page, "Band height reading"));
    ASSERT_NE(band, nullptr);
    EXPECT_EQ(band->text(), "28 px");
    EXPECT_TRUE(switches.empty());
    EXPECT_TRUE(numbers.empty());
}

// Nothing the page draws may fall outside the window it was given: a card cut at the
// bottom edge is a setting nobody can reach.
TEST_F(SettingsViewTest, EveryGroupFitsItsWindow)
{
    for (isle::Section section
         : {isle::Section::Island, isle::Section::Modules, isle::Section::Updates,
            isle::Section::About}) {
        m_page->setSection(section);
        m_window.grab(kFrameNs);
        const double tall = m_window.size().height;
        for (ui::View *one : allOf(m_page)) {
            if (one == m_page || !one->isVisible())
                continue;
            const double bottom = placedAt(one).y + one->geometry().height;
            EXPECT_LE(bottom, tall + 1.0) << one->name() << " in section " << int(section);
        }
    }
}

// A button's words, read off the label it keeps inside it: the toolkit gives a button no
// accessor of its own, and the page sets its text through the button.
std::string wordsOf(ui::View *button)
{
    for (ui::View *one : allOf(button)) {
        if (auto *label = dynamic_cast<ui::Label *>(one))
            return label->text();
    }
    return {};
}

// The update button is one button doing three jobs, and it is called for the job it is about
// to do. A page that kept saying "Check for Update" over a package that is sitting in the cache
// asks the person to look for what has already been found.
TEST_F(SettingsViewTest, UpdateButtonIsNamedForItsNextStage)
{
    m_page->setSection(isle::Section::Updates);
    m_page->setState(isle::IslandState());
    m_window.grab(kFrameNs);
    auto *said = named(m_page, "check");
    ASSERT_NE(said, nullptr);
    EXPECT_EQ(wordsOf(said), "Check for Update");

    isle::IslandState state;
    state.updateAction = "Download 2.1.0";
    m_page->setState(state);
    m_window.grab(kFrameNs);
    EXPECT_EQ(wordsOf(said), "Download 2.1.0");
    EXPECT_TRUE(said->isEnabled());

    // While a stage runs the button cannot be aimed at again, whatever it is called.
    state.updateAction = "Installing…";
    state.checking = true;
    m_page->setState(state);
    m_window.grab(kFrameNs);
    EXPECT_EQ(wordsOf(said), "Installing…");
    EXPECT_FALSE(said->isEnabled());
}

// One press, one ask: the page does not know which stage it is starting, only that the button
// was pressed, so it says so once rather than moving a setting of its own.
TEST_F(SettingsViewTest, UpdateButtonSaysOnce)
{
    m_page->setSection(isle::Section::Updates);
    m_page->setState(isle::IslandState());
    m_window.grab(kFrameNs);

    int asked = 0;
    std::vector<std::pair<std::string, bool>> moved;
    m_page->onUpdate = [&asked] { ++asked; };
    m_page->onSwitch = [&moved](std::string name, bool value) {
        moved.emplace_back(name, value);
    };

    auto *said = named(m_page, "check");
    ASSERT_NE(said, nullptr);
    ui::TestInput::click(m_window, centreInWindow(said));
    EXPECT_EQ(asked, 1);
    EXPECT_TRUE(moved.empty());
}

TEST_F(SettingsViewTest, ThePictureInTheBannerIsALiveFace)
{
    // Twelve seconds of the page's own clock, which is three of the design's longest waits: the
    // pair have to be seen doing something more than once, or the preview is a drawing of a
    // companion rather than one.
    int movedFrames = 0;
    bool shut = false;
    bool leaned = false;
    bool bobbed = false;
    isle::CompanionEyes::Look before = m_page->preview();
    for (int frame = 0; frame < int(12.0 / kBeat); ++frame) {
        m_page->advanceEyes(kBeat);
        const isle::CompanionEyes::Look now = m_page->preview();
        if (std::abs(now.openness - before.openness) > 0.001
                || std::abs(now.glance - before.glance) > 0.001
                || std::abs(now.bob - before.bob) > 0.001)
            ++movedFrames;
        shut = shut || now.openness < 0.9;
        leaned = leaned || std::abs(now.glance) > 0.5;
        bobbed = bobbed || std::abs(now.bob) > 0.5;
        before = now;
    }
    EXPECT_GE(movedFrames, 6) << "the pair sat still for the whole of twelve seconds";
    EXPECT_TRUE(shut || leaned || bobbed) << "nothing a painter would notice ever changed";
}

TEST_F(SettingsViewTest, ThePictureGoesWhenTheCompanionIsSwitchedOff)
{
    isle::IslandState off = m_page->state();
    off.eyes = false;
    m_page->setState(off);
    // A couple of seconds on the page's own clock: the pair fade the way the band's do, rather
    // than being cut off mid-blink.
    for (int frame = 0; frame < int(2.0 / kBeat); ++frame)
        m_page->advanceEyes(kBeat);
    EXPECT_LT(m_page->preview().alpha, 0.01);

    off.eyes = true;
    m_page->setState(off);
    for (int frame = 0; frame < int(2.0 / kBeat); ++frame)
        m_page->advanceEyes(kBeat);
    EXPECT_GT(m_page->preview().alpha, 0.99);
}

} // namespace
