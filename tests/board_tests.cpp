#include "board.hpp"

#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>

using namespace chess3d;

namespace {

int failures = 0;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): the test report's counter

void check(bool ok, const char* what) {
    std::printf("[%s] %s\n", ok ? "OK  " : "FAIL", what);
    if (!ok) ++failures;
}

int countPieces(const Board& b, Color side, PieceType type) {
    int n = 0;
    for (int i = 0; i < b.cellCount(); ++i) {
        if (b.at(i) == Piece{type, side}) ++n;
    }
    return n;
}

bool isPieceAt(const Board& b, Coord c, PieceType type) {
    const auto p = b.at(b.indexOf(c));
    return p && p->type == type;
}

// Number of leaf positions of the legal move tree: the standard regression check for move generators.
unsigned long long perft(const Board& b, int depth) {
    if (depth == 0) return 1;
    const auto moves = b.legalMoves(b.sideToMove());
    if (depth == 1) return moves.size();
    unsigned long long n = 0;
    for (const Move& m : moves) {
        Board next = b;
        next.applyMove(m);
        n += perft(next, depth - 1);
    }
    return n;
}

const char* variantName(Variant v) {
    switch (v) {
        case Variant::Classic: return "classic";
        case Variant::Seven: return "seven";
        case Variant::SevenClassic: return "seven classic";
    }
    return "?";
}

