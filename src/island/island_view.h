// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/island_layout.h"
#include "core/island_shape.h"
#include "core/media_watcher.h"
#include "island/island_glyphs.h"
#include "ui/image.h"
#include "ui/view.h"

namespace cutefish::ui {
class Label;
class Painter;
} // namespace cutefish::ui

namespace cutefish::isle {

// What the card's strip switches between. The order is the design's, left to
// right along the card's top edge.
enum class Tab {
    Music,
    Notifications,
    Focus,
    Reminders,
    Shelf,
    Calendar,
    System,
};

// What the machine itself says, read by the window and handed over: the card's
// System page has no business opening files of its own.
struct Telemetry {
    // 0..1 of one core's worth of load, and the share of memory in use.
    double cpu = 0.0;
    double memory = 0.0;
    // -1 when there is no battery to read.
    int battery = -1;
    bool charging = false;
    // What the network is called, if anything is connected.
    std::string network;
    // The screen's light and the machine's sound, each 0..1, and each -1 when the
    // desktop has nothing to read them from. The card's sliders sit at these and
    // move them back through the same doors.
    double brightness = -1.0;
    double volume = -1.0;
};

// The island's ink: the housing, the band's line, and the card's strip and page.
// The view draws the shape it is given and lays its own content out inside it, so
// the window only has to say where the island is and how far it has come in.
//
// Nothing here talks to the compositor, the bus or the clock. The window feeds it
// what the record says, what the time is and what the machine reports; a test can
// do the same and look at what comes back.
//
// The card is built in one pass, into the lists the drawing then walks: text goes
// through labels because the painter has no text of its own, and everything else
// into boxes it can press. Both the paint and the hit-test read the same list, so
// a control is never in one place to look at and another to press.
class IslandView : public ui::View
{
public:
    IslandView();

    // The housing this frame, which is also the view's size.
    void setShape(const IslandShape &shape);
    // The card's own width, before the page on it asked for more or less of it. The
    // ink is measured against this rather than against the shape mid-morph, so a tab
    // change moves the rectangle's sides and bottom and leaves every icon the size it
    // was. Zero leaves the ink following the shape, which is what a card being opened
    // wants.
    void setRoom(double width);
    const IslandShape &shape() const { return m_shape; }

    // How far the card's content has come in behind its housing, 0 to 1.
    void setContentProgress(double progress);
    double contentProgress() const { return m_content; }
    // The ink's own clocks: the playhead between reports, the bars, the timer.
    void advanceInk(double seconds);

    void setNowPlaying(const NowPlaying &media);
    // The card's strip: the day and the hour, which the band never shows.
    void setDate(const std::string &day);
    void setTime(const std::string &clock);
    void setTelemetry(const Telemetry &came);

    // Whether the island is showing the card rather than the band.
    bool showsCard() const;
    Tab tab() const { return m_tab; }
    void setTab(Tab tab);

    // The Focus page's own state, which the card keeps rather than the settings:
    // it is a timer, not a preference.
    bool focusRunning() const { return m_running; }
    int focusMinutes() const { return m_minutes; }

    // The pointer, and what the card's controls ask for.
    std::function<void()> onEntered;
    std::function<void()> onLeft;
    std::function<void()> onTapped;
    std::function<void()> onPlayPause;
    std::function<void(bool next)> onSkip;
    std::function<void(double fraction)> onSeek;
    std::function<void(double fraction)> onBrightness;
    std::function<void(double fraction)> onVolume;
    std::function<void(Tab)> onTabPicked;

protected:
    void paint(ui::Painter &) override;
    bool acceptsPointer() const override { return true; }
    void pointerEnter() override;
    void pointerLeave() override;
    void pointerPress(const ui::PointerEvent &) override;
    void pointerMove(const ui::PointerEvent &) override;
    void pointerRelease(const ui::PointerEvent &) override;

private:
    // What was pressed last, so the release knows what it let go of. The card has
    // enough of them that one enum is shorter than a hit-test per control.
    enum class Pressed {
        Nothing,
        Scrub,
        Play,
        Back,
        Forward,
        Tab,
        Cluster,
        Row,
        Stepper,
        Start,
        Month,
        Segment,
    };

    // A rail the card's ink can be dragged along: the record's place, the screen's
    // light, the machine's sound. One mechanism rather than three, because they are
    // the same gesture and must feel the same.
    struct Rail {
        ui::RectF box;
        int which = 0; // 0 seek, 1 brightness, 2 volume
    };

