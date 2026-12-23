// SPDX-License-Identifier: BSD-3-Clause

#include "island/companion_ink.h"

#include <algorithm>

#include "core/metrics.h"
#include "ui/painter.h"
#include "ui/path.h"

namespace cutefish::isle {

void paintCompanion(ui::Painter &painter, const ui::RectF &band, double left,
                    const CompanionEyes::Look &look, double scale, ui::Color ink)
{
    if (look.alpha <= 0.004)
        return;

    const double eyeW = companion::kEyeWidth * scale;
    const double eyeH = companion::kEyeHeight * scale;
    const double gap = companion::kEyeGap * scale;
    const double middle = band.y + band.height / 2.0 + look.bob * scale;
    const ui::Color white = ink.withAlpha(ink.a / 255.0 * look.alpha);
    const double radius = companion::kEyeRadius * scale;

    for (int which = 0; which < 2; ++which) {
        const double x = left + which * (eyeW + gap) + look.glance * scale;
        if (look.arched) {
            // ^ ^: an arc over the eye's own box rather than a filled one. The line is
            // heavier than the hairlines the card is drawn with, because the pair has to
            // read as a face from across a desk rather than as a mark.
            const ui::RectF box {x - scale, middle - eyeH * 0.42, eyeW + 2 * scale, eyeH * 0.9};
            ui::Path arc;
            // The toolkit's angles run the other way to the screen's, so the arc that
            // crowns the eye — and not the one that hollows under it — sweeps back.
            arc.arcTo(box, 180.0, -180.0);
            painter.strokePath(arc, white, std::max(1.2, 1.7 * scale), ui::LineCap::Round,
                               ui::LineJoin::Round);
            continue;
        }
        // A blink is the eye's own height changing, not its ink fading: the floor keeps a
        // shut eye a lid rather than a gap in the band.
        const double tall = std::max(1.2 * scale, eyeH * look.openness);
        painter.fillRoundedRect({x, middle - tall / 2.0, eyeW, tall},
                                std::min(radius, tall / 2.0), white, ui::Corners::Continuous);
    }
}

} // namespace cutefish::isle
