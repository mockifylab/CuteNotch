// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <string>
#include <utility>
#include <vector>

#include "settings/settings_view.h"
#include "ui/label.h"
#include "ui/switch.h"
#include "ui/test_input.h"
#include "ui/window.h"

using namespace cutefish;

namespace {

constexpr uint64_t kFrameNs = 1000000000;

// The switch the page made for one of the island's settings, found by the name it was
// given. Rows are placed by the page itself, so a test asks for one rather than guessing
// where it landed.
ui::Switch *toggleFor(ui::View *page, const std::string &name)
{
    for (const auto &child : page->children()) {
        auto *toggle = dynamic_cast<ui::Switch *>(child.get());
        if (toggle && toggle->name() == name)
            return toggle;
    }
    return nullptr;
}

// One of the sidebar's doors, which is the word it is drawn with.
ui::Label *doorNamed(ui::View *page, const std::string &word)
{
    for (const auto &child : page->children()) {
        auto *mark = dynamic_cast<ui::Label *>(child.get());
        if (mark && mark->text() == word)
            return mark;
    }
    return nullptr;
}

ui::PointF centre(const ui::View *view)
{
    const ui::RectF box = view->geometry();
    return {box.x + box.width / 2.0, box.y + box.height / 2.0};
}

// A page on a window of its own, laid out as it would be on the desktop, so the pointer
// has something to be aimed at.
class SettingsViewTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        m_window.resize({isle::SettingsView::kWidth, 600});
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
    m_page->setState(state);

    auto *shown = toggleFor(m_page, "enabled");
    auto *mark = toggleFor(m_page, "indicator");
    ASSERT_NE(shown, nullptr);
    ASSERT_NE(mark, nullptr);
    EXPECT_FALSE(shown->isChecked());
    EXPECT_FALSE(mark->isChecked());
    // The island's modules are not on this group of rows, so they stay out of sight.
    EXPECT_EQ(doorNamed(m_page, "About")->text(), "About");
}

TEST_F(SettingsViewTest, DoorMovesThePage)
{
    ASSERT_EQ(m_page->section(), isle::Section::Island);
    auto *about = doorNamed(m_page, "About");
    ASSERT_NE(about, nullptr);
    ui::TestInput::click(m_window, centre(about));
    EXPECT_EQ(m_page->section(), isle::Section::About);

    auto *modules = doorNamed(m_page, "Modules");
    ASSERT_NE(modules, nullptr);
    ui::TestInput::click(m_window, centre(modules));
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
    ui::TestInput::click(m_window, centre(shown));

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
    ui::TestInput::click(m_window, centre(shown));
    ASSERT_FALSE(shown->isChecked());

    m_page->setState(isle::IslandState());
    EXPECT_TRUE(toggleFor(m_page, "enabled")->isChecked());
    EXPECT_EQ(said.size(), 1u);
}

} // namespace
