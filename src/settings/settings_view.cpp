// SPDX-License-Identifier: BSD-3-Clause

#include "settings/settings_view.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/notch_config.h"
#include "island/island_glyphs.h"
#include "settings/settings_colors.h"
#include "ui/button.h"
#include "ui/color_provider.h"
#include "ui/event.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/slider.h"
#include "ui/switch.h"
#include "ui/text_field.h"
#include "ui/theme.h"
#include "ui/window_header.h"

namespace cutefish::isle {

namespace {

// The sidebar's doors, in the order the page shows them.
struct Door
{
    const char *name;
    Glyph mark;
    Section section;
};

const Door kDoors[] = {
    {"Island", Glyph::Island, Section::Island},
    {"Modules", Glyph::Grid, Section::Modules},
    {"Updates", Glyph::Cloud, Section::Updates},
    {"About", Glyph::Info, Section::About},
};

constexpr double kRowWithNote = 52;
constexpr double kRowPlain = 42;
constexpr double kTitleSize = 21;
constexpr double kWordsSize = 13;
constexpr double kNoteSize = 11.5;

ui::Color ink(ui::ColorId id)
{
    return ui::ColorProvider::current().get(id);
}

ui::Color ink(SettingsColor id)
{
    return ui::ColorProvider::current().get(id);
}

} // namespace

SettingsView::SettingsView()
{
    setName("settings");

    // The window's own buttons, with the page's glass running under them.
    m_bar = addChild<ui::WindowHeader>(kHeaderHeight);
    m_bar->setContentUnderButtons(true);

    // The sidebar's head: what the application is, and which build of it this is.
    m_brand = putText("CuteNotch", 14, 600, ui::ColorId::Text);
    m_release = putText("Island 0.1.0", kNoteSize, 400, ui::ColorId::DisabledText);
    for (const Door &door : kDoors)
        m_doors.push_back(putText(door.name, kWordsSize, 500, ui::ColorId::Text));

    m_title = putText("Island", kTitleSize, 700, ui::ColorId::Text);
    m_subtitle = putText("The notch along the top edge of the screen.", kWordsSize, 400,
                         ui::ColorId::DisabledText, true);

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

SettingsView::Row &SettingsView::addRow(Section section, size_t card, const std::string &name,
                                        const std::string &title, const std::string &note)
{
    Row row;
    row.section = section;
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

void SettingsView::buildIsland()
{
    Row &shown = addRow(Section::Island, 0, "enabled", "Show the island",
                        "The band along the top edge, and the card it opens into.");
    makeToggle(shown);

    Row &peek = addRow(Section::Island, 0, "peek", "Peek on hover",
                       "The card leans out while the pointer rests on the band.");
    makeToggle(peek);

    Row &mark = addRow(Section::Island, 1, "indicator", "Status mark",
                       "The small light that says something is on the island.");
    makeToggle(mark);
    mark.caption = putText("The band is the menu bar's own height, which the island draws "
                           "to rather than decides.",
                           kNoteSize, 400, ui::ColorId::DisabledText, true);

    Row &band = addRow(Section::Island, 2, {}, "Band height");
    band.reading = putText("34 px", kWordsSize, 400, ui::ColorId::DisabledText);
    band.reading->setTextAlignment(ui::Label::TextAlignment::Right);
}

void SettingsView::buildModules()
{
    struct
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
    for (size_t i = 0; i < std::size(kModules); ++i) {
        Row &row = addRow(Section::Modules, 0, kModules[i].name, kModules[i].title, kModules[i].note);
        makeToggle(row);
    }

    Row &shelf = addRow(Section::Modules, 1, "shelf", "Shelf");
    makeToggle(shelf);

    Row &days = addRow(Section::Modules, 1, "shelfDays", "Days kept");
    days.level = addChild<ui::Slider>();
    days.level->setRange(NotchConfig::kLeastShelfDays, NotchConfig::kMostShelfDays);
    days.level->setStepSize(1);
    days.level->setStepped(false);
    days.reading = putText("7 days", kWordsSize, 500, ui::ColorId::DisabledText);
    days.reading->setTextAlignment(ui::Label::TextAlignment::Right);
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
    days.caption = putText("The shelf holds what the island was shown, for this long. What "
                           "is switched off here is left out of the card as well as off the "
                           "shelf.",
                           kNoteSize, 400, ui::ColorId::DisabledText, true);
}

void SettingsView::buildUpdates()
{
    Row &repo = addRow(Section::Updates, 0, "updateRepo", "Releases at");
    repo.field = addChild<ui::TextField>();
    repo.field->setPlaceholder("owner/name");
    repo.field->setMaximumLength(size_t(NotchConfig::kMostUpdateRepoLength));
    repo.field->setTextMargins(10, 10);
    repo.field->onEditingFinished = [this, field = repo.field] {
        if (onText)
            onText("updateRepo", field->text());
    };
    repo.caption = putText("Where the island's published releases are, as owner/name. The "
                           "island only ever asks that repository what its latest is; it "
                           "downloads nothing and installs nothing.",
                           kNoteSize, 400, ui::ColorId::DisabledText, true);

    m_updateLine = putText("", kWordsSize, 400, ui::ColorId::DisabledText, true);
}

void SettingsView::buildAbout()
{
    m_aboutTitle = putText("CuteNotch", 22, 700, ui::ColorId::Text);
    m_aboutTitle->setTextAlignment(ui::Label::TextAlignment::Center);
    m_aboutVersion = putText("Island 0.1.0", kWordsSize, 400, ui::ColorId::DisabledText);
    m_aboutVersion->setTextAlignment(ui::Label::TextAlignment::Center);
    m_aboutState = putText("The island is up and drawing.", kWordsSize, 400, ui::ColorId::Text, true);
    m_aboutState->setTextAlignment(ui::Label::TextAlignment::Center);
    m_aboutLicense = putText("BSD-3-Clause · A dynamic island for the Cutefish desktop", kNoteSize,
                            400, ui::ColorId::DisabledText, true);
    m_aboutLicense->setTextAlignment(ui::Label::TextAlignment::Center);

    m_check = addChild<ui::Button>("Check for Update");
    m_check->onClicked = [this] {
        if (onCheckUpdates)
            onCheckUpdates();
    };
    m_start = addChild<ui::Button>("Start the island");
    m_start->onClicked = [this] {
        if (onStartIsland)
            onStartIsland();
    };
}

void SettingsView::setSection(Section section)
{
    if (section == m_section)
        return;
    m_section = section;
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
    m_release->setText("Island " + state.version);

    for (Row &row : m_rows) {
        if (row.name == "enabled" && row.toggle)
            row.toggle->setChecked(state.enabled);
        else if (row.name == "peek" && row.toggle)
            row.toggle->setChecked(state.peek);
        else if (row.name == "indicator" && row.toggle)
            row.toggle->setChecked(state.indicator);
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
            if (row.reading)
                row.reading->setText(std::to_string(state.shelfDays)
                                     + (state.shelfDays == 1 ? " day" : " days"));
            if (row.reading)
                row.reading->setEnabled(state.shelf);
        } else if (row.name == "updateRepo") {
            if (row.field && row.field->text() != state.updateRepo)
                row.field->setText(state.updateRepo);
        } else if (row.section == Section::Island && row.reading) {
            row.reading->setText(std::to_string(state.height) + " px");
        }
    }

    const bool about = m_section == Section::About;
    const bool updates = m_section == Section::Updates;

    if (m_check) {
        m_check->setText(state.checking ? "Checking…" : "Check for Update");
        m_check->setEnabled(!state.checking);
        m_check->setVisible(updates);
    }
    if (m_start)
        m_start->setVisible(!state.serving);
    if (m_updateLine) {
        m_updateLine->setText(state.updateLine);
        m_updateLine->setVisible(updates && !state.updateLine.empty());
    }
    if (m_aboutState) {
        m_aboutState->setText(state.serving
                                      ? "The island is up, and this page speaks to it."
                                      : "No island is running. What you set here is written "
                                        "to the island's own file and takes effect when it "
                                        "starts.");
    }
    if (m_aboutVersion)
        m_aboutVersion->setText("Island " + state.version);
    if (m_aboutLicense) {
        m_aboutLicense->setText(state.updateRepo.empty()
                                        ? "BSD-3-Clause · releases are not named yet"
                                        : "BSD-3-Clause · releases at github.com/"
                                                  + state.updateRepo);
    }

    if (m_title)
        m_title->setText(kDoors[size_t(m_section)].name);
    if (m_subtitle) {
        static const char *kSubtitles[] = {
            "What the notch does, and how much of the top edge it keeps.",
            "Which of the island's pages the card holds.",
            "Where the island looks for a newer release of itself.",
            "What this island is, and whether it is running.",
        };
        m_subtitle->setText(kSubtitles[size_t(m_section)]);
    }
    for (Row &row : m_rows) {
        const bool mine = row.section == m_section;
        for (ui::View *part : {static_cast<ui::View *>(row.title),
                               static_cast<ui::View *>(row.footnote),
                               static_cast<ui::View *>(row.toggle),
                               static_cast<ui::View *>(row.level),
                               static_cast<ui::View *>(row.field),
                               static_cast<ui::View *>(row.reading),
                               static_cast<ui::View *>(row.caption)}) {
            if (part)
                part->setVisible(mine);
        }
    }
    for (ui::Label *word : m_doors)
        word->setWeight(word == m_doors[size_t(m_section)] ? 600 : 500);
    for (ui::Label *word : {m_aboutTitle, m_aboutVersion, m_aboutState, m_aboutLicense}) {
        if (word)
            word->setVisible(about);
    }
}

void SettingsView::layout()
{
    place();
}

void SettingsView::place()
{
    const double page = kSidebarWidth;
    m_bar->setGeometry({0, 0, geometry().width, kHeaderHeight});
    const double x0 = page + kMargin;
    const double cardWidth = std::max(0.0, geometry().width - page - 2 * kMargin);

    // The sidebar's head under the window's buttons, then its doors.
    const double brand = kHeaderHeight + 8;
    m_brand->setGeometry({kBrandInset + 42, brand + 2, page - kBrandInset - 42 - 12, 18});
    m_release->setGeometry({kBrandInset + 42, brand + 20, page - kBrandInset - 42 - 12, 15});
    for (size_t i = 0; i < m_doors.size(); ++i)
        m_doors[i]->setGeometry(sidebarItemRect(i).adjusted(34, 0, 0, 0));

    m_title->setGeometry({x0, kHeaderHeight + 14, cardWidth, 28});
    m_subtitle->setGeometry({x0, kHeaderHeight + 44, cardWidth, 18});
    double top = kHeaderHeight + 44 + 18 + 18;

    m_groups.clear();
    size_t begun = size_t(-1);
    for (Row &row : m_rows) {
        if (row.section != m_section)
            continue;
        if (row.card != begun) {
            begun = row.card;
            m_groups.push_back({});
            m_groups.back().box = {x0, top, cardWidth, 0};
        }
        Group &group = m_groups.back();
        const double height = row.footnote ? kRowWithNote : kRowPlain;
        row.box = {group.box.x, group.box.y + group.box.height, group.box.width, height};
        group.box.height += height;

        const double controlRight = row.box.right() - 16;
        double wordsWidth = row.box.width - 32;
        ui::SizeF control;
        if (row.toggle)
            control = row.toggle->sizeHint();
        else if (row.level)
            control = {190, row.level->sizeHint().height};
        else if (row.field)
            control = {220, row.field->sizeHint().height};
        else if (row.reading)
            control = {row.reading->sizeHint().width, 18};
        if (control.width > 0)
            wordsWidth -= control.width + 16;

        const double titleTop = row.footnote ? row.box.y + 10 : row.box.y;
        const double titleHeight = row.footnote ? 18 : row.box.height;
        row.title->setGeometry({row.box.x + 16, titleTop, wordsWidth, titleHeight});
        if (row.footnote)
            row.footnote->setGeometry({row.box.x + 16, row.box.y + 28, wordsWidth, 16});
        if (row.toggle)
            row.toggle->setGeometry({controlRight - control.width,
                                     row.box.y + (row.box.height - control.height) / 2.0,
                                     control.width, control.height});
        if (row.reading && !row.level)
            row.reading->setGeometry({controlRight - control.width,
                                      row.box.y + (row.box.height - 18) / 2.0, control.width, 18});
        if (row.level) {
            const double reading = row.reading ? 62 : 0;
            row.level->setGeometry({controlRight - reading - control.width,
                                    row.box.y + (row.box.height - control.height) / 2.0,
                                    control.width, control.height});
            if (row.reading)
                row.reading->setGeometry({controlRight - reading, row.box.y + 12, reading, 18});
        }
        if (row.field)
            row.field->setGeometry({controlRight - control.width,
                                    row.box.y + (row.box.height - control.height) / 2.0,
                                    control.width, control.height});
        if (row.caption) {
            const ui::SizeF hint = row.caption->sizeHint();
            row.caption->setGeometry({row.box.x + 2, group.box.bottom() + 10, row.box.width - 4,
                                      hint.height});
            group.box.height += 10 + hint.height;
        }
        top = group.box.bottom() + kCardGap;
    }

    if (m_section == Section::Updates && m_check) {
        const ui::SizeF hint = m_check->sizeHint();
        m_check->setGeometry({x0, top, hint.width, std::max(hint.height, 30.0)});
        top += std::max(hint.height, 30.0) + 14;
        if (m_updateLine) {
            const ui::SizeF said = m_updateLine->sizeHint();
            m_updateLine->setGeometry({x0, top, cardWidth, std::max(said.height, 18.0)});
        }
    }

    if (m_section == Section::About) {
        const double centre = page + (geometry().width - page) / 2.0;
        const double column = std::min(cardWidth, 420.0);
        // The plate hangs under the header's words, not over them, and everything else
        // falls out of it in turn.
        m_aboutPlate = {centre - 38, kHeaderHeight + 64, 76, 76};
        double y = m_aboutPlate.bottom() + 20;
        m_aboutTitle->setGeometry({centre - column / 2.0, y, column, 30});
        y += 38;
        m_aboutVersion->setGeometry({centre - column / 2.0, y, column, 18});
        y += 34;
        m_aboutState->setGeometry({centre - column / 2.0, y, column, 46});
        y += 58;
        const ui::SizeF hint = m_start->sizeHint();
        m_start->setGeometry({centre - hint.width / 2.0, y, hint.width, std::max(hint.height, 30.0)});
        if (!m_state.serving)
            y += hint.height + 20;
        m_aboutLicense->setGeometry({centre - column / 2.0, y, column, 32});
    }
}

ui::RectF SettingsView::sidebarItemRect(size_t index) const
{
    const double top = kHeaderHeight + 58;
    return {10, top + double(index) * (kItemHeight + 2), kSidebarWidth - 20, kItemHeight};
}

size_t SettingsView::sidebarItemAt(const ui::PointF &where) const
{
    if (where.x > kSidebarWidth)
        return size_t(-1);
    for (size_t i = 0; i < std::size(kDoors); ++i)
        if (sidebarItemRect(i).contains(where))
            return i;
    return size_t(-1);
}

void SettingsView::pointerPress(const ui::PointerEvent &event)
{
    const size_t at = sidebarItemAt(event.position);
    if (at == size_t(-1))
        return;
    setSection(kDoors[at].section);
    sync();
}

void SettingsView::pointerMove(const ui::PointerEvent &event)
{
    const size_t at = sidebarItemAt(event.position);
    if (at == m_hovered)
        return;
    m_hovered = at;
    requestPaint();
}

void SettingsView::pointerLeave()
{
    m_hovered = size_t(-1);
    requestPaint();
}

void SettingsView::paint(ui::Painter &painter)
{
    const ui::Theme &theme = ui::Theme::current();
    const bool dark = theme.darkMode;

    // The two panes, and the hairline that parts them.
    painter.fillRect({0, 0, geometry().width, geometry().height}, ink(SettingsColor::PageBackground));
    painter.fillRect({0, 0, kSidebarWidth, geometry().height}, ink(SettingsColor::SidebarBackground));
    painter.drawVerticalLine(kSidebarWidth, 0, geometry().height, ink(ui::ColorId::Separator));

    // The brand's plate: the island's own silhouette, on the accent, below the buttons.
    const ui::RectF plate {kBrandInset, kHeaderHeight + 8, 34, 34};
    painter.fillRoundedRect(plate, 9, ink(SettingsColor::BrandPlate), ui::themeCorners());
    drawGlyph(painter, Glyph::Island, plate.adjusted(6, 6, -6, -6), ink(SettingsColor::BrandPlateInk),
              1.9);

    for (size_t i = 0; i < std::size(kDoors); ++i) {
        const bool chosen = kDoors[i].section == m_section;
        const ui::RectF box = sidebarItemRect(i);
        if (chosen)
            painter.fillRoundedRect(box, 8, ink(SettingsColor::SidebarItemCurrent),
                                    ui::themeCorners());
        else if (i == m_hovered)
            painter.fillRoundedRect(box, 8, ink(SettingsColor::SidebarItemHovered),
                                    ui::themeCorners());
        drawGlyph(painter, kDoors[i].mark, {box.x + 10, box.y + (box.height - 17) / 2.0, 17, 17},
                  chosen ? ink(ui::ColorId::HighlightedText)
                         : (dark ? ui::Color {235, 235, 245, 200} : ui::Color {60, 60, 67, 190}),
                  1.8);
    }

    // The cards, and the hairline between each pair of rows.
    for (size_t g = 0; g < m_groups.size(); ++g) {
        const ui::RectF box = m_groups[g].box;
        if (box.height <= 0)
            continue;
        painter.drawSmoothRectangle(box, kCardRadius, ink(SettingsColor::CardBackground), 1,
                                    ink(SettingsColor::CardEdge));
        double edge = box.y;
        bool first = true;
        for (const Row &row : m_rows) {
            if (row.section != m_section || row.card != g)
                continue;
            if (!first)
                painter.drawHorizontalLine(box.x + 16, edge, box.width - 16,
                                           ink(ui::ColorId::Separator));
            edge += row.box.height;
            first = false;
        }
    }

    // The About page's own plate, larger than the sidebar's.
    if (m_section == Section::About) {
        painter.fillRoundedRect(m_aboutPlate, 20, ink(SettingsColor::BrandPlate),
                                ui::themeCorners());
        drawGlyph(painter, Glyph::Island, m_aboutPlate.adjusted(15, 15, -15, -15),
                  ink(SettingsColor::BrandPlateInk), 2.4);
    }
}

} // namespace cutefish::isle
