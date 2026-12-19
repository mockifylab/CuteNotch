// SPDX-License-Identifier: BSD-3-Clause

#include "island/island_view.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

#include "core/metrics.h"
#include "ui/event.h"
#include "ui/label.h"
#include "ui/painter.h"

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
        const double cx = std::clamp(x, r, side - r);
        const double cy = std::clamp(y, r, side - r);
        return std::hypot(x - cx, y - cy) <= r;
    };

    ui::Image box(side, side);
    const uint32_t *from = came.bits();
    uint32_t *to = box.bits();
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
            // Two samples across each corner: enough for an edge the eye reads
            // as smooth at this size, cheap enough to do once per track.
            double cover = 0;
            for (int dy = 0; dy < 2; ++dy)
                for (int dx = 0; dx < 2; ++dx)
                    cover += inside(x + 0.5 + dx * 0.5 - 0.5, y + 0.5 + dy * 0.5 - 0.5) ? 1 : 0;
            const int sx = fromX + std::min(take - 1, int(double(x) * take / side));
            const int sy = fromY + std::min(take - 1, int(double(y) * take / side));
            const uint32_t word = from[size_t(sy) * came.width() + sx];
            to[size_t(y) * side + x]
                    = (word & 0x00ffffffu) | (uint32_t(std::lround(cover * 255.0 / 4.0)) << 24);
        }
    }
    return box;
}

} // namespace

IslandView::IslandView()
{
    setName("island");

    m_clock = addChild<ui::Label>();
    m_clock->setName("clock");
    m_clock->setFontFamily(type::kFamily);
    m_clock->setFontSize(type::kClock);
    m_clock->setWeight(type::kClockWeight);
    m_clock->setLetterSpacing(-0.15);
    // The minute digits must not shift the layout as they change.
    m_clock->setFontFeatures({{"tnum", 1}});
    m_clock->setColor(ink::text());
    m_clock->setElide(ui::Label::Elide::None);

    // The card's music: the track over the artist beside the cover, and how far
    // into it at either end of the rule.
    m_title = addChild<ui::Label>();
    m_title->setName("media-title");
    m_title->setFontFamily(type::kFamily);
    m_title->setFontSize(type::kSong);
    m_title->setWeight(600);
    m_title->setElide(ui::Label::Elide::Middle);

    m_artist = addChild<ui::Label>();
    m_artist->setName("media-artist");
    m_artist->setFontFamily(type::kFamily);
    m_artist->setFontSize(type::kPeekSubtitle);
    m_artist->setWeight(400);
    m_artist->setElide(ui::Label::Elide::Right);

    m_position = addChild<ui::Label>();
    m_position->setName("media-position");
    m_length = addChild<ui::Label>();
    m_length->setName("media-length");
    for (ui::Label *time : {m_position, m_length}) {
        time->setFontFamily(type::kFamily);
        time->setFontSize(type::kTime);
        time->setWeight(500);
        time->setLetterSpacing(0.1);
        time->setFontFeatures({{"tnum", 1}});
        time->setElide(ui::Label::Elide::None);
    }
    applyContentAlpha();
}

void IslandView::setShape(const IslandShape &shape)
{
    m_shape = shape;
    setGeometry({0, 0, shape.size.width, shape.size.height});

    const ui::RectF area = contentRect();
    layoutMedia(area);

    // The card gives the music the clock's place; the band and the peek carry the
    // time on their own.
    m_clock->setVisible(!showsMedia());
    if (m_clock->isVisible()) {
        const ui::SizeF hint = m_clock->sizeHint();
        m_clock->setGeometry({area.x + (area.width - hint.width) / 2,
                              area.y + (area.height - hint.height) / 2, hint.width, hint.height});
    }
    requestPaint();
}

void IslandView::setGlass(double amount)
{
    const double clamped = std::clamp(amount, 0.0, 1.0);
    if (clamped == m_glass)
        return;
    m_glass = clamped;
    requestPaint();
}

void IslandView::setContentAlpha(double alpha)
{
    const double clamped = alpha < 0 ? 0 : (alpha > 1 ? 1 : alpha);
    if (clamped == m_contentAlpha)
        return;
    m_contentAlpha = clamped;
    applyContentAlpha();
    requestPaint();
}

void IslandView::applyContentAlpha()
{
    m_clock->setColor(ink::text(m_contentAlpha));
    m_title->setColor(ink::text(m_contentAlpha));
    m_artist->setColor(ink::text(0.62 * m_contentAlpha));
    m_position->setColor(ink::text(0.5 * m_contentAlpha));
    m_length->setColor(ink::text(0.5 * m_contentAlpha));
}

void IslandView::setClock(const std::string &text)
{
    m_clock->setText(text);
}

