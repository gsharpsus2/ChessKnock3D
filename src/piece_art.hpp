#pragma once

#include "board.hpp"

#include <QRectF>

class QPainter;

// Draws a piece pictogram into `rect`. The shapes come from the vectorized outlines of the
// coloring page (see tools/vectorize_pieces.py): a silhouette filled with the piece colour and
// the black strokes drawn on top in the contrast colour. Transparent outside the piece.
void drawPieceArt(QPainter& p, const QRectF& rect, chess3d::PieceType type, chess3d::Color color);