    struct Panel {
        ui::RectF box;
        ui::Color fill;
        double radius = 0;
        ui::Color edge;
        double edgeWidth = 0;
    };
    struct Mark {
        ui::RectF box;
        Glyph glyph = Glyph::Disc;
        ui::Color ink;
        double weight = 1.7;
    };
    struct Rule {
        ui::PointF from;
        ui::PointF to;
        ui::Color ink;
        double width = 1.0;
    };
    struct Ring {
        ui::RectF box;
        double start = 0;
        double sweep = 0;
        double width = 5;
        ui::Color ink;
    };
    struct Shot {
        ui::Image image;
        ui::RectF box;
    };
    struct Press {
        ui::RectF box;
        Pressed what = Pressed::Nothing;
        int index = -1;
    };

    // One pass over the card: the strip, then the page, then what can be pressed.
    void build();
    void buildStrip();
    void buildMusic();
    void buildNotifications();
    void buildFocus();
    void buildReminders();
    void buildShelf();
    void buildCalendar();
    void buildSystem();
    // The parts more than one page is made of. Each returns where the page's own
    // content can start below it.
    double buildHeader(std::optional<Glyph> trailing, const std::string &name,
                       ui::Color tint,
                       const std::string &count, const std::string &action, const ui::RectF &page,
                       double s, double came);
    void buildStepper(const std::string &name, int value, const ui::RectF &box, double s,
                      double came, int which);
    void buildMeter(const std::string &name, double value, const ui::RectF &box, double s,
                    double came);
    // Where the pointer is along the rail being held, and the ink for that share.
    double railAt(double x) const;
    void showRail(double at);
    // One slider: its mark, its track, the part of it filled, and the knob. The
    // rail is what the pointer drags, and it is registered so the release knows.
    void buildRail(const ui::RectF &box, Glyph sign, double value, int which, double s,
                   double came);
    void buildRows(const std::vector<std::string> &rows, const std::string &placeholder,
                   const ui::RectF &page, double s, double came, bool checks);

    // The lists, filled through these so a page cannot leave a box behind.
    ui::Label *put(std::string text, const ui::RectF &box, double size, int weight, ui::Color ink,
                   bool centre = false, bool tabular = false);
    void panel(const ui::RectF &box, double radius, ui::Color fill, ui::Color edge = {},
               double edgeWidth = 0);
    void mark(Glyph glyph, const ui::RectF &box, ui::Color ink, double weight = 1.7);
    void rule(ui::PointF from, ui::PointF to, ui::Color ink, double width = 1.0);
    void ring(const ui::RectF &box, double start, double sweep, double width, ui::Color ink);
    void shot(const ui::Image &image, const ui::RectF &box);
    void pressable(const ui::RectF &box, Pressed what, int index = -1);

    // Where the card's parts are, in the view's own coordinates.
    ui::RectF body() const;
    double scale() const;
    // The strip's own measure, which no page changes: the tiles, their icons, their
    // gaps and the machine's cluster are struck at the card's width rather than at the
    // width the page happens to take.
    double stripScale() const;
    ui::RectF stripBox() const;
    ui::RectF pageBox() const;
    ui::RectF grownBox(const ui::RectF &box) const;

    double playhead() const;
    double waveAt(int index) const;
    double barAt(int index, int count) const;
    void loadCover();
    void tickFocus(double seconds);

    IslandShape m_shape;
    NowPlaying m_media;
    Telemetry m_telemetry;
    ui::Image m_cover;
    std::vector<double> m_wave;
    std::optional<std::string> m_coverLoadedFor;

    // The card as built this frame.
    std::vector<Panel> m_panels;
    std::vector<Mark> m_marks;
    std::vector<Rule> m_rules;
    std::vector<Ring> m_rings;
    std::vector<Shot> m_shots;
    std::vector<Press> m_presses;
    std::vector<Rail> m_rails;
    std::vector<ui::RectF> m_tabs;
    // Text, from the pool, laid out anew each pass.
    std::vector<ui::Label *> m_pool;
    size_t m_taken = 0;

    std::string m_day;
    std::string m_clock;

    double m_room = 0.0;
    double m_content = 1.0;
    double m_since = 0.0;
    double m_beats = 0.0;
    Tab m_tab = Tab::Music;

    // The Focus page's timer.
    int m_minutes = 25;
    int m_break = 5;
    double m_left = 25 * 60.0;
    bool m_running = false;
    // Which month the calendar is on, and which half of the shelf is showing.
    int m_monthShift = 0;
    int m_shelfSegment = 0;

    Pressed m_press = Pressed::Nothing;
    int m_pressIndex = -1;
    int m_rail = -1;
};

} // namespace cutefish::isle
