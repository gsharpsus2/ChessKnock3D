#include "piece_art.hpp"

#include "piece_art_data.hpp"

#include <QColor>
#include <QPainter>
#include <QPainterPath>
#include <QTransform>

#include <array>
#include <cstddef>

using chess3d::Color;
using chess3d::PieceType;

namespace {

struct Outline {
    QPainterPath fill;  // silhouette in the unit square
    QPainterPath ink;   // black strokes in the unit square
};

// Builds a path from the generated data: per contour a point count, then x y pairs.
template <std::size_t N>
QPainterPath pathOf(const float (&data)[N]) {
    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);  // strokes are rings: the inner contour is a hole
    std::size_t i = 0;
    while (i < N) {
        const auto count = static_cast<std::size_t>(data[i++]);
        if (count == 0 || i + 2 * count > N) break;
        path.moveTo(data[i], data[i + 1]);
        for (std::size_t k = 1; k < count; ++k) {
            path.lineTo(data[i + 2 * k], data[i + 2 * k + 1]);
        }
        path.closeSubpath();
        i += 2 * count;
    }
    return path;
}

// Index follows PieceType: King, Queen, Rook, Bishop, Knight, Pawn.
const Outline& outlineOf(PieceType type) {
    using namespace chess3d::art;
    // clang-format off: one piece per line
    static const std::array<Outline, chess3d::kPieceTypeCount> outlines = {
        Outline{pathOf(kKingFill), pathOf(kKingInk)},
        Outline{pathOf(kQueenFill), pathOf(kQueenInk)},
        Outline{pathOf(kRookFill), pathOf(kRookInk)},
        Outline{pathOf(kBishopFill), pathOf(kBishopInk)},
        Outline{pathOf(kKnightFill), pathOf(kKnightInk)},
        Outline{pathOf(kPawnFill), pathOf(kPawnInk)},
    };
    // clang-format on
    return outlines[static_cast<std::size_t>(type)];
}

}  // namespace

void drawPieceArt(QPainter& p, const QRectF& rect, PieceType type, Color color) {
    const Outline& outline = outlineOf(type);

    QTransform toRect;
    toRect.translate(rect.left(), rect.top());
    toRect.scale(rect.width(), rect.height());
    QPainterPath fill = toRect.map(outline.fill);
    QPainterPath ink = toRect.map(outline.ink);
    fill.setFillRule(Qt::OddEvenFill);
    ink.setFillRule(Qt::OddEvenFill);

    const bool white = color == Color::White;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(white ? QColor(246, 240, 226) : QColor(36, 36, 44));
    p.drawPath(fill);
    p.setBrush(white ? QColor(35, 30, 25) : QColor(240, 240, 246));
    p.drawPath(ink);
    p.restore();
}