// Plays a king move without generating moves first (the tests set up positions where it is legal).
void play(Board& b, Coord from, Coord to) { b.applyMove(Move{.from = b.indexOf(from), .to = b.indexOf(to)}); }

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
        check(isPieceAt(b, {3, 0, 3}, PieceType::King), "white king stands in the centre of rank 1");
        check(isPieceAt(b, {3, 6, 3}, PieceType::King), "black king stands in the centre of rank 7");
        check(coordName(b, b.indexOf({3, 0, 3})) == "d1/0", "king's square is named level 0");
        check(!b.legalMoves(Color::White).empty(), "white has legal moves at the start (seven)");
        check(b.state() == GameState::Playing, "start position is Playing (seven)");
    }

    // 1c. Seven variant, classic arrangement without queens.
    {
        Board b = Board::initialPosition(Variant::SevenClassic);
        check(b.size() == 7, "seven classic variant is 7x7x7");
        check(b.castleRights() == kAllCastleRights, "seven classic has castling rights");
        for (Color side : {Color::White, Color::Black}) {
            check(countPieces(b, side, PieceType::Pawn) == 49, "classic 7: 49 pawns per side");
            check(countPieces(b, side, PieceType::Rook) == 16, "classic 7: 16 rooks per side");
            check(countPieces(b, side, PieceType::Knight) == 16, "classic 7: 16 knights per side");
            check(countPieces(b, side, PieceType::Bishop) == 16, "classic 7: 16 bishops per side");
            check(countPieces(b, side, PieceType::Queen) == 0, "classic 7: no queens");
            check(countPieces(b, side, PieceType::King) == 1, "classic 7: 1 king per side");
        }
        check(coordName(b, b.indexOf({3, 0, 3})) == "d1/0", "classic 7: white king on d1 at level 0");
        check(isPieceAt(b, {3, 6, 3}, PieceType::King), "classic 7: black king on d7 at level 0");
        check(isPieceAt(b, {3, 0, 0}, PieceType::Rook),
              "classic 7: middle file is R N B K B N R across the levels (rook at level -3)");
        check(isPieceAt(b, {0, 0, 3}, PieceType::Rook), "classic 7: back rank R N B K B N R (rook at a1)");
        check(!b.legalMoves(Color::White).empty(), "classic 7: white has legal moves at the start");
        check(b.state() == GameState::Playing, "classic 7: start position is Playing");
    }

    // 1d. Perft from the start positions. The numbers were taken from the original copy-per-move generator.
    {
        struct Expected {
            Variant variant;
            unsigned long long d1, d2, d3;
        };
        const Expected expected[] = {
            {Variant::Classic, 196, 38416, 7842392},
            {Variant::Seven, 162, 26195, 4372948},
            {Variant::SevenClassic, 158, 24915, 4082792},
        };
        for (const auto& e : expected) {
            const Board b = Board::initialPosition(e.variant);
            const std::string name = std::string("perft ") + variantName(e.variant);
            check(perft(b, 1) == e.d1, (name + " depth 1").c_str());
            check(perft(b, 2) == e.d2, (name + " depth 2").c_str());
#ifdef NDEBUG  // depth 3 takes seconds in an optimized build and minutes in a debug one
            check(perft(b, 3) == e.d3, (name + " depth 3").c_str());
#endif
        }
    }

    // 2. A lone rook at (3,3,3) of the 8-cube: 3 + 4 squares along each of the 3 axes = 21 moves.
    {
        Board b;
        b.set(b.indexOf({3, 3, 3}), Piece{PieceType::Rook, Color::White});
        b.set(b.indexOf({7, 7, 7}), Piece{PieceType::King, Color::Black});
        b.setSideToMove(Color::White);
        check(b.legalMovesFrom(b.indexOf({3, 3, 3})).size() == 21, "rook in the centre has 21 moves");
    }

    // 3. Knight in a corner.
    {
        Board b;
        b.set(b.indexOf({0, 0, 0}), Piece{PieceType::Knight, Color::White});
        b.set(b.indexOf({7, 7, 7}), Piece{PieceType::King, Color::Black});
        check(b.legalMovesFrom(b.indexOf({0, 0, 0})).size() == 6,
              "knight in the corner has 6 moves (permutation jumps)");
    }

    // 4. Checkmate: black king in corner (0,0,0), its 7 neighbours are own pieces,
    //    white knight at (0,2,1) gives check. No black pawn attacks (0,2,1) and a knight
    //    check cannot be blocked, so it is mate.
    {
        Board b;
        const Color black = Color::Black;
        b.set(b.indexOf({0, 0, 0}), Piece{PieceType::King, black});
        for (Coord c : {Coord{1, 0, 0}, Coord{0, 1, 0}, Coord{0, 0, 1}, Coord{1, 1, 0}, Coord{1, 0, 1}, Coord{0, 1, 1},
                        Coord{1, 1, 1}}) {
            b.set(b.indexOf(c), Piece{PieceType::Pawn, black});
        }
        b.set(b.indexOf({0, 2, 1}), Piece{PieceType::Knight, Color::White});
        b.set(b.indexOf({7, 7, 7}), Piece{PieceType::King, Color::White});
        b.setSideToMove(black);
        check(b.isInCheck(black), "black king is in check from the knight");
        check(b.state() == GameState::Checkmate, "knight check with no escape is checkmate");
    }

    // 4b. Stalemate: the same walled-in black king, without the knight. Nothing of black can move.
    {
        Board b;
        const Color black = Color::Black;
        b.set(b.indexOf({0, 0, 0}), Piece{PieceType::King, black});
        for (Coord c : {Coord{1, 0, 0}, Coord{0, 1, 0}, Coord{0, 0, 1}, Coord{1, 1, 0}, Coord{1, 0, 1}, Coord{0, 1, 1},
                        Coord{1, 1, 1}}) {
            b.set(b.indexOf(c), Piece{PieceType::Pawn, black});
        }
        b.set(b.indexOf({7, 7, 7}), Piece{PieceType::King, Color::White});
        b.setSideToMove(black);
        check(!b.isInCheck(black) && !b.hasLegalMove(black), "walled-in king without check has no move");
        check(b.state() == GameState::Stalemate, "no legal move and no check is stalemate");
    }

    // 5. Random playouts: every generated move must be legal and the game must not crash.
    for (Variant variant : {Variant::Classic, Variant::Seven, Variant::SevenClassic}) {
        std::mt19937 rng(12345);
        const int games = 20;
        int plies = 0;
        bool consistent = true;
        for (int g = 0; g < games; ++g) {
            Board b = Board::initialPosition(variant);
            for (int ply = 0; ply < 300; ++ply) {
                const auto moves = b.legalMoves(b.sideToMove());
                if (moves.empty()) break;
                const Move m = moves[rng() % moves.size()];
                const Color mover = b.sideToMove();
                b.applyMove(m);
                if (b.isInCheck(mover)) consistent = false;  // a legal move never leaves own king in check
                ++plies;
                if (isGameOver(b.state())) break;
            }
        }
        const std::string what =
            std::string("random playouts (") + variantName(variant) + ") never leave own king in check";
        check(consistent, what.c_str());
        std::printf("       (played %d plies in %d random games)\n", plies, games);
    }

    // 5b. Seven variant: a pawn that reaches the far edge may become a queen, rook, bishop or knight.
    {
        Board b(kSevenSize);
        const int pawnFrom = b.indexOf({0, 5, 0});
        const int pawnTo = b.indexOf({0, 6, 0});
        b.set(pawnFrom, Piece{PieceType::Pawn, Color::White});
        b.set(b.indexOf({6, 6, 6}), Piece{PieceType::King, Color::Black});
        b.set(b.indexOf({3, 0, 3}), Piece{PieceType::King, Color::White});
        b.setSideToMove(Color::White);
        int choices = 0;
        for (const Move& m : b.legalMovesFrom(pawnFrom)) {
            if (m.to == pawnTo && m.promotion) ++choices;
        }
        check(choices == 4, "pawn on the last rank offers four promotions (seven)");
        b.applyMove(Move{.from = pawnFrom, .to = pawnTo, .promotion = PieceType::Queen});
        check(isPieceAt(b, {0, 6, 0}, PieceType::Queen), "the pawn becomes a queen (seven)");
    }

    // 5c. Promotion with a capture, into a knight.
    {
        Board b;
        const int pawnFrom = b.indexOf({0, 6, 0});
        const int target = b.indexOf({1, 7, 0});
        b.set(pawnFrom, Piece{PieceType::Pawn, Color::White});
        b.set(target, Piece{PieceType::Rook, Color::Black});
        b.set(b.indexOf({7, 7, 7}), Piece{PieceType::King, Color::Black});
        b.set(b.indexOf({4, 0, 4}), Piece{PieceType::King, Color::White});
        b.setSideToMove(Color::White);
        const Move* knight = nullptr;
        const auto moves = b.legalMovesFrom(pawnFrom);
        for (const Move& m : moves) {
            if (m.to == target && m.capture && m.promotion == PieceType::Knight) knight = &m;
        }
        check(knight != nullptr, "capturing on the last rank offers the knight promotion");
        if (knight) {
            b.applyMove(*knight);
            check(b.at(target) == Piece{PieceType::Knight, Color::White}, "the capturing pawn becomes a white knight");
            check(b.halfmoveClock() == 0, "a capture resets the fifty-move clock");
        }
    }

    // 5d. Pawns capture diagonally across levels: a black pawn on b5 of level +1 takes a4 of level +2.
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
            b.applyMove(*castle);
            check(isPieceAt(b, {6, 0, 4}, PieceType::King), "king lands on g (6,0,4)");
            check(isPieceAt(b, {5, 0, 4}, PieceType::Rook), "rook jumps to f (5,0,4)");
            check(b.at(b.indexOf({7, 0, 4})) == std::nullopt, "rook left the h corner");
            check(b.castleRights() == 0, "castling rights of white are gone after castling");
        }
    }

    // 6b. Castling queen side: king to c (2,0,4), rook from a to d (3,0,4); b, c and d must be empty.
    {
        Board b;
        const int kingFrom = b.indexOf({4, 0, 4});
        const int kingTo = b.indexOf({2, 0, 4});
        b.set(kingFrom, Piece{PieceType::King, Color::White});
        b.set(b.indexOf({0, 0, 4}), Piece{PieceType::Rook, Color::White});
        b.set(b.indexOf({4, 7, 4}), Piece{PieceType::King, Color::Black});
        b.setCastleRights(kWhiteQueenSide);
        b.setSideToMove(Color::White);

        const Move* castle = nullptr;
        const auto moves = b.legalMovesFrom(kingFrom);
        for (const Move& m : moves) {
            if (m.castle && m.to == kingTo) castle = &m;
        }
        check(castle != nullptr, "queen-side castling is generated when b, c and d are empty");
        if (castle) {
            b.applyMove(*castle);
            check(isPieceAt(b, {2, 0, 4}, PieceType::King), "king lands on c (2,0,4)");
            check(isPieceAt(b, {3, 0, 4}, PieceType::Rook), "rook jumps to d (3,0,4)");
            check(b.at(b.indexOf({0, 0, 4})) == std::nullopt, "rook left the a corner");
        }

        // A piece on b blocks it even though the king never crosses b.
        Board blocked;
        blocked.set(kingFrom, Piece{PieceType::King, Color::White});
        blocked.set(blocked.indexOf({0, 0, 4}), Piece{PieceType::Rook, Color::White});
        blocked.set(blocked.indexOf({1, 0, 4}), Piece{PieceType::Knight, Color::White});
        blocked.set(blocked.indexOf({4, 7, 4}), Piece{PieceType::King, Color::Black});
        blocked.setCastleRights(kWhiteQueenSide);
        bool castles = false;
        for (const Move& m : blocked.legalMovesFrom(kingFrom)) castles = castles || m.castle;
        check(!castles, "queen-side castling is blocked by a piece on b");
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

    // 7b. Capturing a rook on its home corner takes that castling right away.
    {
        Board b;
        b.set(b.indexOf({4, 0, 4}), Piece{PieceType::King, Color::White});
        b.set(b.indexOf({7, 0, 4}), Piece{PieceType::Rook, Color::White});
        b.set(b.indexOf({0, 0, 4}), Piece{PieceType::Rook, Color::White});
        b.set(b.indexOf({7, 5, 4}), Piece{PieceType::Rook, Color::Black});
        b.set(b.indexOf({4, 7, 0}), Piece{PieceType::King, Color::Black});
        b.setCastleRights(kWhiteKingSide | kWhiteQueenSide);
        b.setSideToMove(Color::Black);
        b.applyMove(Move{.from = b.indexOf({7, 5, 4}), .to = b.indexOf({7, 0, 4}), .capture = true});
        check(b.castleRights() == kWhiteQueenSide, "the captured h rook's castling right is gone, a's stays");
    }

    // 7c. Eight castlings. The king on e1 (4,0,4) can castle along each of its eight directions: two horizontal and two
    //     vertical with the rook at the end of the line, and four diagonal with the rook in a corner of the back plane.
    //     The king lands two squares along the direction, the rook on the square the king crossed.
    {
        const int sx[8] = {1, -1, 0, 0, 1, -1, 1, -1};  // the line steps, in the order of castleRight()
        const int sz[8] = {0, 0, 1, -1, 1, -1, -1, 1};
        for (Color side : {Color::White, Color::Black}) {
            const int homeY = side == Color::White ? 0 : 7;
            const Coord king{4, homeY, 4};
            // Rooks in the order of the steps: the edges (7,4), (0,4), (4,7), (4,0) for the straight lines and the four
            // corners (7,7), (0,0), (7,0), (0,7) for the diagonal ones.
            const Coord homes[8] = {{7, homeY, 4}, {0, homeY, 4}, {4, homeY, 7}, {4, homeY, 0},
                                    {7, homeY, 7}, {0, homeY, 0}, {7, homeY, 0}, {0, homeY, 7}};
            CastleRights all = 0;
            for (int d = 0; d < kCastleDirCount; ++d) all = static_cast<CastleRights>(all | castleRight(side, d));

            Board b;
            b.set(b.indexOf(king), Piece{PieceType::King, side});
            for (const Coord& h : homes) b.set(b.indexOf(h), Piece{PieceType::Rook, side});
            b.set(b.indexOf({0, 7 - homeY, 0}), Piece{PieceType::King, opposite(side)});
            b.setCastleRights(all);
            b.setSideToMove(side);

            int generated = 0;
            for (const Move& m : b.legalMovesFrom(b.indexOf(king))) {
                if (m.castle) ++generated;
            }
            check(generated == 8,
                  side == Color::White ? "white king has eight castlings" : "black king has eight castlings");

            bool allWork = true;
            for (int d = 0; d < kCastleDirCount; ++d) {
                const Coord dest{4 + 2 * sx[d], homeY, 4 + 2 * sz[d]};
                const Coord rookAt{4 + sx[d], homeY, 4 + sz[d]};
                const auto moves = b.legalMovesFrom(b.indexOf(king));  // named: the pointer below must outlive the loop
                const Move* castle = nullptr;
                for (const Move& m : moves) {
                    if (m.castle && m.to == b.indexOf(dest)) castle = &m;
                }
                if (!castle) {
                    allWork = false;
                    continue;
                }
                Board t = b;
                t.applyMove(*castle);
                const bool moved = isPieceAt(t, dest, PieceType::King) && isPieceAt(t, rookAt, PieceType::Rook) &&
                                   !t.at(t.indexOf(homes[d]));
                allWork = allWork && moved;
            }
            check(allWork, side == Color::White ? "every white castling moves the king and the rook as in the rules"
                                                : "every black castling moves the king and the rook as in the rules");
        }
    }

    // 7d. Diagonal castling to the a-file corner at level +3: the rook a1/+3 goes to d1/+1, the king to c1/+2.
    {
        Board b;
        b.set(b.indexOf({4, 0, 4}), Piece{PieceType::King, Color::White});
        b.set(b.indexOf({0, 0, 7}), Piece{PieceType::Rook, Color::White});
        b.set(b.indexOf({4, 7, 4}), Piece{PieceType::King, Color::Black});
        b.setCastleRights(castleRight(Color::White, 7));
        b.setSideToMove(Color::White);
        const auto moves = b.legalMovesFrom(b.indexOf({4, 0, 4}));
        const Move* castle = nullptr;
        for (const Move& m : moves) {
            if (m.castle && m.to == b.indexOf({2, 0, 6})) castle = &m;
        }
        check(castle != nullptr, "0-0-0 along the diagonal is generated with the rook on a1/+3");
        if (castle) {
            b.applyMove(*castle);
            check(isPieceAt(b, {2, 0, 6}, PieceType::King), "the king lands on c1/+2");
            check(isPieceAt(b, {3, 0, 5}, PieceType::Rook), "the rook lands on d1/+1");
            check(b.at(b.indexOf({0, 0, 7})) == std::nullopt, "the rook left a1/+3");
        }
    }

    // 7d2. The diagonal 0-0-0 needs b1/+3 empty: the rook runs from a1/+3 along the back edge through b1/+3.
    {
        for (bool knightOnB : {false, true}) {
            Board b;
            b.set(b.indexOf({4, 0, 4}), Piece{PieceType::King, Color::White});
            b.set(b.indexOf({0, 0, 7}), Piece{PieceType::Rook, Color::White});
            if (knightOnB) b.set(b.indexOf({1, 0, 7}), Piece{PieceType::Knight, Color::White});
            b.set(b.indexOf({4, 7, 4}), Piece{PieceType::King, Color::Black});
            b.setCastleRights(castleRight(Color::White, 7));
            b.setSideToMove(Color::White);
            bool castles = false;
            for (const Move& m : b.legalMovesFrom(b.indexOf({4, 0, 4}))) castles = castles || m.castle;
            check(castles != knightOnB, knightOnB ? "a knight on b1/+3 blocks the diagonal 0-0-0"
                                                  : "the diagonal 0-0-0 is open when b1/+3 is empty");
        }
    }

    // 7e. Castling rights: a king move ends all eight rights of its side, a rook leaving its corner ends only its own.
    {
        Board b;
        b.set(b.indexOf({4, 0, 4}), Piece{PieceType::King, Color::White});
        b.set(b.indexOf({0, 0, 0}), Piece{PieceType::Rook, Color::White});
        b.set(b.indexOf({4, 7, 4}), Piece{PieceType::King, Color::Black});
        b.setCastleRights(kAllCastleRights);
        b.applyMove(Move{.from = b.indexOf({0, 0, 0}), .to = b.indexOf({0, 1, 0})});
        check(b.castleRights() == static_cast<CastleRights>(kAllCastleRights & ~castleRight(Color::White, 5)),
              "a rook leaving the a1 corner loses only its own castling right");

        b.applyMove(Move{.from = b.indexOf({4, 0, 4}), .to = b.indexOf({4, 0, 3})});
        CastleRights blackOnly = 0;
        for (int d = 0; d < kCastleDirCount; ++d)
            blackOnly = static_cast<CastleRights>(blackOnly | castleRight(Color::Black, d));
        check(b.castleRights() == blackOnly, "a king move ends all of its side's rights and keeps the other side's");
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

        b.applyMove(Move{.from = whitePawnFrom, .to = whitePawnTo});  // double step, now black to move

        const Move* ep = nullptr;
        const auto moves = b.legalMovesFrom(blackPawn);
        for (const Move& m : moves) {
            if (m.enPassant && m.to == epSquare) ep = &m;
        }
        check(ep != nullptr, "black pawn may capture en passant right after the double step");
        if (ep) {
            b.applyMove(*ep);
            check(!b.at(whitePawnTo), "the passed white pawn is removed");
            check(b.at(epSquare) == Piece{PieceType::Pawn, Color::Black}, "black pawn lands on the skipped square");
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
        play(b, {3, 1, 4}, {3, 3, 4});
        play(b, {0, 7, 0}, {0, 6, 0});  // black plays a king move instead
        play(b, {7, 7, 7}, {7, 6, 7});  // white too, so the old chance must not come back
        bool ep = false;
        for (const Move& m : b.legalMovesFrom(b.indexOf({4, 3, 4}))) {
            if (m.enPassant) ep = true;
        }
        check(!ep, "en passant is not available after the opponent moved something else");
    }

    // 10. Draws.
    {
        // Kings with one knight cannot mate; with a rook they can.
        Board minor;
        minor.set(minor.indexOf({0, 0, 0}), Piece{PieceType::King, Color::White});
        minor.set(minor.indexOf({7, 7, 7}), Piece{PieceType::King, Color::Black});
        minor.set(minor.indexOf({3, 3, 3}), Piece{PieceType::Knight, Color::White});
        check(minor.state() == GameState::DrawMaterial, "king and knight against king is a draw");
        minor.set(minor.indexOf({3, 3, 3}), Piece{PieceType::Rook, Color::White});
        check(minor.state() == GameState::Playing, "king and rook against king plays on");

        // Threefold repetition: both kings step out and back twice; the start position comes a third time.
        Board b;
        b.set(b.indexOf({0, 0, 0}), Piece{PieceType::King, Color::White});
        b.set(b.indexOf({7, 7, 7}), Piece{PieceType::King, Color::Black});
        b.set(b.indexOf({3, 3, 3}), Piece{PieceType::Rook, Color::White});
        b.set(b.indexOf({4, 4, 4}), Piece{PieceType::Rook, Color::Black});
        auto shuffle = [&] {
            play(b, {0, 0, 0}, {1, 0, 0});
            play(b, {7, 7, 7}, {6, 7, 7});
            play(b, {1, 0, 0}, {0, 0, 0});
            play(b, {6, 7, 7}, {7, 7, 7});
        };
        shuffle();
        check(b.state() == GameState::Playing, "the second occurrence of a position is not yet a draw");
        shuffle();
        check(b.state() == GameState::DrawRepetition, "the third occurrence of a position is a draw");

        // Fifty-move rule: 100 plies without a capture or a pawn move (it is checked before the repetition).
        for (int i = 0; i < 23; ++i) shuffle();
        check(b.halfmoveClock() == 100, "the fifty-move clock counts plies");
        check(b.state() == GameState::DrawFiftyMoves, "100 plies without capture or pawn move is a draw");

        b.set(b.indexOf({2, 1, 2}), Piece{PieceType::Pawn, Color::White});
        play(b, {2, 1, 2}, {2, 2, 2});
        check(b.halfmoveClock() == 0, "a pawn move resets the fifty-move clock");
    }

    if (failures == 0) {
        std::printf("ALL TESTS PASSED\n");
    } else {
        std::printf("%d TEST(S) FAILED\n", failures);
    }
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
