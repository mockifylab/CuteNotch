// SPDX-License-Identifier: BSD-3-Clause

#include "island/island_view.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>
#include <utility>

#include "core/metrics.h"
#include "ui/event.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/path.h"

namespace cutefish::isle {

namespace {

// A percent-decoded path out of a file:// URI; empty for anything else. Players
// that serve art over http need a fetch of their own, which the island has not.
std::string localCoverPath(const std::string &uri)
{
    const std::string scheme = "file://";
    if (!uri.starts_with(scheme))
        return {};
    std::string path = uri.substr(scheme.size());
    std::string came;
    for (size_t i = 0; i < path.size(); ++i) {
        const bool escaped = path[i] == '%' && i + 2 < path.size()
                && std::isxdigit(unsigned(path[i + 1])) && std::isxdigit(unsigned(path[i + 2]));
        if (!escaped) {
            came += path[i];
            continue;
        }
        came += char(std::stoi(path.substr(i + 1, 2), nullptr, 16));
        i += 2;
    }
    return came;
}

double channelOf(const uint32_t word, int shift)
{
    return double((word >> shift) & 0xffu);
}

double luminance(const uint32_t word)
{
    return 0.2126 * channelOf(word, 16) + 0.7152 * channelOf(word, 8) + 0.0722 * channelOf(word, 0);
}

// The cover at the size it is drawn, centre-cropped to a square, with its
// corners in the pixels: the painter clips rectangles, not shapes.
ui::Image roundedCover(const ui::Image &came, int side, double radius)
{
    if (came.isNull() || side <= 0)
        return {};
    const int take = std::min(came.width(), came.height());
    const int fromX = (came.width() - take) / 2;
    const int fromY = (came.height() - take) / 2;
    const double r = std::clamp(radius, 0.0, side / 2.0);
    const auto inside = [side, r](double x, double y) {
        const double cx = std::clamp(x, r, double(side) - r);
        const double cy = std::clamp(y, r, double(side) - r);
        return std::hypot(x - cx, y - cy) <= r;
    };

    ui::Image box(side, side);
    const uint32_t *from = came.bits();
    uint32_t *to = box.bits();
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
            // Two samples across each corner: enough for an edge the eye reads as
            // smooth at this size, cheap enough to do once per track.
            double cover = 0;
            for (int dy = 0; dy < 2; ++dy)
                for (int dx = 0; dx < 2; ++dx)
                    cover += inside(double(x) + dx * 0.5, double(y) + dy * 0.5) ? 1 : 0;
            const int sx = fromX + std::min(take - 1, int(double(x) * take / side));
            const int sy = fromY + std::min(take - 1, int(double(y) * take / side));
            const uint32_t word = from[size_t(sy) * came.width() + sx];
            to[size_t(y) * side + x]
                    = (word & 0x00ffffffu) | (uint32_t(std::lround(cover * 255.0 / 4.0)) << 24);
        }
    }
    return box;
}

// The track's shape, one height per slice of the wave, out of the same picture:
// how much the light moves from column to column across each slice. MPRIS says
// nothing about the audio, so this is the record's own outline rather than a
// sample of it, which is what makes it hold still between frames and change with
// the track. With no cover, the title's hash stands in, so a track without art
// still has one shape that is always its own.
std::vector<double> waveOf(const ui::Image &came, const std::string &seed)
{
    const int slices = layout::kWaveSamples;
    std::vector<double> out(slices, 0.3);
    if (!came.isNull() && came.width() > 8 && came.height() > 8) {
        const uint32_t *words = came.bits();
        const int w = came.width();
        const int stride = std::max(1, came.height() / 24);
        double loudest = 0;
        for (int slice = 0; slice < slices; ++slice) {
            const int from = slice * w / slices;
            const int to = std::max(from + 2, (slice + 1) * w / slices);
            double energy = 0;
            int seen = 0;
            for (int y = 0; y < came.height(); y += stride) {
                double before = luminance(words[size_t(y) * w + from]);
                for (int x = from + 1; x < to; ++x) {
                    const double now = luminance(words[size_t(y) * w + x]);
                    energy += std::abs(now - before);
                    before = now;
                }
                ++seen;
            }
            out[slice] = seen > 0 ? energy / (to - from) / seen : 0;
            loudest = std::max(loudest, out[slice]);
        }
        if (loudest > 1.0) {
            for (double &one : out)
                one = std::clamp(0.1 + 0.9 * one / loudest, 0.08, 1.0);
            return out;
        }
    }

    uint64_t sum = 1469598103934665603ull;
    for (const char one : seed)
        sum = (sum ^ uint64_t(uint8_t(one))) * 1099511628211ull;
    for (int slice = 0; slice < slices; ++slice) {
        sum = (sum * 6364136223846793005ull) + 1442695040888963407ull;
        const double noise = double((sum >> 33) & 0xffffu) / 65535.0;
        const double ends = 1.0 - std::abs(double(slice) / double(slices - 1) - 0.5) * 1.4;
        out[slice] = std::clamp(0.16 + 0.72 * noise * std::max(0.25, ends), 0.08, 1.0);
    }
    // Three taps of the neighbours: a wave that reads as a shape rather than a hiss.
    std::vector<double> soft = out;
    for (int slice = 1; slice + 1 < slices; ++slice)
        soft[slice] = (out[slice - 1] + 2.0 * out[slice] + out[slice + 1]) / 4.0;
    return soft;
}

// A rect shrunk about its own centre, which is how the card's ink comes in at
// 0.85 of its size and ends at full.
ui::RectF grown(ui::RectF rect, double scale)
{
    if (scale >= 0.999 || rect.width <= 0 || rect.height <= 0)
        return rect;
    const double dx = rect.width * (1.0 - scale) / 2.0;
    const double dy = rect.height * (1.0 - scale) / 2.0;
    return {rect.x + dx, rect.y + dy, rect.width * scale, rect.height * scale};
}

// A rect grown outwards from each edge, which is how a control's place is made
// bigger than the mark drawn in it: a touchscreen needs the room, not the glyph.
ui::RectF padded(ui::RectF rect, double dx, double dy)
{
    return {rect.x - dx, rect.y - dy, rect.width + 2 * dx, rect.height + 2 * dy};
}

// Ease in and out, for the ink's own fade: the springs already carry the housing.
double eased(double t)
{
    const double x = std::clamp(t, 0.0, 1.0);
    return x * x * (3.0 - 2.0 * x);
}

// The tabs, in the order the design puts them along the card's top edge.
struct TabSpec {
    Tab tab;
    Glyph glyph;
    const char *name;
};

// The tabs the strip shows, in the order the design puts them along the card's top
// edge. The island's own settings are not among them: the gear at the strip's end opens
// them, and the page it comes to has the same room the rest of them do.
constexpr TabSpec kTabs[] = {
        {Tab::Music, Glyph::MusicNote, "Music"},
        {Tab::Focus, Glyph::Stopwatch, "Focus"},
        {Tab::Reminders, Glyph::CheckSquare, "Reminders"},
        {Tab::Shelf, Glyph::TrayDown, "Shelf"},
        {Tab::Calendar, Glyph::Calendar, "Calendar"},
        {Tab::Controls, Glyph::Sliders, "Controls"},
        {Tab::System, Glyph::Gauge, "System"},
};


bool inside(const ui::RectF &box, ui::PointF at, double slack = 0.0)
{
    return box.width > 0 && at.x >= box.x - slack && at.x <= box.right() + slack && at.y >= box.y - slack
            && at.y <= box.bottom() + slack;
}

// Where a glyph of the given size sits inside a box.
ui::RectF centred(const ui::RectF &box, double side)
{
    return {box.x + (box.width - side) / 2.0, box.y + (box.height - side) / 2.0, side, side};
}

// "4:12" out of seconds, which is what both the record's times and the focus
// timer have to say.
std::string clockOf(double seconds)
{
    const long whole = std::max(0L, std::lround(seconds));
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%ld:%02ld", whole / 60, whole % 60);
    return buf;
}

// What the machine holds against what it has, as one reading: "8.4 / 15.6 GB". The held
// side keeps a decimal, because it moves; the total drops one when it has none to say.
std::string memReading(double used, double total)
{
    const double gb = 1024.0 * 1024.0 * 1024.0;
    if (used <= 0 || total <= 0)
        return "--";
    char buf[48];
    std::snprintf(buf, sizeof buf, "%.1f / %.0f GB", used / gb, total / gb);
    return buf;
}

// A rate out of /proc, which counts bytes rather than anything a person reads. Below a
// megabyte the whole number is the honest one; above it, one decimal.
std::string rateOf(double perSecond)
{
    const double k = perSecond / 1024.0;
    char buf[32];
    if (k < 10.0)
        std::snprintf(buf, sizeof buf, "%.1f KB/s", k);
    else if (k < 1024.0)
        std::snprintf(buf, sizeof buf, "%.0f KB/s", k);
    else
        std::snprintf(buf, sizeof buf, "%.1f MB/s", k / 1024.0);
    return buf;
}

const char *kMonths[] = {"January", "February", "March", "April", "May", "June", "July", "August",
                         "September", "October", "November", "December"};

// The local day, split into what the strip says and what the calendar needs.
struct Today {
    int year = 2026;
    int month = 0;  // 0 based, as tm does
    int day = 1;
    int weekday = 0;
};

Today todayNow()
{
    const std::time_t now = std::time(nullptr);
    std::tm stamp {};
    localtime_r(&now, &stamp);
    return {stamp.tm_year + 1900, stamp.tm_mon, stamp.tm_mday, stamp.tm_wday};
}

// A month as the grid needs it: where the first day falls and how many there are.
struct MonthGrid {
    int lead = 0;
    int days = 30;
};

