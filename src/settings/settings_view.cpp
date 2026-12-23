// SPDX-License-Identifier: BSD-3-Clause

#include "settings/settings_view.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/island_shape.h"
#include "core/metrics.h"
#include "core/notch_config.h"
#include "core/update_checker.h"
#include "island/island_glyphs.h"
#include "settings/settings_colors.h"
#include "ui/button.h"
#include "ui/color_provider.h"
#include "ui/event.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/path.h"
#include "ui/segmented_control.h"
#include "ui/slider.h"
#include "ui/switch.h"
#include "ui/text_field.h"
#include "ui/theme.h"
#include "ui/window_header.h"

namespace cutefish::isle {

namespace {

// The switcher's four buttons, in the order it shows them.
const char *const kTabs[] = {"Island", "Modules", "Updates", "About"};

constexpr double kRowWithNote = 50;
constexpr double kRowPlain = 40;
constexpr double kTitleSize = 21;
constexpr double kWordsSize = 13;
constexpr double kNoteSize = 11.5;
// The bar's badge, and the height of the pills its words sit in.
constexpr double kBadgeSize = 30;
constexpr double kPillHeight = 22;
// Only a fallback: the header says how wide its buttons are once it has been laid out.
constexpr double kButtonsRoom = 96;
constexpr double kBannerPad = 22;
// The banner's picture of the screen, and how much larger than the screen's own line it is
// drawn, since a band 28 pixels tall says nothing about the corner it is cut with. The scale
// keeps the band a part of the screen it is cut into rather than the whole of it.
constexpr double kPreviewWidth = 296;
constexpr double kPreviewHeight = 92;
constexpr double kPreviewScale = 1.35;
// The room a card keeps inside its own edges, and under its heading.
constexpr double kCardPad = 16;
// What the pair of buttons and the number between them take, which is what the row keeps
// clear of its words.
constexpr double kStepButton = 26;
constexpr double kStepGap = 7;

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

    // The window's own buttons, with the page's glass running under them.
    m_bar = addChild<ui::WindowHeader>(kHeaderHeight);
    m_bar->setContentUnderButtons(true);

    // The bar's parts, left to right: what the application is and which build of it this
    // is, the switcher between the groups, and whether an island is answering.
    m_brand = putText("CuteNotch", 13.5, 650, ui::ColorId::Text);
    m_version = putText(kVersion, 11, 500, ui::ColorId::DisabledText);
    m_status = putText("Active", 11.5, 500, ui::ColorId::Text);

    m_tabs = addChild<ui::SegmentedControl>(
            std::vector<std::string> {kTabs[0], kTabs[1], kTabs[2], kTabs[3]});
    m_tabs->setName("sections");
    m_tabs->setContentHeight(24);
    m_tabs->setFontSize(12);
    m_tabs->setTrackColor(ui::withAlpha(ui::ColorId::Text, 0.06));
    m_tabs->onCurrentChanged = [this](int index) {
        setSection(static_cast<Section>(std::clamp(index, 0, int(kSectionCount) - 1)));
    };

    buildIsland();
    buildModules();
    buildUpdates();
    buildAbout();
    sync();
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
    card.heading = putText(heading, 12, 650, ui::ColorId::Text);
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
    row.title = putText(title, kWordsSize + 0.5, 500, ui::ColorId::Text);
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
                        "only ever asks that repository what its latest is; it downloads nothing "
                        "and installs nothing.");

