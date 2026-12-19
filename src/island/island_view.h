// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <optional>
#include <string>

#include "core/island_shape.h"
#include "core/media_watcher.h"
#include "ui/image.h"
#include "ui/view.h"

namespace cutefish::ui {
class Label;
}

namespace cutefish::isle {

// The idle island's ink: the outline, its inner hairline, and the content kept
// clear of the flare and the round corners.
class IslandView : public ui::View
{
public:
    IslandView();

    void setShape(const IslandShape &shape);
    const IslandShape &shape() const { return m_shape; }

    // How much of the desktop shows through: the page's slider, where 0 is the
    // design's opaque black and 1 the island drawn as glass.
    void setGlass(double amount);

    // Fades the content without touching the ink, for a state change.
    void setContentAlpha(double alpha);
    void setClock(const std::string &text);

    // The card's music: the cover, the track, and how far into it. The band is
    // too short to hold it, so the clock keeps the closed island on its own.
    void setNowPlaying(const NowPlaying &media);

    // The body, inside the flare, with the corners' clear space taken off.
    ui::RectF contentRect() const;

    // The island is the pointer's target along the top edge: hover opens it and a
    // tap shows the card.
    std::function<void()> onEntered;
    std::function<void()> onLeft;
    std::function<void()> onTapped;

protected:
    void paint(ui::Painter &painter) override;
    bool acceptsPointer() const override { return true; }
    void pointerEnter() override;
    void pointerLeave() override;
    void pointerRelease(const ui::PointerEvent &event) override;

private:
    void layoutMedia(const ui::RectF &area);
    // The content's ink, dimmed by whatever fade the state change is carrying.
    void applyContentAlpha();
    // A card tall enough for the music, and music worth showing.
    bool showsMedia() const;
    void loadCover();

    IslandShape m_shape;
    ui::Label *m_clock = nullptr;
    ui::Label *m_title = nullptr;
    ui::Label *m_artist = nullptr;
    ui::Label *m_position = nullptr;
    ui::Label *m_length = nullptr;
    NowPlaying m_media;
    // Where the cover sits, laid out with the rest of the block: the ink draws
    // the picture into exactly that square.
    ui::RectF m_coverBox;
    // The cover, already shrunk to its box and rounded: the painter clips rects,
    // not shapes, so the corners go into the pixels instead.
    ui::Image m_cover;
    std::optional<std::string> m_coverLoadedFor;
    double m_contentAlpha = 1.0;
    double m_glass = 0.0;
};

} // namespace cutefish::isle