MonthGrid gridOf(int year, int month)
{
    std::tm first {};
    first.tm_year = year - 1900;
    first.tm_mon = month;
    first.tm_mday = 1;
    first.tm_hour = 12;
    std::mktime(&first);
    MonthGrid out;
    out.lead = first.tm_wday;
    std::tm last = first;
    last.tm_mon = month + 1;
    last.tm_mday = 0;
    std::mktime(&last);
    out.days = last.tm_mday;
    return out;
}

// The month one step from another, which is what the calendar's arrows do.
void shiftMonth(int &year, int &month, int by)
{
    int at = year * 12 + month + by;
    year = at / 12;
    month = ((at % 12) + 12) % 12;
}

} // namespace

IslandView::IslandView()
{
    setName("island");
}

void IslandView::setShape(const IslandShape &shape)
{
    m_shape = shape;
    setGeometry({0, 0, shape.size.width, shape.size.height});
    build();
    requestPaint();
}

void IslandView::setContentProgress(double progress)
{
    const double clamped = std::clamp(progress, 0.0, 1.0);
    if (clamped == m_content)
        return;
    m_content = clamped;
    build();
    requestPaint();
}

void IslandView::advanceInk(double seconds)
{
    m_since += seconds;
    if (m_media.playing)
        m_beats += seconds;
    if (m_running) {
        tickFocus(seconds);
        build();
    }
    requestPaint();
}

void IslandView::setDate(const std::string &day)
{
    if (day == m_day)
        return;
    m_day = day;
    build();
    requestPaint();
}

void IslandView::setTime(const std::string &clock)
{
    if (clock == m_clock)
        return;
    m_clock = clock;
    build();
    requestPaint();
}

void IslandView::setTelemetry(const Telemetry &came)
{
    const bool same = came.cpu == m_telemetry.cpu && came.memory == m_telemetry.memory
            && came.memoryUsed == m_telemetry.memoryUsed
            && came.memoryTotal == m_telemetry.memoryTotal
            && came.battery == m_telemetry.battery && came.charging == m_telemetry.charging
            && came.network == m_telemetry.network && came.netDown == m_telemetry.netDown
            && came.netUp == m_telemetry.netUp && came.brightness == m_telemetry.brightness
            && came.keyboard == m_telemetry.keyboard && came.volume == m_telemetry.volume;
    if (same)
        return;
    m_telemetry = came;
    // A reading is only ink where a page shows it, and the network's speed moves every
    // second the machine is awake: a band asked to repaint for that is a card that never
    // stops drawing. Opening the card builds the page from what is held anyway.
    if (!showsCard())
        return;
    if (m_tab == Tab::System || m_tab == Tab::Controls)
        build();
    requestPaint();
}

// What the file says about the island's own pages. The window is the one that writes it,
// so a switch the card moved comes back here as the answer; a card that is not showing
// the page does not need the row redrawn under it.
void IslandView::setPrefs(const Prefs &came)
{
    const bool same = came.media == m_prefs.media && came.timers == m_prefs.timers
            && came.shelf == m_prefs.shelf && came.peek == m_prefs.peek
            && came.shelfDays == m_prefs.shelfDays;
    if (same)
        return;
    m_prefs = came;
    // A switch can put the page the card is on out of the strip, which leaves the card
    // showing a page it has no way back from. The record is where it goes.
    const bool gone = (m_tab == Tab::Focus && !came.timers) || (m_tab == Tab::Shelf && !came.shelf);
    if (gone)
        showPage(Tab::Music);
    if (m_tab == Tab::Settings)
        build();
    requestPaint();
}

void IslandView::setRelease(const std::string &version, const std::string &action)
{
    if (version == m_version && action == m_releaseAction)
        return;
    m_version = version;
    m_releaseAction = action;
    if (m_tab == Tab::Settings)
        build();
    requestPaint();
}

void IslandView::setTab(Tab tab)
{
    if (tab == m_tab)
        return;
    m_tab = tab;
    build();
    requestPaint();
}

void IslandView::showPage(Tab picked)
{
    setTab(picked);
    if (onTabPicked)
        onTabPicked(picked);
}

void IslandView::openSettings()
{
    if (m_tab == Tab::Settings)
        return;
    // Kept the way the gear keeps it: the page is the island's own affairs, so leaving it
    // goes back to whatever the card was showing rather than to the record.
    m_return = m_tab;
    showPage(Tab::Settings);
}

bool IslandView::holds(Pref one) const
{
    switch (one) {
    case Pref::Media:
        return m_prefs.media;
    case Pref::Timers:
        return m_prefs.timers;
    case Pref::Shelf:
        return m_prefs.shelf;
    case Pref::Peek:
        return m_prefs.peek;
    }
    return false;
}

void IslandView::setNowPlaying(const NowPlaying &media)
{
    const bool same = media.valid == m_media.valid && media.playing == m_media.playing
            && media.title == m_media.title && media.artist == m_media.artist
            && media.album == m_media.album && media.artUri == m_media.artUri
            && media.lengthUs == m_media.lengthUs && media.positionUs == m_media.positionUs;
    if (same)
        return;
    const bool newTrack = media.title != m_media.title || media.artist != m_media.artist;
    m_media = media;
    if (newTrack)
        m_since = 0.0;
    loadCover();
    // The block, the strip and the wash all hang off the record, so one rebuild
    // moves all three at once.
    build();
    requestPaint();
}

bool IslandView::showsCard() const
{
    // The band is the menu bar's height and nothing more; anything taller is the
    // card, however far the springs have got on the way out.
    return m_shape.size.height > bar::kHeight + 1.0;
}

ui::RectF IslandView::body() const
{
    return islandBody(m_shape);
}

// Inside the card everything is measured against the design's own width, so a
// card the page has made narrower or wider keeps the proportions rather than the
// pixel counts.
double IslandView::scale() const
{
    // Measured against the width this page asked for, not the card's own: a page given
    // more of the screen gets it in its content as well as in its margins, or widening it
    // would only add black beside the same layout. The strip is not measured this way,
    // because its tiles are the same in every page.
    //
    // While the card is coming in or going back, though, that width is a promise rather
    // than a fact. The housing is narrower than it, and a page laid out for the full
    // width runs its content past the ink's own box. So the measure is the smaller of the
    // two: the housing while it is still the narrower, and the page's own width from the
    // moment the housing can hold it.
    const double room = m_room > 0 ? m_room : m_shape.size.width;
    const double target = room
            * std::max(state::cardWidthShare(size_t(m_tab)), state::kLeastCardShare);
    const double across = m_content >= 1.0 ? target : std::min(target, m_shape.size.width);
    return across > 0 ? across / card::kDesignWidth : 1.0;
}

void IslandView::setRoom(double width)
{
    m_room = std::max(0.0, width);
    build();
    requestPaint();
}

// The strip is struck at the card's own measure rather than at the page's, so a tab
// change moves the rectangle's sides and leaves the tiles, their icons and the gaps
// between them exactly where they were. The row is the one thing the seven pages have in
// common, and a row that grew and shrank with each of them reads as seven strips.
//
// Mid-morph the housing is narrower than the measure, and ink hung past the silhouette
// is cut off on screen rather than drawn over the desktop; following the housing on the
// way in and the way back is what makes the row travel with the shape instead of being
// revealed by it.
double IslandView::stripScale() const
{
    const double room = m_room > 0 ? m_room : m_shape.size.width;
    const double across = m_content >= 1.0 ? room : std::min(room, m_shape.size.width);
    return across > 0 ? across / card::kDesignWidth : 1.0;
}

ui::RectF IslandView::stripBox() const
{
    const ui::RectF here = body();
    return {here.x, 0, here.width, card::kStripHeight * stripScale()};
}

ui::RectF IslandView::pageBox() const
{
    const ui::RectF here = body();
    const double s = scale();
    // The page begins under the strip's line, which belongs to the strip's measure and
    // not to the page's, so a tab change moves the page's sides without moving its top.
    const double top = (card::kStripHeight + card::kContentTopGap) * stripScale();
    const double bottom = std::max(top, here.height - card::kContentBottomPad * s);
    return {here.x + card::kInset * s, top, std::max(0.0, here.width - 2 * card::kInset * s),
            std::max(0.0, bottom - top)};
}

ui::RectF IslandView::grownBox(const ui::RectF &box) const
{
    const double came = eased(m_content);
    return grown(box, motion::kContentScaleFrom + (1.0 - motion::kContentScaleFrom) * came);
}

ui::Label *IslandView::put(std::string text, const ui::RectF &box, double size, int weight,
                           ui::Color ink, bool centre, bool tabular)
{
    while (m_pool.size() <= m_taken)
        m_pool.push_back(addChild<ui::Label>());
    ui::Label *one = m_pool[m_taken++];
    one->setName("ink");
    one->setFontFamily(type::kFamily);
    one->setFontSize(size);
    one->setWeight(weight);
    one->setText(std::move(text));
    one->setColor(ink);
    one->setLetterSpacing(-0.2);
    one->setFontFeatures(tabular ? std::vector<std::pair<std::string, int>> {{"tnum", 1}}
                                : std::vector<std::pair<std::string, int>> {});
    one->setElide(tabular ? ui::Label::Elide::None : ui::Label::Elide::Right);
    one->setMaximumLineCount(1);
    one->setVerticallyCentered(true);
    one->setTextAlignment(centre ? ui::Label::TextAlignment::Center
                                : ui::Label::TextAlignment::Left);
    one->setVisible(true);
    one->setGeometry(box);
    return one;
}

void IslandView::panel(const ui::RectF &box, double radius, ui::Color fill, ui::Color edge,
                       double edgeWidth)
{
    if (box.width <= 0 || box.height <= 0 || (fill.a == 0 && edge.a == 0))
        return;
    m_panels.push_back({box, fill, std::min(radius, std::min(box.width, box.height) / 2.0), edge,
                        edgeWidth});
}

