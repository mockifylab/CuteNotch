// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "island/companion_eyes.h"
#include "ui/geometry.h"

namespace cutefish::ui {
class Painter;
} // namespace cutefish::ui

namespace cutefish::isle {

// The pair, drawn into the band they are worn on. One function for the island's own band and
// for the settings application's picture of it, so a blink cannot be one shape on the screen
// and another in the preview.
//
// `band` is the housing's box in the painter's own coordinates and `scale` is how much larger
// than the design's pixels it is drawn at — 1 for the island, more for a picture, since a band
// 28 pixels tall says nothing about a blink at the size a card can show one at. `left` is where
// the first eye starts: the middle of the band normally, and the beginning of a group when the
// welcome note is worn beside it.
void paintCompanion(ui::Painter &painter, const ui::RectF &band, double left,
                    const CompanionEyes::Look &look, double scale, ui::Color ink);

} // namespace cutefish::isle
