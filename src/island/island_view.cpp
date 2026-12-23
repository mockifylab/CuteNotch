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
#include "core/simple_json.h"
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
// edge. The island's settings are not among them: the gear at the strip's end opens the
// application instead. Its summary is, at the far end of the row, because a page that
// says what the island has up and running has to be reachable from the island itself.
constexpr TabSpec kTabs[] = {
        {Tab::Music, Glyph::MusicNote, "Music"},
        {Tab::Focus, Glyph::Stopwatch, "Focus"},
        {Tab::Notifications, Glyph::Bell, "Notifications"},
        {Tab::Shelf, Glyph::TrayDown, "Shelf"},
        {Tab::Calendar, Glyph::Calendar, "Calendar"},
        {Tab::Controls, Glyph::Sliders, "Controls"},
        {Tab::System, Glyph::Gauge, "System"},
        {Tab::Overview, Glyph::Island, "Overview"},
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

// A number with as many decimals as it needs and no more: the memory card says "9.8" and
// "16", because the held side moves and the total does not.
std::string fmtDouble(double value, int places)
{
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.*f", places, value);
    return buf;
}

// How long ago, in the size of the unit a person reads at a glance. The centre's file holds
// a wall-clock stamp, which says nothing on a card; this says the same thing in three
// characters most of the time.
std::string agoText(double seconds)
{
    if (seconds < 60.0)
        return "now";
    if (seconds < 3600.0)
        return std::to_string(int(seconds / 60.0)) + "m";
    if (seconds < 86400.0)
        return std::to_string(int(seconds / 3600.0)) + "h";
    if (seconds < 86400.0 * 7.0)
        return std::to_string(int(seconds / 86400.0)) + "d";
    return std::to_string(int(seconds / (86400.0 * 7.0))) + "w";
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
    // A card came up, or went back: the pair steps out of the way on the same clock the
    // housing moves on, so the two read as one decision rather than two.
    m_eyes.setYielded(!onBand());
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
    // The pair keeps its own beat, which is the only thing moving on a band at rest. What
    // they do is drawn, not built, except for the z a sleeping pair lets go of — that is
    // text, and text goes through the pool like everything else.
    m_eyes.setPlaying(m_media.valid && m_media.playing);
    const bool moved = m_eyes.advance(seconds);
    if (moved && !showsCard() && m_eyes.look().floating)
        build();
    // The pill travels on the ink's clock rather than the springs': a page picked on a card
    // that has already landed has nothing else moving, and the slide is the answer to the
    // pick. It is rebuilt rather than nudged, because the row it travels over is measured
    // again every frame.
    if (m_pill < 1.0) {
        m_pill = std::min(1.0, m_pill + seconds * 1000.0 / double(motion::kPillSlideMs));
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
            && came.keyboard == m_telemetry.keyboard && came.volume == m_telemetry.volume
            // The quick toggles read these, so a mute the card has been asked to make is a
            // page that has to be drawn again.
            && came.muted == m_telemetry.muted && came.nightLight == m_telemetry.nightLight
            && came.nightShift == m_telemetry.nightShift
            && came.quiet == m_telemetry.quiet && came.hasQuiet == m_telemetry.hasQuiet
            // The foot of the system page reads these, so a disk filling up is a page that has
            // to be drawn again.
            && came.diskUsed == m_telemetry.diskUsed && came.diskTotal == m_telemetry.diskTotal
            && came.thermal == m_telemetry.thermal;
    if (same)
        return;
    m_telemetry = came;
    // The history is the sparkline, so it is kept one reading per reading and holds about
    // what the machine reports every couple of seconds for half a minute.
    m_cpu.push_back(std::clamp(came.cpu, 0.0, 1.0));
    if (m_cpu.size() > 40)
        m_cpu.erase(m_cpu.begin());
    // A reading is only ink where a page shows it, and the network's speed moves every
    // second the machine is awake: a band asked to repaint for that is a card that never
    // stops drawing. Opening the card builds the page from what is held anyway.
    if (!showsCard())
        return;
    if (m_tab == Tab::System || m_tab == Tab::Controls)
        build();
    requestPaint();
}

// What the island is set to, as the shell and the file say it. Only the summary page
// reads it, so the rest of the card is left alone when a switch moves.
void IslandView::setFeatures(const Features &came)
{
    const bool same = came.version == m_features.version && came.concave == m_features.concave
            && came.placed == m_features.placed
            && came.bandHeight == m_features.bandHeight
            && came.cornerRadius == m_features.cornerRadius;
    if (same)
        return;
    m_features = came;
    if (showsCard() && m_tab == Tab::Overview)
        build();
    requestPaint();
}

// The centre's list, which the window reads and the page only shows. Nothing about it moves
// but the list itself, so the comparison is of what the page can draw: how many, and the
// newest one's words.
void IslandView::setNotices(const std::vector<Notice> &came)
{
    const bool same = came.size() == m_notices.size()
            && (came.empty()
                || (came.front().title == m_notices.front().title
                    && came.front().body == m_notices.front().body));
    if (same)
        return;
    m_notices = came;
    // Something arrived from outside, which is the machine being used by somebody even when the
    // pointer never came near the band: the pair wake for it rather than lying there through a
    // notification they were asked to show.
    m_eyes.noteActivity();
    if (showsCard() && m_tab == Tab::Notifications)
        build();
    requestPaint();
}

// The shelf's history. The rows carry their own age, which moves whether or not anything new
// was copied, so the list is compared on what a person reads rather than on the stamps.
void IslandView::setClips(const std::vector<Clip> &came)
{
    if (came.size() == m_clips.size()
            && (came.empty() || came.front().text == m_clips.front().text))
        return;
    m_clips = came;
    m_eyes.noteActivity(); // a copy is a hand on the machine
    // A picture the list no longer holds is not coming back, and the shelf only ever
    // shows a handful, so the decoded ones are cut to what is still there.
    std::erase_if(m_thumbs, [&](const auto &one) {
        return !std::any_of(came.begin(), came.end(),
                            [&](const Clip &clip) { return clip.path == one.first; });
    });
    if (showsCard() && m_tab == Tab::Shelf)
        build();
    requestPaint();
}

void IslandView::setShelfSegment(int which)
{
    const int wanted = which == 1 ? 1 : 0;
    if (m_shelfSegment == wanted)
        return;
    m_shelfSegment = wanted;
    if (showsCard() && m_tab == Tab::Shelf)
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

void IslandView::setNowPlaying(const NowPlaying &media)
{
    const bool same = media.valid == m_media.valid && media.playing == m_media.playing
            && media.title == m_media.title && media.artist == m_media.artist
            && media.album == m_media.album && media.artUri == m_media.artUri
            && media.lengthUs == m_media.lengthUs && media.positionUs == m_media.positionUs;
    if (same)
        return;
    const bool newTrack = media.title != m_media.title || media.artist != m_media.artist;
    const bool moved = media.playing != m_media.playing;
    m_media = media;
    if (newTrack || moved)
        m_eyes.noteActivity(); // a record started is a hand on the machine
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

bool IslandView::onBand() const
{
    // The band rather than either of the shapes the island takes besides it: the card
    // is taller, the tab a great deal shorter, and the pair belongs to neither.
    return !showsCard() && m_shape.size.height >= bar::kHeight - 0.5;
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
        // The band is the screen's notch and nothing else: no clock, no marks. The
        // welcome is the exception, because a welcome is the band with a word in it, and
        // a z is the band saying the machine has been left alone.
        if (!showsCard())
            buildBand();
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
    case Tab::Notifications:
        buildNotices();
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
    case Tab::Overview:
        buildOverview();
        break;
    }

    for (size_t i = m_taken; i < m_pool.size(); ++i)
        m_pool[i]->setVisible(false);
}

namespace {

// Ease out hard at the start and soft at the end, which is what a thing that arrives
// rather than drifts looks like. The pill uses it; the housing has its springs.
double outCubic(double t)
{
    const double x = 1.0 - std::clamp(t, 0.0, 1.0);
    return 1.0 - x * x * x;
}

double held(double from, double to, double at)
{
    return from + (to - from) * at;
}

} // namespace

// The strip: the row of tiles the card's pages are picked from, and the machine's own
// cluster at its right hand end. Both are struck at the card's measure rather than the
// page's, and the row gives up parts of itself rather than running off the card.
void IslandView::buildStrip()
{
    const ui::RectF here = grownBox(body());
    const double s = stripScale();
    const double came = eased(m_content);
    const ui::Color lit = ink::text(came);
    const double mid = here.y + card::kStripHeight * s * 0.5;
    const double pill = card::kPillHeight * s;
    const double icon = card::kIconSize * s;
    const double gap = card::kTabGap * s;
    const double tall = card::kTileRadius * s;
    const double left = here.x + card::kInset * s;
    const double edge = here.right() - card::kInset * s;

    // Every tab is a tile of its own, as the reference has them: the same horizontal
    // box with real rounded corners, the icon sitting in the middle of it, and the one
    // the page is on opening wider so it can carry its word too. Same corners on both,
    // so the row reads as one pill at two lengths rather than as circles next to a
    // stadium.
    struct Tile {
        const TabSpec *spec;
        double width;
        ui::Label *word;
    };
    std::vector<Tile> tiles;
    double row = 0;
    for (const TabSpec &one : kTabs) {
        // A page the island's own switches turned off has no tile. Not dimmed, not
        // there: a control that answers to nothing is the card lying about itself.
        if ((one.tab == Tab::Focus && !m_prefs.timers)
                || (one.tab == Tab::Shelf && !m_prefs.shelf))
            continue;
        const bool picked = one.tab == m_tab;
        double width = card::kTileWidth * s;
        ui::Label *word = nullptr;
        if (picked) {
            word = put(one.name, {left, mid - pill / 2.0, 4, pill}, card::kPillLabelSize * s, 600,
                       lit.withAlpha(0.98 * came));
            // Measured where it will be drawn, at the size it is drawn at: the tile
            // is as wide as the word it holds and nothing more.
            width = card::kPillPad * s * 2 + icon + card::kPillIconGap * s + word->sizeHint().width;
        }
        tiles.push_back({&one, width, word});
        row += width + gap;
    }
    if (!tiles.empty())
        row -= gap;

    // The machine's end of the row, measured before any of it is placed: the hour and the
    // day are words of their own width, so the only honest number is the one the face gives.
    ui::Label *hour = nullptr;
    if (!m_clock.empty()) {
        hour = put(m_clock, {0, 0, 4, pill}, card::kTimeSize * s, 600, lit.withAlpha(0.95 * came),
                   false, true);
    }
    ui::Label *day = nullptr;
    if (!m_day.empty()) {
        day = put(m_day, {0, 0, 4, pill}, card::kDateSize * s, 500, lit.withAlpha(0.5 * came),
                  false, true);
    }
    const double cgap = card::kClusterGap * s;
    const double bars = card::kMeterBars;
    const double meterW = card::kMeterWidth * s;
    double cluster = card::kGearSize * s + cgap + meterW;
    if (hour)
        cluster += hour->sizeHint().width + cgap;
    if (day)
        cluster += day->sizeHint().width + cgap;

    // A row too long for the card gives up its least useful parts, in this order: the day,
    // which the hour already names closely enough; the record's bars, which the record's
    // own page carries in full; and last the word in the tile the page is on, which is the
    // one thing in the strip that says where you are. The tiles themselves never shrink —
    // eight of them are the pages, and a page with no door is a page turned off.
    bool holdsDay = day != nullptr;
    bool holdsBars = true;
    bool showsWord = false;
    for (const Tile &one : tiles)
        showsWord = showsWord || one.word != nullptr;
    const double across = std::max(0.0, edge - left);
    double wordExtra = 0;
    for (const Tile &one : tiles)
        if (one.word)
            wordExtra = std::max(wordExtra, one.width - card::kTileWidth * s);
    if (row + cluster > across && holdsDay) {
        holdsDay = false;
        cluster -= day->sizeHint().width + cgap;
    }
    if (row + cluster > across && holdsBars) {
        holdsBars = false;
        cluster -= meterW;
    }
    if (row + cluster > across && showsWord) {
        showsWord = false;
        row -= wordExtra;
    }

    double at = left;
    ui::RectF picked;
    for (Tile &one : tiles) {
        const bool active = one.spec->tab == m_tab;
        const double width = active && showsWord ? one.width : card::kTileWidth * s;
        const double text = active && showsWord && one.word ? one.word->sizeHint().width : 0;
        const ui::RectF slot {at, mid - pill / 2.0, width, pill};
        m_tabs.push_back(slot);
        m_shown.push_back(one.spec->tab);
        pressable(slot, Pressed::Tab, int(m_tabs.size() - 1));
        // The tiles that are not the page's own are filled where they stand. The page's own
        // fill is the pill, drawn once the row exists so it can be seen travelling over the
        // tiles it has left rather than blinking out on the new one.
        if (!active)
            panel(slot, tall, lit.withAlpha(card::kTileFill * came));
        if (active)
            picked = slot;
        const double drawn = slot.x + (width - icon - card::kPillIconGap * s - text) / 2.0;
        mark(one.spec->glyph, {drawn, mid - icon / 2, icon, icon},
             lit.withAlpha((active ? 0.98 : 0.72) * came), active ? 1.7 : 1.6);
        if (one.word) {
            if (active && showsWord)
                one.word->setGeometry({drawn + icon + card::kPillIconGap * s, mid - pill / 2.0, text,
                                       pill});
            else
                one.word->setVisible(false);
        }
        at += width + gap;
    }

    // The pill, aimed at the tile the page is on and travelling there from wherever it
    // stood. Its ends are shares of the strip's width, so a card whose sides move mid-flight
    // carries the pill along with them instead of leaving it where the old measure put it.
    if (picked.width > 0) {
        const double to = (picked.x - here.x) / here.width;
        const double wide = picked.width / here.width;
        if (!m_pillSeen || m_pillTab != m_tab) {
            const double t = outCubic(m_pill);
            m_pillFrom = m_pillSeen ? held(m_pillFrom, m_pillTo, t) : to;
            m_pillWideFrom = m_pillSeen ? held(m_pillWideFrom, m_pillWideTo, t) : wide;
            m_pill = 0;
        }
        m_pillTo = to;
        m_pillWideTo = wide;
        m_pillTab = m_tab;
        m_pillSeen = true;
        const double t = outCubic(m_pill);
        const double x = here.x + held(m_pillFrom, m_pillTo, t) * here.width;
        panel({x, mid - pill / 2.0, held(m_pillWideFrom, m_pillWideTo, t) * here.width, pill}, tall,
              lit.withAlpha(card::kActivePill * came));
    }

    // The machine's own state, running back from the card's right edge: the gear, the
    // hour, the day and the record's bars.
    double right = edge;
    const ui::RectF gear {right - card::kGearSize * s, mid - card::kGearSize * s / 2,
                          card::kGearSize * s, card::kGearSize * s};
    pressable(gear, Pressed::Cluster, 0);
    mark(Glyph::Gear, gear, lit.withAlpha(0.55 * came), 1.5);
    right -= card::kGearSize * s + cgap;

    if (hour) {
        const double wide = hour->sizeHint().width;
        hour->setGeometry({right - wide, mid - pill / 2.0, wide, pill});
        right -= wide + cgap;
    }
    if (holdsDay && day) {
        const double wide = day->sizeHint().width;
        day->setGeometry({right - wide, mid - pill / 2.0, wide, pill});
        right -= wide + cgap;
    } else if (day) {
        day->setVisible(false);
    }

    // The equaliser, which is the record's own shape rather than a beating clock:
    // four bars out of the wave, spread along it. Nothing of the assistant's sits in the
    // strip: the star was the only mark there that did not say something about the
    // machine or the record, and it crowded the day it stood beside.
    if (!holdsBars)
        return;
    const double meterH = card::kMeterHeight * s;
    const ui::RectF meter {right - meterW, mid - meterH / 2, meterW, meterH};
    const double thick = std::max(1.0, meterW / (bars * 2.4));
    for (int i = 0; i < int(bars); ++i) {
        const double high = meterH * barAt(i, int(bars));
        panel({meter.x + i * (meterW / bars), meter.bottom() - high, thick, high}, thick / 2,
              lit.withAlpha(0.85 * came));
    }
}

void IslandView::setEyes(bool on)
{
    if (m_eyes.enabled() == on)
        return;
    m_eyes.setEnabled(on);
    requestPaint();
}

void IslandView::reactEyes(int way)
{
    // Asked of the band, which is the only shape that wears them: a card that is opening has
    // the pair stepping aside on the same clock, and the lean is what is seen of them going.
    m_eyes.react(way);
    requestPaint();
}

bool IslandView::eyesAwake() const
{
    // Off, or faded out from under a card that has not gone back yet, and there is
    // nothing left to move. The tab is not a band: it is six pixels tall, and a pair
    // of eyes ten tall has nowhere to sit.
    return m_eyes.enabled() && onBand();
}

void IslandView::setWelcoming(bool on)
{
    if (m_welcome == on)
        return;
    m_welcome = on;
    build();
    requestPaint();
}

// Do not disturb. The card's own pill says it, the window acts on it: the view has no
// way to stop the band coming up because it is not the view that asks it to.
// The state only. The pill's press is what asks the island to be quiet; this is what the
// window says back when the desktop's own switch moved, and an ask of its own would be the
// card telling the machine what the machine just told the card.
void IslandView::setQuiet(bool on)
{
    if (m_quiet == on)
        return;
    m_quiet = on;
    build();
    requestPaint();
}

// The band's own words, which are the only text it ever holds.
void IslandView::buildBand()
{
    // The tab has no room for a word and no room for a z, and the pair are not drawn on it
    // either, so the short housing is left to itself.
    if (!onBand())
        return;

    const CompanionEyes::Look look = m_eyes.look();
    const double across = m_shape.size.width;
    const double down = m_shape.size.height;

    if (m_welcome) {
        // The pair and the word are one thing, and one thing is centred. The band has
        // stretched sideways to hold the sentence, so the eyes go with it rather than being
        // left at the edge of the room they were cut from.
        const double pair = 2 * companion::kEyeWidth + companion::kEyeGap;
        ui::Label *said = put("Welcome back", {0, 0, across, down}, bar::kWelcomeWord, 500,
                              companion::kWhite.withAlpha(look.alpha));
        const double word = said->sizeHint().width + 4;
        const double held = pair + bar::kWelcomeGap + word;
        const double from = std::max(bar::kWelcomeInset, (across - held) / 2.0);
        m_eyesLeft = from;
        said->setGeometry({from + pair + bar::kWelcomeGap, 0, word, down});
    }

    if (look.floating) {
        // A z up and away from the pair, thinning as it goes. It rides the same clock the
        // eyes do, so it is gone before the next one starts.
        const double at = look.zProgress;
        const double size = companion::kZSize * (0.8 + 0.4 * at);
        const double x = across / 2.0 + companion::kEyeGap + companion::kEyeWidth * 0.6
                + at * companion::kEyeWidth * 2.0;
        const double y = down / 2.0 - at * companion::kZRise;
        put("z", {x, y - size, size * 1.8, size * 2.0}, size, 600,
            companion::kWhite.withAlpha(look.alpha * (1.0 - at) * 0.85));
    }
}

void IslandView::paintEyes(ui::Painter &painter)
{
    const CompanionEyes::Look look = m_eyes.look();
    // The tab is too short to wear them, and a card takes them out of the way: the pair are
    // the band's, and of nothing else on it.
    if (look.alpha <= 0.004 || !onBand())
        return;

    const double pair = 2 * companion::kEyeWidth + companion::kEyeGap;
    // The pair is centred in the band all day, and moved by the welcome's own centring when
    // the band is holding a word as well — which is where the band's words put them.
    const double left = m_welcome ? m_eyesLeft : (m_shape.size.width - pair) / 2.0;
    // The welcome is said by a pair that are glad about it, which is the same arch the
    // pointer gets coming near.
    CompanionEyes::Look shown = look;
    shown.arched = look.arched || m_welcome;
    paintCompanion(painter, {0, 0, m_shape.size.width, m_shape.size.height}, left, shown, 1.0,
                   companion::kWhite);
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

    // The words, which no player here serves. The column is a card of its own — the same
    // sub-card the other pages are made of — and says what is missing inside it rather than
    // leaving text loose on the housing's black.
    if (words.width > 60) {
        panel(words, card::kLyricRadius * s, lit.withAlpha(card::kRowFill * came),
              lit.withAlpha(0.08 * came), 1.0);
        const double pad = card::kLyricPad * s;
        const ui::RectF within {words.x + pad, words.y + pad, std::max(0.0, words.width - 2 * pad),
                                std::max(0.0, words.height - 2 * pad)};
        const double lead = card::kLyricLine * s;
        const double wave = std::min(card::kLyricWave * s, within.height * 0.4);
        put("No words", {within.x, within.y, within.width, lead}, card::kLyricLeadSize * s, 700,
            lit.withAlpha(0.75 * came));
        put("from this player", {within.x, within.y + lead * 0.95, within.width, lead},
            card::kLyricSize * s, 400, lit.withAlpha(0.32 * came));

        // The wave along the card's floor: the record's own shape, with the part of it
        // already gone by lit and the rest left dim, so the two ends of the column say the
        // same thing about where the track is.
        if (wave > 8) {
            const int count = card::kLyricWaveBars;
            const double step = within.width / double(count);
            const double thick = std::max(1.4, step * 0.42);
            const double floor = within.bottom();
            const double at = playhead();
            for (int i = 0; i < count; ++i) {
                const double share = double(i) / double(count - 1);
                const double up = wave * (0.22 + 0.78 * waveAt(i));
                panel({within.x + i * step + (step - thick) / 2, floor - up, thick, up}, thick / 2,
                      lit.withAlpha((share <= at ? 0.7 : 0.18) * came));
            }
        }
    }
}

// The three levels the machine can be set from, each on a line of its own: the screen's
// light, the keys' light, the sound. They are one page rather than one apiece because
// they are one gesture, and the page holds nothing else, so the rails have the card's
// whole height to sit apart in.
// The page the machine is set from: the quick toggles at the card's left, the levels at its
// right. Side by side rather than stacked because the card is wide and not tall, and a page
// of rails over a page of pills reads as two pages.
void IslandView::buildControls()
{
    const ui::RectF page = grownBox(pageBox());
    const double s = scale();
    const double came = eased(m_content);
    const ui::Color lit = ink::text(came);

    // A level the desktop cannot be asked about is left off the page rather than drawn
    // dead: a rail that answers to nothing is worse than one fewer rail. The same rule
    // decides the toggles, which is why the radios are not among them — reaching them needs
    // the machine's own keys, and the card says so by not pretending.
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

    struct Switch {
        const char *name;
        Glyph glyph;
        bool on;
        int which;
    };
    std::vector<Switch> switches;
    if (m_telemetry.volume >= 0.0)
        switches.push_back({"Sound", m_telemetry.muted ? Glyph::Close : Glyph::Speaker,
                            !m_telemetry.muted, 0});
    if (m_telemetry.nightLight)
        switches.push_back({"Night shift", Glyph::Sun, m_telemetry.nightShift, 1});
    // The desktop's own switch where the desktop has one, and the island's own otherwise:
    // the pill says what is true rather than what the card would like to be true.
    switches.push_back({"Do not disturb", Glyph::Bell,
                        m_telemetry.hasQuiet ? m_telemetry.quiet : m_quiet, 2});
    switches.push_back({"Companion", Glyph::Island, m_eyes.enabled(), 3});

    const double gap = card::kToggleGap * s;
    const double split = page.width * card::kToggleSplit;
    const ui::RectF grid {page.x, page.y, std::max(0.0, split - gap * 0.5), page.height};
    const ui::RectF rails {grid.right() + gap * 0.5, page.y,
                           std::max(0.0, page.right() - grid.right() - gap * 0.5), page.height};

    // One pill to a line, and the lines spread through whatever height the card has left.
    // Two to a line is what the design's sheet has, and it cannot be had here: the card is
    // wide and not tall, so a row of four pills makes each one too narrow for the word it
    // says, and a page of half-words is worse than a page of lines.
    const size_t count = switches.size();
    const double tall = std::min(card::kToggleRow * s,
                                 count > 0 ? (grid.height - gap * double(count - 1)) / double(count)
                                           : grid.height);
    const double first = grid.y
            + std::max(0.0, (grid.height - (tall * double(count) + gap * double(count - 1))) / 2.0);
    for (size_t i = 0; i < count; ++i)
        buildSwitch(switches[i].name, switches[i].glyph, switches[i].on, switches[i].which,
                    {grid.x, first + double(i) * (tall + gap), grid.width, tall}, s, came);

    if (levels.empty()) {
        put("Nothing to set", {rails.x, rails.y + rails.height * 0.35, rails.width,
                               card::kTitleSize * s * 1.4},
            card::kTitleSize * s, 600, lit.withAlpha(0.45 * came), true);
        put("The desktop has no light or sound to reach",
            {rails.x, rails.y + rails.height * 0.35 + card::kTitleSize * s * 1.5, rails.width,
             card::kArtistSize * s * 1.4},
            card::kArtistSize * s, 400, lit.withAlpha(0.25 * came), true);
        return;
    }

    // Struck from the room rather than from the design's row, so three lines spread
    // themselves through a card of any height and cannot reach past its floor.
    const double lines = double(levels.size());
    const double row = std::min(card::kLevelRow * s, rails.height / lines);
    const double pitch = lines > 1.0 ? std::max(0.0, (rails.height - row * lines) / (lines - 1.0)) : 0.0;
    const double top = rails.y
            + std::max(0.0, (rails.height - (row * lines + pitch * (lines - 1.0))) / 2.0);
    for (size_t i = 0; i < levels.size(); ++i)
        buildRail(levels[i].name, {rails.x, top + double(i) * (row + pitch), rails.width, row},
                  levels[i].glyph, levels[i].value, levels[i].which, s, came);
}

// One quick toggle: the box, its mark, its word, and the little switch at its right hand end
// that says where it stands. The whole pill is the pressed place, which is what the row is
// for: a switch a finger has to find is a switch that gets missed.
void IslandView::buildSwitch(const std::string &name, Glyph sign, bool on, int which,
                             const ui::RectF &box, double s, double came)
{
    const ui::Color lit = ink::text(came);
    panel(box, card::kToggleRadius * s, lit.withAlpha((on ? 0.14 : card::kRowFill) * came),
          lit.withAlpha(0.09 * came), 1.0);
    const double pad = card::kTogglePad * s;
    const double markSide = card::kToggleIcon * s;
    mark(sign, {box.x + pad, box.y + (box.height - markSide) / 2, markSide, markSide},
         lit.withAlpha((on ? 0.95 : 0.55) * came), 1.7);

    const double switchWide = card::kSwitchWidth * s;
    const double switchTall = card::kSwitchHeight * s;
    const ui::RectF track {box.right() - pad - switchWide, box.y + (box.height - switchTall) / 2,
                           switchWide, switchTall};
    panel(track, switchTall / 2, on ? ink::kGreen.withAlpha(0.95 * came)
                                    : lit.withAlpha(0.16 * came));
    const double knob = switchTall - 2 * std::max(2.0, switchTall * 0.12);
    panel({on ? track.right() - knob - knob * 0.5 : track.x + knob * 0.5, track.y + (track.height - knob) / 2,
           knob, knob},
          knob / 2, ink::text(came));

    const double from = box.x + pad + markSide + pad;
    put(name, {from, box.y, std::max(0.0, track.x - from - card::kPillIconGap * s), box.height},
        card::kToggleNameSize * s, 500, lit.withAlpha((on ? 0.92 : 0.6) * came));
    pressable(box, Pressed::Toggle, which);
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

void IslandView::buildNotices()
{
    const ui::RectF page = grownBox(pageBox());
    const double s = scale();
    const double came = eased(m_content);
    const ui::Color lit = ink::text(came);

    // The design's orange, and the count of what the desktop has actually said. There is no
    // plus on this page: the centre keeps what arrives and the island has no door to put
    // something into it, so a control that could not be filled in is not drawn.
    const double top = buildHeader(std::nullopt, "Notifications", ink::kOrange.withAlpha(came),
                                   std::to_string(m_notices.size()), {}, page, s, came);

    const double room = std::max(0.0, page.bottom() - top);
    if (m_notices.empty()) {
        put("Nothing the desktop has said", {page.x, top, page.width, room},
            card::kRowBodySize * s, 500, lit.withAlpha(0.3 * came), true);
        return;
    }

    // Two lines to a thing: what it was called, and the sentence under it. The rows are
    // struck from the room rather than from the design's height, so four of them fit the
    // card the page is on and never reach past its floor.
    const size_t shown = std::min(m_notices.size(), size_t(4));
    const double row = room / double(shown);
    const double sign = std::min(card::kRowIcon * s, row * 0.62);
    const double textX = page.x + sign + card::kCoverTextGap * s;
    const double said = card::kRowTitleSize * s;
    const double under = card::kRowBodySize * s;
    for (size_t i = 0; i < shown; ++i) {
        const Notice &one = m_notices[i];
        const ui::RectF line {page.x, top + double(i) * row, page.width, row};
        // The application's own first letter, which is the nearest thing to its icon the
        // island can draw: the file says what it is called, not what it looks like.
        panel({line.x, line.y + (row - sign) / 2, sign, sign}, card::kRowRadius * s,
              lit.withAlpha(0.12 * came));
        const std::string initial = one.app.empty() ? std::string("?") : one.app.substr(0, 1);
        put(initial, {line.x, line.y + (row - sign) / 2, sign, sign}, sign * 0.62, 600,
            lit.withAlpha(0.8 * came), true);

        const double at = line.y + row * 0.5 - (said + under) * 0.52;
        const std::string when = agoText(one.agoSeconds);
        const ui::Label *stamp = put(when, {line.right() - card::kRowAgoWidth * s, at,
                                            card::kRowAgoWidth * s, said},
                                     card::kRowAgoSize * s, 500, lit.withAlpha(0.38 * came), true,
                                     true);
        const double across = std::max(0.0, stamp->geometry().x - textX - card::kHeaderGap * s);
        put(one.title, {textX, at, across, said}, card::kRowTitleSize * s, 600,
            lit.withAlpha(0.92 * came));
        if (!one.body.empty())
            put(one.body, {textX, at + said * 1.06, across, under}, card::kRowBodySize * s, 400,
                lit.withAlpha(0.45 * came));
        if (i + 1 < shown)
            rule({textX, line.bottom()}, {line.right(), line.bottom()},
                 lit.withAlpha(card::kRuleAlpha * came), 1.0);
        pressable(line, Pressed::Row, int(i));
    }
}

void IslandView::buildShelf()
{
    const ui::RectF page = grownBox(pageBox());
    const double s = scale();
    const double came = eased(m_content);
    const ui::Color lit = ink::text(came);

    // The two halves of what the desktop's own history holds: the words that were copied as
    // text, and the files and pictures that were copied as files. The segments switch which
    // half the page lists.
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

    // No row of tools beside the segments: a sort, a link and a bin drawn where a control
    // would be is a control that does nothing, and the page has no way to change the order,
    // unlink an entry or throw one away.
    const ui::RectF shelf {page.x, segY + segH + card::kEventGap * s, page.width,
                           std::max(0.0, page.bottom() - (segY + segH + card::kEventGap * s))};

    // The half the segment asks for, and only what the island is willing to remember: the
    // setting says how many days, and a row older than that is not drawn rather than drawn
    // and left alone.
    const double holds = double(m_prefs.shelfDays) * 86400.0;
    m_clipSlots.clear();
    for (size_t i = 0; i < m_clips.size() && m_clipSlots.size() < 4; ++i) {
        const Clip &one = m_clips[i];
        if (one.file == (m_shelfSegment == 1) && one.agoSeconds <= holds)
            m_clipSlots.push_back(i);
    }
    if (shelf.height <= 24)
        return;
    if (m_clipSlots.empty()) {
        const char *empty[2] = {"Nothing copied yet", "Nothing copied as files"};
        put(empty[m_shelfSegment], {shelf.x, shelf.y, shelf.width, shelf.height},
            card::kRowBodySize * s, 500, lit.withAlpha(0.3 * came), true);
        return;
    }

    const double row = shelf.height / double(m_clipSlots.size());
    // One block for every row, wide enough for the face of a picture. A row is lined up
    // against the others rather than against its own content, which is what makes a list
    // read as a list.
    const double flat = std::min(card::kRowIcon * s, row * 0.62);
    double lead = flat;
    for (const size_t at : m_clipSlots)
        if (m_clips[at].image)
            lead = std::max(lead, std::min(card::kShelfThumb * s, row * 0.8));
    const double textX = shelf.x + lead + card::kCoverTextGap * s;
    for (size_t slot = 0; slot < m_clipSlots.size(); ++slot) {
        const Clip &one = m_clips[m_clipSlots[slot]];
        const ui::RectF line {shelf.x, shelf.y + double(slot) * row, shelf.width, row};
        const ui::RectF block {line.x, line.y + (row - lead) / 2, lead, lead};
        // A picture shows its own face. The mark is what the row wears when the file
        // cannot be read, which is the honest answer rather than an empty square.
        const ui::Image face = one.image ? thumbFor(one.path) : ui::Image();
        if (!face.isNull()) {
            shot(face, block);
            panel(block, card::kShelfThumbRadius * s, {}, lit.withAlpha(0.22 * came), 1.0);
        } else {
            panel(block, card::kRowRadius * s, lit.withAlpha(0.12 * came));
            mark(one.image ? Glyph::Picture : (one.file ? Glyph::Document : Glyph::Clipboard),
                 centred(block, lead * 0.6), lit.withAlpha(0.75 * came), 1.6);
        }
        const std::string when = agoText(one.agoSeconds);
        const ui::Label *stamp = put(when, {line.right() - card::kRowAgoWidth * s, line.y,
                                            card::kRowAgoWidth * s, row},
                                     card::kRowAgoSize * s, 500, lit.withAlpha(0.38 * came), true,
                                     true);
        put(json::clip(one.text, one.file ? 54 : 70), {textX, line.y,
                       std::max(0.0, stamp->geometry().x - textX - card::kHeaderGap * s), row},
            card::kRowTitleSize * s, 500, lit.withAlpha(0.9 * came));
        if (slot + 1 < m_clipSlots.size())
            rule({textX, line.bottom()}, {line.right(), line.bottom()},
                 lit.withAlpha(card::kRuleAlpha * came), 1.0);
        pressable(line, Pressed::Clip, int(slot));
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

// The machine, in three cards of the same size: the load, what is held, and what is
// crossing the wire. Equal because the three readings are worth the same to the person
// looking, and cards because a page of loose numbers on black reads as a log rather than as
// an instrument.
void IslandView::buildSystem()
{
    const ui::RectF page = grownBox(pageBox());
    const double s = scale();
    const double came = eased(m_content);
    const ui::Color lit = ink::text(came);

    // The charge left is the one reading the three cards have no room of their own for, so
    // it rides the page's heading when the machine has a battery to read.
    const std::string charge = m_telemetry.battery >= 0
            ? std::string(m_telemetry.charging ? "Charging " : "Battery ")
                    + std::to_string(m_telemetry.battery) + "%"
            : std::string();
    const double top = buildHeader(std::nullopt, "System", lit.withAlpha(0.75 * came), charge, {},
                                   page, s, came);
    // The foot takes its room off the cards only when the cards have room to give: three
    // readings the person is meant to glance at are worth more than two the page squeezed in
    // under them, so a short card says its disk and its heat nowhere rather than over itself.
    const bool knowsDisk = m_telemetry.diskTotal > 0;
    const bool knowsHeat = m_telemetry.thermal >= 0;
    const double gap = card::kTelemetryGap * s;
    const double pad = card::kTelemetryPad * s;
    const double head = card::kArtistSize * s * 1.4;
    const double least = head * 3.4;
    const double bare = std::max(0.0, page.bottom() - top);
    const double foot = (knowsDisk || knowsHeat) ? card::kTelemetryStrip * s : 0.0;
    const bool holdsFoot = foot > 0 && bare - foot - gap >= least;
    const double room = std::max(0.0, bare - (holdsFoot ? foot + gap : 0.0));
    const double wide = std::max(0.0, (page.width - 2 * gap) / 3.0);

    // One card: its frame, its word, the word said at the far end of the same line, and the
    // room inside it under them. The tag is where a card's own summary belongs — the share of
    // memory held, the name of the rate — because the line under the word is the number's, and
    // a second number in it is the collision the page used to draw.
    const auto cardAt = [&](const ui::RectF &box, const char *name, const std::string &tag = {}) {
        panel(box, card::kTelemetryRadius * s, lit.withAlpha(card::kRowFill * came),
              lit.withAlpha(0.08 * came), 1.0);
        put(name, {box.x + pad, box.y + pad, box.width - 2 * pad, head}, card::kArtistSize * s, 600,
            lit.withAlpha(0.5 * came));
        if (!tag.empty()) {
            ui::Label *said = put(tag, {box.x + pad, box.y + pad, box.width - 2 * pad, head},
                                  card::kArtistSize * s, 600, lit.withAlpha(0.5 * came), false, true);
            const double span = said->sizeHint().width;
            said->setGeometry({box.right() - pad - span, box.y + pad, span, head});
        }
        return ui::RectF {box.x + pad, box.y + pad + head, std::max(0.0, box.width - 2 * pad),
                          std::max(0.0, box.height - 2 * pad - head)};
    };

    // Processor: the gauge is the load, which is the one number worth a shape, and the
    // bars under it are the last half-minute of it — a gauge says where the machine is and
    // the sparkline says whether it has been there long. The chip's temperature rides the
    // word when there is no foot to say it on, because heat is the reading a short card would
    // otherwise drop entirely.
    const ui::RectF cpuBox {page.x, top, wide, room};
    const std::string heat = knowsHeat ? fmtDouble(m_telemetry.thermal, 0) + "°C" : std::string();
    const ui::RectF cpu = cardAt(cpuBox, "CPU", holdsFoot ? std::string() : heat);
    // The rail of bars is the last half-minute, and it is struck first: whatever is left above
    // it is the dial's, so the two meet at a line rather than at wherever the dial happened to
    // end once its own share was taken.
    const double spark = std::min(card::kSparkHeight * s, cpu.height * 0.34);
    const double side = std::min(cpu.width, std::max(0.0, cpu.height - spark));
    const ui::RectF dial {cpu.x + (cpu.width - side) / 2, cpu.y, side, side};
    const double thick = std::max(3.0, card::kRingStroke * s);
    const double load = std::clamp(m_telemetry.cpu, 0.0, 1.0);
    ring(dial, 205.0, -250.0, thick, lit.withAlpha(0.14 * came));
    ring(dial, 205.0, -250.0 * load, thick, lit.withAlpha(0.95 * came));
    put(std::to_string(int(std::lround(load * 100.0))) + "%",
        {dial.x, dial.y + side * 0.37, side, side * 0.26}, side * 0.24, 700,
        lit.withAlpha(0.98 * came), true, true);
    {
        const double bars = std::min(double(m_cpu.size()), card::kSparkBars);
        const double tall = std::min(spark, std::max(0.0, cpu.bottom() - dial.bottom()));
        if (bars > 1 && tall > 6) {
            const double step = cpu.width / bars;
            const double rail = std::max(1.4, step * 0.45);
            const size_t from = m_cpu.size() - size_t(bars);
            for (size_t i = from; i < m_cpu.size(); ++i) {
                const double up = tall * std::clamp(m_cpu[i], 0.02, 1.0);
                panel({cpu.x + double(i - from) * step + (step - rail) / 2, cpu.bottom() - up, rail,
                       up},
                      rail / 2, lit.withAlpha(0.5 * came));
            }
        }
    }

    // Memory: the reading in the machine's own units, and the share of it held as a row of
    // segments rather than a smooth rail — memory is held in blocks, and a rail makes a
    // single number of it. The percent rides the card's word, so the room under it is the
    // number's and the rail's and nobody is drawn over anybody.
    const double gb = 1024.0 * 1024.0 * 1024.0;
    const bool knows = m_telemetry.memoryUsed > 0 && m_telemetry.memoryTotal > 0;
    const double held = knows ? m_telemetry.memoryUsed / gb : 0;
    const double whole = knows ? m_telemetry.memoryTotal / gb : 0;
    const std::string share =
            knows ? std::to_string(int(std::lround(m_telemetry.memory * 100.0))) + "%" : std::string();
    const ui::RectF mem = cardAt({page.x + wide + gap, top, wide, room}, "Memory", share);
    {
        const int parts = int(card::kMemorySegments);
        const double tall = std::min(std::max(6.0, card::kScrubberHeight * s * 1.6),
                                     mem.height * 0.24);
        const double railY = mem.bottom() - tall;
        const double step = mem.width / (parts * 2.0 - 1.0);
        const double filled = std::clamp(m_telemetry.memory, 0.0, 1.0) * parts;
        for (int i = 0; i < parts; ++i) {
            const double part = std::clamp(filled - double(i), 0.0, 1.0);
            const double x = mem.x + double(i) * step * 2;
            panel({x, railY, step, tall}, step / 2, lit.withAlpha(0.13 * came));
            if (part > 0.02)
                panel({x, railY, step * part, tall}, step / 2, lit.withAlpha(0.92 * came));
        }
        // The number is as large as the room between the word and the rail lets it be, which is
        // what keeps a short card legible instead of merely crowded.
        const double tall2 = std::max(head, railY - mem.y);
        ui::Label *amount = put(knows ? fmtDouble(held, 1) : "--", {mem.x, mem.y, mem.width, tall2},
                                std::min(head * 1.5, tall2 * 0.78), 700, lit.withAlpha(0.97 * came),
                                false, true);
        const double said = amount->sizeHint().width;
        if (knows)
            put("/ " + fmtDouble(whole, 0) + " GB",
                {mem.x + said + head * 0.25, mem.y + tall2 * 0.45, mem.width - said, head},
                card::kArtistSize * s, 500, lit.withAlpha(0.42 * came), false, true);
    }

    // Network: what the card is for at the head of it, and which interface the numbers came
    // from said at the far end — a rate is worth knowing, but not worth trusting unnamed. Both
    // arrows are drawn rather than typed, because the face the card is set to has no business
    // being asked for a glyph it may not carry.
    const ui::RectF net = cardAt({page.x + (wide + gap) * 2, top, wide, room}, "Network",
                                 m_telemetry.network);
    const double sign = std::max(11.0, card::kSpeedSign * s);
    // Two lines, each the half it has, and a face no bigger than the line it is set in: the
    // rates are the page's fastest-changing numbers, and a pair that runs into each other
    // says nothing about either.
    const double pitch = std::max(0.0, net.height / 2.0);
    const double size = std::min(card::kSpeedSize * s * 1.15, pitch * 0.62);
    const std::string down = m_telemetry.network.empty() ? "--" : rateOf(m_telemetry.netDown);
    const std::string up = m_telemetry.network.empty() ? "--" : rateOf(m_telemetry.netUp);
    for (int i = 0; i < 2; ++i) {
        // The two directions in the two signal colours the design already keeps: blue coming
        // in, amber going out. A pair of white rates is two numbers; a coloured pair is a
        // direction, which is what the arrows are there to say.
        const ui::Color signal = (i == 0 ? ink::kAccent : ink::kOrange).withAlpha(0.95 * came);
        const double line = net.y + double(i) * pitch;
        const double at = line + (pitch - sign) / 2;
        mark(i == 0 ? Glyph::ArrowDown : Glyph::ArrowUp, {net.x, at, sign, sign}, signal, 1.9);
        const double word = card::kArtistSize * s * 1.5;
        ui::Label *rate = put(i == 0 ? down : up,
                              {net.x + sign + card::kPillIconGap * s, line,
                               std::max(0.0, net.width - sign - card::kPillIconGap * s - word),
                               pitch},
                              size, 600, signal, false, true);
        rate->setGeometry({net.x + sign + card::kPillIconGap * s,
                           line + (pitch - rate->sizeHint().height) / 2, rate->sizeHint().width,
                           rate->sizeHint().height});
        put(i == 0 ? "in" : "out", {net.right() - word, line, word, pitch},
            card::kArtistSize * s * 0.9, 500, lit.withAlpha(0.32 * came), true);
    }

    // The foot: what the machine holds on its own disk, and how warm its processor is. Both are
    // said in the machine's units rather than as a bare percent, because a percent of a disk
    // nobody has named is the riddle the memory card above was written to avoid.
    if (holdsFoot) {
        const double at = page.bottom() - foot;
        panel({page.x, at, page.width, foot}, card::kTelemetryRadius * s,
              lit.withAlpha(card::kRowFill * came), lit.withAlpha(0.08 * came), 1.0);
        const double word = card::kArtistSize * s;
        double x = page.x + pad;
        // Words laid end to end, each taking the width it is drawn with rather than a field's
        // worth of it, so the line reads as one sentence.
        const auto say = [&](const std::string &text, double size, int weight, ui::Color colour) {
            ui::Label *one = put(text, {x, at, word * 14, foot}, size, weight, colour, false, true);
            const double span = one->sizeHint().width;
            one->setGeometry({x, at, span, foot});
            x += span + word * 0.45;
            return one;
        };
        say("Storage", word * 0.92, 600, lit.withAlpha(0.5 * came));
        say(knowsDisk ? fmtDouble(m_telemetry.diskUsed / gb, 0) + " / "
                            + fmtDouble(m_telemetry.diskTotal / gb, 0) + " GB"
                      : "not readable",
            word * 1.1, 700, lit.withAlpha(0.95 * came));
        // The chip's temperature, at the far end and in amber past the point where a person would
        // rather be told than shown. A machine with no sensor the island trusts says so. It is
        // struck before the disk rail, because the rail is the one thing on the line that can be
        // shortened without losing a reading.
        const bool warm = knowsHeat && m_telemetry.thermal >= card::kThermalWarm;
        const ui::Color hot = warm ? ink::kOrange : ui::Color {255, 255, 255, 255};
        ui::Label *deg = put(knowsHeat ? fmtDouble(m_telemetry.thermal, 0) + "°C" : "no sensor",
                             {page.right() - pad - word * 8, at, word * 8, foot}, word * 1.1, 700,
                             hot.withAlpha(hot.a / 255.0 * 0.95 * came), true, true);
        const double degWide = deg->sizeHint().width;
        deg->setGeometry({page.right() - pad - degWide, at, degWide, foot});
        ui::Label *named = put("Thermal", {page.x, at, word * 8, foot}, word * 0.92, 600,
                               lit.withAlpha(0.5 * came), false, true);
        const double namedWide = named->sizeHint().width;
        named->setGeometry({deg->geometry().x - word * 0.45 - namedWide, at, namedWide, foot});
        const double held = named->geometry().x - word * 0.6;
        if (knowsDisk) {
            // The share, drawn rather than repeated: the rail and the number above it are the
            // one reading, and a disk nearly full is the kind of thing a bar says first.
            const double share = std::clamp(m_telemetry.diskUsed / m_telemetry.diskTotal, 0.0, 1.0);
            const double railH = std::max(3.0, 4.0 * s);
            const double railW = std::clamp(held - x, 0.0, std::max(0.0, page.width * 0.13));
            const double railY = at + (foot - railH) / 2.0;
            if (railW > 8.0) {
                panel({x, railY, railW, railH}, railH / 2, lit.withAlpha(0.13 * came));
                const ui::Color full = share >= 0.9 ? ink::kOrange : ui::Color {255, 255, 255, 255};
                panel({x, railY, railW * share, railH}, railH / 2,
                      full.withAlpha(full.a / 255.0 * 0.9 * came));
            }
        }
    }
}

// The island's own page: what it is called, how it is numbered, where its pages are, and
// what it has up and running. Nothing here is a switch — the gear at the strip's end opens
// the application that owns them — so the page reports rather than asks.
void IslandView::buildOverview()
{
    const ui::RectF page = grownBox(pageBox());
    const double s = scale();
    const double came = eased(m_content);
    const ui::Color lit = ink::text(came);

    // The name and its number, then the pages under them; the column at the card's right
    // edge is what the island can actually say about itself today.
    const double split = page.width * card::kJumpSplit;
    const ui::RectF left {page.x, page.y, split, page.height};
    const ui::RectF right {page.x + split + card::kCoverTextGap * s, page.y,
                           std::max(0.0, page.right() - page.x - split - card::kCoverTextGap * s),
                           page.height};

    const double tall = card::kNameSize * s * 1.5;
    ui::Label *called = put("CuteNotch", {left.x, left.y, tall * 6, tall}, card::kNameSize * s, 700,
                            lit.withAlpha(0.97 * came));
    const double named = called->sizeHint().width;
    called->setGeometry({left.x, left.y, named, tall});

    // The number the build carried, in a pill the width of what it says: the version is a
    // fact about the machine, not part of the name.
    const std::string number = m_features.version.empty() ? "0.0" : m_features.version;
    const double vpad = card::kVersionPad * s;
    ui::Label *tag = put("v" + number, {left.x + named + vpad, left.y + tall * 0.16, tall * 4,
                                        tall * 0.68},
                         card::kVersionSize * s, 600, lit.withAlpha(0.62 * came), true, true);
    const double tagWide = tag->sizeHint().width + vpad * 2;
    const ui::RectF badge {left.x + named + vpad, left.y + tall * 0.16, tagWide, tall * 0.68};
    panel(badge, badge.height / 2, lit.withAlpha(card::kRowFill * came),
          lit.withAlpha(0.12 * came), 1.0);
    tag->setGeometry({badge.x, badge.y, badge.width, badge.height});

    const double said = card::kSummarySize * s * 1.4;
    put("A dynamic island for the desktop's own notch",
        {left.x, badge.bottom() + said * 0.25, left.width, said}, card::kSummarySize * s, 400,
        lit.withAlpha(0.42 * came));

    // The pages it can be moved to, in the order the strip has them, with this one left
    // out: a door that opens onto the room you are standing in is not a door.
    const double rowAt = left.y + tall + said * 1.35 + card::kEventGap * s;
    const double vgap = card::kJumpGap * s;
    const double sign = card::kJumpIcon * s;

    // The tiles are measured before any of them is inked, because how many rows they make
    // is what says how tall each row may be. Struck at the design's height, eight pages run
    // off the card's floor.
    struct Jump {
        const TabSpec *spec;
        ui::Label *word;
        size_t slot;
        double wide;
        int row;
    };
    std::vector<Jump> jumps;
    double at = left.x;
    int rows = 1;
    for (size_t i = 0; i < m_shown.size(); ++i) {
        if (m_shown[i] == m_tab)
            continue;
        const TabSpec *one = &kTabs[0];
        for (const TabSpec &each: kTabs)
            if (each.tab == m_shown[i])
                one = &each;
        ui::Label *word = put(one->name, {left.x, left.y, 4, card::kJumpTile * s},
                              card::kJumpNameSize * s, 500, lit.withAlpha(0.85 * came));
        const double wide = word->sizeHint().width + sign + card::kJumpTile * s * 0.5
                + card::kPillIconGap * s;
        if (at > left.x && at + wide > left.right()) {
            at = left.x;
            ++rows;
        }
        jumps.push_back({one, word, i, wide, rows - 1});
        at += wide + vgap;
    }

    const double below = std::max(0.0, left.bottom() - rowAt);
    const double tile = std::max(sign * 1.5,
                                 std::min(card::kJumpTile * s, (below - vgap * (rows - 1)) / double(rows)));
    double x = left.x;
    int kept = -1;
    for (const Jump &one : jumps) {
        if (one.row != kept) {
            x = left.x;
            kept = one.row;
        }
        const ui::RectF slot {x, rowAt + double(one.row) * (tile + vgap), one.wide, tile};
        const double drawn = slot.x + tile * 0.26;
        panel(slot, tile / 2, lit.withAlpha(card::kRowFill * came), lit.withAlpha(0.09 * came), 1.0);
        mark(one.spec->glyph, {drawn, slot.y + (tile - sign) / 2, sign, sign},
             lit.withAlpha(0.72 * came), 1.6);
        one.word->setGeometry({drawn + sign + card::kPillIconGap * s, slot.y,
                               std::max(0.0, slot.right() - drawn - sign - card::kPillIconGap * s),
                               slot.height});
        pressable(slot, Pressed::Tab, int(one.slot));
        x += slot.width + vgap;
    }

    // What is up. Every line is something the island knows from the shell, the file or its
    // own ink rather than from the design's list, and each says what it is rather than only
    // that it is on: a page of ticks cannot be checked against anything.
    const double heading = card::kHeaderSize * s * 1.3;
    put("LIVE", {right.x, right.y, right.width, heading}, heading * 0.62, 700,
        lit.withAlpha(0.4 * came));

    struct Line {
        const char *name;
        std::string value;
        bool good;
    };
    const std::vector<Line> lines = {
            {"Housing", m_features.concave ? "Concave ears" : "Square corners", m_features.concave},
            {"Backdrop", "Solid black", true},
            {"Companion eyes", m_eyes.enabled() ? "Awake on the band" : "Quiet", m_eyes.enabled()},
            {"Peek on hover", m_prefs.peek ? "Opens at the pointer" : "Silent", m_prefs.peek},
            {"Band height", m_features.bandHeight > 0
                                    ? std::to_string(int(std::lround(m_features.bandHeight)))
                                              + " px, the bar's own"
                                    : "The bar's own",
             m_features.bandHeight > 0},
            {"Screen notch", m_features.placed ? "Follows the display" : "Centred on the edge",
             m_features.placed},
            {"Live modules", std::to_string(int(m_shown.size())) + " pages on the strip",
             !m_shown.empty()},
            // The one machine reading the System page has no room for at the widths the island
            // opens at, said here rather than nowhere: what is on the disk, in its own units.
            {"Disk", m_telemetry.diskTotal > 0
                             ? fmtDouble(m_telemetry.diskUsed / (1024.0 * 1024.0 * 1024.0), 0)
                                       + " / " + fmtDouble(m_telemetry.diskTotal / (1024.0 * 1024.0 * 1024.0), 0)
                                       + " GB"
                             : "not readable",
             m_telemetry.diskTotal <= 0
                     || m_telemetry.diskUsed / m_telemetry.diskTotal < card::kDiskWarm},
    };
    const double room = std::max(0.0, right.bottom() - (right.y + heading));
    const double pitch = std::min(card::kStatusRow * s, room / double(lines.size()));
    const double first = right.y + heading + std::max(0.0, (room - pitch * lines.size()) * 0.5);
    const double dot = card::kStatusDot * s;
    const double line = std::max(11.0, card::kStatusNameSize * s);
    for (size_t i = 0; i < lines.size(); ++i) {
        const double y = first + double(i) * pitch;
        const double axis = y + pitch / 2;
        panel(centred({right.x, axis - dot / 2, dot, dot}, dot), dot / 2,
              (lines[i].good ? ink::kGreen : ink::kOrange).withAlpha(0.9 * came));
        put(lines[i].name, {right.x + dot + card::kPillIconGap * s, y, right.width * 0.55, pitch},
            line, 500, lit.withAlpha(0.72 * came));
        ui::Label *how = put(lines[i].value,
                             {right.right() - right.width * 0.5, y, right.width * 0.5, pitch},
                             card::kStatusValueSize * s, 600, lit.withAlpha(0.95 * came), true);
        const double wide = how->sizeHint().width;
        how->setGeometry({right.right() - wide, y, wide, pitch});
        if (i + 1 < lines.size())
            rule({right.x, y + pitch}, {right.right(), y + pitch}, lit.withAlpha(card::kRuleAlpha * came));
    }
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

ui::Image IslandView::thumbFor(const std::string &path)
{
    for (const auto &one : m_thumbs)
        if (one.first == path)
            return one.second;
    // Twice the block the row draws into, so the corners stay smooth at the display's
    // scale. A file that cannot be read is cached as nothing rather than tried again on
    // every frame the card is up.
    const ui::Image came = roundedCover(ui::Image::fromFile(path), int(card::kShelfThumb * 2.0),
                                        card::kShelfThumbRadius * 2.0);
    if (m_thumbs.size() >= 8)
        m_thumbs.erase(m_thumbs.begin());
    m_thumbs.push_back({path, came});
    return came;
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
    // The pointer coming near the band is the pair being looked at, which is the one
    // expression they wear rather than wait for.
    m_eyes.setNear(true);
    m_eyes.noteActivity();
    if (onEntered)
        onEntered();
}

void IslandView::pointerLeave()
{
    m_eyes.setNear(false);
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
    m_eyes.noteActivity();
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
        // The gear is the island's own affairs, which live in an application of their
        // own now: the card says who is to be asked and draws nothing of it.
        if (onSettings)
            onSettings();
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
        setShelfSegment(index);
        return;
    case Pressed::Toggle:
        // Each pill asks the machine for the one thing it can actually be asked for. The
        // island's own two — quiet and the companion — are the view's to answer, and the
        // window is told either way because it is the window that talks to the settings.
        switch (index) {
        case 0:
            if (onMute)
                onMute();
            break;
        case 1:
            if (onNightShift)
                onNightShift();
            break;
        case 2:
            // The pill answers at once, and the window is asked to make it so. Where the
            // desktop has its own switch, what it says afterwards outranks this flip.
            setQuiet(!m_quiet);
            if (onQuiet)
                onQuiet(m_quiet);
            break;
        case 3:
            if (onEyes)
                onEyes(!m_eyes.enabled());
            break;
        default:
            break;
        }
        return;
    case Pressed::Clip: {
        // The row says which of the shelf's entries it was, so the whole thing goes back
        // rather than what the card could fit: a snippet keeps its newlines, and a file is
        // opened where it lives.
        if (index < 0 || size_t(index) >= m_clipSlots.size())
            return;
        const Clip &one = m_clips[m_clipSlots[size_t(index)]];
        if (onClipPicked)
            onClipPicked(one.text, one.path, one.file);
        return;
    }
    case Pressed::Row:
        // A page's own row — the mark in a header's corner, a line of the System
        // page — is still the card's surface, so it falls to the tap below.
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

    // The pair, which the band wears and a card does not: drawn before the card's ink so
    // anything that comes up over them is the thing on top.
    paintEyes(painter);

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