void IslandView::mark(Glyph glyph, const ui::RectF &box, ui::Color ink, double weight)
{
    if (box.width <= 0 || box.height <= 0 || ink.a == 0)
        return;
    m_marks.push_back({box, glyph, ink, weight});
}

void IslandView::rule(ui::PointF from, ui::PointF to, ui::Color ink, double width)
{
    if (ink.a == 0)
        return;
    m_rules.push_back({from, to, ink, width});
}

void IslandView::ring(const ui::RectF &box, double start, double sweep, double width, ui::Color ink)
{
    if (box.width <= 0 || box.height <= 0 || ink.a == 0 || std::abs(sweep) < 0.01)
        return;
    m_rings.push_back({box, start, sweep, width, ink});
}

void IslandView::shot(const ui::Image &image, const ui::RectF &box)
{
    if (image.isNull() || box.width <= 0 || box.height <= 0)
        return;
    m_shots.push_back({image, box});
}

void IslandView::pressable(const ui::RectF &box, Pressed what, int index)
{
    m_presses.push_back({box, what, index});
}

void IslandView::build()
{
    m_panels.clear();
    m_marks.clear();
    m_rules.clear();
    m_rings.clear();
    m_shots.clear();
    m_presses.clear();
    m_tabs.clear();
    m_shown.clear();
    // A rail only lives as long as the page it was drawn on, so a page turning under a
    // held pointer cannot leave a drag pointing at a dial that is no longer there.
    m_rails.clear();
    m_rail = -1;
    m_taken = 0;

    if (!showsCard() || eased(m_content) < 0.02) {
        // The band is the screen's notch and nothing else: no clock, no marks.
        for (size_t i = m_taken; i < m_pool.size(); ++i)
            m_pool[i]->setVisible(false);
        return;
    }

    buildStrip();
    switch (m_tab) {
    case Tab::Music:
        buildMusic();
        break;
    case Tab::Focus:
        buildFocus();
        break;
    case Tab::Reminders:
        buildReminders();
        break;
    case Tab::Shelf:
        buildShelf();
        break;
    case Tab::Calendar:
        buildCalendar();
        break;
    case Tab::Controls:
        buildControls();
        break;
    case Tab::System:
        buildSystem();
        break;
    case Tab::Settings:
        buildSettings();
        break;
    }

    for (size_t i = m_taken; i < m_pool.size(); ++i)
        m_pool[i]->setVisible(false);
}

void IslandView::buildStrip()
{
    const ui::RectF here = grownBox(body());
    // The row's own measure, which no page changes: the tiles and the cluster keep their
    // size and their gaps when the card's sides move.
    const double s = stripScale();
    const double came = eased(m_content);
    const ui::Color lit = ink::text(came);
    const double mid = here.y + card::kStripHeight * s * 0.5;
    const double pill = card::kPillHeight * s;
    const double icon = card::kIconSize * s;

    // Every tab is a tile of its own, as the reference has them: the same horizontal
    // box with real rounded corners, the icon sitting in the middle of it, and the one
    // the page is on opening wider so it can carry its word too. Same corners on both,
    // so the row reads as one pill at two lengths rather than as circles next to a
    // stadium.
    const double gap = card::kTabGap * s;
    const double tall = card::kTileRadius * s;
    double at = here.x + card::kInset * s;
    for (const TabSpec &one : kTabs) {
        // A page the island's own switches turned off has no tile. Not dimmed, not
        // there: a control that answers to nothing is the card lying about itself.
        if ((one.tab == Tab::Focus && !m_prefs.timers)
                || (one.tab == Tab::Shelf && !m_prefs.shelf))
            continue;
        const bool picked = one.tab == m_tab;
        double width = card::kTileWidth * s;
        double text = 0;
        ui::Label *word = nullptr;
        if (picked) {
            const ui::RectF probe {at, mid - pill / 2.0, 4, pill};
            word = put(one.name, probe, card::kPillLabelSize * s, 600,
                       lit.withAlpha(0.98 * came));
            // Measured where it will be drawn, at the size it is drawn at: the tile
            // is as wide as the word it holds and nothing more.
            text = word->sizeHint().width;
            width = card::kPillPad * s * 2 + icon + card::kPillIconGap * s + text;
        }
        const ui::RectF slot {at, mid - pill / 2.0, width, pill};
        m_tabs.push_back(slot);
        m_shown.push_back(one.tab);
        pressable(slot, Pressed::Tab, int(m_tabs.size() - 1));
        panel(slot, tall, lit.withAlpha((picked ? card::kActivePill : card::kTileFill) * came));
        const double signX = slot.x + (width - icon) / 2;
        const double drawn = signX - (picked ? (icon + card::kPillIconGap * s + text) / 2 : 0);
        mark(one.glyph, {drawn, mid - icon / 2, icon, icon},
             lit.withAlpha((picked ? 0.98 : 0.72) * came), picked ? 1.7 : 1.6);
        if (word)
            word->setGeometry({drawn + icon + card::kPillIconGap * s, mid - pill / 2.0, text, pill});
        at += width + gap;
    }

    // The machine's own state, running back from the card's right edge: the bars,
    // the assistant's spark, the day, the hour and the gear.
    double right = here.right() - card::kInset * s;
    const ui::RectF gear {right - card::kGearSize * s, mid - card::kGearSize * s / 2,
                          card::kGearSize * s, card::kGearSize * s};
    pressable(gear, Pressed::Cluster, 0);
    mark(Glyph::Gear, gear, lit.withAlpha(0.55 * came), 1.5);
    right -= card::kGearSize * s + card::kClusterGap * s;

    if (!m_clock.empty()) {
        ui::RectF probe {0, 0, 4, pill};
        ui::Label *hour = put(m_clock, probe, card::kTimeSize * s, 600,
                              lit.withAlpha(0.95 * came), false, true);
        const double wide = hour->sizeHint().width;
        hour->setGeometry({right - wide, mid - pill / 2.0, wide, pill});
        right -= wide + card::kClusterGap * s;
    }
    if (!m_day.empty()) {
        ui::RectF probe {0, 0, 4, pill};
        ui::Label *day = put(m_day, probe, card::kDateSize * s, 500,
                             lit.withAlpha(0.5 * came), false, true);
        const double wide = day->sizeHint().width;
        day->setGeometry({right - wide, mid - pill / 2.0, wide, pill});
        right -= wide + card::kClusterGap * s;
    }

    // The equaliser, which is the record's own shape rather than a beating clock:
    // four bars out of the wave, spread along it. Nothing of the assistant's sits in the
    // strip: the star was the only mark there that did not say something about the
    // machine or the record, and it crowded the day it stood beside.
    const double meterW = card::kMeterWidth * s;
    const double meterH = card::kMeterHeight * s;
    const ui::RectF meter {right - meterW, mid - meterH / 2, meterW, meterH};
    const double bars = card::kMeterBars;
    const double thick = std::max(1.0, meterW / (bars * 2.4));
    for (int i = 0; i < int(bars); ++i) {
        const double tall = meterH * barAt(i, int(bars));
        panel({meter.x + i * (meterW / bars), meter.bottom() - tall, thick, tall}, thick / 2,
              lit.withAlpha(0.85 * came));
    }
}