    m_answer = addCard(Section::Updates, 1, "The last answer");
    m_check = addChild<ui::Button>("Check for Update");
    m_check->setName("check");
    m_check->onClicked = [this] {
        if (onCheckUpdates)
            onCheckUpdates();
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
        m_check->setText(state.checking ? "Checking…" : "Check for Update");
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
}

void SettingsView::place()
{
    const double wide = geometry().width;
    m_bar->setGeometry({0, 0, wide, kHeaderHeight});
    // The header says how much room its buttons took once it has been laid out; the first
    // pass has nothing to go on but the room they need in any appearance.
    const double lead = std::max(kButtonsRoom, m_bar->leadingInset() + 6.0);

    // The bar: badge, name, its build, then the switcher in what is left of the middle, and
    // the island's own state at the far end. The window's buttons are drawn over the page, so
    // the bar's own parts start clear of them.
    m_badge = {lead, (kHeaderHeight - kBadgeSize) / 2.0, kBadgeSize, kBadgeSize};
    const double named = m_badge.right() + 10;
    // The name takes its own width and no more, so the build's pill sits beside it rather
    // than a field's worth away.
    const double brandWidth = std::max(60.0, m_brand->sizeHint().width);
    m_brand->setGeometry({named, 0, brandWidth, kHeaderHeight});
    const double versionWidth = m_version->sizeHint().width + 18;
    m_versionPill = {named + brandWidth + 10, (kHeaderHeight - kPillHeight) / 2.0, versionWidth,
                     kPillHeight};
    m_version->setGeometry({m_versionPill.x + 9, m_versionPill.y, m_versionPill.width - 18,
                            m_versionPill.height});

    // The dot has its own room at the pill's left end, so the words never stand on it.
    constexpr double kDotRoom = 9 + 7 + 9;
    const double statusWidth = kDotRoom + m_status->sizeHint().width + 11;
    m_statusPill = {wide - kMargin - statusWidth, (kHeaderHeight - kPillHeight) / 2.0, statusWidth,
                    kPillHeight};
    m_status->setGeometry({m_statusPill.x + kDotRoom, m_statusPill.y, statusWidth - kDotRoom - 11,
                           m_statusPill.height});

    // The switcher's own width, which is the widest button times how many there are: the
    // toolkit shares the width it is given equally, so a control sized to the sum of the
    // words it says would elide every button but the longest. Each button keeps a little room
    // past its own word, so the plate reads as a plate rather than as an underline.
    constexpr double kTabSlack = 14;
    ui::SizeF tabs = m_tabs->sizeHint();
    double widest = 0;
    double summed = 0;
    for (size_t index = 0; index < m_tabs->count(); ++index) {
        const double one = m_tabs->implicitItemWidth(index);
        widest = std::max(widest, one);
        summed += one;
    }
    tabs.width += (widest + kTabSlack) * double(m_tabs->count()) - summed;
    const double centre = (wide - tabs.width) / 2.0;
    const double least = m_versionPill.right() + 22;
    const double most = m_statusPill.x - tabs.width - 22;
    m_tabs->setGeometry({std::clamp(centre, least, std::max(least, most)),
                         (kHeaderHeight - tabs.height) / 2.0, tabs.width, tabs.height});

    // The banner across the top of the group: its words on the left, and the island drawn
    // from the same state on the right.
    const double contentW = std::max(0.0, wide - 2 * kMargin);
    const ui::RectF banner {kMargin, kHeaderHeight + 18, contentW, kBannerHeight};
    m_banner[size_t(m_section)] = banner;
    Banner &shown = m_banners[size_t(m_section)];
    const double said = banner.width - 2 * kBannerPad - kPreviewWidth - 22;
    shown.title->setGeometry({banner.x + kBannerPad, banner.y + 22, said, 26});
    shown.note->setGeometry({banner.x + kBannerPad, banner.y + 52, said, 46});

    // Two columns of cards under the banner, each filling downwards on its own.
    const double columnW = (contentW - kCardGap) / 2.0;
    for (int column = 0; column < 2; ++column) {
        double top = banner.bottom() + kCardGap;
        for (size_t index = 0; index < m_cards.size(); ++index) {
            Card &card = m_cards[index];
            if (card.section != m_section || card.column != column)
                continue;
            card.box = {kMargin + column * (columnW + kCardGap), top, columnW, 0};
            card.heading->setGeometry({card.box.x + kCardPad, card.box.y + 14,
                                       card.box.width - 2 * kCardPad, 16});
            double axis = card.box.y + 14 + 16 + 10;

            for (Row &row : m_rows) {
                if (row.card != index || m_cards[row.card].section != m_section)
                    continue;
                const double height = row.footnote ? kRowWithNote : kRowPlain;
                row.box = {card.box.x, axis, card.box.width, height};
                axis += height;
                placeControl(row, card.box.width - 2 * kCardPad);
            }

            card.box.height = axis - card.box.y + 14;
            // The card's own words are said under it, not in it: the box ends where its rows
            // do, and the next card in the column starts clear of what has been said.
            double below = card.box.bottom();
            if (card.caption)
                below += 10 + card.caption->sizeHint().height;
            top = below + kCardGap;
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
    double right = 0;
    if (row.toggle)
        right = row.toggle->sizeHint().width;
    else if (row.level)
        right = 150 + 8 + 58;
    else if (row.field)
        right = std::min(230.0, inside * 0.5);
    else if (row.less)
        right = row.reading ? 2 * (kStepButton + kStepGap) + readingWidth(row.reading) + 18 : 0;
    else if (row.reading)
        right = readingWidth(row.reading) + 18;

    const double words = std::max(60.0, inside - right - 14);
    const double titleTop = row.footnote ? row.box.y + 9 : row.box.y;
    const double titleHeight = row.footnote ? 18 : row.box.height;
    row.title->setGeometry({row.box.x + kCardPad, titleTop, words, titleHeight});
    if (row.footnote)
        row.footnote->setGeometry({row.box.x + kCardPad, row.box.y + 27, words, 16});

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
        // Less, the number, more: the way the pair reads left to right, with the number
        // centred between them rather than squeezed to one side.
        const double tall = std::max(24.0, row.less->sizeHint().height);
        const double y = row.box.y + (row.box.height - tall) / 2.0;
        const double said = readingWidth(row.reading);
        row.more->setGeometry({edge - kStepButton, y, kStepButton, tall});
        row.reading->setGeometry({edge - kStepButton - kStepGap - said - 9,
                                  row.box.y + (row.box.height - 20) / 2.0, said, 20});
        row.less->setGeometry({row.reading->geometry().x - 9 - kStepGap - kStepButton, y,
                               kStepButton, tall});
    } else if (row.reading) {
        const double said = readingWidth(row.reading);
        row.reading->setGeometry({edge - 9 - said, row.box.y + (row.box.height - 20) / 2.0, said,
                                  20});
    }
}

void SettingsView::paint(ui::Painter &painter)
{
    // The page, and the hairline that parts the bar from the cards.
    painter.fillRect({0, 0, geometry().width, geometry().height}, shade(SettingsColor::PageBackground));
    painter.drawHorizontalLine(0, kHeaderHeight, geometry().width, shade(ui::ColorId::Separator));

    // The badge is the island's own material in either appearance, because that is what the
    // band on the screen is.
    painter.drawSmoothRectangle(m_badge, 9, shade(SettingsColor::BrandPlate), 1,
                                shade(SettingsColor::BrandPlateEdge));
    drawGlyph(painter, Glyph::Island, m_badge.adjusted(6, 6, -6, -6),
              shade(SettingsColor::BrandPlateInk), 1.8);

    // The two pills the bar carries, and the dot that says whether an island answers.
    painter.fillRoundedRect(m_versionPill, kPillHeight / 2.0, shade(SettingsColor::ReadingBackground),
                            ui::themeCorners());
    painter.fillRoundedRect(m_statusPill, kPillHeight / 2.0, shade(SettingsColor::ReadingBackground),
                            ui::themeCorners());
    if (m_statusPill.height > 0) {
        const double middle = m_statusPill.y + m_statusPill.height / 2.0;
        const double x = m_statusPill.x + 9 + 3.5;
        const ui::Color lit = m_state.serving ? shade(SettingsColor::StatusOn)
                                              : shade(SettingsColor::StatusIdle);
        if (m_state.serving)
            // The glow is the point of the dot: a light nobody can see is a state nobody
            // reads, so it bleeds a little past itself.
            painter.fillEllipse({x - 4, middle - 4, 15, 15}, lit.withAlpha(lit.a / 255.0 * 0.22));
        painter.fillEllipse({x, middle - 3.5, 7, 7}, lit);
    }

    const ui::RectF banner = m_banner[size_t(m_section)];
    if (banner.height > 0) {
        painter.drawSmoothRectangle(banner, kCardRadius, shade(SettingsColor::BannerBackground), 1,
                                    shade(SettingsColor::BannerEdge));
        drawPreview(painter, {banner.right() - kBannerPad - kPreviewWidth,
                              banner.y + (banner.height - kPreviewHeight) / 2.0, kPreviewWidth,
                              kPreviewHeight});
    }

    // The cards, and the hairline between each pair of rows.
    for (size_t index = 0; index < m_cards.size(); ++index) {
        const Card &card = m_cards[index];
        if (card.section != m_section || card.box.height <= 0)
            continue;
        painter.drawSmoothRectangle(card.box, kCardRadius, shade(SettingsColor::CardBackground), 1,
                                    shade(SettingsColor::CardEdge));
        double edge = card.box.y + 14 + 16 + 10;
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

    // The pill a read-out sits in, under the label that says the number. A rail's own
    // reading is left plain: the number belongs to the rail it was measured from.
    for (const Row &row : m_rows) {
        if (m_cards[row.card].section != m_section || !row.reading || row.level)
            continue;
        const ui::RectF box = row.reading->geometry();
        if (box.height <= 0)
            continue;
        painter.fillRoundedRect({box.x - 9, box.y - 1, box.width + 18, box.height + 2},
                                (box.height + 2) / 2.0, shade(SettingsColor::ReadingBackground),
                                ui::themeCorners());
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
        const double wide = companion::kEyeWidth * kPreviewScale;
        const double high = companion::kEyeHeight * kPreviewScale;
        const double gap = companion::kEyeGap * kPreviewScale;
        const double y = band.y + (band.height - high) / 2.0;
        const ui::Color white = ui::Color::rgb(0xFFFFFF).withAlpha(0.92 * shown);
        const double radius = companion::kEyeRadius * kPreviewScale;
        painter.fillRoundedRect({band.x + band.width / 2.0 - gap / 2.0 - wide, y, wide, high},
                                radius, white, ui::themeCorners());
        painter.fillRoundedRect({band.x + band.width / 2.0 + gap / 2.0, y, wide, high}, radius,
                                white, ui::themeCorners());
    }
    if (state.indicator) {
        constexpr double dot = 4;
        painter.fillEllipse({band.right() - 12 - dot, band.y + (band.height - dot) / 2.0, dot, dot},
                            ink::kGreen.withAlpha(0.86 * shown));
    }
}

} // namespace cutefish::isle
