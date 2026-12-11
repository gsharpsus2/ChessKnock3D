#include "move_planes.hpp"

#include "piece_art.hpp"

#include <QEvent>
#include <QFont>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>

#include <array>
#include <cstddef>
#include <functional>
#include <optional>

using chess3d::Coord;

namespace {

constexpr int kCell = 15;                          // one board square in pixels
constexpr int kMaxSize = chess3d::kClassicSize;    // planes are laid out for the largest board
constexpr int kEdge = 14;                          // room left of each plane for its row coordinates
constexpr int kEdgeBottom = 11;                    // room below each plane for its column coordinates
constexpr int kSlot = kEdge + kMaxSize * kCell;    // width of a plane slot; smaller boards sit at its left
constexpr int kBoardGap = 8;                       // horizontal gap between neighbouring planes
constexpr int kLabel = 16;                         // caption above each plane
constexpr int kRowGap = 8;
constexpr int kTitle = 24;                         // title line at the top
constexpr int kColumns = 4;                        // 4 plane slots per row
constexpr int kRows = 3;                           // rows 1-2: the level planes; row 3: the vertical sections
constexpr int kSectionTile = 2 * kColumns;         // the sections always start on row 3
constexpr int kRowHeight = kLabel + kSlot + kRowGap;
constexpr int kHeight = kTitle + kRows * kRowHeight + 4;

enum Mark : unsigned char { None, Quiet, Capture };

using CellOf = std::function<std::optional<Coord>(int col, int row)>;  // row counts up from the bottom

// One plane of the panel: its caption, the board cell under each square, and the coordinate
// printed at each column and row (colName takes the column, rowName takes the row counted from the bottom).
// cellOf is empty when the plane is not shown (a section without a selected piece).
struct Tile {
    QString caption;
    CellOf cellOf;
    std::function<QString(int)> colName;
    std::function<QString(int)> rowName;
};

// "−4", "+3", "0": a signed number with a true minus sign.
QString signedText(int value) {
    if (value == 0) return QStringLiteral("0");
    return (value > 0 ? QStringLiteral("+") : QStringLiteral("−")) + QString::number(value > 0 ? value : -value);
}

QString fileText(int x) { return QString(QChar('a' + x)); }      // x: a, b, c...
QString rankText(int y) { return QString::number(y + 1); }       // y: 1, 2, 3...

// Level planes: tile 0 is the top level (z = n-1, top left), tile n-1 is the bottom level (z = 0).
// The captions count levels from the king's level, which is 0 (z = n/2); the row labels use the same numbers.
// Tiles kSectionTile.. are the vertical sections through the selected piece.
Tile tileOf(int tile, int n, bool hasOrigin, const Coord& o) {
    auto levelText = [n](int z) { return signedText(z - n / 2); };
    if (tile < n) {
        const int z = n - 1 - tile;
        QString caption = QStringLiteral("/") + levelText(z);
        if (z == n / 2) caption += QStringLiteral("  король");
        return {caption, [z](int x, int y) -> std::optional<Coord> { return Coord{x, y, z}; },
                fileText, rankText};
    }
    if (!hasOrigin || tile < kSectionTile) return {};  // sections exist only for the selected piece
    switch (tile - kSectionTile) {
        case 0:  // x = x0: columns y, rows z
            return {QStringLiteral("x = %1").arg(fileText(o.x)),
                    [o](int y, int z) -> std::optional<Coord> { return Coord{o.x, y, z}; },
                    rankText, levelText};
        case 1:  // y = y0: columns x, rows z
            return {QStringLiteral("y = %1").arg(rankText(o.y)),
                    [o](int x, int z) -> std::optional<Coord> { return Coord{x, o.y, z}; },
                    fileText, levelText};
        case 2: {  // x - y = c: columns x, y = x - c, rows z
            const int c = o.x - o.y;
            return {QStringLiteral("x − y = ") + signedText(c), [c, n](int x, int z) -> std::optional<Coord> {
                        const int y = x - c;
                        if (y < 0 || y >= n) return std::nullopt;
                        return Coord{x, y, z};
                    }, fileText, levelText};
        }
        default: {  // x + y = s: columns x, y = s - x, rows z
            const int s = o.x + o.y;
            return {QStringLiteral("x + y = %1").arg(s), [s, n](int x, int z) -> std::optional<Coord> {
                        const int y = s - x;
                        if (y < 0 || y >= n) return std::nullopt;
                        return Coord{x, y, z};
                    }, fileText, levelText};
        }
    }
}

// Top-left corner of a tile in widget coordinates; the grid is centred in the given width.
QPoint tileCorner(int tile, int widgetWidth) {
    const int gridWidth = kColumns * kSlot + (kColumns - 1) * kBoardGap;
    const int left0 = (widgetWidth - gridWidth) / 2;
    const int row = tile / kColumns;
    const int column = tile % kColumns;
    return {left0 + column * (kSlot + kBoardGap), kTitle + row * kRowHeight};
}

void drawTile(QPainter& p, int left, int top, int n, const Tile& tile, const chess3d::Board& board,
              const std::vector<Mark>& marks, int origin, int hover) {
    p.drawText(QRect(left, top, kSlot, kLabel), Qt::AlignLeft | Qt::AlignVCenter, tile.caption);

    const int boardLeft = left + kEdge;
    const int boardTop = top + kLabel;
    for (int row = 0; row < n; ++row) {            // row 0 is the top of the picture
        for (int col = 0; col < n; ++col) {
            const int up = n - 1 - row;            // 0 at the bottom, n-1 at the top
            const auto cell = tile.cellOf(col, up);
            const QRectF r(boardLeft + col * kCell, boardTop + row * kCell, kCell - 1, kCell - 1);
            if (!cell) {
                p.fillRect(r, QColor(60, 60, 60));  // outside the board: this section has no square here
                continue;
            }
            const int idx = board.indexOf(*cell);
            QColor color = chess3d::isLightCell(*cell) ? QColor(236, 226, 200) : QColor(120, 100, 80);
            switch (marks[static_cast<std::size_t>(idx)]) {
                case Quiet:   color = QColor(102, 187, 106); break;
                case Capture: color = QColor(229, 57, 53); break;
                case None:    break;
            }
            if (idx == origin) color = QColor(255, 213, 79);
            p.fillRect(r, color);
            if (idx == hover) {
                p.save();  // the pen is shared with the captions drawn later
                p.setPen(QPen(QColor(255, 255, 255), 2));
                p.setBrush(Qt::NoBrush);
                p.drawRect(r.adjusted(1, 1, -1, -1));
                p.restore();
            }
            if (const auto& piece = board.at(idx)) {
                drawPieceArt(p, r.adjusted(1, 1, -1, -1), piece->type, piece->color);
            }
        }
    }

    // Coordinates along the edges: columns under the plane, rows to its left.
    p.save();
    QFont small = p.font();
    small.setPixelSize(9);
    p.setFont(small);
    for (int col = 0; col < n; ++col) {
        p.drawText(QRect(boardLeft + col * kCell, boardTop + n * kCell, kCell, kEdgeBottom),
                   Qt::AlignHCenter | Qt::AlignTop, tile.colName(col));
    }
    for (int row = 0; row < n; ++row) {
        p.drawText(QRect(left, boardTop + row * kCell, kEdge - 2, kCell), Qt::AlignRight | Qt::AlignVCenter,
                   tile.rowName(n - 1 - row));
    }
    p.restore();
}

}  // namespace

