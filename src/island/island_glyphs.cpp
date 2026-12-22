// SPDX-License-Identifier: BSD-3-Clause

#include "island/island_glyphs.h"

#include <algorithm>
#include <cmath>

#include "base/transform.h"
#include "ui/painter.h"
#include "ui/path.h"

namespace cutefish::isle {

namespace {

// Everything is drawn on a 24 by 24 grid and put where it is asked for, so the same
// marks serve the strip's small tabs and the transport's larger ones without a
// second set of measurements.
//
// A mark is written in grid units and laid into the box by the pen, never by hand:
// a path drawn straight at the painter arrives at twenty four pixels wide whatever
// box it was meant to fill.
struct Pen {
    ui::RectF box;
    double scale = 1.0;
    ui::Color ink;
    double line = 1.7;

    // The grid's unit axes onto the box, so one place covers every mark.
    base::AffineTransform at() const { return {scale, 0, 0, scale, box.x, box.y}; }
    ui::Path place(const ui::Path &grid) const { return grid.transformed(at()); }

    // The stroke the design asks for, thickened with the glyph so a small mark does
    // not turn to a hairline. It is a width in the box's units, not the grid's: the
    // path is placed before it is drawn, and a stroke does not ride along with it.
    double stroke() const { return std::max(1.0, line * scale); }

