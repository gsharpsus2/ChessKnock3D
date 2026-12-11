#include "move_text.hpp"

#include "ui_text.hpp"

using chess3d::PieceType;

QString pieceName(PieceType type) {
    using enum PieceType;
    using ui::Id;
    switch (type) {
        case King: return ui::text(Id::PieceKing);
        case Queen: return ui::text(Id::PieceQueen);
        case Rook: return ui::text(Id::PieceRook);
        case Bishop: return ui::text(Id::PieceBishop);
        case Knight: return ui::text(Id::PieceKnight);
        case Pawn: return ui::text(Id::PiecePawn);
    }
    return QStringLiteral("?");
}

QString pieceNameAccusative(PieceType type) {
    using enum PieceType;
    using ui::Id;
    switch (type) {
        case King: return ui::text(Id::PieceKingAcc);
        case Queen: return ui::text(Id::PieceQueenAcc);
        case Rook: return ui::text(Id::PieceRookAcc);
        case Bishop: return ui::text(Id::PieceBishopAcc);
        case Knight: return ui::text(Id::PieceKnightAcc);
        case Pawn: return ui::text(Id::PiecePawnAcc);
    }
    return QStringLiteral("?");
}

QString moveText(const chess3d::Board& before, const chess3d::Move& m) {
    const auto piece = before.at(m.from);
    QString text = piece ? pieceName(piece->type) : QStringLiteral("?");
    text += QStringLiteral(" %1 → %2")
                .arg(QString::fromStdString(chess3d::coordName(before, m.from)),
                     QString::fromStdString(chess3d::coordName(before, m.to)));
    if (m.castle) {
        text += ui::text(ui::Id::MoveCastle);
    } else if (m.enPassant) {
        text += ui::text(ui::Id::MoveEnPassant);
    } else if (m.capture) {
        text += ui::text(ui::Id::MoveCapture);
    }
    if (m.promotion) text += ui::text(ui::Id::MovePromotion).arg(pieceNameAccusative(*m.promotion));
    return text;
}