void IslandView::setNowPlaying(const NowPlaying &media)
{
    const bool same = media.valid == m_media.valid && media.playing == m_media.playing
            && media.title == m_media.title && media.artist == m_media.artist
            && media.artUri == m_media.artUri && media.lengthUs == m_media.lengthUs
            && media.positionUs == m_media.positionUs;
    if (same)
        return;
    m_media = media;
    loadCover();
    // The block, the clock and the ink all hang off the shape, so one call moves
    // all three at once.
    setShape(m_shape);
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

void IslandView::pointerRelease(const ui::PointerEvent &event)
{
    if (event.button != ui::MouseButton::Left)
        return;
    if (onTapped)
        onTapped();
}

bool IslandView::showsMedia() const
{
    // The band and the peek have no room for the block: the clock keeps them.
    return m_media.valid && m_shape.size.height > state::kPeekHeight;
}

void IslandView::layoutMedia(const ui::RectF &area)
{
    const bool shows = showsMedia();
    for (ui::Label *label : {m_title, m_artist, m_position, m_length})
        label->setVisible(shows);
    if (!shows)
        return;

    m_title->setText(m_media.title);
    m_artist->setText(m_media.artist);
    m_position->setText(m_media.positionText());
    m_length->setText(m_media.lengthText());

    // The times and the rule own the bottom of the card; the cover and its text
    // are centred in what is left, so a tall card does not read as empty.
    const ui::SizeF at = m_position->sizeHint();
    const double rule = area.y + area.height - layout::kProgress;
    const double room = std::max(0.0, rule - layout::kProgressGap - at.height - area.y);
    const double side = std::min(layout::kCover, room);
    const ui::RectF art {area.x, area.y + (room - side) / 2, side, side};
    m_coverBox = art;

    const double column = std::max(0.0, area.x + area.width - art.x - art.width - layout::kCoverGap);
    const ui::SizeF titleHint = m_title->sizeHint();
    const ui::SizeF artistHint = m_artist->sizeHint();
    // The two lines sit against the cover's own height rather than floating in
    // the card, so a short title still reads as one block with the art.
    const double block = titleHint.height + 3 + artistHint.height;
    const double textY = art.y + (art.height - block) / 2;
    m_title->setGeometry({art.x + art.width + layout::kCoverGap, textY, column, titleHint.height});
    m_artist->setGeometry({art.x + art.width + layout::kCoverGap, textY + titleHint.height + 3, column,
                           artistHint.height});

    m_position->setGeometry({area.x, rule - layout::kProgressGap - at.height, at.width, at.height});
    const ui::SizeF whole = m_length->sizeHint();
    m_length->setGeometry({area.x + area.width - whole.width, rule - layout::kProgressGap - whole.height,
                           whole.width, whole.height});
}

void IslandView::loadCover()
{
    if (m_coverLoadedFor && *m_coverLoadedFor == m_media.artUri)
        return;
    m_coverLoadedFor = m_media.artUri;
    m_cover = {};
    const std::string path = localCoverPath(m_media.artUri);
    if (path.empty())
        return;
    // Twice the box, so the corners stay smooth at the display's scale. This is
    // the only moment the whole picture is in memory.
    const ui::Image came = ui::Image::fromFile(path);
    m_cover = roundedCover(came, int(layout::kCover * 2), layout::kCoverRadius * 2);
}

ui::RectF IslandView::contentRect() const{
    const ui::RectF body = islandBody(m_shape);
    // The signs keep two pixels of clear space to the band's edges; the corners
    // take their own bite out of the ends.
    const double inset = layout::kSignClear;
    const double shoulder = clampedShoulder(m_shape);
    const double left = shoulder > 0 ? shoulder : m_shape.radius;
    const double right = shoulder > 0 ? shoulder : m_shape.radius;
    return {body.x + std::min(left, body.width / 2) + inset, body.y + inset,
            std::max(0.0, body.width - 2 * inset - std::min(left, body.width / 2)
                            - std::min(right, body.width / 2)),
            std::max(0.0, body.height - 2 * inset)};
}

void IslandView::paint(ui::Painter &painter)
{
    const ui::Path outline = islandOutline(m_shape);
    if (outline.isEmpty())
        return;

    // The page's glass is how much of the desktop shows through the same shape. The
    // blur is the compositor's to draw, so the ink only thins a little: enough for
    // the blurred image to read, never enough to lose the cut-out silhouette.
    painter.fillPath(outline, material::kBlackFill.withAlpha(1.0 - 0.28 * m_glass));

    // The rim light lives inside the edge only: the outer half of the pen is
    // cut away, so the island keeps a hard silhouette against the desktop.
    const ui::Path ring =
            outline.stroked(material::kRimWidth).intersected(outline);
    if (!ring.isEmpty()) {
        const ui::RectF box {0, 0, m_shape.size.width, m_shape.size.height};
        painter.fillPath(ring, ui::LinearGradient::vertical(box, ink::text(material::kRimAlphaTop),
                                                            ink::text(material::kRimAlphaBottom)));
    }

    if (!showsMedia())
        return;

    const ui::RectF area = contentRect();
    const ui::RectF art = m_coverBox;
    const double corner = layout::kCoverRadius * (art.width / layout::kCover);
    if (!m_cover.isNull()) {
        painter.drawImage(m_cover, art);
    } else {
        // Nothing to show: a disc in the same square, so the text does not shift
        // when a track arrives without art.
        painter.fillRoundedRect(art, corner, ink::text(0.07 * m_contentAlpha));
        painter.fillEllipse({art.x + art.width * 0.22, art.y + art.height * 0.22, art.width * 0.56,
                             art.height * 0.56},
                            ink::text(0.16 * m_contentAlpha));
        painter.fillEllipse({art.x + art.width * 0.44, art.y + art.height * 0.44, art.width * 0.12,
                             art.height * 0.12},
                            ink::text(0.32 * m_contentAlpha));
    }

    // The rule the track rides, across the card's whole width.
    const ui::RectF rule {area.x, area.y + area.height - layout::kProgress, area.width,
                          layout::kProgress};
    painter.fillRoundedRect(rule, layout::kProgress / 2, ink::text(0.16 * m_contentAlpha));
    const double filled = std::clamp(m_media.progress(), 0.0, 1.0) * rule.width;
    if (filled > layout::kProgress)
        painter.fillRoundedRect({rule.x, rule.y, filled, rule.height}, layout::kProgress / 2,
                                ink::text(0.85 * m_contentAlpha));
}

} // namespace cutefish::isle