    void fill(const ui::Path &grid, ui::Painter &painter) const
    {
        painter.fillPath(place(grid), ink);
    }
    void stroke(const ui::Path &grid, ui::Painter &painter, double times = 1.0) const
    {
        painter.strokePath(place(grid), ink, stroke() * times, ui::LineCap::Round,
                           ui::LineJoin::Round);
    }
    void dot(ui::Painter &painter, double cx, double cy, double radius) const
    {
        ui::Path round;
        round.addEllipse({cx - radius, cy - radius, radius * 2, radius * 2});
        fill(round, painter);
    }
    void bar(ui::Painter &painter, double px, double py, double w, double h,
             double round = 0.9) const
    {
        ui::Path block;
        block.addRoundedRect({px, py, w, h}, round, round);
        fill(block, painter);
    }
};

// A mark's own path, so each case says what it draws and nothing about where.
template <typename Write>
ui::Path of(Write &&write)
{
    ui::Path path;
    write(path);
    return path;
}

} // namespace

void drawGlyph(ui::Painter &painter, Glyph glyph, const ui::RectF &requested, ui::Color ink,
               double weight)
{
    if (requested.width <= 0 || requested.height <= 0)
        return;
    // Square, centred, and never larger than the shorter axis: a round mark given a
    // wide box stays round rather than turning into an oval.
    const double side = std::min(requested.width, requested.height);
    const Pen pen {{requested.x + (requested.width - side) / 2.0,
                    requested.y + (requested.height - side) / 2.0, side, side},
                   side / 24.0,
                   ink,
                   weight};

    switch (glyph) {
    case Glyph::MusicNote: {
        // Two heads, two stems and the beam that joins them, which is the shape a
        // pair of eighth notes makes and the one the design uses for the record.
        pen.stroke(of([&](ui::Path &p) {
            p.moveTo(9.2, 17.4);
            p.lineTo(9.2, 5.6);
            p.lineTo(19.4, 3.4);
            p.lineTo(19.4, 15.2);
        }), painter, 0.78);
        pen.bar(painter, 4.6, 14.6, 5.2, 4.4, 2.2);
        pen.bar(painter, 14.8, 12.4, 5.2, 4.4, 2.2);
        break;
    }
    case Glyph::Bell: {
        pen.fill(of([&](ui::Path &p) {
            p.moveTo(5.6, 16.4);
            p.cubicTo(5.6, 16.4, 7.0, 14.6, 7.0, 11.4);
            p.cubicTo(7.0, 7.6, 9.2, 5.6, 12.0, 5.6);
            p.cubicTo(14.8, 5.6, 17.0, 7.6, 17.0, 11.4);
            p.cubicTo(17.0, 14.6, 18.4, 16.4, 18.4, 16.4);
            p.close();
        }), painter);
        pen.bar(painter, 4.4, 16.4, 15.2, 1.8, 0.9);
        pen.dot(painter, 12.0, 19.6, 1.5);
        break;
    }
    case Glyph::Stopwatch: {
        ui::Path ring;
        ring.addEllipse({4.6, 6.6, 14.8, 14.8});
        pen.stroke(ring, painter);
        pen.bar(painter, 11.1, 2.0, 1.8, 2.6, 0.9);
        pen.bar(painter, 15.4, 3.0, 2.6, 1.4, 0.7);
        pen.stroke(of([&](ui::Path &p) {
            p.moveTo(12.0, 14.0);
            p.lineTo(12.0, 10.4);
            p.moveTo(12.0, 14.0);
            p.lineTo(14.6, 14.0);
        }), painter, 0.85);
        break;
    }
    case Glyph::CheckSquare: {
        ui::Path box;
        box.addRoundedRect({4.2, 4.2, 15.6, 15.6}, 4.6, 4.6);
        pen.stroke(box, painter);
        pen.stroke(of([&](ui::Path &p) {
            p.moveTo(8.2, 12.2);
            p.lineTo(10.8, 14.8);
            p.lineTo(15.8, 9.4);
        }), painter, 0.85);
        break;
    }
    case Glyph::TrayDown: {
        pen.stroke(of([&](ui::Path &p) {
            p.moveTo(4.4, 13.6);
            p.lineTo(4.4, 18.0);
            p.cubicTo(4.4, 19.6, 5.6, 20.4, 7.0, 20.4);
            p.lineTo(17.0, 20.4);
            p.cubicTo(18.4, 20.4, 19.6, 19.6, 19.6, 18.0);
            p.lineTo(19.6, 13.6);
        }), painter);
        pen.stroke(of([&](ui::Path &p) {
            p.moveTo(12.0, 3.6);
            p.lineTo(12.0, 13.4);
            p.moveTo(12.0, 13.4);
            p.lineTo(8.6, 10.0);
            p.moveTo(12.0, 13.4);
            p.lineTo(15.4, 10.0);
        }), painter, 0.85);
        break;
    }
    case Glyph::Calendar: {
        ui::Path frame;
        frame.addRoundedRect({3.8, 5.4, 16.4, 15.0}, 3.4, 3.4);
        pen.stroke(frame, painter);
        pen.bar(painter, 3.8, 9.0, 16.4, 1.5, 0.4);
        pen.stroke(of([&](ui::Path &p) {
            p.moveTo(8.0, 3.6);
            p.lineTo(8.0, 7.0);
            p.moveTo(16.0, 3.6);
            p.lineTo(16.0, 7.0);
        }), painter, 0.8);
        pen.dot(painter, 8.6, 13.6, 1.0);
        pen.dot(painter, 12.0, 13.6, 1.0);
        pen.dot(painter, 15.4, 13.6, 1.0);
        pen.dot(painter, 8.6, 17.0, 1.0);
        pen.dot(painter, 12.0, 17.0, 1.0);
        break;
    }
    case Glyph::Gauge: {
        ui::Path dial;
        dial.arcTo({4.2, 6.0, 15.6, 15.6}, 205.0, -130.0);
        pen.stroke(dial, painter);
        pen.stroke(of([&](ui::Path &p) {
            p.moveTo(12.0, 14.6);
            p.lineTo(15.8, 10.2);
        }), painter, 0.85);
        pen.dot(painter, 12.0, 15.0, 1.3);
        break;
    }
    case Glyph::Meter: {
        // Four bars, tallest in the middle, which is the design's own idle shape.
        const double heights[4] = {7.0, 13.0, 10.0, 16.0};
        for (int i = 0; i < 4; ++i)
            pen.bar(painter, 4.0 + i * 4.2, 20.0 - heights[i], 2.6, heights[i], 1.3);
        break;
    }
    case Glyph::Gear: {
        // A cog rather than a sun: the teeth are wide capsules rooted inside the ring's
        // line, so they merge with it, and the ring is heavier than the rest of the card's
        // strokes. Thin rays with a gap before them read as a star at this size, which is
        // what the first cut of this mark did.
        ui::Path hub;
        hub.addEllipse({5.9, 5.9, 12.2, 12.2});
        pen.stroke(hub, painter, 1.5);
        for (int i = 0; i < 8; ++i) {
            const double a = (i * 45.0 + 22.5) * 3.14159265358979 / 180.0;
            pen.stroke(of([&](ui::Path &p) {
                p.moveTo(12.0 + std::cos(a) * 5.0, 12.0 + std::sin(a) * 5.0);
                p.lineTo(12.0 + std::cos(a) * 8.5, 12.0 + std::sin(a) * 8.5);
            }), painter, 2.1);
        }
        break;
    }
    case Glyph::Search: {
        ui::Path glass;
        glass.addEllipse({4.6, 4.6, 10.8, 10.8});
        pen.stroke(glass, painter);
        pen.stroke(of([&](ui::Path &p) {
            p.moveTo(14.6, 14.6);
            p.lineTo(19.4, 19.4);
        }), painter, 1.0);
        break;
    }
    case Glyph::Trash: {
        pen.stroke(of([&](ui::Path &p) {
            p.moveTo(5.6, 7.4);
            p.lineTo(18.4, 7.4);
            p.moveTo(9.4, 4.4);
            p.lineTo(14.6, 4.4);
            p.moveTo(8.6, 4.4);
            p.lineTo(8.6, 7.4);
            p.moveTo(15.4, 4.4);
            p.lineTo(15.4, 7.4);
        }), painter, 0.85);
        pen.stroke(of([&](ui::Path &p) {
            p.moveTo(7.0, 7.4);
            p.lineTo(7.9, 19.4);
            p.cubicTo(8.0, 20.2, 8.7, 20.6, 9.4, 20.6);
            p.lineTo(14.6, 20.6);
            p.cubicTo(15.3, 20.6, 16.0, 20.2, 16.1, 19.4);
            p.lineTo(17.0, 7.4);
        }), painter, 0.85);
        break;
    }
    case Glyph::Sort: {
        const double widths[3] = {15.0, 11.0, 7.0};
        for (int i = 0; i < 3; ++i)
            pen.bar(painter, 4.6, 7.0 + i * 5.0, widths[i], 1.8, 0.9);
        break;
    }
    case Glyph::Link: {
        ui::Path one;
        one.arcTo({3.6, 8.4, 10.4, 7.2}, 130.0, 190.0);
        pen.stroke(one, painter, 0.85);
        ui::Path two;
        two.arcTo({10.0, 8.4, 10.4, 7.2}, 310.0, 190.0);
        pen.stroke(two, painter, 0.85);
        break;
    }
    case Glyph::Picture: {
        ui::Path frame;
        frame.addRoundedRect({3.6, 5.0, 16.8, 14.0}, 3.0, 3.0);
        pen.stroke(frame, painter, 0.85);
        pen.dot(painter, 8.6, 9.6, 1.5);
        pen.stroke(of([&](ui::Path &p) {
            p.moveTo(5.0, 17.6);
            p.lineTo(9.6, 12.6);
            p.lineTo(13.0, 16.0);
            p.lineTo(15.4, 13.6);
            p.lineTo(19.0, 17.6);
        }), painter, 0.85);
        break;
    }
    case Glyph::Document: {
        pen.stroke(of([&](ui::Path &p) {
            p.moveTo(6.4, 3.6);
            p.lineTo(13.6, 3.6);
            p.lineTo(18.4, 8.4);
            p.lineTo(18.4, 20.4);
            p.lineTo(6.4, 20.4);
            p.close();
        }), painter, 0.85);
        pen.stroke(of([&](ui::Path &p) {
            p.moveTo(13.6, 3.6);
            p.lineTo(13.6, 8.4);
            p.lineTo(18.4, 8.4);
        }), painter, 0.7);
        break;
    }
    case Glyph::ChevronLeft:
    case Glyph::ChevronRight: {
        const bool left = glyph == Glyph::ChevronLeft;
        pen.stroke(of([&](ui::Path &p) {
            p.moveTo(left ? 14.0 : 10.0, 6.0);
            p.lineTo(left ? 9.4 : 14.6, 12.0);
            p.lineTo(left ? 14.0 : 10.0, 18.0);
        }), painter, 0.9);
        break;
    }
    case Glyph::Plus:
    case Glyph::Minus: {
        pen.stroke(of([&](ui::Path &p) {
            p.moveTo(5.4, 12.0);
            p.lineTo(18.6, 12.0);
            if (glyph == Glyph::Plus) {
                p.moveTo(12.0, 5.4);
                p.lineTo(12.0, 18.6);
            }
        }), painter, 0.95);
        break;
    }
    case Glyph::Play: {
        pen.fill(of([&](ui::Path &p) {
            p.moveTo(8.0, 5.4);
            p.lineTo(18.4, 12.0);
            p.lineTo(8.0, 18.6);
            p.close();
        }), painter);
        break;
    }
    case Glyph::Pause: {
        pen.bar(painter, 7.6, 5.4, 3.0, 13.2, 1.5);
        pen.bar(painter, 13.4, 5.4, 3.0, 13.2, 1.5);
        break;
    }
    case Glyph::Prev:
    case Glyph::Next: {
        const bool next = glyph == Glyph::Next;
        const auto tri = [&](double point, double back) {
            pen.fill(of([&](ui::Path &p) {
                p.moveTo(back, 6.2);
                p.lineTo(point, 12.0);
                p.lineTo(back, 17.8);
                p.close();
            }), painter);
        };
        tri(next ? 17.6 : 6.4, next ? 9.0 : 15.0);
        tri(next ? 11.0 : 13.0, next ? 2.4 : 21.6);
        break;
    }
    case Glyph::Pin: {
        ui::Path head;
        head.addRoundedRect({7.4, 4.0, 9.2, 8.4}, 3.0, 3.0);
        pen.fill(head, painter);
        pen.stroke(of([&](ui::Path &p) {
            p.moveTo(12.0, 12.4);
            p.lineTo(12.0, 20.0);
        }), painter, 0.85);
        break;
    }
    case Glyph::Chat: {
        ui::Path bubble;
        bubble.addRoundedRect({4.0, 5.2, 16.0, 11.6}, 4.4, 4.4);
        pen.fill(bubble, painter);
        pen.fill(of([&](ui::Path &p) {
            p.moveTo(8.0, 16.0);
            p.lineTo(8.0, 19.8);
            p.lineTo(12.0, 16.0);
            p.close();
        }), painter);
        break;
    }
    case Glyph::Headphones: {
        ui::Path band;
        // Angles run the other way here: 180 is the left and a negative sweep
        // climbs through the top, which is where the band belongs.
        band.arcTo({4.4, 6.4, 15.2, 13.2}, 180.0, -180.0);
        pen.stroke(band, painter);
        pen.bar(painter, 3.6, 12.4, 4.2, 8.2, 2.1);
        pen.bar(painter, 16.2, 12.4, 4.2, 8.2, 2.1);
        break;
    }
    case Glyph::Check: {
        pen.stroke(of([&](ui::Path &p) {
            p.moveTo(5.0, 12.6);
            p.lineTo(9.8, 17.4);
            p.lineTo(19.0, 6.8);
        }), painter, 1.1);
        break;
    }
    case Glyph::Disc: {
        ui::Path outer;
        outer.addEllipse({3.6, 3.6, 16.8, 16.8});
        pen.stroke(outer, painter, 0.85);
        pen.dot(painter, 12.0, 12.0, 2.2);
        break;
    }
    case Glyph::Sun: {
        ui::Path core;
        core.addEllipse({8.8, 8.8, 6.4, 6.4});
        pen.fill(core, painter);
        for (int i = 0; i < 8; ++i) {
            const double a = i * 45.0 * 3.14159265358979 / 180.0;
            pen.stroke(of([&](ui::Path &p) {
                p.moveTo(12.0 + std::cos(a) * 8.4, 12.0 + std::sin(a) * 8.4);
                p.lineTo(12.0 + std::cos(a) * 10.9, 12.0 + std::sin(a) * 10.9);
            }), painter, 0.9);
        }
        break;
    }
    case Glyph::Speaker: {
        pen.fill(of([&](ui::Path &p) {
            p.moveTo(3.8, 9.8);
            p.lineTo(7.4, 9.8);
            p.lineTo(11.4, 5.4);
            p.lineTo(11.4, 18.6);
            p.lineTo(7.4, 14.2);
            p.lineTo(3.8, 14.2);
            p.close();
        }), painter);
        // One arc of sound, bulging out from the cone's mouth.
        pen.stroke(of([&](ui::Path &p) { p.arcTo({12.4, 7.8, 8.4, 8.4}, 62.0, -124.0); }),
                   painter, 0.95);
        break;
    }
    case Glyph::Clipboard: {
        ui::Path board;
        board.addRoundedRect({5.0, 4.6, 14.0, 16.4}, 3.0, 3.0);
        pen.stroke(board, painter, 0.85);
        pen.bar(painter, 9.0, 3.0, 6.0, 3.4, 1.5);
        break;
    }
    case Glyph::Close: {
        pen.stroke(of([&](ui::Path &p) {
            p.moveTo(6.4, 6.4);
            p.lineTo(17.6, 17.6);
            p.moveTo(17.6, 6.4);
            p.lineTo(6.4, 17.6);
        }), painter, 0.95);
        break;
    }
    case Glyph::Keyboard: {
        // A slab with a row of keys over the space bar, which is the keyboard's own
        // light rather than a piano: the mark the controls page carries for it.
        ui::Path slab;
        slab.addRoundedRect({2.6, 7.6, 18.8, 9.4}, 2.8, 2.8);
        pen.stroke(slab, painter, 0.85);
        for (int i = 0; i < 4; ++i)
            pen.dot(painter, 6.9 + i * 3.4, 11.0, 0.95);
        pen.bar(painter, 8.0, 13.5, 8.0, 1.7, 0.85);
        break;
    }
    case Glyph::Sliders: {
        // Two rails with their handles at different points along them, which is what
        // a page of levels is.
        pen.bar(painter, 3.4, 7.8, 17.2, 1.7, 0.85);
        pen.bar(painter, 3.4, 14.6, 17.2, 1.7, 0.85);
        pen.dot(painter, 9.0, 8.6, 2.4);
        pen.dot(painter, 15.8, 15.4, 2.4);
        break;
    }
    case Glyph::ArrowDown:
    case Glyph::ArrowUp: {
        // Drawn rather than typed: the card is at the mercy of whatever face the desktop
        // was set to, and an arrow is not one of the glyphs it promises.
        const bool down = glyph == Glyph::ArrowDown;
        const double tip = down ? 18.2 : 5.8;
        const double foot = down ? 5.6 : 18.4;
        const double barb = down ? 12.8 : 11.2;
        pen.stroke(of([&](ui::Path &p) {
            p.moveTo(12.0, foot);
            p.lineTo(12.0, tip);
            p.moveTo(7.4, barb);
            p.lineTo(12.0, tip);
            p.lineTo(16.6, barb);
        }), painter, 0.9);
        break;
    }
    case Glyph::Island: {
        // The screen's top edge and the pill hanging from it, which is the island
        // itself: the mark the application is named for.
        pen.stroke(of([&](ui::Path &p) {
            p.moveTo(2.4, 6.4);
            p.lineTo(6.6, 6.4);
            p.moveTo(17.4, 6.4);
            p.lineTo(21.6, 6.4);
        }), painter, 0.8);
        pen.bar(painter, 6.6, 6.4, 10.8, 6.2, 3.1);
        break;
    }
    case Glyph::Grid: {
        // Four plates, which is what the card's pages are: a set of things the island
        // is allowed to hold.
        for (const double corner : {4.4, 14.2})
            for (const double other : {4.4, 14.2})
                pen.bar(painter, corner, other, 5.4, 5.4, 1.8);
        break;
    }
    case Glyph::Cloud: {
        // A cloud with the arrow coming down out of it, because the page asks a
        // repository for a release rather than sending one up.
        pen.stroke(of([&](ui::Path &p) {
            p.arcTo({6.2, 8.0, 7.4, 7.4}, 250.0, 140.0);
            p.arcTo({10.4, 6.6, 8.4, 8.4}, 200.0, 120.0);
            p.lineTo(18.2, 14.6);
            p.lineTo(6.2, 14.6);
        }), painter, 0.85);
        pen.stroke(of([&](ui::Path &p) {
            p.moveTo(12.0, 12.4);
            p.lineTo(12.0, 19.6);
            p.moveTo(8.8, 16.4);
            p.lineTo(12.0, 19.6);
            p.lineTo(15.2, 16.4);
        }), painter, 0.85);
        break;
    }
    case Glyph::Info: {
        // A ring with the dot over the stem, which is what the page says about the
        // island rather than about a setting.
        ui::Path ring;
        ring.addEllipse({4.2, 4.2, 15.6, 15.6});
        pen.stroke(ring, painter, 0.85);
        pen.dot(painter, 12.0, 8.6, 1.15);
        pen.bar(painter, 11.0, 11.0, 2.0, 6.0, 1.0);
        break;
    }
    }
}

} // namespace cutefish::isle
