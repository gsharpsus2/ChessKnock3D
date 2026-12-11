#include "board.hpp"

#include <cstdio>
#include <cstdlib>
#include <random>

using namespace chess3d;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("[%s] %s\n", ok ? "OK  " : "FAIL", what);
    if (!ok) ++failures;
}

int countPieces(const Board& b, Color side, PieceType type) {
    int n = 0;
    for (int i = 0; i < b.cellCount(); ++i) {
        const auto& p = b.at(i);
        if (p && p->color == side && p->type == type) ++n;
    }
    return n;
}

}  // namespace

int main() {
    // 1. Classic starting position: piece counts per side.
    {
        Board b = Board::initialPosition(Variant::Classic);
        for (Color side : {Color::White, Color::Black}) {
            check(countPieces(b, side, PieceType::Pawn) == 64, "64 pawns per side");
            // a and h files (8 + 8 levels) plus two on the e file's standard set = 18
            check(countPieces(b, side, PieceType::Rook) == 18, "18 rooks per side");
            check(countPieces(b, side, PieceType::Knight) == 18, "18 knights per side");
            check(countPieces(b, side, PieceType::Bishop) == 18, "18 bishops per side");
            // d file (8 levels) plus the queen on level -1 of the e file = 9
            check(countPieces(b, side, PieceType::Queen) == 9, "9 queens per side");
            check(countPieces(b, side, PieceType::King) == 1, "1 king per side");
        }
        check(!b.legalMoves(Color::White).empty(), "white has legal moves at the start");
        check(b.state() == GameState::Playing, "start position is Playing");
    }

    // 1b. Seven variant: rings around the king on rank 1, all pawns on rank 2, no queens.
    {
        Board b = Board::initialPosition(Variant::Seven);
        check(b.size() == 7, "seven variant is 7x7x7");
        for (Color side : {Color::White, Color::Black}) {
            check(countPieces(b, side, PieceType::Pawn) == 49, "49 pawns per side");
            check(countPieces(b, side, PieceType::Bishop) == 8, "8 bishops per side (first ring)");
            check(countPieces(b, side, PieceType::Knight) == 16, "16 knights per side (second ring)");
            check(countPieces(b, side, PieceType::Rook) == 24, "24 rooks per side (outer ring)");
            check(countPieces(b, side, PieceType::Queen) == 0, "no queens at the start");
            check(countPieces(b, side, PieceType::King) == 1, "1 king per side");
        }
        check(b.at(b.indexOf({3, 0, 3})) && b.at(b.indexOf({3, 0, 3}))->type == PieceType::King,
              "white king stands in the centre of rank 1");
        check(b.at(b.indexOf({3, 6, 3})) && b.at(b.indexOf({3, 6, 3}))->type == PieceType::King,
              "black king stands in the centre of rank 7");
        check(coordName(b, b.indexOf({3, 0, 3})) == "d1/0", "king's square is named level 0");
        check(!b.legalMoves(Color::White).empty(), "white has legal moves at the start (seven)");
        check(b.state() == GameState::Playing, "start position is Playing (seven)");
    }

    // 1c. Seven variant, classic arrangement without queens.
    {
        Board b = Board::initialPosition(Variant::SevenClassic);
        check(b.size() == 7, "seven classic variant is 7x7x7");
        check(b.castleRights() == (kWhiteKingSide | kWhiteQueenSide | kBlackKingSide | kBlackQueenSide),
              "seven classic has castling rights");
        for (Color side : {Color::White, Color::Black}) {
            check(countPieces(b, side, PieceType::Pawn) == 49, "classic 7: 49 pawns per side");
            check(countPieces(b, side, PieceType::Rook) == 16, "classic 7: 16 rooks per side");
            check(countPieces(b, side, PieceType::Knight) == 16, "classic 7: 16 knights per side");
            check(countPieces(b, side, PieceType::Bishop) == 16, "classic 7: 16 bishops per side");
            check(countPieces(b, side, PieceType::Queen) == 0, "classic 7: no queens");
            check(countPieces(b, side, PieceType::King) == 1, "classic 7: 1 king per side");
        }
        check(coordName(b, b.indexOf({3, 0, 3})) == "d1/0", "classic 7: white king on d1 at level 0");
        check(b.at(b.indexOf({3, 6, 3})) && b.at(b.indexOf({3, 6, 3}))->type == PieceType::King,
              "classic 7: black king on d7 at level 0");
        check(b.at(b.indexOf({3, 0, 0})) && b.at(b.indexOf({3, 0, 0}))->type == PieceType::Rook,
              "classic 7: middle file is R N B K B N R across the levels (rook at level -3)");
        check(b.at(b.indexOf({0, 0, 3})) && b.at(b.indexOf({0, 0, 3}))->type == PieceType::Rook,
              "classic 7: back rank R N B K B N R (rook at a1)");
        check(!b.legalMoves(Color::White).empty(), "classic 7: white has legal moves at the start");
        check(b.state() == GameState::Playing, "classic 7: start position is Playing");
    }

    // 2. A lone rook in the middle of the cube: 7 squares in each of 6 directions minus
    //    the start-adjacent ones -> 3+4 per axis = 21 moves.
    {
        Board b;
        b.set(b.indexOf({3, 3, 3}), Piece{PieceType::Rook, Color::White});
        b.set(b.indexOf({7, 7, 7}), Piece{PieceType::King, Color::Black});
        b.setSideToMove(Color::White);
        check(b.legalMovesFrom(b.indexOf({3, 3, 3})).size() == 21, "rook in the centre has 21 moves");
    }

    // 3. Knight on a corner-ish square, and bishop move set (12 diagonals).
    {
        Board b;
        b.set(b.indexOf({0, 0, 0}), Piece{PieceType::Knight, Color::White});
        b.set(b.indexOf({7, 7, 7}), Piece{PieceType::King, Color::Black});
        check(b.legalMovesFrom(b.indexOf({0, 0, 0})).size() == 6, "knight in the corner has 6 moves (permutation jumps)");
    }

    // 4. Checkmate: black king in corner (0,0,0), its 7 neighbours are own pieces,
    //    white knight at (0,2,1) gives check. No black pawn attacks (0,2,1) and a knight
    //    check cannot be blocked, so it is mate.
    {
        Board b;
        const Color black = Color::Black;
        const int kingIdx = b.indexOf({0, 0, 0});
        b.set(kingIdx, Piece{PieceType::King, black});
        for (Coord c : {Coord{1, 0, 0}, Coord{0, 1, 0}, Coord{0, 0, 1}, Coord{1, 1, 0},
                        Coord{1, 0, 1}, Coord{0, 1, 1}, Coord{1, 1, 1}}) {
            b.set(b.indexOf(c), Piece{PieceType::Pawn, black});
        }
        b.set(b.indexOf({0, 2, 1}), Piece{PieceType::Knight, Color::White});
        b.set(b.indexOf({7, 7, 7}), Piece{PieceType::King, Color::White});
        b.setSideToMove(black);
        check(b.isInCheck(black), "black king is in check from the knight");
        check(b.state() == GameState::Checkmate, "knight check with no escape is checkmate");
    }

    // 5. Random playouts: every generated move must be legal and the game must not crash.
    for (Variant variant : {Variant::Classic, Variant::Seven, Variant::SevenClassic}) {
        std::mt19937 rng(12345);
        int games = 20;
        int plies = 0;
        bool consistent = true;
        for (int g = 0; g < games; ++g) {
            Board b = Board::initialPosition(variant);
            for (int ply = 0; ply < 300; ++ply) {
                auto moves = b.legalMoves(b.sideToMove());
                if (moves.empty()) break;
                Move m = moves[rng() % moves.size()];
                const Color mover = b.sideToMove();
                b.applyMove(m);
                if (b.isInCheck(mover)) consistent = false;  // a legal move never leaves own king in check
                ++plies;
                if (b.state() == GameState::Checkmate || b.state() == GameState::Stalemate) break;
            }
        }
        check(consistent, variant == Variant::Classic ? "random playouts (classic) never leave own king in check"
                                                      : "random playouts (seven) never leave own king in check");
        std::printf("       (played %d plies in %d random games)\n", plies, games);
    }

    // 5b. Seven variant: a pawn that reaches the far edge promotes to a queen.
    {
        Board b(kSevenSize);
        const int pawnFrom = b.indexOf({0, 5, 0});
        const int pawnTo = b.indexOf({0, 6, 0});
        b.set(pawnFrom, Piece{PieceType::Pawn, Color::White});
        b.set(b.indexOf({6, 6, 6}), Piece{PieceType::King, Color::Black});
        b.set(b.indexOf({3, 0, 3}), Piece{PieceType::King, Color::White});
        b.setSideToMove(Color::White);
        bool promotes = false;
        for (const Move& m : b.legalMovesFrom(pawnFrom)) {
            if (m.to == pawnTo && m.promotion) promotes = true;
        }
        check(promotes, "pawn on the last rank is marked for promotion (seven)");
        b.applyMove(Move{pawnFrom, pawnTo, false, true});
        check(b.at(pawnTo) && b.at(pawnTo)->type == PieceType::Queen, "the pawn becomes a queen (seven)");
    }

    // 5c. Pawns capture diagonally across levels: a black pawn on b5 of level +1 takes a4 of level +2.
    {
        Board b;
        const int pawn = b.indexOf({1, 4, 5});    // b5 on level +1 (classic: level = z - 4)
        const int target = b.indexOf({0, 3, 6});  // a4 on level +2
        b.set(pawn, Piece{PieceType::Pawn, Color::Black});
        b.set(target, Piece{PieceType::Knight, Color::White});
        b.set(b.indexOf({0, 0, 0}), Piece{PieceType::King, Color::White});
        b.set(b.indexOf({7, 7, 7}), Piece{PieceType::King, Color::Black});
        b.setSideToMove(Color::Black);
        bool captures = false;
        bool sideways = false;  // two steps aside in x and z must not be a capture
        for (const Move& m : b.legalMovesFrom(pawn)) {
            if (m.to == target && m.capture) captures = true;
            if (m.capture && m.to == b.indexOf({3, 3, 3})) sideways = true;
        }
        check(captures, "pawn captures the diagonal cell one level up (b5/+1 x a4/+2)");
        check(!sideways, "pawn does not capture two cells away sideways");
    }

    // 6. Castling king side: king on e (4,0,4), rook on h (7,0,4), f and g empty.
    {
        Board b;
        const int kingFrom = b.indexOf({4, 0, 4});
        const int kingTo = b.indexOf({6, 0, 4});
        b.set(kingFrom, Piece{PieceType::King, Color::White});
        b.set(b.indexOf({7, 0, 4}), Piece{PieceType::Rook, Color::White});
        b.set(b.indexOf({4, 7, 4}), Piece{PieceType::King, Color::Black});
        b.setCastleRights(kWhiteKingSide | kWhiteQueenSide);
        b.setSideToMove(Color::White);

        const Move* castle = nullptr;
        const auto moves = b.legalMovesFrom(kingFrom);
        for (const Move& m : moves) {
            if (m.castle && m.to == kingTo) castle = &m;
        }
        check(castle != nullptr, "king-side castling is generated when the path is clear");
        if (castle) {
            const Move chosen = *castle;
            b.applyMove(chosen);
            check(b.at(kingTo) && b.at(kingTo)->type == PieceType::King, "king lands on g (6,0,4)");
            check(b.at(b.indexOf({5, 0, 4})) && b.at(b.indexOf({5, 0, 4}))->type == PieceType::Rook,
                  "rook jumps to f (5,0,4)");
            check(b.at(b.indexOf({7, 0, 4})) == std::nullopt, "rook left the h corner");
            check(b.castleRights() == 0, "castling rights of white are gone after castling");
        }
    }

    // 7. Castling is forbidden through an attacked square: black rook on (5,5,4) hits f1 along the file.
    {
        Board b;
        const int kingFrom = b.indexOf({4, 0, 4});
        b.set(kingFrom, Piece{PieceType::King, Color::White});
        b.set(b.indexOf({7, 0, 4}), Piece{PieceType::Rook, Color::White});
        b.set(b.indexOf({5, 5, 4}), Piece{PieceType::Rook, Color::Black});
        b.set(b.indexOf({4, 7, 4}), Piece{PieceType::King, Color::Black});
        b.setCastleRights(kWhiteKingSide);
        b.setSideToMove(Color::White);

        bool castle = false;
        for (const Move& m : b.legalMovesFrom(kingFrom)) {
            if (m.castle) castle = true;
        }
        check(!castle, "castling is blocked when f1 is attacked");
    }

    // 8. En passant: white pawn double-steps past a black pawn on the neighbouring file.
    {
        Board b;
        const int whitePawnFrom = b.indexOf({3, 1, 4});
        const int whitePawnTo = b.indexOf({3, 3, 4});
        const int blackPawn = b.indexOf({4, 3, 4});
        const int epSquare = b.indexOf({3, 2, 4});
        b.set(whitePawnFrom, Piece{PieceType::Pawn, Color::White});
        b.set(blackPawn, Piece{PieceType::Pawn, Color::Black});
        b.set(b.indexOf({7, 7, 7}), Piece{PieceType::King, Color::White});
        b.set(b.indexOf({0, 7, 0}), Piece{PieceType::King, Color::Black});
        b.setSideToMove(Color::White);

        b.applyMove(Move{whitePawnFrom, whitePawnTo});  // double step, now black to move

        const Move* ep = nullptr;
        const auto moves = b.legalMovesFrom(blackPawn);
        for (const Move& m : moves) {
            if (m.enPassant && m.to == epSquare) ep = &m;
        }
        check(ep != nullptr, "black pawn may capture en passant right after the double step");
        if (ep) {
            const Move chosen = *ep;
            b.applyMove(chosen);
            check(!b.at(whitePawnTo), "the passed white pawn is removed");
            check(b.at(epSquare) && b.at(epSquare)->color == Color::Black, "black pawn lands on the skipped square");
        }
    }

    // 9. En passant expires: if black does not capture at once, the chance is gone.
    {
        Board b;
        b.set(b.indexOf({3, 1, 4}), Piece{PieceType::Pawn, Color::White});
        b.set(b.indexOf({4, 3, 4}), Piece{PieceType::Pawn, Color::Black});
        b.set(b.indexOf({7, 7, 7}), Piece{PieceType::King, Color::White});
        b.set(b.indexOf({0, 7, 0}), Piece{PieceType::King, Color::Black});
        b.setSideToMove(Color::White);
        b.applyMove(Move{b.indexOf({3, 1, 4}), b.indexOf({3, 3, 4})});
        // Black plays a king move instead.
        b.applyMove(Move{b.indexOf({0, 7, 0}), b.indexOf({0, 6, 0})});
        // White plays a king move too, so the old en passant chance must not come back.
        b.applyMove(Move{b.indexOf({7, 7, 7}), b.indexOf({7, 6, 7})});
        bool ep = false;
        for (const Move& m : b.legalMovesFrom(b.indexOf({4, 3, 4}))) {
            if (m.enPassant) ep = true;
        }
        check(!ep, "en passant is not available after the opponent moved something else");
    }

    std::printf(failures == 0 ? "ALL TESTS PASSED\n" : "%d TEST(S) FAILED\n", failures);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
