// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "base/timer.h"
#include "core/update_checker.h"
#include "island/companion_eyes.h"
#include "ui/color_mixer.h"
#include "ui/view.h"

namespace cutefish::ui {
class Button;
class Label;
class SegmentedControl;
class Slider;
class Switch;
class TextField;
class WindowHeader;
} // namespace cutefish::ui

namespace cutefish::isle {

// Which group of cards the top switcher has picked. Four, because that is what the
// island has to say about itself: what it does, what it holds, where it looks for a
// newer one, and what it is.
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
    // The companion the band wears while nothing is up, and the shoulders it is cut with.
    bool eyes = true;
    bool concave = true;
    int shelfDays = 7;
    // How round the housing is, which is the one shape the page does offer: it changes
    // how the island looks, not how much of the top edge there is of it.
    int cornerRadius = 22;
    // The band's height, which is the menu bar's own and nothing the page decides.
    int height = 34;
    // What the island says it is, which is the build's own version unless a page is being
    // drawn with some other story in it.
    std::string version {kVersion};
    std::string updateRepo;
    // The line under the check: what the island's release was found to be, or why it
    // could not be said. Empty until someone asks.
    std::string updateLine;
    // What pressing the update button now does, said as its own words. Empty is the plain
    // ask for news; the stages that follow name themselves, because a button that goes on
    // saying "Check for Update" after an update is in hand is a button that lies.
    std::string updateAction;
    // Whether a stage of the update is running, which is when the button is not to be aimed at.
    bool checking = false;
};

// The settings application's page: one bar across the top that carries the window's
// buttons, the island's name, the switcher between the four groups and the island's own
// state, and below it a banner of what the group is for over the cards of its rows.
//
// The controls are the toolkit's — the same switch, slider, field and segmented control
// every other Cutefish app uses — so the page takes the appearance the session has, light
// or dark, without holding colours of its own. What is drawn here is the furniture around
// them: the cards, the hairlines between rows, the pills in the bar, and the words.
class SettingsView : public ui::View
{
public:
    // The strip the window's buttons, the name, the switcher and the state share, drawn
    // over the top of this page. Tall enough for the name and its build to sit one over the
    // other, which is how the bar is arranged, and for the window's own buttons above them.
    static constexpr double kHeaderHeight = 135;
    // The page's own margins, the room its cards keep from each other, and the corners
    // they are drawn with.
    static constexpr double kMargin = 25;
    static constexpr double kCardGap = 18;
    static constexpr double kCardRadius = 14;
    static constexpr double kBannerHeight = 146;
    static constexpr double kWidth = 960;
    // How tall the page has to be for the tallest group's cards and the words under them to be
    // said whole. The design sheet is cut off short of this, so its last row runs past its own
    // window; a page that squeezed everything into the sheet's height instead would crush the
    // rows into their own separators.
    static constexpr double kHeight = 700;
    // The four groups, which is how many banners and how many cards the page holds.
    static constexpr size_t kSectionCount = 4;

    SettingsView();

    // What the page says now. Every row is refreshed, including the ones the user did
    // not touch, because a notch that moved a setting on its own has to be followed.
    void setState(const IslandState &state);    const IslandState &state() const { return m_state; }

    void setSection(Section section);
    Section section() const { return m_section; }

    // One frame of the picture's own clock, in seconds. The pair in the banner's picture of the
    // band are the same companion the island wears, on the same kind of clock, so the preview
    // blinks and looks about rather than being two white marks that never move. The page runs
    // it from a timer of its own when it is a window; the capture harness runs it by hand when
    // it is a picture, which is what keeps a captured page showing the same eyes every time.
    void advanceEyes(double seconds);
    // What the picture's pair are doing, which is what a test watches to be sure they are
    // doing something.
    CompanionEyes::Look preview() const { return m_preview.look(); }

    // A row the user moved, by the name the notch uses for it. The window answers for
    // them: what comes back through setState is the page drawn from what the island
    // now holds, which is what lets a refused write roll its switch back.
    std::function<void(std::string name, bool value)> onSwitch;
    std::function<void(std::string name, int value)> onNumber;
    std::function<void(std::string name, std::string value)> onText;
    // The update button, which does whatever the state says the next stage of the update is:
    // ask, take the package down, put it in. The page does not know which it is asking for,
    // only what it last said, so the answer is what moves it on.
    std::function<void()> onUpdate;
    // Asked of a machine whose island is not up: start it, rather than leave the page
    // with nothing to talk to.
    std::function<void()> onStartIsland;

protected:
    void layout() override;
    void paint(ui::Painter &painter) override;    // The page takes the pointer so its controls are reachable, and handles nothing with it:
    // a press always lands on the switch, the rail or the button under the cursor.
    bool acceptsPointer() const override { return true; }

private:
    // One line of a card: its words at the left, the control that answers for them at
    // the right. A row with no control only says something, which is what a read-out is.
    struct Row
    {
        size_t card = 0;
        // What the notch calls this setting, empty for a row that holds nothing.
        std::string name;
        ui::Label *title = nullptr;
        ui::Label *footnote = nullptr;
        ui::Switch *toggle = nullptr;
        ui::Slider *level = nullptr;
        ui::TextField *field = nullptr;
        ui::Label *reading = nullptr;
        // The pair that moves a number one bound at a time, for a setting with few
        // enough values that dragging a rail over them is the slower way to choose.
        ui::Button *less = nullptr;
        ui::Button *more = nullptr;
        // The one plate the pair of buttons and the number between them share, which is what
        // makes a stepper read as a single control rather than as three.
        ui::RectF pill;
        ui::RectF box;
    };
    // One card of the group shown: its name over its rows, and the words said under it
    // about the card as a whole.
    struct Card
    {
        Section section = Section::Island;
        // Which of the two columns the card sits in.
        int column = 0;
        ui::Label *heading = nullptr;
        ui::Label *caption = nullptr;
        ui::RectF box;
    };
    // The full-width card over the rows: what the group is for, and a picture of the
    // island drawn from the same state the rows are.
    struct Banner
    {
        ui::Label *title = nullptr;
        ui::Label *note = nullptr;
    };