void IslandView::buildMusic()
{
    const ui::RectF page = grownBox(pageBox());
    const double s = scale();
    const double came = eased(m_content);
    const ui::Color lit = ink::text(came);
    const double gap = card::kCoverTextGap * s;

    if (!m_media.valid) {
        // Nothing is playing: the record's place goes to what the design shows an
        // empty card with, and the transport is left out rather than drawn dead.
        const double sign = std::min(card::kCover * s * 0.62, page.height * 0.4);
        mark(Glyph::MusicNote,
             {page.x + page.width * 0.28 - sign / 2, page.y + page.height * 0.4 - sign / 2, sign,
              sign},
             lit.withAlpha(0.22 * came), 1.6);
        const double line = page.y + page.height * 0.66;
        put("Nothing is playing", {page.x, line - 12, page.width, 24}, card::kTitleSize * s, 600,
            lit.withAlpha(0.5 * came), true);
        put("Start a track and it comes here", {page.x, line + 16, page.width, 20},
            card::kArtistSize * s, 400, lit.withAlpha(0.3 * came), true);
        return;
    }

    // The record owns the left hand of the card and the words the rest of it, which
    // is where the card's width goes when there is a track to show.
    const double split = page.width * card::kLyricsSplit;
    const ui::RectF left {page.x, page.y, split, page.height};
    const ui::RectF words {page.x + split + gap, page.y,
                           std::max(0.0, page.right() - page.x - split - gap), page.height};

    const double side = std::min(card::kCover * s, left.width * 0.42);
    const ui::RectF cover {left.x, left.y, side, side};
    if (!m_cover.isNull()) {
        shot(m_cover, cover);
    } else {
        panel(cover, card::kCoverRadius * s, lit.withAlpha(0.07 * came));
        mark(Glyph::Disc, centred(cover, side * 0.5), lit.withAlpha(0.3 * came), 1.6);
    }

    // The two lines the record answers with, level with the top of its square.
    const double textX = cover.right() + gap;
    const double column = std::max(0.0, left.right() - textX);
    const double lead = card::kTitleSize * s * 1.3;
    put(m_media.title, {textX, cover.y - lead * 0.06, column, lead}, card::kTitleSize * s, 700,
        lit.withAlpha(0.97 * came));
    put(m_media.artist, {textX, cover.y + lead * 0.92, column, lead}, card::kArtistSize * s, 400,
        lit.withAlpha(0.5 * came));

    // The four bars, which is the design's own way of saying the record is running.
    {
        const double under = cover.y + lead * 2.05;
        const double tall = card::kMeterHeight * s * 0.8;
        const double wide = card::kMeterWidth * s * 0.8;
        const double thick = std::max(1.4, wide / (card::kMeterBars * 1.9));
        for (int i = 0; i < int(card::kMeterBars); ++i) {
            const double up = tall * barAt(i, int(card::kMeterBars));
            panel({textX + i * (wide / card::kMeterBars), under + tall - up, thick, up}, thick / 2,
                  lit.withAlpha(0.7 * came));
        }
    }

    // The rail, with its times at either end. The pressed place is taller than the
    // line drawn so the card stays easy to scrub on a screen you touch.
    const double glyph = card::kScrubTimeSize * s;
    const double railY = cover.bottom() + glyph * 1.5;
    const std::string gone = m_media.positionText();
    const std::string whole = "-" + m_media.lengthText();
    ui::Label *from = put(gone, {left.x, railY - glyph, glyph * 3.4, glyph * 1.8},
                          card::kScrubTimeSize * s, 500, lit.withAlpha(0.55 * came), true, true);
    const double fromWide = from->sizeHint().width;
    from->setGeometry({left.x, railY - glyph * 0.9, fromWide, glyph * 1.8});
    ui::Label *to = put(whole, {left.right() - glyph * 3.4, railY - glyph, glyph * 3.4, glyph * 1.8},
                        card::kScrubTimeSize * s, 500, lit.withAlpha(0.45 * came), true, true);
    const double toWide = to->sizeHint().width;
    to->setGeometry({left.right() - toWide, railY - glyph * 0.9, toWide, glyph * 1.8});
    const ui::RectF rail {left.x + fromWide + gap * 0.6, railY - 9 * s,
                          std::max(0.0, left.right() - toWide - (left.x + fromWide) - gap * 1.2),
                          18 * s};
    const double at = playhead();
    const double thick = std::max(2.0, card::kScrubberHeight * s);
    const double centre = rail.y + rail.height / 2.0;
    panel({rail.x, centre - thick / 2, rail.width, thick}, thick / 2, lit.withAlpha(0.17 * came));
    panel({rail.x, centre - thick / 2, rail.width * at, thick}, thick / 2, lit.withAlpha(0.92 * came));
    const double knob = thick * 1.7;
    panel({rail.x + rail.width * at - knob / 2, centre - knob / 2, knob, knob}, knob / 2,
          lit.withAlpha(came));
    m_rails.push_back({padded(rail, 4, 12), 0});

    // The transport, on the card's own line at its foot: what the player answers to,
    // spread along the record's column with the play in the middle of it.
    const double rowH = card::kTransportRow * s;
    const double rowY = left.bottom() - rowH;
    const double mid = rowY + rowH / 2;
    const double button = card::kTransportButton * s;
    const double first = left.x + button / 2;
    const double last = left.right() - button / 2;
    const double play = first + (last - first) * 0.5;
    const double back = first + (play - first) * 0.55;
    const double fwd = play + (last - play) * 0.45;

    const double face = rowH * 0.72;
    panel({first - face / 2, mid - face / 2, face, face}, face / 2, lit.withAlpha(0.12 * came));
    mark(Glyph::Chat, centred({first - button / 2, mid - button / 2, button, button}, button * 0.78),
         lit.withAlpha(0.85 * came), 1.6);
    const double pair = button * 1.14;
    mark(Glyph::Prev, {back - pair / 2, mid - pair / 2, pair, pair},
         lit.withAlpha(0.9 * came), 1.6);
    mark(Glyph::Next, {fwd - pair / 2, mid - pair / 2, pair, pair},
         lit.withAlpha(0.9 * came), 1.6);
    mark(m_media.playing ? Glyph::Pause : Glyph::Play,
         {play - button / 2, mid - button / 2, button, button}, lit.withAlpha(0.98 * came), 1.8);
    mark(Glyph::Headphones, centred({last - button / 2, mid - button / 2, button, button}, button),
         lit.withAlpha(0.45 * came), 1.6);
    pressable({first - face / 2, mid - face / 2, face, face}, Pressed::Row, 2);
    pressable(padded({back - button / 2, mid - button / 2, button, button}, 6, 6), Pressed::Back);
    pressable(padded({play - button / 2, mid - button / 2, button, button}, 6, 6), Pressed::Play);
    pressable(padded({fwd - button / 2, mid - button / 2, button, button}, 6, 6), Pressed::Forward);

    // The words, which no player here serves. The column keeps the design's place
    // and says what is missing in it rather than inventing a line.
    if (words.width > 60) {
        const double lead = card::kLyricLine * s;
        put("No words", {words.x, words.y + lead * 0.2, words.width, lead},
            card::kLyricLeadSize * s, 700, lit.withAlpha(0.75 * came));
        put("from this player", {words.x, words.y + lead * 1.15, words.width, lead},
            card::kLyricSize * s, 400, lit.withAlpha(0.32 * came));
    }
}

// The three levels the machine can be set from, each on a line of its own: the screen's
// light, the keys' light, the sound. They are one page rather than one apiece because
// they are one gesture, and the page holds nothing else, so the rails have the card's
// whole height to sit apart in.
void IslandView::buildControls()
{
    const ui::RectF page = grownBox(pageBox());
    const double s = scale();
    const double came = eased(m_content);
    const ui::Color lit = ink::text(came);

    // A level the desktop cannot be asked about is left off the page rather than drawn
    // dead: a rail that answers to nothing is worse than one fewer rail.
    struct Level {
        const char *name;
        Glyph glyph;
        double value;
        int which;
    };
    std::vector<Level> levels;
    if (m_telemetry.brightness >= 0.0)
        levels.push_back({"Screen", Glyph::Sun, m_telemetry.brightness, 1});
    if (m_telemetry.keyboard >= 0.0)
        levels.push_back({"Keyboard", Glyph::Keyboard, m_telemetry.keyboard, 3});
    if (m_telemetry.volume >= 0.0)
        levels.push_back({"Sound", Glyph::Speaker, m_telemetry.volume, 2});

    if (levels.empty()) {
        put("Nothing to set", {page.x, page.y + page.height * 0.32, page.width,
                               card::kTitleSize * s * 1.4},
            card::kTitleSize * s, 600, lit.withAlpha(0.45 * came), true);
        put("The desktop has no light or sound to reach",
            {page.x, page.y + page.height * 0.32 + card::kTitleSize * s * 1.5, page.width,
             card::kArtistSize * s * 1.4},
            card::kArtistSize * s, 400, lit.withAlpha(0.25 * came), true);
        return;
    }

    // Struck from the room rather than from the design's row, so three lines spread
    // themselves through a card of any height and cannot reach past its floor.
    const double count = double(levels.size());
    const double row = std::min(card::kLevelRow * s, page.height / count);
    const double gap = count > 1.0 ? std::max(0.0, (page.height - row * count) / (count - 1.0)) : 0.0;
    const double first = page.y + std::max(0.0, (page.height - (row * count + gap * (count - 1.0))) / 2.0);
    for (size_t i = 0; i < levels.size(); ++i)
        buildRail(levels[i].name, {page.x, first + double(i) * (row + gap), page.width, row},
                  levels[i].glyph, levels[i].value, levels[i].which, s, came);
}

// The island's own affairs, opened by the gear in the strip: which of the card's pages
// the island keeps, and how long the shelf holds what is dropped on it. Nothing here
// sizes or shapes the island — that is the file's, and a panel that could widen the
// card could widen it off the screen.
void IslandView::buildSettings()
{
    const ui::RectF page = grownBox(pageBox());
    const double s = scale();
    const double came = eased(m_content);
    const ui::Color lit = ink::text(came);

    // The version, then what can be done about it: the page says what the island is
    // before it says whether a newer one is out.
    const double top = buildHeader(Glyph::Close, "Notch settings", lit.withAlpha(0.75 * came),
                                   m_version, m_releaseAction, page, s, came);

    struct Row {
        Pref which;
        const char *name;
        bool on;
    };
    const Row rows[] = {
            {Pref::Media, "Now playing", m_prefs.media},
            {Pref::Timers, "Focus timer", m_prefs.timers},
            {Pref::Shelf, "Shelf", m_prefs.shelf},
            {Pref::Peek, "Open on hover", m_prefs.peek},
    };

    // Four switches, set two columns of two: a card this short has no room for one row
    // apiece. Each line is struck from the room rather than from the design's row and the
    // switch is centred in it, so the page keeps its measure at any card height.
    const double days = card::kSwitchRow * s;
    const double room = std::max(0.0, page.bottom() - top - days - card::kSwitchGap * s);
    const double pitch = room / 2.0;
    const double colW = (page.width - card::kHeaderGap * s) / 2.0;
    const double pill = std::min(card::kSwitchWidth * s, colW * 0.36);
    for (size_t i = 0; i < std::size(rows); ++i) {
        const ui::RectF cell {page.x + double(i % 2) * (colW + card::kHeaderGap * s),
                              top + double(i / 2) * pitch, colW, pitch};
        // One word per switch, on the pill's own line: the card is short, and a second
        // line of explanation under each name is what turns a panel into a paragraph.
        put(rows[i].name, {cell.x, cell.y, std::max(40.0, cell.width - pill
                                                    - card::kPillIconGap * s * 2),
                           cell.height},
            card::kSwitchNameSize * s, 500, lit.withAlpha((rows[i].on ? 0.95 : 0.5) * came));
        buildSwitch(rows[i].which, rows[i].on, cell, s, came);
    }

    // How long the shelf keeps what it holds, which is the one setting with a number in
    // it. It rides the card's floor, and it dims with the shelf it belongs to.
    const double y = page.bottom() - days;
    const double alive = m_prefs.shelf ? 1.0 : 0.35;
    const double button = std::min(days * 0.78, card::kSwitchHeight * s * 1.2);
    const double sign = button * 0.42;
    const double step = card::kStepperGap * s;
    // The two buttons first, then the number clear of the left one: struck from the
    // card's right edge inwards, so the pair lands on the same line as the pills above.
    const ui::RectF less {page.right() - 2 * button - step, y + (days - button) / 2, button, button};
    const ui::RectF more {page.right() - button, y + (days - button) / 2, button, button};
    const std::string held = std::to_string(m_prefs.shelfDays)
            + (m_prefs.shelfDays == 1 ? " day" : " days");
    put("Keep dropped files for", {page.x, y, colW * 1.3, days}, card::kSwitchNameSize * s, 500,
        lit.withAlpha(0.7 * alive * came));
    ui::Label *word = put(held, {less.x - step - card::kSwitchNameSize * s * 6.0, y,
                                 card::kSwitchNameSize * s * 6.0, days},
                          card::kSwitchNameSize * s, 700, lit.withAlpha(0.95 * alive * came), true,
                          true);
    const double wide = std::max(word->sizeHint().width, card::kSwitchNameSize * s * 4.0);
    word->setGeometry({less.x - step - wide, y, wide, days});
    const ui::RectF pair[2] = {less, more};
    for (int i = 0; i < 2; ++i) {
        const ui::RectF &box = pair[i];
        panel(box, box.height / 2, lit.withAlpha((m_prefs.shelf ? 0.14 : 0.05) * came));
        mark(i == 0 ? Glyph::Minus : Glyph::Plus, centred(box, sign),
             lit.withAlpha(0.85 * alive * came), 1.9);
        if (m_prefs.shelf)
            pressable(padded(box, 4, 4), Pressed::Days, i == 0 ? -1 : 1);
    }
}

