// SPDX-License-Identifier: BSD-3-Clause

#include "island/island_window.h"

#include <algorithm>
#include <chrono>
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
    m_window->setBackgroundColor(ui::Color {0, 0, 0, 0});
    m_window->setContentView(std::make_unique<ui::View>());

    m_view = m_window->contentView()->addChild<IslandView>();
    m_view->onEntered = [this] { pointerEntered(); };
    m_view->onLeft = [this] { pointerLeft(); };
    m_view->onTapped = [this] { tapped(); };

    m_layout.setState(m_hidden ? IslandState::Rest : IslandState::Compact);
    m_layout.snap();
    m_box = m_layout.box();
    m_window->resize(m_box);
    commit();
    followMedia();
    m_window->show();
    m_window->setInputTransparent(m_hidden);
    m_window->setOpacity(m_hidden ? 0.0 : 1.0);

    // A monitor that comes, goes or moves takes the island with its own, so the
    // band keeps hanging from the top edge of the screen it was opened on.
    if (auto *app = ui::Application::instance()) {
        m_screens = app->screensChanged.connect([this, screenName] {
            if (!aimAt(screenName) || !m_window)
                return;
            m_box = m_layout.box();
            m_window->resize(m_box);
            commit();
        });
    }
    return true;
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
    // While the shape moves the pointer goes through the box, so the strip the card
    // has not filled yet does not swallow a click meant for the bar.
    if (m_window)
        m_window->setInputTransparent(true);
    commit();
    // The room is asked for before the ink moves into it, so one configure covers
    // the whole animation.
    if (m_window && m_box != m_layout.box()) {
        m_box = m_layout.box();
        m_window->resize(m_box);
    }
    m_frame.start(kFrame);
}

void IslandWindow::tick()
{
    const bool moving = m_layout.advance(kFrameSeconds);
    commit();
    if (moving)
        return;
    m_frame.stop();
    // A card that closed hands its room back once the ink is inside it again.
    if (m_window && m_box != m_layout.box()) {
        m_box = m_layout.box();
        m_window->resize(m_box);
        m_window->setScreenPosition(m_layout.origin());
    }
    if (m_window)
        m_window->setInputTransparent(m_hidden);
}

void IslandWindow::commit()
{
    if (!m_window || !m_view)
        return;
    const IslandShape shape = m_layout.shape();
    const ui::PointF offset = m_layout.inkOffset();
    m_view->setShape(shape);
    // The ink hangs from the top edge and stays centred across the box as it grows.
    m_view->setGeometry({offset.x, 0, shape.size.width, shape.size.height});
    m_box = m_layout.box();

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
    m_placed = m_window->setScreenPosition(m_layout.origin());
}

} // namespace cutefish::isle
