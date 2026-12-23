// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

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
        m_window.resize({isle::SettingsView::kWidth, 640});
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

} // namespace