void IslandView::buildFocus()
{
    const ui::RectF page = grownBox(pageBox());
    const double s = scale();
    const double came = eased(m_content);
    const ui::Color lit = ink::text(came);

    // Three parts on one line: the ring at the card's left, the two steppers in the
    // middle of it, the switch at its right edge.
    const double axis = page.y + page.height * 0.5;

    const double side = std::min(card::kRing * s, page.height * 0.86);
    const ui::RectF dial {page.x, axis - side / 2, side, side};
    const double thick = std::max(3.0, card::kRingStroke * s);
    const double whole = m_minutes * 60.0;
    const double held = whole > 0 ? std::clamp(m_left / whole, 0.0, 1.0) : 0.0;
    ring(dial, 90.0, 360.0, thick, lit.withAlpha(0.13 * came));
    ring(dial, 90.0, -360.0 * held, thick, lit.withAlpha(0.96 * came));
    put(clockOf(m_left), {dial.x, dial.y + side * 0.29, side, side * 0.28},
        card::kRingTimeSize * s, 700, lit.withAlpha(0.98 * came), true, true);
    put(m_running || m_left >= double(m_minutes) * 60.0 ? "Focus" : "Paused",
        {dial.x, dial.y + side * 0.60, side, side * 0.2},
        card::kRingLabelSize * s, 500, lit.withAlpha(0.45 * came), true);

    const double wide = std::min(card::kStepperWidth * s, page.width * 0.3);
    const double tall = std::min(card::kStepperHeight * s, page.height * 0.22);
    const double step = card::kStepperGap * s;
    const double x = page.x + page.width * 0.33;
    buildStepper("Work", m_minutes, {x, axis - tall - step / 2, wide, tall}, s, came, 0);
    buildStepper("Break", m_break, {x, axis + step / 2, wide, tall}, s, came, 1);

    const double goW = std::min(card::kStartWidth * s, page.width * 0.22);
    const double goH = std::min(card::kStartHeight * s, page.height * 0.3);
    const ui::RectF go {page.right() - goW, axis - goH / 2, goW, goH};
    panel(go, goH / 2, m_running ? ink::text(0.95 * came) : lit.withAlpha(0.16 * came));
    const double sign = goH * 0.34;
    const ui::Color inside = m_running ? ui::Color {0, 0, 0, 255}.withAlpha(came)
                                       : lit.withAlpha(0.95 * came);
    mark(m_running ? Glyph::Pause : Glyph::Play,
         {go.x + goH * 0.34 - sign / 2, go.y + (goH - sign) / 2, sign, sign}, inside, 1.6);
    put(m_running ? "Pause" : "Start", {go.x + goH * 0.66, go.y, go.width - goH * 0.8, go.height},
        card::kStartTextSize * s, 600, inside, true);
    pressable(go, Pressed::Start);
}

void IslandView::buildStepper(const std::string &name, int value, const ui::RectF &box, double s,
                              double came, int which)
{
    const ui::Color lit = ink::text(came);
    panel(box, box.height / 2, lit.withAlpha(0.09 * came));
    const double sign = box.height * 0.36;
    const double pad = box.height * 0.32;
    const double pitch = sign * 1.85;
    put(name, {box.x + pad, box.y, box.width * 0.42, box.height}, card::kStepperNameSize * s, 500,
        lit.withAlpha(0.5 * came));
    const ui::RectF plus {box.right() - pad - sign, box.y + (box.height - sign) / 2, sign, sign};
    const ui::RectF minus {plus.x - pitch - sign, plus.y, sign, sign};
    const std::string whole = std::to_string(value);
    ui::Label *how = put(whole, {minus.x - 24 - pad, box.y, 24, box.height},
                         card::kStepperValueSize * s, 700, lit.withAlpha(0.96 * came), true, true);
    const double wide = how->sizeHint().width;
    how->setGeometry({minus.x - pad - wide, box.y, wide, box.height});
    mark(Glyph::Minus, minus, lit.withAlpha(0.85 * came), 1.8);
    mark(Glyph::Plus, plus, lit.withAlpha(0.85 * came), 1.8);
    pressable(padded(minus, 6, 6), Pressed::Stepper, which * 2);
    pressable(padded(plus, 6, 6), Pressed::Stepper, which * 2 + 1);
}

void IslandView::buildReminders()
{
    const ui::RectF page = grownBox(pageBox());
    const double s = scale();
    const double came = eased(m_content);
    const ui::Color lit = ink::text(came);

    // The design's orange, and the count of what is in the list, which is honest:
    // there is nowhere to keep one yet.
    const double top = buildHeader(Glyph::Plus, "Reminders", ink::kOrange.withAlpha(came), "0",
                                   {}, page, s, came);

    // The store is not there yet, so the page holds the one row the design shows
    // for adding, and nothing that would be a lie.
    const double row = std::min(card::kRowHeight * s, std::max(24.0, page.bottom() - top));
    const double check = card::kCheck * s;
    const ui::RectF add {page.x, top, page.width, row};
    ring(centred({add.x, add.y, check, row}, check), 0.0, 360.0, std::max(1.4, check * 0.075),
         lit.withAlpha(0.3 * came));
    put("New reminder", {add.x + check + card::kCoverTextGap * s, add.y,
                         add.width - check * 2, row}, card::kRowBodySize * s, 400,
        lit.withAlpha(0.26 * came));
    buildRows({}, {}, {page.x, add.bottom(), page.width,
                       std::max(0.0, page.bottom() - add.bottom())}, s, came, true);
}

void IslandView::buildShelf()
{
    const ui::RectF page = grownBox(pageBox());
    const double s = scale();
    const double came = eased(m_content);
    const ui::Color lit = ink::text(came);


    // The two places things come from, then the row of tools, then what is in
    // there. The segments switch what the page says, which is all it has to say
    // until something is dropped onto the island.
    const double segH = std::min(card::kSegmentHeight * s, page.height * 0.3);
    const double segY = page.y;
    const char *names[2] = {"Clipboard", "Files"};
    ui::Label *words[2];
    double widths[2];
    double at = page.x;
    for (int i = 0; i < 2; ++i) {
        words[i] = put(names[i], {at, segY, 4, segH}, card::kArtistSize * s, 600,
                       lit.withAlpha(i == m_shelfSegment ? 0.95 * came : 0.45 * came), true);
        widths[i] = words[i]->sizeHint().width + card::kPillPad * s * 2;
        at += widths[i];
    }
    const ui::RectF group {page.x, segY, at - page.x, segH};
    panel(group, segH / 2, lit.withAlpha(card::kRowFill * came));
    double where = page.x;
    for (int i = 0; i < 2; ++i) {
        const ui::RectF seg {where, segY, widths[i], segH};
        if (i == m_shelfSegment)
            panel(seg, segH / 2, lit.withAlpha(0.17 * came));
        words[i]->setGeometry({seg.x, seg.y, seg.width, seg.height});
        pressable(padded(seg, 2, 4), Pressed::Segment, i);
        where = seg.right();
    }

    const double tools = std::min(card::kToolButton * s, segH * 1.1);
    const double sign = card::kIconSize * s * 0.86;
    const double barW = tools * 4.2;
    const ui::RectF bar {page.right() - barW - segH * 2.3, segY, barW, segH};
    panel(bar, segH / 2, lit.withAlpha(card::kRowFill * came));
    const Glyph kit[4] = {Glyph::Sort, Glyph::Link, Glyph::Picture, Glyph::Document};
    for (int i = 0; i < 4; ++i)
        mark(kit[i], centred({bar.x + i * (bar.width / 4), segY, bar.width / 4, segH}, sign),
             lit.withAlpha(0.5 * came), 1.6);
    for (int i = 0; i < 2; ++i) {
        const ui::RectF round {page.right() - segH * (1 + i * 1.15), segY, segH, segH};
        panel(round, segH / 2, lit.withAlpha(card::kRowFill * came));
        mark(i == 0 ? Glyph::Search : Glyph::Trash, centred(round, sign),
             lit.withAlpha((i == 0 ? 0.6 : 0.45) * came), 1.6);
    }

    const ui::RectF shelf {page.x, segY + segH + card::kEventGap * s, page.width,
                           std::max(0.0, page.bottom() - (segY + segH + card::kEventGap * s))};
    if (shelf.height > 24) {
        const char *empty[2] = {"Nothing copied yet", "Nothing dropped here yet"};
        buildRows({}, empty[m_shelfSegment], shelf, s, came, false);
    }
}

