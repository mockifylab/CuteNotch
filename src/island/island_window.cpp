// SPDX-License-Identifier: BSD-3-Clause

#include "island/island_window.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/dbus.h"
#include "core/metrics.h"
#include "island/island_view.h"
#include "ui/application.h"

namespace cutefish::isle {

namespace {

// A frame at the display's usual rate; the springs clamp a long one themselves.
constexpr auto kFrame = std::chrono::milliseconds(16);
constexpr double kFrameSeconds = 0.016;

// How long to keep drawing after asking for a room the compositor has not granted
// yet, so a configure that lands late still gets its ink centred on it.
constexpr int kRoomGraceFrames = 10;

// How often the machine is asked what it is doing. The card's System page is a
// readout, not a monitor, and one a second is more than enough for that.
constexpr auto kMachine = std::chrono::seconds(1);

double firstNumber(const std::string &line, size_t skip)
{
    size_t at = line.find_first_of("0123456789", skip);
    if (at == std::string::npos)
        return -1;
    return std::stod(line.substr(at));
}

// The share of one core's worth of load the machine is under, and the share of its
// memory held. Nothing there gives -1, which the page reads as no reading.
double cpuShare()
{
    std::fstream load("/proc/loadavg");
    if (!load.is_open())
        return -1;
    std::string line;
    std::getline(load, line);
    const double one = firstNumber(line, 0);
    if (one < 0)
        return -1;
    std::fstream cpus("/proc/cpuinfo");
    int cores = 0;
    std::string each;
    while (std::getline(cpus, each))
        if (each.rfind("processor", 0) == 0)
            ++cores;
    if (cores <= 0)
        cores = 1;
    return std::clamp(one / cores, 0.0, 1.0);
}

double memoryShare()
{
    std::fstream mem("/proc/meminfo");
    if (!mem.is_open())
        return -1;
    double total = 0, free_ = 0;
    std::string line;
    while (std::getline(mem, line)) {
        if (line.rfind("MemTotal:", 0) == 0)
            total = firstNumber(line, 9);
        else if (line.rfind("MemAvailable:", 0) == 0)
            free_ = firstNumber(line, 13);
    }
    if (total <= 0 || free_ < 0)
        return -1;
    return std::clamp((total - free_) / total, 0.0, 1.0);
}

// The first battery the machine has, and whether it is on its charger.
void readBattery(int &percent, bool &charging)
{
    percent = -1;
    charging = false;
    std::fstream supplies("/sys/class/power_supply");
    // No directory listing without a filesystem helper, so the usual names are
    // tried: the driver decides which of them exists.
    for (const char *name : {"BAT0", "BAT1", "BAT", "USB"}) {
        const std::string base = std::string("/sys/class/power_supply/") + name;
        std::fstream cap(base + "/capacity");
        if (!cap.is_open())
            continue;
        int value = -1;
        cap >> value;
        if (value < 0)
            continue;
        std::fstream kind(base + "/type");
        std::string type;
        std::getline(kind, type);
        if (type == "Battery") {
            percent = std::clamp(value, 0, 100);
            std::fstream state(base + "/status");
            std::string now;
            std::getline(state, now);
            charging = now == "Charging";
            return;
        }
    }
}

std::string readNetwork()
{
    // The first interface carrying a cable or holding a connection, which is what
    // the card has to say about it.
    for (const char *name : {"wlan0", "wlp2s0", "eth0", "enp0s31f6"}) {
        std::fstream state(std::string("/sys/class/net/") + name + "/operstate");
        if (!state.is_open())
            continue;
        std::string now;
        std::getline(state, now);
        if (now == "up")
            return name;
    }
    return {};
}

// The screen's light, which the compositor's services daemon serves to anything on
// the session bus: the same door its own control centre opens. Both the reading and
// the setting are percents, so the card's slider holds one of those. -1 when there is
// no display to dim.
double readBrightness()
{
    auto *bus = cutefish::base::dbus::Connection::session();
    if (!bus)
        return -1;
    const cutefish::base::dbus::Proxy lights(bus, "org.cutefish.Services",
                                             "/org/cutefish/Services/Brightness",
                                             "org.cutefish.Services.Brightness");
    const int now = lights.property<std::int32_t>("brightness").value_or(-1);
    if (now < 0)
        return -1;
    return std::clamp(double(now) / 100.0, 0.0, 1.0);
}

void writeBrightness(double fraction)
{
    auto *bus = cutefish::base::dbus::Connection::session();
    if (!bus)
        return;
    const cutefish::base::dbus::Proxy lights(bus, "org.cutefish.Services",
                                             "/org/cutefish/Services/Brightness",
                                             "org.cutefish.Services.Brightness");
    // Awaited rather than sent: the card reads the number back on the same gesture,
    // and the daemon has the new one by the time it replies.
    lights.call("setValue", std::int32_t(std::lround(std::clamp(fraction, 0.0, 1.0) * 100)));
}

// The machine's sound. Nothing on the bus owns it here, so the card goes through the
// same tool a person would type: a fixed command with a number this file formatted,
// run once a gesture rather than once a frame.
double readVolume()
{
    FILE *out = popen("wpctl get-volume @DEFAULT_AUDIO_SINK@ 2>/dev/null", "r");
    if (!out)
        return -1;
    std::string line;
    char each[256];
    while (fgets(each, sizeof each, out))
        line += each;
    pclose(out);
    const size_t at = line.find("Volume:");
    if (at == std::string::npos)
        return -1;
    const double value = firstNumber(line, at + 7);
    return value < 0 ? -1 : std::clamp(value, 0.0, 1.0);
}

void writeVolume(double fraction)
{
    char command[128];
    std::snprintf(command, sizeof command, "wpctl set-volume @DEFAULT_AUDIO_SINK@ %.3f 2>/dev/null",
                  std::clamp(fraction, 0.0, 1.0));
    std::system(command);
}

} // namespace

IslandWindow::IslandWindow(NotchConfig &config, NotchService &service)
    : m_config(config)
    , m_service(service)
{
    m_layout.setSettings(config.values());
    // The band is the menu bar's height, which is what the settings page reads out.
    m_service.setMenuBarHeight(int(bar::kHeight));
    m_hidden = !config.enabled();
    m_follow = config.changed.connect([this](std::string) { applySettings(); });

    m_frame.onTimeout = [this] { tick(); };
    m_watch.onTimeout = [this] { watchMachine(); };
    followMedia();
}

IslandWindow::~IslandWindow()
{
    m_frame.stop();
    m_dwell.stop();
    m_watch.stop();
    m_follow.reset();
    m_screens.reset();
    m_mediaChanged.reset();
    m_media.reset();
    m_view = nullptr;
    m_window.reset();
}

bool IslandWindow::open(const std::string &screenName)
{
    m_screen = screenName;
    if (!aimAt(screenName))
        return false;

    m_window = std::make_unique<ui::Window>();
    m_window->setTitle("Isle Notch");
    m_window->setSkipTaskbar(true);
    m_window->setUserResizable(false);
    // The island draws its own silhouette, so the compositor neither clips it to a
    // rounded rectangle nor casts a shadow for it.
    m_window->setCastsShadow(false);
    m_window->setAlwaysOnTop(true);
    m_window->setLevel(ui::WindowLevel::AboveDock);
    // The island hangs from the middle of its output, so a resize of any state is a
    // resize about that middle. Asking the compositor to anchor the centre is what
    // keeps the band in place while the card around it grows and shrinks, which no
    // amount of repositioning from here could match frame for frame.
    m_window->setResizeAroundCenter(true);
    m_window->setBackgroundColor(ui::Color {0, 0, 0, 0});
    m_window->setContentView(std::make_unique<ui::View>());

    m_view = m_window->contentView()->addChild<IslandView>();
    m_view->onEntered = [this] { pointerEntered(); };
    m_view->onLeft = [this] { pointerLeft(); };
    m_view->onTapped = [this] { tapped(); };
    // The card's own controls, which ask the player the island is watching and
    // nothing else: what comes back is the same signal the card already follows.
    m_view->onPlayPause = [this] {
        if (m_media)
            m_media->playPause();
    };
    m_view->onSkip = [this](bool next) {
        if (m_media)
            m_media->skip(next);
    };
    m_view->onSeek = [this](double fraction) {
        if (!m_media)
            return;
        const NowPlaying &now = m_media->current();
        if (now.lengthUs <= 0)
            return;
        m_media->seekBy(std::int64_t(fraction * double(now.lengthUs)) - now.positionUs);
    };
    // The two rails the machine answers to. Each writes, then reads the number back,
    // so the knob rests where the display or the sink actually landed rather than
    // where the drag happened to let go.
    m_view->onBrightness = [this](double fraction) {
        writeBrightness(fraction);
        watchMachine();
    };
    m_view->onVolume = [this](double fraction) {
        writeVolume(fraction);
        watchMachine();
    };
    // A tab the card picked is a page becoming another, and each page asks for its
    // own room, so the card morphs into the new size through the same two springs
    // that open it. The room is asked for first, as everywhere else, so one
    // configure covers the whole of the change.
    m_view->onTabPicked = [this](Tab picked) {
        setCardExtent(picked);
        if (m_hidden)
            return;
        if (m_window && m_box != m_layout.box())
            reserveRoom(m_layout.box());
        commit();
        m_frame.start(kFrame);
    };

    setCardExtent(m_view->tab());
    m_layout.setState(m_hidden ? IslandState::Rest : IslandState::Compact);
    m_layout.snap();
    reserveRoom(m_layout.box());
    commit();
    followMedia();
    watchMachine();
    m_watch.start(kMachine);
    // The compositor only says where the island ended up once it has put it there,
    // which is the moment the place is worth asking for again.
    m_window->onScreenPositionChanged = [this] { commit(); };
    m_window->show();
    commit();
    m_window->setInputTransparent(m_hidden);
    m_window->setOpacity(m_hidden ? 0.0 : 1.0);

    // A monitor that comes, goes or moves takes the island with its own, so the
    // band keeps hanging from the top edge of the screen it was opened on.
    if (auto *app = ui::Application::instance()) {
        m_screens = app->screensChanged.connect([this, screenName] {
            if (!aimAt(screenName) || !m_window)
                return;
            reserveRoom(m_layout.box());
            commit();
        });
    }
    return true;
}

// The room the window holds on screen. Asking for it is a request rather than an
// order: the compositor configures a window back to the size it already knows, and
// the toolkit keeps that size unless the window's own limits rule it out. So both
// limits travel with the resize, which is also what tells the compositor the island
// grew. Without them the band keeps the width it mapped with while the ink moves to
// the middle of a card's room, and only its right edge is left on screen.
void IslandWindow::reserveRoom(ui::SizeF box)
{
    m_box = box;
    m_grace = kRoomGraceFrames;
    m_window->setMinimumSize(box);
    m_window->setMaximumSize(box);
    m_window->resize(box);
}

// The screen's own size, not the work area: the bar's strip is exactly where the
// island goes. False when the session has no screen of that name, which leaves the
// layout on whatever it last knew.
bool IslandWindow::aimAt(const std::string &screenName)
{
    auto *app = ui::Application::instance();
    if (!app)
        return false;
    const auto screens = app->screens();
    if (screens.empty())
        return false;

    const ui::Application::Screen *chosen = &screens.front();
    for (const auto &screen : screens) {
        if (screen.name == screenName)
            chosen = &screen;
    }
    m_layout.setOutput({chosen->geometry.width, chosen->geometry.height},
                       {chosen->geometry.x, chosen->geometry.y});
    return true;
}

void IslandWindow::setClock(const std::string &clock, const std::string &day)
{
    if (!m_view)
        return;
    m_view->setDate(day);
    m_view->setTime(clock);
}

// The card's System page reads what the machine says rather than what the design
// shows, so an idle machine draws an idle gauge.
void IslandWindow::watchMachine()
{
    if (!m_view)
        return;
    Telemetry came;
    came.cpu = std::max(0.0, cpuShare());
    came.memory = std::max(0.0, memoryShare());
    readBattery(came.battery, came.charging);
    came.network = readNetwork();
    came.brightness = readBrightness();
    came.volume = readVolume();
    m_view->setTelemetry(came);
}

void IslandWindow::pointerEntered()
{
    if (m_hidden || !m_config.peek())
        return;
    // The dwell is the design's: passing through a corner is not a request. Hover
    // opens the whole card — there is no half-way look to come through.
    m_dwell.setSingleShot(true);
    m_dwell.onTimeout = [this] {
        if (m_layout.state() != IslandState::Expanded)
            setState(IslandState::Expanded);
    };
    m_dwell.start(std::chrono::milliseconds(state::kHoverRestMs));
}

void IslandWindow::pointerLeft()
{
    if (m_hidden)
        return;
    m_dwell.setSingleShot(true);
    // A card the user tapped stays open until they tap it shut; what only hover
    // raised goes back to the band.
    m_dwell.onTimeout = [this] {
        if (!m_pinned)
            setState(IslandState::Compact);
    };
    m_dwell.start(std::chrono::milliseconds(state::kLeaveCloseMs));
}

void IslandWindow::tapped()
{
    if (m_hidden)
        return;
    m_dwell.stop();
    m_pinned = m_layout.state() != IslandState::Expanded;
    setState(m_pinned ? IslandState::Expanded : IslandState::Compact);
}

void IslandWindow::applySettings()
{
    m_layout.setSettings(m_config.values());
    const bool wasHidden = m_hidden;
    m_hidden = !m_config.enabled();
    if (wasHidden != m_hidden) {
        m_pinned = false;
        setState(m_hidden ? IslandState::Rest : IslandState::Compact);
    }
    if (m_window) {
        m_window->setOpacity(m_hidden ? 0.0 : 1.0);
        // Off is off: nothing to see, and the pointer goes through to the bar.
        m_window->setInputTransparent(m_hidden);
    }
    followMedia();
}

// The page's media switch decides whether the island listens to the players at
// all: off leaves the card to the clock.
void IslandWindow::followMedia()
{
    if (!m_config.media()) {
        m_mediaChanged.reset();
        m_media.reset();
        if (m_view)
            m_view->setNowPlaying({});
        return;
    }
    if (m_media)
        return;
    m_media = std::make_unique<MediaWatcher>();
    if (!m_media->start()) {
        // No session bus to listen on: the card stays on the clock.
        m_media.reset();
        return;
    }
    m_mediaChanged = m_media->changed.connect([this] {
        if (m_view)
            m_view->setNowPlaying(m_media->current());
        // A track that starts while the card is already open needs the frames back,
        // since nothing else is asking for them.
        if (m_media->current().playing && m_layout.state() == IslandState::Expanded)
            m_frame.start(kFrame);
    });
    if (m_view)
        m_view->setNowPlaying(m_media->current());
}

// Which page the card is on decides how much of the screen it takes. The table is
// the design's own, in the order of the strip.
void IslandWindow::setCardExtent(Tab picked)
{
    const size_t count = sizeof(state::kCardWidthShares) / sizeof(state::kCardWidthShares[0]);
    const size_t which = size_t(picked);
    m_layout.setCardExtent(state::kCardWidthShares[which < count ? which : count - 1]);
}

void IslandWindow::setState(IslandState state)
{
    if (m_layout.state() == state)
        return;
    // The card opens on the record, wherever the last look left it. Before the room
    // is asked for, because each page is a width of its own and the animation is
    // measured against the room it lands in.
    if (state == IslandState::Expanded && m_view && m_view->tab() != Tab::Music) {
        m_view->setTab(Tab::Music);
        setCardExtent(Tab::Music);
    }
    m_layout.setState(state);
    // The room is asked for before the ink moves into it, so one configure covers
    // the whole animation. Asking first is also what keeps the ink on screen: the
    // card is clipped to the surface, and the box the ink is centred in is already
    // the one it is growing towards.
    //
    // Only ever grown, though. A closing card is still the card's ink for the
    // half-second its springs take, and a room cut back to the band at once clips the
    // ink off mid-move and drags the window's position with the resize; tick hands
    // the room back when everything has landed, which is the only moment it is safe.
    const ui::SizeF want = m_layout.box();
    if (m_window && (want.width > m_box.width || want.height > m_box.height))
        reserveRoom(want);
    commit();
    m_frame.start(kFrame);
}

void IslandWindow::tick()
{
    const bool moving = m_layout.advance(kFrameSeconds);
    if (!m_window)
        return;
    // The ink has its own clock once it is on screen: the playhead and the bars
    // move whether or not the housing still is.
    if (m_view)
        m_view->advanceInk(kFrameSeconds);
    // The room keeps up with the ink the moment it is exceeded, which is what the
    // spring's overshoot needs, and is only given back once everything has come to
    // rest so a closing card never clips the way down.
    const ui::SizeF want = m_layout.box();
    if (want.width > m_box.width || want.height > m_box.height)
        reserveRoom(want);
    else if (!moving && m_box != want)
        reserveRoom(want);
    commit();
    // The room asked for is not yet the room held until the configure says so, and
    // the ink has to be centred on the one that arrives rather than the one hoped
    // for; a few more frames cover the round trip.
    if (m_box != m_window->size() && m_grace > 0) {
        --m_grace;
        return;
    }
    // A card with a track in it keeps drawing after the springs have landed, which
    // is the only way its playhead moves; a closed one stops at once.
    const IslandState now = m_layout.state();
    // A card is the only thing that animates on its own: the playhead, the bars and
    // the focus timer. The band is still, and stops drawing at once.
    const bool live = now == IslandState::Expanded
            && !m_hidden && m_media && m_media->current().playing;
    if (moving || live)
        return;
    m_frame.stop();
    m_window->setInputTransparent(m_hidden);
}

void IslandWindow::commit()
{
    if (!m_window || !m_view)
        return;
    const IslandShape shape = m_layout.shape();
    // Everything is centred on the room the window actually holds rather than the one
    // it asked for: the two differ while a configure is in flight, and centring on the
    // wrong of them slides the island sideways mid-animation.
    const ui::SizeF room = m_window->size();
    const ui::PointF offset = m_layout.inkOffsetFor(room);
    m_view->setShape(shape);
    // The ink is measured against the width the page asked for rather than the one
    // mid-morph, so the icons hold their size while the rectangle's sides move.
    m_view->setRoom(double(m_layout.settings().expandedWidth));
    // The ink hangs from the top edge and stays centred across the box as it grows.
    m_view->setGeometry({offset.x, 0, shape.size.width, shape.size.height});

    // The outline the compositor clips to. Nothing is blurred behind the island and
    // nothing of the desktop shows through it: the housing is the screen's own black,
    // so the bar has no backdrop to bleed into.
    const ui::Path outline = islandOutline(shape).translated(offset.x, 0);
    m_window->setBodyShape(outline);
    m_view->setContentProgress(m_layout.contentProgress());
    // The place is asked for whenever the island is not where it belongs, which is
    // the middle of its output flush with its top edge: a request made before the
    // window is mapped goes nowhere, and the compositor places a window of its own
    // accord until told otherwise. Measured across the middle rather than the corner
    // so a resize in flight, which moves the corner and not the island, asks for
    // nothing; the centre anchor is what carries the island through it.
    const ui::PointF at = m_layout.originFor(room);
    const double middle = at.x + room.width / 2.0;
    const auto here = m_window->screenPosition();
    const bool astray = !here || std::abs(here->x + room.width / 2.0 - middle) > 1.0
            || std::abs(here->y - at.y) > 1.0;
    const bool moved = here && (!m_seen
            || std::abs(here->x - m_seen->x) > 1.0 || std::abs(here->y - m_seen->y) > 1.0);
    if (astray && (moved || !m_asked)) {
        m_asked = true;
        m_seen = here;
        m_placed = m_window->setScreenPosition(at);
    }
}

} // namespace cutefish::isle
