// SPDX-License-Identifier: BSD-3-Clause

#include "island/island_window.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>
#include <string>
#include <utility>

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
    followMedia();
}

IslandWindow::~IslandWindow()
{
    m_frame.stop();
    m_dwell.stop();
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

    m_layout.setState(m_hidden ? IslandState::Rest : IslandState::Compact);
    m_layout.snap();
    reserveRoom(m_layout.box());
    commit();
    followMedia();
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

void IslandWindow::setClock(const std::string &text)
{
    if (m_view)
        m_view->setClock(text);
}

void IslandWindow::pointerEntered()
{
    if (m_hidden || !m_config.peek())
        return;
    // The dwell is the design's: passing through a corner is not a request.
    m_dwell.setSingleShot(true);
    m_dwell.onTimeout = [this] { setState(IslandState::Peek); };
    m_dwell.start(std::chrono::milliseconds(state::kHoverRestMs));
}

void IslandWindow::pointerLeft()
{
    if (m_hidden)
        return;
    m_dwell.setSingleShot(true);
    // A card the user opened stays open; what only hover raised goes back to the bar.
    const IslandState back = m_layout.state() == IslandState::Expanded ? IslandState::Expanded
                                                                       : IslandState::Compact;
    m_dwell.onTimeout = [this, back] {
        if (m_layout.state() != IslandState::Expanded)
            setState(back);
    };
    m_dwell.start(std::chrono::milliseconds(state::kLeaveCloseMs));
}

void IslandWindow::tapped()
{
    if (m_hidden)
        return;
    m_dwell.stop();
    setState(m_layout.state() == IslandState::Expanded ? IslandState::Compact : IslandState::Expanded);
}

void IslandWindow::applySettings()
{
    m_layout.setSettings(m_config.values());
    const bool wasHidden = m_hidden;
    m_hidden = !m_config.enabled();
    if (wasHidden != m_hidden)
        setState(m_hidden ? IslandState::Rest : IslandState::Compact);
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
    });
    if (m_view)
        m_view->setNowPlaying(m_media->current());
}

void IslandWindow::setState(IslandState state)
{
    if (m_layout.state() == state)
        return;
    m_layout.setState(state);
    // The room is asked for before the ink moves into it, so one configure covers
    // the whole animation. Asking first is also what keeps the ink on screen: the
    // card is clipped to the surface, and the box the ink is centred in is already
    // the one it is growing towards.
    if (m_window && m_box != m_layout.box())
        reserveRoom(m_layout.box());
    commit();
    m_frame.start(kFrame);
}

void IslandWindow::tick()
{
    const bool moving = m_layout.advance(kFrameSeconds);
    if (!m_window)
        return;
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
    if (moving)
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
    // The ink hangs from the top edge and stays centred across the box as it grows.
    m_view->setGeometry({offset.x, 0, shape.size.width, shape.size.height});

    // The outline the compositor blurs behind, in the window's own coordinates.
    const ui::Path outline = islandOutline(shape).translated(offset.x, 0);
    m_window->setBodyShape(outline);
    m_window->setBackgroundBlur({offset.x, 0, shape.size.width, shape.size.height}, material::kBlurRadius);
    m_window->setBackgroundBlurShape(outline);

    const double glass = std::clamp(m_config.glass(), 0.0, 1.0);
    m_view->setGlass(glass);
    if (glass <= 0.01) {
        m_window->setBackgroundGlass(std::nullopt);
    } else {
        ui::GlassMaterial material;
        // More glass is more of the desktop showing through, and a softer image.
        material.blurSigma = 1.2 + 4.0 * glass;
        material.tintAlpha = 0.06 + 0.34 * (1.0 - glass);
        material.rim = material::kRimWidth;
        m_window->setBackgroundGlass(material);
    }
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