void IslandView::buildCalendar()
{
    const ui::RectF page = grownBox(pageBox());
    const double s = scale();
    const double came = eased(m_content);
    const ui::Color lit = ink::text(came);
    const Today now = todayNow();
    int year = now.year;
    int month = now.month;
    shiftMonth(year, month, m_monthShift);
    const bool home = m_monthShift == 0;

    // The calendar's month is its own heading, so the page starts with it rather
    // than with the row the other pages open on.
    const double split = page.width * 0.52;
    const ui::RectF grid {page.x, page.y, split, page.height};
    const ui::RectF day {page.x + split + card::kCoverTextGap * s, page.y,
                         std::max(0.0, page.right() - page.x - split - card::kCoverTextGap * s),
                         page.height};

    // The month's own name, the year beside it, and the two arrows that move it.
    const double head = std::min(card::kWeekday * s * 1.2, grid.height * 0.2);
    std::string called(kMonths[month]);
    for (char &one : called)
        one = char(std::toupper(unsigned(one)));
    ui::Label *month_label = put(called, {grid.x, grid.y, head * 7, head}, head * 0.42, 700,
                                ink::kRed.withAlpha(0.95 * came));
    const double monthWide = month_label->sizeHint().width;
    month_label->setGeometry({grid.x, grid.y, monthWide, head});
    ui::Label *year_label = put(std::to_string(year), {grid.x, grid.y, head * 4, head}, head * 0.42,
                               500, lit.withAlpha(0.35 * came));
    const double yearWide = year_label->sizeHint().width;
    year_label->setGeometry({grid.x + monthWide + head * 0.35, grid.y, yearWide, head});
    const double arrow = head * 0.5;
    const ui::RectF back {grid.x + monthWide + yearWide + head * 1.3, grid.y + (head - arrow) / 2,
                          arrow, arrow};
    const ui::RectF fwd {back.right() + head * 0.12, back.y, arrow, arrow};
    mark(Glyph::ChevronLeft, back, lit.withAlpha(0.55 * came), 1.8);
    mark(Glyph::ChevronRight, fwd, lit.withAlpha(0.55 * came), 1.8);
    pressable(padded(back, 4, 4), Pressed::Month, -1);
    pressable(padded(fwd, 4, 4), Pressed::Month, 1);

    // Weekdays, then the days themselves on a grid of seven columns.
    const double rowH = std::min(card::kDayRow * s, (grid.height - head) / 6.2);
    const double top = grid.y + head + rowH * 0.35;
    const double pitch = grid.width / 7.0;
    const char *letters = "SMTWTFS";
    for (int i = 0; i < 7; ++i) {
        const std::string one(1, letters[i]);
        put(one, {grid.x + i * pitch, top - rowH * 0.7, pitch, rowH * 0.6}, rowH * 0.42, 600,
            lit.withAlpha(0.46 * came), true);
    }
    const MonthGrid months = gridOf(year, month);
    const double numbers = top + rowH * 0.2;
    const int shown = home ? now.day : -1;
    for (int i = 0; i < months.days; ++i) {
        const int stamp = i + 1;
        const int slot = months.lead + i;
        const ui::RectF cell {grid.x + (slot % 7) * pitch, numbers + (slot / 7) * rowH, pitch, rowH};
        const bool today = stamp == shown && home;
        const std::string text = std::to_string(stamp);
        put(text, cell, rowH * 0.46, today ? 700 : 500,
            today ? ink::text(came) : lit.withAlpha(0.62 * came), true, true);
        if (today) {
            const double dot = rowH * 0.78;
            panel(centred(cell, dot), dot / 2, ink::kRed.withAlpha(0.92 * came));
        }
    }

    // The day's own list, which nothing fills yet.
    const double line = std::min(card::kEventRow * s, day.height * 0.2);
    const std::string heading = home ? std::string("Today, ") + std::to_string(now.day) + " "
                                            + kMonths[month]
                                     : std::string(kMonths[month]) + " " + std::to_string(year);
    put(heading, {day.x, day.y + line * 0.1, day.width, line}, card::kTitleSize * s, 700,
        lit.withAlpha(0.95 * came));
    const ui::RectF field {day.x, day.y + line * 1.5, day.width, line * 1.15};
    panel(field, field.height / 2, lit.withAlpha(card::kRowFill * came),
          lit.withAlpha(0.1 * came), 1.0);
    const double plus = field.height * 0.5;
    mark(Glyph::Plus, {field.x + field.height * 0.35 - plus / 2, field.y + (field.height - plus) / 2,
                       plus, plus}, lit.withAlpha(0.4 * came), 1.8);
    put("Add event", {field.x + field.height * 0.9, field.y, field.width - field.height,
                      field.height}, card::kArtistSize * s, 500, lit.withAlpha(0.32 * came));
    put("Nothing planned", {day.x, field.bottom() + line * 0.9, day.width, line},
        card::kArtistSize * s, 400, lit.withAlpha(0.3 * came), true);
}

void IslandView::buildSystem()
{
    const ui::RectF page = grownBox(pageBox());
    const double s = scale();
    const double came = eased(m_content);
    const ui::Color lit = ink::text(came);

    const double top = buildHeader(std::nullopt, "System", lit.withAlpha(0.75 * came), {}, {}, page,
                                   s, came);
    const double room = std::max(0.0, page.bottom() - top);

    // The gauge is the load, which is the one number worth a shape: it is read at a
    // glance rather than looked at.
    const double side = std::min(card::kGauge * s, room * 0.92);
    const ui::RectF dial {page.x, top + (room - side) / 2, side, side};
    const double thick = std::max(3.0, card::kRingStroke * s);
    const double sweep = -250.0 * std::clamp(m_telemetry.cpu, 0.0, 1.0);
    ring({dial.x, dial.y + side * 0.12, side, side}, 205.0, -250.0, thick, lit.withAlpha(0.14 * came));
    ring({dial.x, dial.y + side * 0.12, side, side}, 205.0, sweep, thick,
         lit.withAlpha(0.95 * came));
    put(std::to_string(int(std::lround(m_telemetry.cpu * 100.0))) + "%",
        {dial.x, dial.y + side * 0.42, side, side * 0.26}, side * 0.22, 700,
        lit.withAlpha(0.98 * came), true, true);
    put("CPU", {dial.x, dial.y + side * 0.68, side, side * 0.16}, side * 0.1, 500,
        lit.withAlpha(0.45 * came), true);

    // What the machine says about itself, in three lines down its right hand side: the
    // memory held, the charge left, and the traffic crossing the interface in use. The
    // lines are struck from the room rather than from the design's row, and spread by
    // what the room has left over, so they cannot reach past the card's floor.
    const double wide = std::min(page.width * 0.4, card::kStepperWidth * s * 1.2);
    const double x = page.right() - wide;
    const bool holds = m_telemetry.battery >= 0;
    const double pitch = room / (holds ? 3.0 : 2.0);
    buildMeter("Memory", m_telemetry.memory,
               memReading(m_telemetry.memoryUsed, m_telemetry.memoryTotal), {x, top, wide, pitch}, s,
               came);
    double at = top + pitch;
    if (holds) {
        buildMeter(m_telemetry.charging ? "Charging" : "Battery",
                   std::clamp(double(m_telemetry.battery) / 100.0, 0.0, 1.0),
                   std::to_string(m_telemetry.battery) + "%", {x, at, wide, pitch}, s, came);
        at += pitch;
    }

    // The network is not a share of anything, so it has no rail: its name, and what is
    // crossing it each way. Both arrows are drawn rather than typed, because the face the
    // card is set to has no business being asked for a glyph it may not carry.
    const double line = pitch;
    const std::string net = m_telemetry.network.empty() ? "No network" : m_telemetry.network;
    const double name = card::kArtistSize * s * 1.5;
    put(net, {x, at, wide, name}, card::kArtistSize * s, 600, lit.withAlpha(0.7 * came));
    const double sign = std::max(9.0, card::kSpeedSign * s);
    const double rail = name + card::kEventGap * s * 0.6;
    const double size = card::kSpeedSize * s;
    const ui::Color dim = lit.withAlpha(0.5 * came);
    const std::string down = m_telemetry.network.empty() ? "--" : rateOf(m_telemetry.netDown);
    const std::string up = m_telemetry.network.empty() ? "--" : rateOf(m_telemetry.netUp);
    mark(Glyph::ArrowDown, {x, at + rail, sign, sign}, dim, 1.9);
    put(down, {x + sign + card::kPillIconGap * s, at + rail - (line - name) / 2, wide * 0.34, name},
        size, 600, dim, false, true);
    const double second = x + wide * 0.52;
    mark(Glyph::ArrowUp, {second, at + rail, sign, sign}, dim, 1.9);
    put(up, {second + sign + card::kPillIconGap * s, at + rail - (line - name) / 2, wide * 0.34, name},
        size, 600, dim, false, true);
}

