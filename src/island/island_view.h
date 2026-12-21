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

// What the card's strip switches between, in the order the design puts them left to
// right along the card's top edge. Settings is last and has no tile of its own: the
// gear at the strip's right hand end is what opens it, because it is the island's own
// affairs rather than another thing to look at.
enum class Tab {
    Music,
    Focus,
    Reminders,
    Shelf,
    Calendar,
    Controls,
    System,
    Settings,
};

// The switch the island's own settings page offers, named for the key it writes. Every
// one of them changes what the card does: a page of switches that answered to nothing
// would be the island lying about itself. The island's own visibility is not among them,
// because an island that can hide itself cannot be shown again from inside itself.
enum class Pref {
    Media,
    Timers,
    Shelf,
    Peek,
};

// What the machine itself says, read by the window and handed over: the card's System
// page has no business opening files of its own.
struct Telemetry {
    // 0..1 of one core's worth of load, and the share of memory in use.
    double cpu = 0.0;
    double memory = 0.0;
    // The same reading as it stands in the machine: the bytes held and the bytes there
    // are, so the page can say what a percent is a percent of.
    double memoryUsed = 0.0;
    double memoryTotal = 0.0;
    // -1 when there is no battery to read.
    int battery = -1;
    bool charging = false;
    // What the network is called, if anything is connected, and the bytes a second
    // crossing it in each direction. Both speeds are 0 while nothing is running.
    std::string network;
    double netDown = 0.0;
    double netUp = 0.0;
    // The screen's light, the keys' light and the machine's sound, each 0..1, and
    // each -1 when the desktop has nothing to read them from. The card's rails sit at
    // these and move them back through the same doors. The keyboard's own light has no
    // way to be set on every machine, so it says so rather than drawing a dead rail.
    double brightness = -1.0;
    double keyboard = -1.0;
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

    // What the island's own settings page reads and changes. The window owns the file,
    // so the card only says which switch moved: what comes back through setPrefs is the
    // same page drawn from what the file now holds.
    struct Prefs {
        bool media = true;
        bool timers = true;
        bool shelf = true;
        bool peek = true;
        int shelfDays = 7;
    };
    void setPrefs(const Prefs &came);
    const Prefs &prefs() const { return m_prefs; }

    // What the island's own page says about its release: the version it is, and the
    // word on the pill. The window words it, so the card never has to know what a
    // repository answered. An empty pill takes the pill out of the header.
    void setRelease(const std::string &version, const std::string &action);

    // Whether the island is showing the card rather than the band.
    bool showsCard() const;
    Tab tab() const { return m_tab; }
    void setTab(Tab tab);
    // Opens the island's own page from wherever the card stands, which is what the
    // strip's gear does and what the app entry asks the running island for.
    void openSettings();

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
    std::function<void(double fraction)> onKeyboard;
    // One of the island's own settings moved: the switch the page says, and where it
    // went. The window writes it and reads the file back, which is what answers.
    std::function<void(Pref, bool)> onPref;
    std::function<void(int days)> onShelfDays;
    // The pill on the island's own page, which asks for news of a newer island.
    std::function<void()> onCheckUpdates;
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
        Toggle,
        Days,
    };

    // A rail the card's ink can be dragged along: the record's place, the screen's
    // light, the keys' light, the machine's sound. One mechanism rather than four,
    // because they are the same gesture and must feel the same.
    struct Rail {
        ui::RectF box;
        int which = 0; // 0 seek, 1 brightness, 2 volume, 3 keyboard light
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
    void buildFocus();
    void buildReminders();
    void buildShelf();
    void buildCalendar();
    void buildControls();
    void buildSystem();
    void buildSettings();
    // The parts more than one page is made of. Each returns where the page's own
    // content can start below it.
    double buildHeader(std::optional<Glyph> trailing, const std::string &name,
                       ui::Color tint,
                       const std::string &count, const std::string &action, const ui::RectF &page,
                       double s, double came);
    void buildStepper(const std::string &name, int value, const ui::RectF &box, double s,
                      double came, int which);
    // One line of the System page: its name, what it reads, and how full it is. The
    // reading is passed as words rather than as a number because a line of memory says
    // gigabytes and a line of battery says percent.
    void buildMeter(const std::string &name, double value, const std::string &reading,
                    const ui::RectF &box, double s, double came);
    // Where the pointer is along the rail being held, and the ink for that share.
    double railAt(double x) const;
    void showRail(double at);
    // One slider: its word, its mark, its track, the part of it filled, the knob, and
    // the number it stands at. The rail is what the pointer drags, and it is registered
    // so the release knows which of the machine's dials to turn.
    void buildRail(const std::string &name, const ui::RectF &box, Glyph sign, double value,
                   int which, double s, double came);
    // One switch: the pill that says which way it is, at the right hand end of the cell,
    // with the whole cell answering to the pointer. The page writes its own word.
    void buildSwitch(Pref which, bool on, const ui::RectF &box, double s, double came);
    void buildRows(const std::vector<std::string> &rows, const std::string &placeholder,
                   const ui::RectF &page, double s, double came, bool checks);
    // A page the card moves to, whether by one of the strip's tiles or by the gear. The
    // window is told either way, because each page asks for a width of its own.
    void showPage(Tab picked);
    // Which way one of the island's own switches stands, as the file last said.
    bool holds(Pref one) const;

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
    Prefs m_prefs;
    // The release line on the island's own page, as words the window chose.
    std::string m_version;
    std::string m_releaseAction;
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
    // Which page each tile above stands for, in the order they were drawn. A switch on the
    // island's own page can take a tile out of the strip, so the two are not the design's
    // list and a press has to be read against what is actually there.
    std::vector<Tab> m_shown;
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
    // Where the card was before the gear opened its own page, which is where the cross
    // in that page's corner takes it back to.
    Tab m_return = Tab::Music;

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
