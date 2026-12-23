// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/clipboard_store.h"
#include "core/island_layout.h"
#include "core/island_shape.h"
#include "core/media_watcher.h"
#include "core/notification_store.h"
#include "island/companion_eyes.h"
#include "island/companion_ink.h"
#include "island/island_glyphs.h"
#include "ui/image.h"
#include "ui/view.h"

namespace cutefish::ui {
class Label;
class Painter;
} // namespace cutefish::ui

namespace cutefish::isle {

// What the card's strip switches between, in the order the design puts them left to
// right along the card's top edge. The island's settings are not among them: the gear at
// the strip's right hand end opens the settings application instead of a page, because a
// form of switches and steppers drawn in the card's room is one nobody can fill in. What
// is among them is the island's own summary — what it is called, and what it has up and
// running — which is a page rather than a form.
enum class Tab {
    Music,
    Focus,
    Notifications,
    Shelf,
    Calendar,
    Controls,
    System,
    // The island's own affairs, at the strip's right hand end: what it is called, what
    // version, and which of its parts are actually up and running.
    Overview,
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
    // The root filesystem, in the machine's own bytes: what is held and what there is. Both
    // stay at nothing when the disk could not be opened, which the page says as dashes.
    double diskUsed = 0.0;
    double diskTotal = 0.0;
    // The processor's temperature in degrees, or -1 when the kernel has no sensor the island is
    // willing to call the machine's own. A board sensor and a drive sensor are not this number.
    double thermal = -1.0;
    // Whether the sink is muted, and what the compositor's night light says: `nightLight`
    // is whether the display can be warmed at all, `nightShift` whether it is. A pill for
    // either is drawn only when the machine has the thing to answer for.
    bool muted = false;
    bool nightLight = false;
    bool nightShift = false;
    // Whether the desktop's own do not disturb is on, and whether the desktop has one to
    // ask about. Where it does, the card's quiet pill says what the desktop says; where it
    // does not, the island's own state stands on its own.
    bool quiet = false;
    bool hasQuiet = false;
};

// What the island is rather than what the machine is: the Overview page's subject, and
// every part of it something the window can actually say. The card has no business
// guessing at these, so they arrive from outside like the telemetry does.
struct Features {
    // What the build was numbered, which is the same word the settings application and
    // the update checker use.
    std::string version = ISLE_NOTCH_VERSION;
    // The housing's own shape, which the page can turn the ears off without a reboot.
    bool concave = true;
    // Whether the compositor handed a geometry over. Without it the island draws where
    // it was put rather than where the screen's notch is, and says so.
    bool placed = false;
    // The band's height, which the menu bar owns and the island only matches.
    double bandHeight = 0.0;
    // The corner the page asked for.
    double cornerRadius = 0.0;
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
    // What the island itself is set to, for its own page. The switches the card can
    // reach are in Prefs; the rest of it the window reports.
    void setFeatures(const Features &came);
    const Features &features() const { return m_features; }
    // What the desktop's notification centre has said lately, read by the window and handed
    // over: the card's page has no business opening files of its own. Newest first.
    void setNotices(const std::vector<Notice> &came);
    // What the machine has held lately, the same arrangement: the shelf shows the desktop's
    // own history, and both halves of it come in one list because a row says which it is.
    void setClips(const std::vector<Clip> &came);
    // Which half of the shelf the page is on: 0 the words, 1 the files and pictures. It stays
    // as the pointer left it between openings, because a person who was looking for a file is
    // still looking for one.
    int shelfSegment() const { return m_shelfSegment; }
    void setShelfSegment(int which);

    // Which of the card's pages the island keeps, and how long the shelf holds what is
    // dropped on it. The settings are the application's affair; the card is told.
    struct Prefs {
        bool media = true;
        bool timers = true;
        bool shelf = true;
        bool peek = true;
        int shelfDays = 7;
    };
    void setPrefs(const Prefs &came);
    const Prefs &prefs() const { return m_prefs; }

