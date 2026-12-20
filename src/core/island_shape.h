// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "ui/geometry.h"
#include "ui/path.h"

namespace cutefish::isle {

// The island's outline: square to the screen edge at the top, pinched in by a
// concave shoulder on each side, and rounded at the bottom. The shoulder is
// what makes it read as cut out of the display rather than as a floating card.
struct IslandShape
{
    // The whole ink box, top left at the window's origin.
    ui::SizeF size {0, 0};
    // Bottom corner radius.
    double radius = 0;
    // Concave flare radius at the top; 0 for none.
    double shoulder = 0;
    // A pill floats free of the edge and rounds all four corners instead.
    bool pill = false;
};

// A shoulder that the box can actually carry: no wider than the corner it
// joins, no taller than half the island, and not so wide that the two of them
// meet in the middle.
double clampedShoulder(const IslandShape &shape);

// The outline in the shape's own coordinates, empty for a degenerate box.
ui::Path islandOutline(const IslandShape &shape);

// The outline with the line along its top left off: the two shoulders, the two sides
// and the floor. Every edge the island has itself rather than shares with the screen,
// which is what a stroke of it lights. A pill floats free of the edge, so all four of
// its sides are its own and it comes back whole.
ui::Path islandRim(const IslandShape &shape);

// The body edges at the bottom of the flare, inside the ink box.
ui::RectF islandBody(const IslandShape &shape);

} // namespace cutefish::isle