void IslandView::buildMeter(const std::string &name, double value, const std::string &reading,
                            const ui::RectF &box, double s, double came)
{
    const ui::Color lit = ink::text(came);
    const double bar = std::max(4.0, card::kScrubberHeight * s * 1.2);
    // The words and their rail are one thing, struck from the font rather than from a
    // share of the row: in a row the room has made short, a name given less than its own
    // line climbs over the meter above it. What the row has left over is the gap between
    // them, capped, and the pair sits in the middle of what it was given.
    const double lead = card::kArtistSize * s * 1.5;
    const double gap = std::min(card::kEventGap * s,
                                std::max(0.0, box.height - lead - bar));
    const double top = box.y + std::max(0.0, (box.height - lead - bar - gap) / 2.0);
    put(name, {box.x, top, box.width * 0.55, lead}, card::kArtistSize * s, 600,
        lit.withAlpha(0.7 * came));
    // What the line reads, rather than a percent of it: a meter of memory is worth more
    // said in gigabytes, and the rail already carries the share.
    ui::Label *how = put(reading, {box.right() - box.width * 0.45, top, box.width * 0.45, lead},
                         card::kArtistSize * s, 600, lit.withAlpha(0.45 * came), true, true);
    const double wide = how->sizeHint().width;
    how->setGeometry({box.right() - wide, top, wide, lead});
    const ui::RectF rail {box.x, top + lead + gap, box.width, bar};
    panel(rail, bar / 2, lit.withAlpha(0.12 * came));
    panel({rail.x, rail.y, rail.width * std::clamp(value, 0.0, 1.0), bar}, bar / 2,
          lit.withAlpha(0.9 * came));
}

// Every page but the record's own opens the same way: the mark, the word, however
// many there are, and the one thing you can do about them at the right hand end.
double IslandView::buildHeader(std::optional<Glyph> trailing, const std::string &name,
                               ui::Color tint, const std::string &count, const std::string &action,
                               const ui::RectF &page, double s, double came)
{
    const ui::Color lit = ink::text(came);
    const double line = card::kHeaderSize * s * 1.8;
    const double y = page.y + card::kHeaderGap * s;
    // The strip's pill already says which page this is, so the word here is the
    // page's own title and nothing more; a page that leads with its controls, the
    // shelf does, passes no word at all.
    if (!name.empty())
        put(name, {page.x, y, page.width * 0.6, line}, card::kHeaderSize * s, 700, tint);

    // What the page can act on runs back from its edge: the pill, the count, the mark.
    double right = page.right();
    if (!action.empty()) {
        ui::Label *word = put(action, {right - line * 4, y, line * 4, line},
                              card::kHeaderSize * s, 600, lit.withAlpha(0.92 * came), true);
        const double wide = word->sizeHint().width + line * 1.15;
        const ui::RectF pill {right - wide, y, wide, line};
        panel(pill, pill.height / 2, lit.withAlpha(0.11 * came));
        word->setGeometry({pill.x, pill.y, pill.width, pill.height});
        pressable(pill, Pressed::Row, 0);
        right = pill.x - line * 0.8;
    }
    if (trailing) {
        const double sign = card::kHeaderSize * s * 1.1;
        const ui::RectF box {right - sign, y + (line - sign) / 2, sign, sign};
        mark(*trailing, box, lit.withAlpha(0.72 * came), 1.85);
        pressable(padded(box, 5, 5), Pressed::Row, 1);
        right = box.x - line * 0.55;
    }
    if (!count.empty()) {
        ui::Label *how = put(count, {right - line * 2, y, line * 2, line},
                             card::kHeaderSize * s, 700, tint, true, true);
        const double wide = how->sizeHint().width;
        how->setGeometry({right - wide, y, wide, line});
        right -= wide + line * 0.7;
    }
    return y + line + card::kEventGap * s * 0.7;
}

// One line of the Controls page: the mark of what it sets, its word, the rail, and the
// number it stands at. The rail is registered rather than pressed, because dragging one
// is a move and not a click.
void IslandView::buildRail(const std::string &name, const ui::RectF &box, Glyph glyph,
                           double value, int which, double s, double came)
{
    const ui::Color lit = ink::text(came);
    // The row's own measure, not the page's: a rail struck as a share of a tall row is a
    // bar rather than a line, and three of them stacked read as a mixer.
    const double sign = std::min(box.height, card::kLevelSign * s);
    mark(glyph, centred({box.x, box.y, sign, box.height}, sign), lit.withAlpha(0.7 * came), 1.7);

    const double word = std::min(card::kLevelNameWidth * s, box.width * 0.26);
    put(name, {box.x + sign + card::kPillIconGap * s, box.y, word, box.height},
        card::kLevelNameSize * s, 500, lit.withAlpha(0.8 * came));
    const double number = card::kLevelValueWidth * s;
    const double held = std::clamp(value, 0.0, 1.0);
    put(std::to_string(int(std::lround(held * 100.0))) + "%",
        {box.right() - number, box.y, number, box.height}, card::kLevelValueSize * s, 600,
        lit.withAlpha(0.45 * came), true, true);

    const double x = box.x + sign + card::kPillIconGap * s + word + card::kHeaderGap * s;
    const double wide = std::max(24.0, box.right() - number - card::kHeaderGap * s - x);
    const double thick = std::max(2.5, card::kLevelTrack * s);
    const ui::RectF track {x, box.y + (box.height - thick) / 2, wide, thick};
    panel(track, track.height / 2, lit.withAlpha(0.15 * came));
    panel({track.x, track.y, track.width * held, track.height}, track.height / 2,
          lit.withAlpha(0.85 * came));
    const double knob = std::max(thick * 2.2, card::kLevelKnob * s);
    panel({track.x + track.width * held - knob / 2, track.y + (track.height - knob) / 2, knob, knob},
          knob / 2, lit.withAlpha(came));
    // The place the pointer holds is taller than the line drawn: the rail is the
    // thinnest thing on the card and the finger is the widest.
    m_rails.push_back({padded({x, box.y, wide, box.height}, 2, 6), which});
}

// One switch of the island's own page: its word, and the pill that says which way it
// is. The whole row is the thing that answers to a tap, which is what the settings
// window does too — a switch this small is not a target on a screen you touch.
void IslandView::buildSwitch(Pref which, bool on, const ui::RectF &box, double s, double came)
{
    const ui::Color lit = ink::text(came);
    const double wide = std::min(card::kSwitchWidth * s, box.width * 0.4);
    const double tall = std::min({card::kSwitchHeight * s, box.height * 0.8, wide * 0.62});
    const ui::RectF pill {box.right() - wide, box.y + (box.height - tall) / 2, wide, tall};
    panel(pill, pill.height / 2, lit.withAlpha((on ? 0.42 : 0.14) * came));
    const double knob = tall - std::max(2.0, tall * 0.16);
    const ui::RectF head {on ? pill.right() - knob - knob * 0.16 : pill.x + knob * 0.16,
                          pill.y + (pill.height - knob) / 2, knob, knob};
    panel(head, head.height / 2, lit.withAlpha(0.98 * came));
    // The whole cell answers to the pointer, not just the pill: the word and its switch
    // are one thing, and a tap that misses by a few pixels should still move it.
    pressable(box, Pressed::Toggle, int(which));
}

// The design's list: one row per thing, a rule between them, and the dim line the
// page keeps for whatever comes next. Checks are the reminder's circles.
void IslandView::buildRows(const std::vector<std::string> &rows, const std::string &placeholder,
                           const ui::RectF &page, double s, double came, bool checks)
{
    const ui::Color lit = ink::text(came);
    if (rows.empty()) {
        if (!placeholder.empty())
            put(placeholder, {page.x, page.y, page.width, page.height}, card::kRowBodySize * s, 500,
                lit.withAlpha(0.3 * came), true);
        return;
    }
    const double row = std::min(card::kRowHeight * s, page.height / double(rows.size() + 1));
    const double sign = card::kRowIcon * s;
    const double textX = page.x + sign + card::kCoverTextGap * s;
    for (size_t i = 0; i < rows.size(); ++i) {
        const ui::RectF line {page.x, page.y + double(i) * row, page.width, row};
        if (checks) {
            // An unchecked reminder is an empty ring, which is what the design
            // draws; the tick only appears on the one you have done.
            const ui::RectF box = centred({line.x, line.y, sign, row}, sign);
            ring(box, 0.0, 360.0, std::max(1.4, sign * 0.075), lit.withAlpha(0.34 * came));
        } else {
            panel({line.x, line.y + (row - sign) / 2, sign, sign}, card::kRowRadius * s,
                  lit.withAlpha(0.12 * came));
            mark(Glyph::Document, centred({line.x, line.y, sign, row}, sign * 0.62),
                 lit.withAlpha(0.8 * came), 1.6);
        }
        put(rows[i], {textX, line.y, line.width - sign - card::kCoverTextGap * s, line.height},
            card::kRowBodySize * s, 500, lit.withAlpha(0.92 * came));
        rule({textX, line.bottom()}, {line.right(), line.bottom()},
             lit.withAlpha(card::kRuleAlpha * came), 1.0);
        pressable(line, Pressed::Row, int(i));
    }
    if (!placeholder.empty())
        put(placeholder, {textX, page.y + row * rows.size(), page.width - textX + page.x, row},
            card::kRowBodySize * s, 400, lit.withAlpha(0.26 * came));
}

void IslandView::loadCover()
{
    if (m_coverLoadedFor && *m_coverLoadedFor == m_media.artUri)
        return;
    m_coverLoadedFor = m_media.artUri;
    m_cover = {};
    m_wave = waveOf({}, m_media.title + m_media.artist);
    const std::string path = localCoverPath(m_media.artUri);
    if (path.empty())
        return;
    // Twice the box it is drawn into, so the corners stay smooth at the display's
    // scale. This is the only moment the whole picture is in memory.
    const ui::Image came = ui::Image::fromFile(path);
    if (came.isNull())
        return;
    m_cover = roundedCover(came, int(card::kCover * 2.4), card::kCoverRadius * 2.4);
    m_wave = waveOf(came, m_media.title + m_media.artist);
}

double IslandView::playhead() const
{
    if (m_media.lengthUs <= 0)
        return 0.0;
    // The player reports where it was; the island knows how long ago that was, so
    // the rail's edge moves between reports instead of in whole-second steps.
    const double at = double(m_media.positionUs) / 1000000.0
            + (m_media.playing && m_rail != 0 ? m_since : 0.0);
    return std::clamp(at * 1000000.0 / double(m_media.lengthUs), 0.0, 1.0);
}