MovePlanesView::MovePlanesView(QWidget* parent) : QWidget(parent) {
    setFixedHeight(kHeight);
    setMouseTracking(true);  // hover highlight without pressing a button
}

void MovePlanesView::setPosition(const chess3d::Board& board, int origin, const QString& title,
                                 const std::vector<chess3d::Move>& moves) {
    board_ = board;
    origin_ = origin;
    title_ = title;
    moves_ = moves;
    update();
}

int MovePlanesView::cellIndexAt(const QPointF& pos) const {
    const int n = board_.size();
    const bool hasOrigin = origin_ >= 0;
    const Coord o = hasOrigin ? board_.coordOf(origin_) : Coord{0, 0, 0};
    for (int tile = 0; tile < kColumns * kRows; ++tile) {
        const Tile spec = tileOf(tile, n, hasOrigin, o);
        if (!spec.cellOf) continue;
        const QPoint corner = tileCorner(tile, width());
        const int boardLeft = corner.x() + kEdge;
        const int boardTop = corner.y() + kLabel;
        const QRectF board(boardLeft, boardTop, n * kCell, n * kCell);
        if (!board.contains(pos)) continue;
        const int col = static_cast<int>((pos.x() - boardLeft) / kCell);
        const int row = static_cast<int>((pos.y() - boardTop) / kCell);
        const auto cell = spec.cellOf(col, n - 1 - row);
        return cell ? board_.indexOf(*cell) : -1;
    }
    return -1;
}

void MovePlanesView::mouseMoveEvent(QMouseEvent* event) {
    const int hover = cellIndexAt(event->position());
    if (hover != hover_) {
        hover_ = hover;
        setCursor(hover >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }
}

void MovePlanesView::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    const int idx = cellIndexAt(event->position());
    if (idx >= 0) emit cellClicked(idx);
}

void MovePlanesView::leaveEvent(QEvent* /*event*/) {
    hover_ = -1;
    setCursor(Qt::ArrowCursor);
    update();
}

void MovePlanesView::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    p.fillRect(rect(), palette().window());
    p.setRenderHint(QPainter::TextAntialiasing, true);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(palette().text().color());

    const int n = board_.size();
    // Mark every reachable square once: a capture wins over a quiet move if both are listed.
    std::vector<Mark> marks(static_cast<std::size_t>(board_.cellCount()), None);
    for (const auto& m : moves_) {
        const auto idx = static_cast<std::size_t>(m.to);
        marks[idx] = (m.capture || marks[idx] == Capture) ? Capture : Quiet;
    }

    // Title, or a hint when nothing is selected.
    const QString text = origin_ >= 0 && !title_.isEmpty()
                             ? title_
                             : QStringLiteral("Выберите фигуру — её ходы появятся по уровням и сечениям");
    p.drawText(QRect(8, 0, width() - 16, kTitle), Qt::AlignLeft | Qt::AlignVCenter, text);

    const bool hasOrigin = origin_ >= 0;
    const Coord o = hasOrigin ? board_.coordOf(origin_) : Coord{0, 0, 0};
    for (int tile = 0; tile < kColumns * kRows; ++tile) {
        const Tile spec = tileOf(tile, n, hasOrigin, o);
        if (!spec.cellOf) continue;
        const QPoint corner = tileCorner(tile, width());
        drawTile(p, corner.x(), corner.y(), n, spec, board_, marks, origin_, hover_);
    }
}
