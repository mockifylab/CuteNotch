// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <memory>
#include <string>

#include "base/signal.h"
#include "base/timer.h"
#include "core/island_layout.h"
#include "core/media_watcher.h"
#include "core/notch_config.h"
#include "core/notch_service.h"
#include "ui/window.h"

namespace cutefish::ui {
class TrustedConnection;
}

namespace cutefish::isle {

class IslandView;

// The island on screen: one window along the output's top edge, centred on it,
// stacked above the menu bar, and exactly as tall as that bar while it is closed.
// Its size comes from IslandLayout, so what is drawn, what the compositor was asked
// for, and where it goes all move together.
//
// Being placed, and being above the bar, is the session's shell's doing: the window
// is made on the trusted connection the session hands over. Without one nothing is
// mapped, and the notch keeps serving its settings rather than drawing an island in
// the wrong layer.
class IslandWindow
{
public:
    IslandWindow(NotchConfig &config, NotchService &service, ui::TrustedConnection *trusted);
    ~IslandWindow();

    IslandWindow(const IslandWindow &) = delete;
    IslandWindow &operator=(const IslandWindow &) = delete;

    // Maps the island on the output of that name, which is a wl_output name from
    // TrustedConnection::outputs(). False when there is no shell to place it with.
    bool open(const std::string &outputName);
    bool isOpen() const { return m_window != nullptr; }

    // The clock, which is all the closed band shows.
    void setClock(const std::string &text);

    IslandState state() const { return m_layout.state(); }
    // What the pointer does, split out so a test can drive the states without one.
    void pointerEntered();
    void pointerLeft();
    void tapped();

private:
    // What the page changed, taken as the island's own bounds and material.
    void applySettings();
    // Listens to the players, or stops: the page's media switch decides both.
    void followMedia();
    void setState(IslandState state);
    // One frame of spring motion; ends the timer once the shape has landed.
    void tick();
    // Asks for the box and the place, then draws the ink into it.
    void commit();

    NotchConfig &m_config;
    NotchService &m_service;
    ui::TrustedConnection *m_trusted = nullptr;
    IslandLayout m_layout;

    std::unique_ptr<ui::Window> m_window;
    IslandView *m_view = nullptr;
    base::Timer m_frame;
    base::Timer m_dwell;
    cutefish::base::Subscription m_follow;

    // The music, while the page says the island may show it.
    std::unique_ptr<MediaWatcher> m_media;
    cutefish::base::Subscription m_mediaChanged;

    ui::SizeF m_box {0, 0};
    bool m_hidden = false;
};

} // namespace cutefish::isle
