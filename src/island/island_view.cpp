// SPDX-License-Identifier: BSD-3-Clause

#include "island/island_view.h"

#include <algorithm>

#include "core/metrics.h"
#include "ui/event.h"
#include "ui/label.h"
#include "ui/painter.h"

namespace cutefish::isle {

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
}

void IslandView::setShape(const IslandShape &shape)
{
    m_shape = shape;
    setGeometry({0, 0, shape.size.width, shape.size.height});

    const ui::RectF area = contentRect();
    const ui::SizeF hint = m_clock->sizeHint();
    m_clock->setGeometry({area.x + (area.width - hint.width) / 2,
                          area.y + (area.height - hint.height) / 2, hint.width, hint.height});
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
    m_clock->setColor(ink::text(clamped));
    requestPaint();
}

void IslandView::setClock(const std::string &text)
{
    m_clock->setText(text);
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
}

} // namespace cutefish::isle
