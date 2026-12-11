#pragma once

#include "board.hpp"

#include <QString>

// Texts of the moves for the UI, in the current language (see ui_text.hpp). The rules library (board.hpp) stays
// language-free.

// "Ферзь" / "Queen", "Ладья" / "Rook", ...
[[nodiscard]] QString pieceName(chess3d::PieceType type);
// "ферзя" / "queen", ...: the piece as the object of "promotion to ...".
[[nodiscard]] QString pieceNameAccusative(chess3d::PieceType type);
// "Пешка e2/0 → e4/0" / "Pawn e2/0 → e4/0", with the kind of move in brackets: capture, castling, en passant,
// promotion.
[[nodiscard]] QString moveText(const chess3d::Board& before, const chess3d::Move& m);
