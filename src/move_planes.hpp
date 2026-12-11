#pragma once

#include "board.hpp"

#include <QString>
#include <QWidget>

#include <vector>

// Side panel: the position and the reachable cells of the selected piece, drawn as planes.
// Rows 1-2: one 8x8 plane per level, captioned in the cell notation "/-4" .. "/+3" (the king's plane is "/0").
// Row 3: vertical sections through the selected piece: "x = g", "y = 1", "x−y = c", "x+y = s".
// Every plane shows the pieces standing in it as pictograms. Marks on the selected piece's planes:
// green - quiet move, red - capture, yellow - the piece itself.
// A click on a square of any plane selects that board cell, the same as a click in the 3D view.
class MovePlanesView : public QWidget {
    Q_OBJECT

public:
    explicit MovePlanesView(QWidget* parent = nullptr);

    // board: the current position; origin: selected cell index or -1; title: shown above the planes;
    // moves: legal moves of the selected piece.
    void setPosition(const chess3d::Board& board, int origin, const QString& title,
                     const std::vector<chess3d::Move>& moves);

signals:
    void cellClicked(int index);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    int cellIndexAt(const QPointF& pos) const;  // board cell under the point, or -1

    chess3d::Board board_;
    int origin_ = -1;
    QString title_;
    std::vector<chess3d::Move> moves_;
    int hover_ = -1;  // cell under the mouse pointer, or -1
};
