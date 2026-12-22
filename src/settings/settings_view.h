// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <deque>
#include <functional>
#include <string>
#include <vector>

#include "ui/color_mixer.h"
#include "ui/view.h"

namespace cutefish::ui {
class Button;
class Label;
class Slider;
class Switch;
class TextField;
class WindowHeader;
} // namespace cutefish::ui

namespace cutefish::isle {

// Which group of rows the sidebar has picked. Four, because that is what the island
// has to say about itself: what it is for, what it holds, where it looks for a newer
// one, and what it is.
enum class Section {
    Island,
    Modules,
    Updates,
    About,
};

// Everything the page shows, said by whoever owns the island. The page draws this and
// nothing else: it never opens the settings file nor calls on the bus, so a capture and
// a test can hold the same page up with any story in it.
struct IslandState
{
    // Whether a notch answers on the bus. A page with nobody to ask writes the file
    // instead and says so, rather than leaving a row that looks like it works.
    bool serving = false;
    bool enabled = true;
    bool media = true;
    bool timers = true;
    bool assistant = true;
    bool bot = true;
    bool peek = true;
    bool indicator = true;
    bool shelf = true;
    int shelfDays = 7;
    // The band's height, which is the menu bar's own and nothing the page decides.
    int height = 34;
    std::string version = "0.1.0";
    std::string updateRepo;
    // The line under the check: what the island's release was found to be, or why it
    // could not be said. Empty until someone asks.
    std::string updateLine;
    bool checking = false;
};

// The settings application's page: its sidebar along the left and the rows of the group
// the sidebar picked, on cards the desktop's own colours fill.
//
// The controls are the toolkit's — the same switch, slider and field every other
// Cutefish app uses — so the page takes the appearance the session has, light or dark,
// without holding colours of its own. What is drawn here is the furniture around them:
// the sidebar's selection, the cards, the hairlines between rows, and the words.
// The window's whole content: its own bar of window buttons across the top, the sidebar
// down its left, and the rows of whichever group the sidebar picked.
class SettingsView : public ui::View
{
public:
    // The strip the window's own buttons sit in, drawn over the top of this page, and
    // the room the brand keeps from them.
    static constexpr double kHeaderHeight = 48;
    static constexpr double kBrandInset = 16;
    static constexpr double kSidebarWidth = 216;
    static constexpr double kWidth = 780;
    // The page's own margins, the room its cards keep from each other, and the corners
    // they are drawn with.
    static constexpr double kMargin = 24;
    static constexpr double kCardGap = 18;
    static constexpr double kCardRadius = 12;
    static constexpr double kItemHeight = 32;

    SettingsView();

    // What the page says now. Every row is refreshed, including the ones the user did
    // not touch, because a notch that moved a setting on its own has to be followed.
    void setState(const IslandState &state);
    const IslandState &state() const { return m_state; }

    void setSection(Section section);
    Section section() const { return m_section; }

    // A row the user moved, by the name the notch uses for it. The window answers for
    // them: what comes back through setState is the page drawn from what the island
    // now holds, which is what lets a refused write roll its switch back.
    std::function<void(std::string name, bool value)> onSwitch;
    std::function<void(std::string name, int value)> onNumber;
    std::function<void(std::string name, std::string value)> onText;
    std::function<void()> onCheckUpdates;
    // Asked of a machine whose island is not up: start it, rather than leave the page
    // with nothing to talk to.
    std::function<void()> onStartIsland;

protected:
    void layout() override;
    void paint(ui::Painter &painter) override;
    bool acceptsPointer() const override { return true; }
    void pointerPress(const ui::PointerEvent &event) override;
    void pointerMove(const ui::PointerEvent &event) override;
    void pointerLeave() override;

private:
    // One line of a card: its words at the left, the control that answers for them at
    // the right, and which of the section's cards it belongs to. A row with no control
    // only says something, which is what a read-out is.
    struct Row
    {
        Section section = Section::Island;
        size_t card = 0;
        // What the notch calls this setting, empty for a row that holds nothing.
        std::string name;
        ui::Label *title = nullptr;
        ui::Label *footnote = nullptr;
        ui::Switch *toggle = nullptr;
        ui::Slider *level = nullptr;
        ui::TextField *field = nullptr;
        ui::Label *reading = nullptr;
        // The words said under the card this row ends, about the card as a whole.
        ui::Label *caption = nullptr;
        ui::RectF box;
    };
    // One card of the section shown, which is the rows it holds and the room its
    // caption took under it.
    struct Group
    {
        ui::RectF box;
    };

    ui::Label *putText(const std::string &text, double size, int weight, ui::ColorRecipe ink,
                       bool wrap = false);
    // A row's parts, made once and then filled in by sync().
    Row &addRow(Section section, size_t card, const std::string &name, const std::string &title,
                const std::string &footnote = {});
    // The switch a row's setting answers for, said back to whoever owns the island.
    void makeToggle(Row &row);
    void buildIsland();
    void buildModules();
    void buildUpdates();
    void buildAbout();
    // Which rows the section shown has, and the cards they fall into.
    void place();
    void sync();
    ui::RectF sidebarItemRect(size_t index) const;
    size_t sidebarItemAt(const ui::PointF &where) const;

    IslandState m_state;
    Section m_section = Section::Island;
    size_t m_hovered = size_t(-1);

    // A deque, not a vector: the builders hold a row's reference while they add the next
    // one, and a row must stay where it was put.
    std::deque<Row> m_rows;
    std::vector<Group> m_groups;
    // The window's buttons, over the top of the page rather than in a band of their own.
    ui::WindowHeader *m_bar = nullptr;
    ui::Label *m_title = nullptr;
    ui::Label *m_subtitle = nullptr;
    ui::Button *m_check = nullptr;
    ui::Button *m_start = nullptr;
    ui::TextField *m_repo = nullptr;
    // What the island's release was found to be, said under the check.
    ui::Label *m_updateLine = nullptr;
    // The sidebar's doors: their marks, and the words beside them.
    std::vector<ui::Label *> m_doors;
    ui::Label *m_brand = nullptr;
    ui::Label *m_release = nullptr;
    // The About page's own words, which are not rows.
    ui::Label *m_aboutTitle = nullptr;
    ui::Label *m_aboutVersion = nullptr;
    ui::Label *m_aboutState = nullptr;
    ui::Label *m_aboutLicense = nullptr;
    // Where its plate is, said by place() and painted from there.
    ui::RectF m_aboutPlate;
};

} // namespace cutefish::isle
