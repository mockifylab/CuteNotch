// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <string>

#include "core/island_shape.h"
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

    // Fades the content without touching the ink, for a state change.
    void setContentAlpha(double alpha);
    void setClock(const std::string &text);

    // The body, inside the flare, with the corners' clear space taken off.
    ui::RectF contentRect() const;

protected:
    void paint(ui::Painter &painter) override;

private:
    IslandShape m_shape;
    ui::Label *m_clock = nullptr;
    double m_contentAlpha = 1.0;
};

} // namespace cutefish::isle