    // The companion: the pair of eyes the band wears, and the welcome it stretches into
    // when the session comes back. Both are the band's own affair; a card never wears
    // them, and says so by taking the pair out of the way.
    void setEyes(bool on);
    bool eyes() const { return m_eyes.enabled(); }
    // What the pair is doing right now, which is the view's own affair but the island's
    // picture to judge, and whether the machine was used, which is what wakes them.
    CompanionEyes::Look look() const { return m_eyes.look(); }
    void noteActivity() { m_eyes.noteActivity(); }
    // The pair blink and lean the way asked, which is what the band says as the card opens
    // (left) and once it has finished closing (right). Asked of the window, which is the one
    // that knows which way the housing is going.
    void reactEyes(int way);
    // Whether the band still has something to draw, which is what keeps a window awake
    // at its own slow beat rather than at the springs' fast one.
    bool eyesAwake() const;
    void setWelcoming(bool on);
    bool welcoming() const { return m_welcome; }

    // Whether the island is showing the card rather than the band.
    bool showsCard() const;
    // Whether the card's ink has something of its own still moving, which is what keeps
    // the window drawing frames after the springs have landed.
    bool inkMoving() const { return m_pill < 1.0; }
    // Whether what is up is the band: not the card, and not the tab either, which is too
    // short to wear the pair. The only shape the eyes are awake on.
    bool onBand() const;
    Tab tab() const { return m_tab; }
    void setTab(Tab tab);

    // The Focus page's own state, which the card keeps rather than the settings:
    // it is a timer, not a preference.
    bool focusRunning() const { return m_running; }
    int focusMinutes() const { return m_minutes; }

    // Do not disturb, which the desktop owns where it has it: with it on the island stops
    // coming up on its own. The card still opens when it is asked for, because being told to
    // stay shut is not what the switch says. Setting this is for the window, which hears the
    // desktop move; pressing the pill is what asks, through `onQuiet`.
    bool quiet() const { return m_quiet; }
    void setQuiet(bool on);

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
    // The quick toggles, each asking the machine for the one thing it can actually be
    // asked: the sink's mute, the compositor's night light, and the island's own companion.
    std::function<void()> onMute;
    std::function<void()> onNightShift;
    std::function<void(bool on)> onEyes;
    // Do not disturb, which the window is told about because it is the window that decides
    // whether the band comes up on its own.
    std::function<void(bool on)> onQuiet;
    // The strip's gear, which asks for the island's own application rather than a page:
    // the card has no room for the switches, and says nothing about what opens.
    std::function<void()> onSettings;
    std::function<void(Tab)> onTabPicked;
    // A row of the shelf, which asks for the thing to be put back: the text goes on the
    // clipboard, the file is opened where it lives. The card hands over what the row holds so
    // the window does not have to keep its own copy of the list to know what was pressed.
    std::function<void(const std::string &text, const std::string &path, bool file)>
            onClipPicked;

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
        Clip,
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
    // The band's own words: the welcome the session says coming back, and the z a
    // sleepy pair lets go of. Both are text, so both go through the pool.
    void buildBand();
    // The pair, drawn straight from their state: they are awake when there is no card to
    // build, so they cannot ride the lists the card's ink is made of.
    void paintEyes(ui::Painter &painter);
    void buildMusic();
    void buildFocus();
    void buildNotices();
    void buildShelf();
    void buildCalendar();
    void buildControls();
    // One quick toggle: its mark, its word and the little switch that says where it
    // stands. Returns the row it took, so the grid can be struck from what is left.
    void buildSwitch(const std::string &name, Glyph sign, bool on, int which,
                     const ui::RectF &box, double s, double came);
    void buildSystem();
    void buildOverview();
    // The parts more than one page is made of. Each returns where the page's own
    // content can start below it.
    double buildHeader(std::optional<Glyph> trailing, const std::string &name,
                       ui::Color tint,
                       const std::string &count, const std::string &action, const ui::RectF &page,
                       double s, double came);
    void buildStepper(const std::string &name, int value, const ui::RectF &box, double s,
                      double came, int which);
    // Where the pointer is along the rail being held, and the ink for that share.
    double railAt(double x) const;
    void showRail(double at);
    // One slider: its word, its mark, its track, the part of it filled, the knob, and
    // the number it stands at. The rail is what the pointer drags, and it is registered
    // so the release knows which of the machine's dials to turn.
    void buildRail(const std::string &name, const ui::RectF &box, Glyph sign, double value,
                   int which, double s, double came);
    void buildRows(const std::vector<std::string> &rows, const std::string &placeholder,
                   const ui::RectF &page, double s, double came, bool checks);
    // A page the card moves to, whether by one of the strip's tiles or by the gear. The
    // window is told either way, because each page asks for a width of its own.
    void showPage(Tab picked);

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
    // A picture the shelf is holding, decoded once at the block's size and kept until the
    // list moves: the card rebuilds its ink every frame, and a file is not something to
    // re-read for that. Null when the file cannot be read, which is cached too.
    ui::Image thumbFor(const std::string &path);
    void tickFocus(double seconds);

