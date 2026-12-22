// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "ui/geometry.h"

namespace cutefish::ui {
class Painter;
} // namespace cutefish::ui

namespace cutefish::isle {

// The island's marks and the settings application's, drawn rather than loaded: the
// card's tabs, its controls, the little state glyphs in its strip, and the sidebar's
// four doors. Each is designed on a 24 by 24 grid and scaled into whatever box it is
// given, so one set serves the band, the strip, the page's previews and the window
// without a file to install or a size to get wrong.
//
// They are strokes where the design draws with a line and fills where it draws a
// shape, which is why the weight travels with the call.
enum class Glyph {
    MusicNote,
    Bell,
    Stopwatch,
    CheckSquare,
    TrayDown,
    Calendar,
    Gauge,
    Meter,
    Gear,
    Search,
    Trash,
    Sort,
    Link,
    Picture,
    Document,
    ChevronLeft,
    ChevronRight,
    Plus,
    Minus,
    Play,
    Pause,
    Prev,
    Next,
    Pin,
    Chat,
    Headphones,
    Check,
    Disc,
    Sun,
    Speaker,
    Clipboard,
    Close,
    Keyboard,
    Sliders,
    ArrowDown,
    ArrowUp,
    // The settings application's own doors.
    Island,
    Grid,
    Cloud,
    Info,
};

// Draws the mark inside box, which it fills along its shorter axis so a wide box
// does not stretch a round glyph.
void drawGlyph(ui::Painter &painter, Glyph glyph, const ui::RectF &box, ui::Color ink,
               double weight = 1.7);

} // namespace cutefish::isle
