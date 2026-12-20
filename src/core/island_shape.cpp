// SPDX-License-Identifier: BSD-3-Clause

#include "core/island_shape.h"

#include <algorithm>
#include <cmath>

namespace cutefish::isle {

namespace {

// A quarter circle as a cubic: the standard approximation, which stays within
// 0.02% of the true arc and lands exactly on both endpoints.
constexpr double kKappa = 0.5522847498307933;

struct Vec
{
    double x;
    double y;
};

// `fromDir` and `toDir` are unit tangents along the direction of travel, so
// the control points sit one kappa-radius out from each end.
void addQuarter(ui::Path &path, ui::PointF from, ui::PointF to, Vec fromDir, Vec toDir, double radius)
{
    if (radius <= 0.001) {
        path.lineTo(to);
        return;
    }
    const ui::PointF first {from.x + fromDir.x * radius * kKappa,
                            from.y + fromDir.y * radius * kKappa};
    const ui::PointF second {to.x - toDir.x * radius * kKappa, to.y - toDir.y * radius * kKappa};
    path.cubicTo(first, second, to);
}

} // namespace

double clampedShoulder(const IslandShape &shape)
{
    const double w = shape.size.width;
    const double h = shape.size.height;
    if (shape.pill || w <= 0 || h <= 0)
        return 0;
    return std::clamp(shape.shoulder, 0.0, std::min({shape.radius, h / 2, w / 4}));
}

ui::RectF islandBody(const IslandShape &shape)
{
    if (shape.size.width <= 0 || shape.size.height <= 0)
        return {};
    const double s = clampedShoulder(shape);
    return {s, 0, std::max(0.0, shape.size.width - 2 * s), shape.size.height};
}

ui::Path islandOutline(const IslandShape &shape)
{
    const double w = shape.size.width;
    const double h = shape.size.height;
    if (w <= 0 || h <= 0)
        return {};

    ui::Path path;
    if (shape.pill) {
        path.addRoundedRect({0, 0, w, h}, shape.radius, shape.radius);
        return path;
    }

    const double s = clampedShoulder(shape);
    const double left = s;
    const double right = w - s;
    const double r = std::min(std::min(shape.radius, h / 2), (right - left) / 2);

    path.moveTo(0, 0);
    path.lineTo(w, 0);
    addQuarter(path, {w, 0}, {right, s}, {-1, 0}, {0, 1}, s);
    path.lineTo(right, h - r);
    addQuarter(path, {right, h - r}, {right - r, h}, {0, 1}, {-1, 0}, r);
    path.lineTo(left + r, h);
    addQuarter(path, {left + r, h}, {left, h - r}, {-1, 0}, {0, -1}, r);
    path.lineTo(left, s);
    addQuarter(path, {left, s}, {0, 0}, {0, -1}, {-1, 0}, s);
    path.close();
    return path;
}

ui::Path islandRim(const IslandShape &shape)
{
    const double w = shape.size.width;
    const double h = shape.size.height;
    if (w <= 0 || h <= 0)
        return {};
    if (shape.pill)
        return islandOutline(shape);

    const double s = clampedShoulder(shape);
    const double left = s;
    const double right = w - s;
    const double r = std::min(std::min(shape.radius, h / 2), (right - left) / 2);

    // The same travel as the outline, from the right end of the top line, and never
    // along that line: it stops at either end of it, where the screen begins.
    ui::Path path;
    path.moveTo(w, 0);
    addQuarter(path, {w, 0}, {right, s}, {-1, 0}, {0, 1}, s);
    path.lineTo(right, h - r);
    addQuarter(path, {right, h - r}, {right - r, h}, {0, 1}, {-1, 0}, r);
    path.lineTo(left + r, h);
    addQuarter(path, {left + r, h}, {left, h - r}, {-1, 0}, {0, -1}, r);
    path.lineTo(left, s);
    addQuarter(path, {left, s}, {0, 0}, {0, -1}, {-1, 0}, s);
    return path;
}

} // namespace cutefish::isle