double IslandView::waveAt(int index) const
{
    if (m_wave.empty() || index < 0 || size_t(index) >= m_wave.size())
        return 0.2;
    return m_wave[size_t(index)];
}

double IslandView::barAt(int index, int count) const
{
    if (index < 0 || count <= 0)
        return motion::kVisualizerIdle;
    if (m_wave.empty()) {
        // No track to read a wave off: the four bars hold the shape the design
        // draws for them, tallest at the right, rather than falling to dots.
        static const double idle[4] = {0.42, 0.82, 0.6, 1.0};
        return idle[index % 4];
    }

    // The bars are the part of the track the playhead is passing through, so the
    // animation belongs to the record rather than to a clock of its own. They are
    // measured against the loudest of the group, because a cluster scaled to the
    // whole record flattens to nothing in a quiet bar.
    const int n = int(m_wave.size());
    const int at = int(playhead() * double(n - 1));
    const int step = n / count + 1;
    const int bars = std::min(count, 8);
    if (index >= bars)
        return 0.22;
    double here[8];
    double loud = 0.0;
    for (int i = 0; i < bars; ++i) {
        here[i] = waveAt((((at + i * step) % n) + n) % n);
        loud = std::max(loud, here[i]);
    }
    const double gain = loud > 0.05 ? 1.0 / loud : 1.0;
    const double wobble = m_media.playing ? 0.88 + 0.12 * std::sin(m_beats * 5.2 + index * 1.7)
                                          : 0.62;
    return std::clamp(here[index] * gain * wobble, 0.22, 1.0);
}

void IslandView::tickFocus(double seconds)
{
    m_left -= seconds;
    if (m_left > 0)
        return;
    // The timer runs out and stops rather than starting a break on its own, which
    // is what the card's only control says it does.
    m_running = false;
    m_left = m_minutes * 60.0;
}

void IslandView::pointerEnter()
{
    if (onEntered)
        onEntered();
}

void IslandView::pointerLeave()
{
    if (onLeft)
        onLeft();
}

// The value a rail is being pointed at, and the ink that shows it. What the rail
// drives is told when the finger lifts, so a drag across the card is one request
// rather than one per frame.
double IslandView::railAt(double x) const
{
    const Rail &one = m_rails[size_t(m_rail)];
    return std::clamp((x - one.box.x) / std::max(1.0, one.box.width), 0.0, 1.0);
}

void IslandView::showRail(double at)
{
    switch (m_rails[size_t(m_rail)].which) {
    case 1:
        m_telemetry.brightness = at;
        break;
    case 2:
        m_telemetry.volume = at;
        break;
    case 3:
        m_telemetry.keyboard = at;
        break;
    default:
        m_media.positionUs = std::int64_t(double(m_media.lengthUs) * at);
        m_since = 0.0;
        break;
    }
    build();
    requestPaint();
}

void IslandView::pointerPress(const ui::PointerEvent &event)
{
    m_press = Pressed::Nothing;
    m_pressIndex = -1;
    m_rail = -1;
    for (size_t i = 0; i < m_rails.size(); ++i) {
        if (!inside(m_rails[i].box, event.position))
            continue;
        m_rail = int(i);
        showRail(railAt(event.position.x));
        return;
    }
    for (const Press &one : m_presses) {
        if (!inside(one.box, event.position))
            continue;
        m_press = one.what;
        m_pressIndex = one.index;
        break;
    }
}

void IslandView::pointerMove(const ui::PointerEvent &event)
{
    if (m_rail < 0)
        return;
    showRail(railAt(event.position.x));
}

void IslandView::pointerRelease(const ui::PointerEvent &event)
{
    if (event.button != ui::MouseButton::Left)
        return;
    const Pressed came = m_press;
    const int index = m_pressIndex;
    m_press = Pressed::Nothing;
    m_pressIndex = -1;

    if (m_rail >= 0) {
        const int which = m_rails[size_t(m_rail)].which;
        m_rail = -1;
        if (which == 1 && onBrightness)
            onBrightness(std::clamp(m_telemetry.brightness, 0.0, 1.0));
        else if (which == 2 && onVolume)
            onVolume(std::clamp(m_telemetry.volume, 0.0, 1.0));
        else if (which == 3 && onKeyboard)
            onKeyboard(std::clamp(m_telemetry.keyboard, 0.0, 1.0));
        else if (which == 0 && onSeek && m_media.lengthUs > 0)
            onSeek(double(m_media.positionUs) / double(m_media.lengthUs));
        return;
    }
    switch (came) {
    case Pressed::Tab:
        if (index >= 0 && size_t(index) < m_shown.size())
            showPage(m_shown[size_t(index)]);
        return;
    case Pressed::Cluster:
        // The gear is the island's own affairs. It opens that page from wherever the card
        // was, and pressing it again on the page goes back there rather than to the
        // record, which is what the cross in its corner does too.
        if (m_tab == Tab::Settings)
            showPage(m_return);
        else
            openSettings();
        return;
    case Pressed::Play:
        if (onPlayPause)
            onPlayPause();
        return;
    case Pressed::Back:
        if (onSkip)
            onSkip(false);
        return;
    case Pressed::Forward:
        if (onSkip)
            onSkip(true);
        return;
    case Pressed::Toggle:
        // The card only says which way it was moved: the window writes the file and the
        // answer comes back as a page drawn from what it holds, so a refusal leaves the
        // switch where it was.
        if (index >= 0 && size_t(index) <= size_t(Pref::Peek) && onPref)
            onPref(Pref(index), !holds(Pref(index)));
        return;
    case Pressed::Days:
        if (onShelfDays)
            onShelfDays(m_prefs.shelfDays + index);
        return;
    case Pressed::Stepper: {
        int &at = index / 2 == 0 ? m_minutes : m_break;
        at += index % 2 == 0 ? -5 : 5;
        at = std::clamp(at, 5, index / 2 == 0 ? 90 : 30);
        if (index / 2 == 0 && !m_running)
            m_left = double(m_minutes) * 60.0;
        build();
        return;
    }
    case Pressed::Start:
        m_running = !m_running;
        if (!m_running)
            m_left = double(m_minutes) * 60.0;
        build();
        return;
    case Pressed::Month:
        m_monthShift += index;
        build();
        return;
    case Pressed::Segment:
        m_shelfSegment = index;
        build();
        return;
    case Pressed::Row:
        // On the island's own page, the cross in the corner is the row the header pressed,
        // and the pill before it asks whether a newer island has been published.
        if (m_tab == Tab::Settings && index == 1) {
            showPage(m_return);
            return;
        }
        if (m_tab == Tab::Settings && index == 0) {
            if (onCheckUpdates)
                onCheckUpdates();
            return;
        }
        break;
    case Pressed::Scrub:
    case Pressed::Nothing:
        break;
    }
    // Anywhere else on the island, a tap is the card's open and close.
    if (onTapped)
        onTapped();
}

void IslandView::paint(ui::Painter &painter)
{
    const ui::Path outline = islandOutline(m_shape);
    if (outline.isEmpty())
        return;
    const ui::RectF card {0, 0, m_shape.size.width, m_shape.size.height};
    const double came = eased(m_content);
    const bool open = showsCard();

    // The housing is the screen's own black and it is opaque: nothing of the desktop
    // reads through it, and the record's colour is not washed over it either. What the
    // card is made of is black and the ink on top of it.
    painter.fillPath(outline, material::kBlackFill);

    // The edge light, which only the card wears: a lit hairline along the two sides,
    // the floor and the two shoulders where the housing curves out to meet the screen.
    // The line along the top is left out because that line is the display's own edge
    // rather than one the housing has, so the rim is drawn as the open path that stops
    // at either end of it. Twice the width asked for, because the window is clipped to
    // the outline and only the inner half of the stroke is ever on screen.
    const ui::Path rim = islandRim(m_shape);
    if (open && came > 0.01 && !rim.isEmpty())
        painter.strokePath(rim, ink::text(material::kEdgeLineAlpha * came),
                           2.0 * material::kEdgeLineWidth, ui::LineCap::Round, ui::LineJoin::Round);

    // The housing's own edge, which the band wears too: half a pixel of white at eight
    // percent inside the silhouette, enough to hold the shape off the bar.
    if (!rim.isEmpty())
        painter.strokePath(rim, ink::text(material::kInnerBorderAlpha), 2.0 * material::kInnerBorder,
                           ui::LineCap::Round, ui::LineJoin::Round);

    // The card's ink, in the order it sits: the boxes, then what is drawn in them,
    // then the pictures, then the lines over all of it.
    for (const Panel &one : m_panels) {
        if (one.fill.a > 0)
            painter.fillRoundedRect(one.box, one.radius, one.fill, ui::Corners::Continuous);
        if (one.edge.a > 0 && one.edgeWidth > 0)
            painter.strokeRoundedRect(one.box, one.radius, one.edge, int(std::lround(one.edgeWidth)),
                                      ui::Corners::Continuous);
    }
    for (const Shot &one : m_shots)
        painter.drawImage(one.image, one.box);
    for (const Ring &one : m_rings) {
        ui::Path arc;
        arc.arcTo(one.box, one.start, one.sweep);
        painter.strokePath(arc, one.ink, one.width, ui::LineCap::Round, ui::LineJoin::Round);
    }
    for (const Rule &one : m_rules)
        painter.drawLine(one.from, one.to, one.ink, std::max(1.0, one.width));
    for (const Mark &one : m_marks)
        drawGlyph(painter, one.glyph, one.box, one.ink, one.weight);
    (void) card;
}

} // namespace cutefish::isle
