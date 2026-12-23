// SPDX-License-Identifier: BSD-3-Clause

#include "settings/settings_view.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

#include "core/island_shape.h"
#include "core/metrics.h"
#include "core/notch_config.h"
#include "core/update_checker.h"
#include "island/companion_ink.h"
#include "island/island_glyphs.h"
#include "settings/settings_colors.h"
#include "ui/button.h"
#include "ui/color_provider.h"
#include "ui/event.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/path.h"
#include "ui/popup_glass.h"
#include "ui/segmented_control.h"
#include "ui/slider.h"
#include "ui/switch.h"
#include "ui/text_field.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "ui/window_header.h"

namespace cutefish::isle {

namespace {

// The switcher's four buttons, in the order it shows them.
const char *const kTabs[] = {"Island", "Modules", "Updates", "About"};

// Every measure here is the design sheet's own, taken off it at its own size: the page is
// drawn at the sheet's 960 pixels wide, so a row the sheet says is 68 tall is 68 tall here.
constexpr double kRowWithNote = 74;
constexpr double kRowPlain = 68;
// The banner's headline, the cards' names, and a row's own words: three sizes, at the weights
// that make the three read as a heading, a label and a note rather than as one page of text.
constexpr double kTitleSize = 22;
constexpr double kHeadingSize = 15;
constexpr double kRowTitleSize = 16;
constexpr double kWordsSize = 14;
constexpr double kNoteSize = 13.5;
// The bar's badge, and the height of the pills its words sit in.
constexpr double kBadgeSize = 40;
constexpr double kBadgeTop = 48;
constexpr double kPillHeight = 29;
// Only a fallback: the header says how wide its buttons are once it has been laid out.
constexpr double kButtonsRoom = 96;
constexpr double kBannerPad = 23;
// Where the switcher sits, and how tall it is: the sheet puts its track at a fixed distance
// from the left edge rather than centring it, because the brand block to its left and the
// island's state to its right are of different widths.
constexpr double kTabsLeft = 270;
constexpr double kTabsWidth = 420;
// The switcher's own measure: its height, the mark each of its four doors is drawn with, the
// room the mark keeps from its word, and how far its plate stands in from the track.
constexpr double kTabHeight = 40;
constexpr double kTabMark = 18;
constexpr double kTabMarkGap = 10;
constexpr double kTabInner = 12;
// The banner's picture of the screen, and how much larger than the screen's own line it is
// drawn, since a band 28 pixels tall says nothing about the corner it is cut with. It is wider
// and taller than the room the banner has left for it and runs off its right and bottom edges,
// clipped by the card, which is what says it is a window onto the top of a screen rather than a
// plate drawn down to fit.
constexpr double kPreviewWidth = 316;
constexpr double kPreviewHeight = 200;
constexpr double kPreviewScale = 1.14;
constexpr double kPreviewLeft = 594;
constexpr double kPreviewTop = 39;
// The picture's own clock, in seconds a tick. The band moves on the same beat, so the pair in
// the banner blink at the same rate as the ones on the top edge, and a captured page can be
// wound forward by the same amount.
constexpr double kPreviewBeat = 0.033;
// The room a card keeps inside its own edges, and above its name.
constexpr double kCardPad = 22;
constexpr double kCardTopPad = 20;
constexpr double kHeadingRoom = 16;
// The room a card keeps below its last row.
constexpr double kCardBottomPad = 16;
// A stepper's own plate: the width of the two ends the number is held between, and the height
// of the plate itself, which is what the row keeps clear of its words.
constexpr double kPillRadius = 10;
constexpr double kStepButton = 40;
constexpr double kStepHeight = 30;

// The colour a name stands for in the session's appearance. Said `shade` rather than
// `ink` because the island's own palette of fixed colours is called `ink`.
ui::Color shade(ui::ColorId id)
{
    return ui::ColorProvider::current().get(id);
}

ui::Color shade(SettingsColor id)
{
    return ui::ColorProvider::current().get(id);
}

// How wide the words a row reads out are, which is what the pill drawn around them is.
double readingWidth(ui::Label *words)
{
    return std::max(30.0, words->sizeHint().width);
}

} // namespace

SettingsView::SettingsView()
{
    setName("settings");

    // The window's own buttons, with the page's glass running under them. The bar is tall
    // enough for the brand to sit under them rather than beside them, which is how the design
    // arranges it, so the buttons keep a margin of their own at the top.
    m_bar = addChild<ui::WindowHeader>(kHeaderHeight);
    m_bar->setContentUnderButtons(true);
    // The sheet's own traffic lights: 14 across, 15 in from either edge, which is what leaves
    // the brand's badge room to begin under them rather than beside them.
    m_bar->setButtonMargin(15);
    m_bar->setButtonSize(14);

    // The bar's parts, left to right: what the application is over which build of it this
    // is, the switcher between the groups, and whether an island is answering.
    m_brand = putText("CuteNotch", kTitleSize, 700, ui::ColorId::Text);
    m_version = putText(kVersion, 11, 500, ui::ColorId::DisabledText);
    m_status = putText("Active", 15, 500, ui::ColorId::Text);

    m_tabs = addChild<ui::SegmentedControl>(
            std::vector<std::string> {kTabs[0], kTabs[1], kTabs[2], kTabs[3]});
    m_tabs->setName("sections");
    m_tabs->setContentHeight(kTabHeight - 16);
    m_tabs->setFontSize(15);
    m_tabs->setPlateInset(kTabInner);
    m_tabs->setTrackColor(ui::withAlpha(ui::ColorId::Text, 0.06));
    m_tabs->onCurrentChanged = [this](int index) {
        setSection(static_cast<Section>(std::clamp(index, 0, int(kSectionCount) - 1)));
    };

    buildIsland();
    buildModules();
    buildUpdates();
    buildAbout();
    sync();

    // The pair in the banner's picture move on a clock of the page's own, so a preview is the
    // island's companion rather than a drawing of one. Nothing is repainted on a tick that
    // moved nothing.
    m_beat.onTimeout = [this] { advanceEyes(kPreviewBeat); };
    m_beat.start(std::chrono::milliseconds(int(kPreviewBeat * 1000 + 0.5)));
}

void SettingsView::advanceEyes(double seconds)
{
    // The page is only open while somebody is looking at it, so the picture is not allowed to
    // lie down the way the band does when the machine is left alone.
    m_preview.noteActivity();
    if (m_preview.advance(seconds))
        requestPaint();
}

ui::Label *SettingsView::putText(const std::string &text, double size, int weight,
                                 ui::ColorRecipe colour, bool wrap)
{
    ui::Label *word = addChild<ui::Label>(text);
    word->setFontSize(size);
    word->setWeight(weight);
    word->setColor(colour);
    word->setLetterSpacing(-0.1);
    word->setWrap(wrap);
    word->setMaximumLineCount(wrap ? 3 : 1);
    word->setElide(wrap ? ui::Label::Elide::None : ui::Label::Elide::Right);
    word->setVerticallyCentered(!wrap);
    return word;
}

size_t SettingsView::addCard(Section section, int column, const std::string &heading)
{
    Card card;
    card.section = section;
    card.column = column;
    // The card's name is said quietly: in the design it is the same grey as a row's own note,
    // and it is the rows that carry the weight.
    card.heading = putText(heading, kHeadingSize, 600, ui::ColorId::DisabledText);
    m_cards.push_back(std::move(card));
    return m_cards.size() - 1;
}

void SettingsView::setCaption(size_t card, const std::string &words)
{
    if (card < m_cards.size())
        m_cards[card].caption = putText(words, kNoteSize, 400, ui::ColorId::DisabledText, true);
}

SettingsView::Row &SettingsView::addRow(size_t card, const std::string &name,
                                        const std::string &title, const std::string &note)
{
    Row row;
    row.card = card;
    row.name = name;
    row.title = putText(title, kRowTitleSize, 500, ui::ColorId::Text);
    if (!note.empty())
        row.footnote = putText(note, kNoteSize, 400, ui::ColorId::DisabledText, true);
    m_rows.push_back(std::move(row));
    return m_rows.back();
}

void SettingsView::makeToggle(Row &row)
{
    row.toggle = addChild<ui::Switch>();
    const std::string name = row.name;
    // Named for the setting it answers for, which is what the bus calls it too.
    row.toggle->setName(name);
    row.toggle->onToggled = [this, name](bool on) {
        if (onSwitch)
            onSwitch(name, on);
    };
}

ui::Label *SettingsView::makeReading(Row &row, const std::string &words)
{
    row.reading = putText(words, kWordsSize, 500, ui::ColorId::DisabledText);
    row.reading->setTextAlignment(ui::Label::TextAlignment::Center);
    // Named for the row it answers for, so a test or a capture can ask for the number a row
    // says rather than for the row's own title.
    row.reading->setName(row.title->text() + " reading");
    return row.reading;
}

void SettingsView::makeStepper(Row &row, int IslandState::*member, int least, int most)
{
    makeReading(row, std::to_string(m_state.*member));
    row.less = addChild<ui::Button>(std::string {"−"});
    row.more = addChild<ui::Button>(std::string {"+"});
    row.less->setName(row.name + "-less");
    row.more->setName(row.name + "-more");
    const std::string name = row.name;
    // The step is asked of the value the island says it holds rather than of a number kept
    // here, so a write the island turned down cannot leave the row somewhere else.
    auto step = [this, name, member, least, most](int by) {
        const int next = std::clamp(m_state.*member + by, least, most);
        if (next != m_state.*member && onNumber)
            onNumber(name, next);
    };
    row.less->onClicked = [step] { step(-1); };
    row.more->onClicked = [step] { step(1); };
}

void SettingsView::buildIsland()
{
    m_banners[size_t(Section::Island)] = {
        putText("Island Behavior", kTitleSize, 700, ui::ColorId::Text),
        putText("What the band along the top edge of the screen does, and how it is cut.",
                kWordsSize, 400, ui::ColorId::DisabledText, true),
    };

    m_sight = addCard(Section::Island, 0, "Visibility & Triggers");
    makeToggle(addRow(m_sight, "enabled", "Show the island",
                      "The band along the top edge, and the card it opens into."));
    makeToggle(addRow(m_sight, "peek", "Peek on hover",
                      "The card leans out while the pointer rests on the band."));
    makeToggle(addRow(m_sight, "indicator", "Status mark",
                      "The small light that says something is on the island."));
    makeToggle(addRow(m_sight, "eyes", "Companion eyes",
                      "Two eyes the band wears while nothing else is up."));
    setCaption(m_sight, "What is put away here is put away on the band as well, not only "
                        "hidden behind something else.");

    m_shape = addCard(Section::Island, 1, "Geometry & Dimensions");
    Row &band = addRow(m_shape, {}, "Band height",
                       "The menu bar's own, drawn to rather than decided.");
    m_bandWords = makeReading(band, std::to_string(m_state.height) + " px");
    Row &corner = addRow(m_shape, "cornerRadius", "Corner radius",
                         "How round the housing is, in pixels.");
    makeStepper(corner, &IslandState::cornerRadius, NotchConfig::kLeastCornerRadius,
                NotchConfig::kMostCornerRadius);
    makeToggle(addRow(m_shape, "concave", "Concave ears",
                      "The shoulders where the housing meets the screen's edge."));
    setCaption(m_shape, "The band's height belongs to the menu bar, so this page only reads it "
                        "out. How round the housing is, and whether it is cut with ears, are "
                        "the island's own to change.");
}

void SettingsView::buildModules()
{
    m_banners[size_t(Section::Modules)] = {
        putText("Modules", kTitleSize, 700, ui::ColorId::Text),
        putText("Which of the island's pages the card holds, and what the shelf keeps.",
                kWordsSize, 400, ui::ColorId::DisabledText, true),
    };

    m_pages = addCard(Section::Modules, 0, "Pages in the card");
    struct Module
    {
        const char *name;
        const char *title;
        const char *note;
    } kModules[] = {
        {"media", "Now playing", "The record the machine is playing, and its transport."},
        {"timers", "Timers", "A timer counting down where one was started."},
        {"assistant", "Assistant", "What the island says when it is asked."},
        {"bot", "Bot", "Messages from the bot the island is wired to."},
    };
    for (const Module &one: kModules)
        makeToggle(addRow(m_pages, one.name, one.title, one.note));
    setCaption(m_pages, "A page that is off here is taken out of the strip's row as well as "
                        "emptied of what it holds.");

    m_held = addCard(Section::Modules, 1, "The shelf");
    makeToggle(addRow(m_held, "shelf", "Shelf",
                      "What the island was shown, kept to be taken up again."));
    Row &days = addRow(m_held, "shelfDays", "Days kept");
    days.level = addChild<ui::Slider>();
    days.level->setRange(NotchConfig::kLeastShelfDays, NotchConfig::kMostShelfDays);
    days.level->setStepSize(1);
    days.level->setStepped(false);
    days.reading = makeReading(days, std::to_string(m_state.shelfDays) + " days");
    days.level->onMoved = [this, reading = days.reading](double value) {
        const int kept = int(std::lround(value));
        m_state.shelfDays = kept;
        // Only the number beside the rail is rewritten here; a full sync mid-drag would
        // hand the rail back to it and the handle would fight the pointer.
        if (reading)
            reading->setText(std::to_string(kept) + (kept == 1 ? " day" : " days"));
        if (onNumber)
            onNumber("shelfDays", kept);
    };
    setCaption(m_held, "The shelf holds what the island was shown, for this long.");
}

void SettingsView::buildUpdates()
{
    m_banners[size_t(Section::Updates)] = {
        putText("Updates", kTitleSize, 700, ui::ColorId::Text),
        putText("Where the island looks for a newer release of itself, and what it asked for.",
                kWordsSize, 400, ui::ColorId::DisabledText, true),
    };

    m_where = addCard(Section::Updates, 0, "Where to look");
    Row &repo = addRow(m_where, "updateRepo", "Releases at");
    repo.field = addChild<ui::TextField>();
    repo.field->setPlaceholder("owner/name");
    repo.field->setMaximumLength(size_t(NotchConfig::kMostUpdateRepoLength));
    repo.field->setTextMargins(10, 10);
    repo.field->onEditingFinished = [this, field = repo.field] {
        if (onText)
            onText("updateRepo", field->text());
    };
    setCaption(m_where, "Where the island's published releases are, as owner/name. The island "
                        "asks that repository what its latest is, brings the package that "
                        "release carries down into its own corner of the cache, and hands it to "
                        "the system's installer, which asks before it writes. Nothing happens "
                        "that this page was not pressed to do.");

    m_answer = addCard(Section::Updates, 1, "The last answer");
    m_check = addChild<ui::Button>("Check for Update");
    m_check->setName("check");
    m_check->onClicked = [this] {
        if (onUpdate)
            onUpdate();
    };
    m_updateLine = putText("", kWordsSize, 400, ui::ColorId::DisabledText, true);
    m_updateLine->setName("update-line");
}

void SettingsView::buildAbout()
{
    m_banners[size_t(Section::About)] = {
        putText("About", kTitleSize, 700, ui::ColorId::Text),
        putText("What this island is, and whether it is running.", kWordsSize, 400,
                ui::ColorId::DisabledText, true),
    };

    m_build = addCard(Section::About, 0, "This build");
    m_versionWords = makeReading(addRow(m_build, {}, "Version"), kVersion);
    m_licenseWords = makeReading(addRow(m_build, {}, "Licence"), "BSD-3-Clause");
    m_releaseWords = makeReading(addRow(m_build, {}, "Releases"), "not named");
    setCaption(m_build, "The island is an application of its own, drawn with the same toolkit "
                        "the desktop's shell is: Skia for the ink, and the session's own bus for "
                        "what the band says.");

    m_running = addCard(Section::About, 1, "Running now");
    m_runningWords = makeReading(addRow(m_running, {}, "On the bus"), "answering");
    m_start = addChild<ui::Button>("Start the island");
    m_start->setName("start");
    m_start->onClicked = [this] {
        if (onStartIsland)
            onStartIsland();
    };
    setCaption(m_running, "With nobody on the bus this page writes the island's own file, which "
                          "takes effect when it next starts.");
}

void SettingsView::setSection(Section section)
{
    if (section == m_section)
        return;
    m_section = section;
    // Asked from outside — a capture, a test, a keyboard move through the switcher — the
    // plate has to be where the group is, so it slides rather than jumps.
    if (m_tabs)
        m_tabs->setCurrentIndex(int(section), true);
    sync();
    requestPaint();
}

void SettingsView::setState(const IslandState &state)
{
    m_state = state;
    sync();
    requestPaint();
}

void SettingsView::sync()
{
    const IslandState &state = m_state;
    m_version->setText(state.version);
    m_status->setText(state.serving ? "Active" : "Not running");
    // The picture wears the companion the band wears, so switching it off on the row sends the
    // pair in the banner away too rather than leaving a face the island no longer has.
    m_preview.setEnabled(state.eyes);

    for (Row &row : m_rows) {
        if (row.name == "enabled" && row.toggle)
            row.toggle->setChecked(state.enabled);
        else if (row.name == "peek" && row.toggle)
            row.toggle->setChecked(state.peek);
        else if (row.name == "indicator" && row.toggle)
            row.toggle->setChecked(state.indicator);
        else if (row.name == "eyes" && row.toggle)
            row.toggle->setChecked(state.eyes);
        else if (row.name == "concave" && row.toggle)
            row.toggle->setChecked(state.concave);
        else if (row.name == "media" && row.toggle)
            row.toggle->setChecked(state.media);
        else if (row.name == "timers" && row.toggle)
            row.toggle->setChecked(state.timers);
        else if (row.name == "assistant" && row.toggle)
            row.toggle->setChecked(state.assistant);
        else if (row.name == "bot" && row.toggle)
            row.toggle->setChecked(state.bot);
        else if (row.name == "shelf" && row.toggle)
            row.toggle->setChecked(state.shelf);
        else if (row.name == "shelfDays") {
            if (row.level) {
                row.level->setValue(double(state.shelfDays));
                // A shelf that is off has no days to keep, so its rail is put away
                // rather than left to move something that shows nothing.
                row.level->setEnabled(state.shelf);
                row.title->setEnabled(state.shelf);
            }
            if (row.reading) {
                row.reading->setText(std::to_string(state.shelfDays)
                                     + (state.shelfDays == 1 ? " day" : " days"));
                row.reading->setEnabled(state.shelf);
            }
        } else if (row.name == "cornerRadius") {
            if (row.reading)
                row.reading->setText(std::to_string(state.cornerRadius) + " px");
            // A number at its bound has no step left in that direction, so the button that
            // would take it there is put away rather than left to do nothing.
            if (row.less)
                row.less->setEnabled(state.cornerRadius > NotchConfig::kLeastCornerRadius);
            if (row.more)
                row.more->setEnabled(state.cornerRadius < NotchConfig::kMostCornerRadius);
        } else if (row.name == "updateRepo") {
            if (row.field && row.field->text() != state.updateRepo)
                row.field->setText(state.updateRepo);
        }
    }

    m_bandWords->setText(std::to_string(state.height) + " px");
    m_versionWords->setText(state.version);
    m_releaseWords->setText(state.updateRepo.empty() ? "not named" : state.updateRepo);
    m_runningWords->setText(state.serving ? "answering" : "nobody to ask");

    const bool updates = m_section == Section::Updates;
    if (m_check) {
        // A stage that is running has its own words already, and cannot be asked again; a
        // stage that is not is named by whatever the island last found, which is the ask
        // until something newer turns up.
        m_check->setText(state.updateAction.empty() ? "Check for Update" : state.updateAction);
        m_check->setEnabled(!state.checking);
        m_check->setVisible(updates);
    }
    if (m_updateLine) {
        m_updateLine->setText(state.updateLine);
        m_updateLine->setVisible(updates && !state.updateLine.empty());
    }
    // The button is the page's way out of a machine with no island on it, so it is said once,
    // on the group that talks about whether the thing is running at all.
    if (m_start)
        m_start->setVisible(m_section == Section::About && !state.serving);

    for (const Banner &banner : m_banners) {
        banner.title->setVisible(false);
        banner.note->setVisible(false);
    }
    m_banners[size_t(m_section)].title->setVisible(true);
    m_banners[size_t(m_section)].note->setVisible(true);
    for (Card &card : m_cards) {
        const bool mine = card.section == m_section;
        card.heading->setVisible(mine);
        if (card.caption)
            card.caption->setVisible(mine);
    }
    for (Row &row : m_rows) {
        const bool mine = m_cards[row.card].section == m_section;
        for (ui::View *part : {static_cast<ui::View *>(row.title),
                               static_cast<ui::View *>(row.footnote),
                               static_cast<ui::View *>(row.toggle),
                               static_cast<ui::View *>(row.level),
                               static_cast<ui::View *>(row.field),
                               static_cast<ui::View *>(row.reading),
                               static_cast<ui::View *>(row.less),
                               static_cast<ui::View *>(row.more)}) {
            if (part)
                part->setVisible(mine);
        }
    }
}

void SettingsView::layout()
{
    place();
    frost();
}

void SettingsView::frost()
{
    ui::Window *owner = window();
    if (!owner)
        return;

    const ui::RectF bounds {0, 0, geometry().width, geometry().height};
    const bool dark = ui::Theme::current().darkMode;
    if (m_frosted && m_frost == bounds && m_frostDark == dark)
        return;
    if (!owner->backgroundGlassAvailable()) {
        // This compositor draws no blur, so the page's own inks carry all the contrast there is
        // and the words are antialiased the way text over a solid window is.
        owner->setTranslucentSubpixelText(true);
        return;
    }

    // The toolkit's popup material, with the tint raised: a menu is a line or two long and can
    // afford to let the desktop show through it, and a pageful of rows cannot.
    ui::GlassMaterial glass = ui::popupGlass(dark);
    glass.tintAlpha = dark ? 0.78 : 0.86;
    owner->setTranslucentSubpixelText(false);
    owner->setBackgroundBlur(bounds, ui::Theme::current().windowRadius);
    owner->setBackgroundGlass(glass);
    m_frost = bounds;
    m_frostDark = dark;
    m_frosted = true;
}

void SettingsView::place()
{
    const double wide = geometry().width;
    m_bar->setGeometry({0, 0, wide, kHeaderHeight});
    // The header says how much room its buttons took once it has been laid out; the first
    // pass has nothing to go on but the room they need in any appearance.
    const double lead = std::max(kButtonsRoom, m_bar->leadingInset() + 6.0);

    // The bar's row: the badge, the name with its build under it, the switcher a fixed way in
    // from the left, and the island's own state at the far end. The window's buttons are above
    // this row rather than in it, which is what the design does and why the bar is as tall as it
    // is, and the name is held to the badge's own height so a longer brand cannot run into the
    // switcher.
    m_badge = {kMargin, kBadgeTop, kBadgeSize, kBadgeSize};
    const double named = std::max(lead, m_badge.right() + 11);
    const double brandWidth = std::max(60.0, m_brand->sizeHint().width);
    m_brand->setGeometry({named, kBadgeTop + 2, brandWidth, 22});
    // The build is said under the name, not beside it: a number in a pill next to the title
    // reads as part of the title, and here it is a footnote to it.
    const double versionWidth = m_version->sizeHint().width + 18;
    m_versionPill = {named, kBadgeTop + 26, versionWidth, 15};
    m_version->setGeometry({m_versionPill.x + 9, m_versionPill.y - 2, m_versionPill.width - 18,
                            m_versionPill.height + 4});

    // The switcher sits where the sheet puts it, and the state pill keeps the page's own margin
    // at its right hand end while sharing the switcher's middle line.
    const double tabsX = std::max(named + versionWidth + 22, kTabsLeft);
    const double tabsY = kBadgeTop + (kBadgeSize - kTabHeight) / 2.0 + 7;
    m_tabs->setGeometry({tabsX, tabsY, kTabsWidth, kTabHeight});
    // Where the marks go: the control divides its own width between its buttons, so the four
    // boxes follow from this one, and the mark is drawn at the word's left.
    m_tabsBox = {tabsX, tabsY, kTabsWidth, kTabHeight};

    // The dot has its own room at the pill's left end, so the words never stand on it.
    constexpr double kDot = 9;
    constexpr double kDotRoom = 12 + kDot + 9;
    const double statusWidth = kDotRoom + m_status->sizeHint().width + 13;
    m_statusPill = {wide - kMargin - statusWidth, tabsY + (kTabHeight - kPillHeight) / 2.0,
                    statusWidth, kPillHeight};
    m_status->setGeometry({m_statusPill.x + kDotRoom, m_statusPill.y, statusWidth - kDotRoom - 13,
                           m_statusPill.height});

    // The banner across the top of the group: its words on the left, and the island drawn
    // from the same state on the right, running off the card's edge.
    const double contentW = std::max(0.0, wide - 2 * kMargin);
    const ui::RectF banner {kMargin, kHeaderHeight, contentW, kBannerHeight};
    m_banner[size_t(m_section)] = banner;
    Banner &shown = m_banners[size_t(m_section)];
    // The headline over its two lines, with the picture taking the rest of the card.
    constexpr double kBannerWords = 300;
    shown.title->setGeometry({banner.x + kBannerPad, banner.y + 43, kBannerWords, 24});
    shown.note->setGeometry({banner.x + kBannerPad, banner.y + 72, kBannerWords, 52});

    // Two columns of cards under the banner, each filling downwards on its own.
    const double columnW = (contentW - kCardGap) / 2.0;
    for (int column = 0; column < 2; ++column) {
        double top = banner.bottom() + kCardGap + 2;
        for (size_t index = 0; index < m_cards.size(); ++index) {
            Card &card = m_cards[index];
            if (card.section != m_section || card.column != column)
                continue;
            card.box = {kMargin + column * (columnW + kCardGap), top, columnW, 0};
            card.heading->setGeometry({card.box.x + kCardPad, card.box.y + kCardTopPad,
                                       card.box.width - 2 * kCardPad, kHeadingRoom});
            double axis = card.box.y + kCardTopPad + kHeadingRoom + 1;

            for (Row &row : m_rows) {
                if (row.card != index || m_cards[row.card].section != m_section)
                    continue;
                const double height = row.footnote ? kRowWithNote : kRowPlain;
                row.box = {card.box.x, axis, card.box.width, height};
                axis += height;
                placeControl(row, card.box.width - 2 * kCardPad);
            }

            card.box.height = axis - card.box.y + kCardBottomPad;
            // The card's own words are said under it, not in it: the box ends where its rows
            // do, and the next card in the column starts clear of what has been said.
            double below = card.box.bottom();
            if (card.caption)
                below += 10 + card.caption->sizeHint().height;
            top = below + kCardGap + 2;
        }
    }

    // The two buttons that live in a card rather than on a row, and the answer the check
    // leaves under itself. Both work outwards from the card's top, so they are placed before
    // the cards say their own words underneath.
    Card &answer = m_cards[m_answer];
    if (m_check && m_section == Section::Updates) {
        const double tall = std::max(m_check->sizeHint().height, 30.0);
        m_check->setGeometry({answer.box.x + kCardPad, answer.box.y + 44,
                              std::max(m_check->sizeHint().width, 160.0), tall});
        double held = answer.box.y + 44 + tall + 12;
        if (m_updateLine && !state().updateLine.empty()) {
            const ui::SizeF said = m_updateLine->sizeHint();
            m_updateLine->setGeometry({answer.box.x + kCardPad, held,
                                       answer.box.width - 2 * kCardPad, std::max(said.height, 18.0)});
            held += std::max(said.height, 18.0) + 10;
        }
        answer.box.height = std::max(answer.box.height, held - answer.box.y + 14);
    }
    Card &running = m_cards[m_running];
    if (m_start && m_section == Section::About && !state().serving) {
        const ui::SizeF hint = m_start->sizeHint();
        const double tall = std::max(hint.height, 30.0);
        running.box.height += tall + 12;
        m_start->setGeometry({running.box.x + kCardPad, running.box.bottom() - 12 - tall,
                              std::max(hint.width, 170.0), tall});
    }
    // Said last: a card that carries a button rather than a row is only as tall as it ends up
    // being once that button has been put where it goes.
    for (const Card &card : m_cards) {
        if (card.section != m_section || !card.caption)
            continue;
        card.caption->setGeometry({card.box.x + 2, card.box.bottom() + 10, card.box.width - 4,
                                   card.caption->sizeHint().height});
    }
}

void SettingsView::placeControl(Row &row, double inside)
{
    // What the control at the row's right hand end takes, and the words left beside it.
    // A number — whether a pair of buttons moves it or nobody does — is always said in one
    // plate, which is what makes a read-out and a stepper belong to the same page.
    row.pill = {};
    double right = 0;
    if (row.toggle)
        right = row.toggle->sizeHint().width;
    else if (row.level)
        right = 150 + 8 + 58;
    else if (row.field)
        right = std::min(230.0, inside * 0.5);
    else if (row.less && row.reading)
        right = 2 * kStepButton + std::max(44.0, readingWidth(row.reading));
    else if (row.reading)
        right = std::max(64.0, readingWidth(row.reading) + 24);

    const double words = std::max(60.0, inside - right - 14);
    // The title sits above the row's middle and its note below, so the pair reads as one block
    // rather than as two labels sharing a line.
    const double titleTop = row.footnote ? row.box.y + 16 : row.box.y;
    const double titleHeight = row.footnote ? 24 : row.box.height;
    row.title->setGeometry({row.box.x + kCardPad, titleTop, words, titleHeight});
    if (row.footnote)
        row.footnote->setGeometry({row.box.x + kCardPad, row.box.y + 42, words, 20});

    const double edge = row.box.right() - kCardPad;
    if (row.toggle) {
        const ui::SizeF hint = row.toggle->sizeHint();
        row.toggle->setGeometry({edge - hint.width, row.box.y + (row.box.height - hint.height) / 2.0,
                                 hint.width, hint.height});
    } else if (row.level) {
        const ui::SizeF hint = {150, row.level->sizeHint().height};
        row.reading->setGeometry({edge - 58, row.box.y + (row.box.height - 20) / 2.0, 58, 20});
        row.level->setGeometry({edge - 58 - 8 - hint.width,
                                row.box.y + (row.box.height - hint.height) / 2.0, hint.width,
                                hint.height});
    } else if (row.field) {
        const ui::SizeF hint = {right, row.field->sizeHint().height};
        row.field->setGeometry({edge - hint.width, row.box.y + (row.box.height - hint.height) / 2.0,
                                hint.width, hint.height});
    } else if (row.less && row.more && row.reading) {
        // One plate with the number in its middle and a step at either end. The buttons are
        // given the plate's own height, so their plates and the plate are one surface.
        const double said = std::max(44.0, readingWidth(row.reading));
        const double y = row.box.y + (row.box.height - kStepHeight) / 2.0;
        row.pill = {edge - right, y, right, kStepHeight};
        const double tall = std::min(kStepHeight, row.less->sizeHint().height);
        const double at = y + (kStepHeight - tall) / 2.0;
        row.less->setGeometry({row.pill.x, at, kStepButton, tall});
        row.more->setGeometry({row.pill.right() - kStepButton, at, kStepButton, tall});
        row.reading->setGeometry({row.pill.x + kStepButton, y, said, kStepHeight});
    } else if (row.reading) {
        const double y = row.box.y + (row.box.height - kStepHeight) / 2.0;
        row.pill = {edge - right, y, right, kStepHeight};
        row.reading->setGeometry({row.pill.x, y, row.pill.width, kStepHeight});
    }
}

void SettingsView::paint(ui::Painter &painter)
{
    // The page. The bar is parted from the cards by the banner that begins where it ends, not
    // by a line of its own, which is how the design carries it.
    painter.fillRect({0, 0, geometry().width, geometry().height}, shade(SettingsColor::PageBackground));

    // The badge is the island's own material in either appearance, because that is what the
    // band on the screen is.
    painter.drawSmoothRectangle(m_badge, 10, shade(SettingsColor::BrandPlate), 1,
                                shade(SettingsColor::BrandPlateEdge));
    drawGlyph(painter, Glyph::Island, m_badge.adjusted(8, 8, -8, -8),
              shade(SettingsColor::BrandPlateInk), 1.8);

    // The two pills the bar carries, and the dot that says whether an island answers.
    painter.fillRoundedRect(m_versionPill, m_versionPill.height / 2.0,
                            shade(SettingsColor::ReadingBackground), ui::themeCorners());
    painter.fillRoundedRect(m_statusPill, kPillHeight / 2.0, shade(SettingsColor::ReadingBackground),
                            ui::themeCorners());
    if (m_statusPill.height > 0) {
        const double middle = m_statusPill.y + m_statusPill.height / 2.0;
        const double x = m_statusPill.x + 12;
        const ui::Color lit = m_state.serving ? shade(SettingsColor::StatusOn)
                                              : shade(SettingsColor::StatusIdle);
        if (m_state.serving)
            // The glow is the point of the dot: a light nobody can see is a state nobody
            // reads, so it bleeds a little past itself.
            painter.fillEllipse({x - 3.5, middle - 4.5, 16, 16},
                                lit.withAlpha(lit.a / 255.0 * 0.22));
        painter.fillEllipse({x, middle - 4.5, 9, 9}, lit);
    }

    // The switcher's marks. The control says the words and slides its own plate; what it cannot
    // do is carry a sign beside them, so the page draws the four it knows with, one to each
    // button, at the place the control divides its width into equal parts.
    if (m_tabsBox.width > 0) {
        const double each = m_tabsBox.width / double(kSectionCount);
        const Glyph marks[] = {Glyph::Island, Glyph::Grid, Glyph::Cloud, Glyph::Info};
        for (size_t index = 0; index < kSectionCount; ++index) {
            const double centre = m_tabsBox.x + each * (double(index) + 0.5);
            const double said = m_tabs->implicitItemWidth(index);
            const double at = centre - (said + kTabMark + kTabMarkGap) / 2.0;
            const ui::RectF mark {at, m_tabsBox.y + (m_tabsBox.height - kTabMark) / 2.0, kTabMark,
                                  kTabMark};
            const bool picked = size_t(m_section) == index;
            drawGlyph(painter, marks[index], mark,
                      picked ? shade(ui::ColorId::Text)
                             : shade(ui::ColorId::Text).withAlpha(0.62),
                      1.6);
        }
    }

    const ui::RectF banner = m_banner[size_t(m_section)];
    if (banner.height > 0) {
        painter.drawSmoothRectangle(banner, kCardRadius, shade(SettingsColor::BannerBackground), 1,
                                    shade(SettingsColor::BannerEdge));
        // The picture runs past the card and is cut by it, which is what says the page is
        // showing a part of the screen rather than a plate drawn down to fit.
        painter.save();
        painter.clipRoundedRect(banner, kCardRadius, ui::Corners::Continuous);
        drawPreview(painter, {banner.x + kPreviewLeft, banner.y + kPreviewTop, kPreviewWidth,
                              kPreviewHeight});
        painter.restore();
    }

    // The cards, and the hairline between each pair of rows.
    for (size_t index = 0; index < m_cards.size(); ++index) {
        const Card &card = m_cards[index];
        if (card.section != m_section || card.box.height <= 0)
            continue;
        painter.drawSmoothRectangle(card.box, kCardRadius, shade(SettingsColor::CardBackground), 1,
                                    shade(SettingsColor::CardEdge));
        double edge = card.box.y + kCardTopPad + kHeadingRoom + 1;
        bool first = true;
        for (const Row &row : m_rows) {
            if (row.card != index)
                continue;
            if (!first)
                painter.drawHorizontalLine(card.box.x + kCardPad, edge,
                                           card.box.width - 2 * kCardPad, shade(ui::ColorId::Separator));
            edge += row.box.height;
            first = false;
        }
    }

    // The plate a number sits in, under the label that says it and the buttons that move it.
    // A rail's own reading is left plain: the number belongs to the rail it was measured from.
    for (const Row &row : m_rows) {
        if (m_cards[row.card].section != m_section || row.pill.width <= 0)
            continue;
        painter.drawSmoothRectangle(row.pill, kPillRadius, shade(SettingsColor::StepPlate), 1,
                                    shade(SettingsColor::StepPlateEdge));
    }
}

void SettingsView::drawPreview(ui::Painter &painter, const ui::RectF &screen)
{
    const IslandState &state = m_state;
    // The picture is the island's own outline, translated into the space the banner has for
    // it, so what the rows change is what the card shows: the ears, the corner, the eyes.
    painter.drawSmoothRectangle(screen, 10, shade(SettingsColor::PreviewScreen), 1,
                                shade(SettingsColor::PreviewEdge));

    IslandShape shape;
    shape.size = {bar::kInBarWidth * kPreviewScale, bar::kHeight * kPreviewScale};
    // The same proportion and the same leave the layout uses for the band, so the picture
    // cannot show a corner the island itself would refuse.
    shape.radius = std::min(double(state.cornerRadius) * (bar::kInBarRadius / 22.0),
                            shape.size.height / 2.0);
    shape.shoulder = state.concave ? bar::kInBarShoulder * kPreviewScale : 0;
    const double x = screen.x + (screen.width - shape.size.width) / 2.0;
    const ui::RectF band {x, screen.y, shape.size.width, shape.size.height};

    // The bar's own bottom edge carried on past the band at either side, which is what says
    // the notch is cut out of the top edge rather than standing on top of it.
    const ui::Color edgeLine = shade(SettingsColor::PreviewEdge);
    const double barBottom = screen.y + band.height;
    painter.drawHorizontalLine(screen.x + 9, barBottom, band.x - screen.x - 13, edgeLine);
    painter.drawHorizontalLine(band.right() + 4, barBottom, screen.right() - band.right() - 13,
                               edgeLine);

    // An island that is switched off is still the shape the page describes, said faintly,
    // because a preview that vanished at the switch would say nothing about where it went.
    const double shown = state.enabled ? 1.0 : 0.28;
    const ui::Color body = shade(SettingsColor::PreviewBand);
    const ui::Color rim = shade(SettingsColor::PreviewRim);
    painter.fillPath(islandOutline(shape).translated(band.x, band.y),
                     body.withAlpha(body.a / 255.0 * shown));
    painter.strokePath(islandRim(shape).translated(band.x, band.y),
                       rim.withAlpha(rim.a / 255.0 * shown), 1.2);

    if (state.eyes) {
        // The band's own pair, drawn by the same hand: the same sizes, the same blink that
        // narrows the eye instead of fading it, and the same glance and hop. Two white marks
        // that never move are what the page used to say about a companion it had.
        const double pair = (2 * companion::kEyeWidth + companion::kEyeGap) * kPreviewScale;
        paintCompanion(painter, band, band.x + (band.width - pair) / 2.0, m_preview.look(),
                       kPreviewScale, ui::Color::rgb(0xFFFFFF).withAlpha(0.92 * shown));
    }
    if (state.indicator) {
        constexpr double dot = 4;
        painter.fillEllipse({band.right() - 12 - dot, band.y + (band.height - dot) / 2.0, dot, dot},
                            ink::kGreen.withAlpha(0.86 * shown));
    }
}

} // namespace cutefish::isle