    ui::Label *putText(const std::string &text, double size, int weight, ui::ColorRecipe ink,
                       bool wrap = false);
    // A card of the group, with its name, in the column given.
    size_t addCard(Section section, int column, const std::string &heading);
    // A card's own words, said under it once its rows are drawn.
    void setCaption(size_t card, const std::string &words);
    // One row's parts, made once and then filled in by sync().
    Row &addRow(size_t card, const std::string &name, const std::string &title,
                const std::string &footnote = {});
    // The switch a row's setting answers for, said back to whoever owns the island.
    void makeToggle(Row &row);
    // The read-out a row's answer sits in, right aligned: a height the page only reports,
    // or the number a stepper is moving.
    ui::Label *makeReading(Row &row, const std::string &words);
    // A number the row moves one step at a time, between the bounds the notch itself keeps.
    // The value is read out of the state the island last reported, so a write that was
    // turned down cannot drift the row away from the truth.
    void makeStepper(Row &row, int IslandState::*member, int least, int most);
    void buildIsland();
    void buildModules();
    void buildUpdates();
    void buildAbout();
    // Which rows the group shown has, and the cards they fall into.
    void place();
    // One row's control, at its right hand end, with the words kept clear of it.
    void placeControl(Row &row, double inside);
    void sync();
    // The glass the page's inks are laid over: the window asks its compositor to blur what is
    // behind it, the way the toolkit's own dialogs and menus do, so a translucent card is a
    // frosted one rather than a film over whatever happens to be on the desktop.
    void frost();
    // The island's own silhouette, drawn from the state the rows are set from, in the
    // banner's right hand side.
    void drawPreview(ui::Painter &painter, const ui::RectF &screen);

    IslandState m_state;
    Section m_section = Section::Island;

    // A deque, not a vector: the builders hold a row's reference while they add the next
    // one, and a row must stay where it was put.
    std::deque<Row> m_rows;
    std::deque<Card> m_cards;
    // The eight cards, named for what they hold, because the buttons that live in a card
    // rather than on a row — the check, the start — have to find the box they belong to, and
    // a page that counted on their order instead of saying it is a page that moves a button
    // onto the wrong card when somebody adds one.
    size_t m_sight = 0;
    size_t m_shape = 0;
    size_t m_pages = 0;
    size_t m_held = 0;
    size_t m_where = 0;
    size_t m_answer = 0;
    size_t m_build = 0;
    size_t m_running = 0;
    // The read-outs whose words come from what the island says rather than from a control.
    ui::Label *m_bandWords = nullptr;
    ui::Label *m_versionWords = nullptr;
    ui::Label *m_licenseWords = nullptr;
    ui::Label *m_releaseWords = nullptr;
    ui::Label *m_runningWords = nullptr;
    Banner m_banners[kSectionCount];
    // The pair the banner's picture wears, and the clock they move on: the same state machine
    // the band itself runs, so a blink in the picture is the island's own blink rather than a
    // drawing of one.
    CompanionEyes m_preview;
    base::Timer m_beat;
    // What the window was last asked to frost, and whether it said it draws the blur. A page
    // laid out before its window was mapped has nothing to be blurred yet, so it asks again.
    ui::RectF m_frost;
    std::optional<bool> m_frostDark;
    bool m_frosted = false;
    // The window's buttons, over the top of the page rather than in a band of their own.
    ui::WindowHeader *m_bar = nullptr;
    // The switcher between the four groups, with its plate sliding from one to the next.
    ui::SegmentedControl *m_tabs = nullptr;
    // The bar's own words: what the application is, which build of it this is, and whether
    // the island is up.
    ui::Label *m_brand = nullptr;
    ui::Label *m_version = nullptr;
    ui::Label *m_status = nullptr;
    ui::Button *m_check = nullptr;
    ui::Button *m_start = nullptr;
    ui::TextField *m_repo = nullptr;
    // What the island's release was found to be, said under the check.
    ui::Label *m_updateLine = nullptr;
    // The plate the bar draws under the island's own state, and the pill its build's number
    // sits in under the name.
    ui::RectF m_versionPill;
    ui::RectF m_statusPill;
    ui::RectF m_badge;
    // Where the switcher was put, which is where its marks are drawn beside its words: the
    // control divides its own width between its buttons, so the four boxes follow from this.
    ui::RectF m_tabsBox;
    ui::RectF m_banner[kSectionCount];
};

} // namespace cutefish::isle