    IslandShape m_shape;
    NowPlaying m_media;
    Telemetry m_telemetry;
    Features m_features;
    Prefs m_prefs;
    // The pair, and whether the band is stretched for the welcome. Neither is the card's
    // business: a card takes the pair out of the way rather than wearing them.
    CompanionEyes m_eyes;
    bool m_welcome = false;
    // Where the pair is drawn, which the band's words decide: a welcome is centred as one
    // thing — the pair, its gap, and the word — so the eyes have to be told where they went
    // rather than kept in the middle of a band that now holds a sentence.
    double m_eyesLeft = 0.0;
    ui::Image m_cover;
    std::vector<double> m_wave;
    // The load as it has read lately, oldest first, which is the System page's sparkline.
    // Kept here rather than in the window because it is ink: the card is the only thing
    // that shows it, and a page nobody has opened needs no history of its own.
    std::vector<double> m_cpu;
    // What the centre has said, as the window read it. Kept here because it is ink: the
    // page is the only thing that shows it.
    std::vector<Notice> m_notices;
    std::vector<Clip> m_clips;
    // Which of the shelf's rows is which entry, for the half of them the page is showing.
    // Rebuilt with the page, because a segment change moves them.
    std::vector<size_t> m_clipSlots;
    // The pictures among them, decoded at the block's size, newest last. Kept beside the
    // list rather than in it because the list is what the window hands over, and an image
    // is the card's own affair.
    std::vector<std::pair<std::string, ui::Image>> m_thumbs;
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
    // The strip's active pill, which travels between the tiles rather than appearing on
    // the one the pointer picked. Both ends are kept as shares of the strip's own width,
    // which is the only way a pill can survive a card whose sides move while it is in
    // flight: the tile it left and the tile it is aimed at are measured again every frame.
    double m_pillFrom = 0;
    double m_pillWideFrom = 0;
    double m_pillTo = 0;
    double m_pillWideTo = 0;
    double m_pill = 1.0;
    // Which tile the pill is on its way to, which is what says a new ask came in.
    Tab m_pillTab = Tab::Music;
    bool m_pillSeen = false;

    // The Focus page's timer.
    int m_minutes = 25;
    int m_break = 5;
    double m_left = 25 * 60.0;
    bool m_running = false;
    // Do not disturb, which the card's own quick toggle turns over.
    bool m_quiet = false;
    // Which month the calendar is on, and which half of the shelf is showing.
    int m_monthShift = 0;
    int m_shelfSegment = 0;

    Pressed m_press = Pressed::Nothing;
    int m_pressIndex = -1;
    int m_rail = -1;
};

} // namespace cutefish::isle
