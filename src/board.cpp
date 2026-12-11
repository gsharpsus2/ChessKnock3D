#include "board.hpp"

#include <algorithm>
#include <cstdlib>

namespace chess3d {
namespace {

struct Vec3i {
    int x;
    int y;
    int z;
};

int nonZeroCount(int x, int y, int z) { return (x != 0) + (y != 0) + (z != 0); }

// Directions for sliding and stepping pieces, built once.
const std::vector<Vec3i> kAxisDirs = [] {  // rook: 6 straight directions
    std::vector<Vec3i> d;
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y)
            for (int z = -1; z <= 1; ++z)
                if (nonZeroCount(x, y, z) == 1) d.push_back({x, y, z});
    return d;
}();

const std::vector<Vec3i> kDiag2Dirs = [] {  // bishop: 12 diagonals inside one plane
    std::vector<Vec3i> d;
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y)
            for (int z = -1; z <= 1; ++z)
                if (nonZeroCount(x, y, z) == 2) d.push_back({x, y, z});
    return d;
}();

const std::vector<Vec3i> kAllDirs = [] {  // queen and king: all 26 neighbours
    std::vector<Vec3i> d;
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y)
            for (int z = -1; z <= 1; ++z)
                if (nonZeroCount(x, y, z) > 0) d.push_back({x, y, z});
    return d;
}();

const std::vector<Vec3i> kKnightJumps = [] {  // knight: offsets that are a permutation of (0, 1, 2) with signs
    std::vector<Vec3i> d;
    for (int x = -2; x <= 2; ++x)
        for (int y = -2; y <= 2; ++y)
            for (int z = -2; z <= 2; ++z) {
                int a[3] = {std::abs(x), std::abs(y), std::abs(z)};
                if (a[0] > a[1]) std::swap(a[0], a[1]);
                if (a[1] > a[2]) std::swap(a[1], a[2]);
                if (a[0] > a[1]) std::swap(a[0], a[1]);
                if (a[0] == 0 && a[1] == 1 && a[2] == 2) d.push_back({x, y, z});
            }
    return d;
}();

// Pawns advance along y (rank): white towards the last rank, black towards rank 1.
int forwardDy(Color c) { return c == Color::White ? 1 : -1; }
int startRank(Color c, int n) { return c == Color::White ? 1 : n - 2; }
int lastRank(Color c, int n) { return c == Color::White ? n - 1 : 0; }

// Classic 8x8x8: on every level the back rank holds a rook, knight, bishop, queen, king (e file), bishop,
// knight, rook; the e file holds the standard set along the levels: K on level 0, Q on -1, B on +1, and so on.
Board classicPosition() {
    constexpr PieceType kEFile[kClassicSize] = {
        PieceType::Rook,    // level -4
        PieceType::Knight,  // level -3
        PieceType::Bishop,  // level -2
        PieceType::Queen,   // level -1
        PieceType::King,    // level  0
        PieceType::Bishop,  // level +1
        PieceType::Knight,  // level +2
        PieceType::Rook,    // level +3
    };
    constexpr PieceType kBackRank[kClassicSize] = {
        PieceType::Rook, PieceType::Knight, PieceType::Bishop, PieceType::Queen,
        PieceType::King /* e file, replaced by kEFile */, PieceType::Bishop, PieceType::Knight, PieceType::Rook,
    };

    Board b(kClassicSize);
    const int n = b.size();
    for (Color side : {Color::White, Color::Black}) {
        const bool white = side == Color::White;
        // Row 0 of the layout is the back rank and row 1 the pawn rank, counted from the side's own edge.
        auto rankY = [&](int fromEdge) { return white ? fromEdge : n - 1 - fromEdge; };

        for (int z = 0; z < n; ++z) {
            for (int x = 0; x < n; ++x) {
                b.set(b.indexOf({x, rankY(1), z}), Piece{PieceType::Pawn, side});  // pawns on rank 2 / rank 7
                const PieceType type = (x == n / 2) ? kEFile[z] : kBackRank[x];
                b.set(b.indexOf({x, rankY(0), z}), Piece{type, side});
            }
        }
    }
    b.setCastleRights(kWhiteKingSide | kWhiteQueenSide | kBlackKingSide | kBlackQueenSide);
    return b;
}

// Seven: no queens and no castling. Rank 1 of each side is a ring around the king in its (x, z) plane:
// the king in the centre, bishops on the first ring around it, knights on the second, rooks on the outer ring.
// Rank 2 is all pawns.
Board sevenPosition() {
    Board b(kSevenSize);
    const int n = b.size();
    const int c = b.center();
    for (Color side : {Color::White, Color::Black}) {
        const bool white = side == Color::White;
        auto rankY = [&](int fromEdge) { return white ? fromEdge : n - 1 - fromEdge; };

        for (int z = 0; z < n; ++z) {
            for (int x = 0; x < n; ++x) {
                b.set(b.indexOf({x, rankY(1), z}), Piece{PieceType::Pawn, side});
                const int ring = std::max(std::abs(x - c), std::abs(z - c));
                const PieceType type = ring == 0   ? PieceType::King
                                       : ring == 1 ? PieceType::Bishop
                                       : ring == 2 ? PieceType::Knight
                                                   : PieceType::Rook;
                b.set(b.indexOf({x, rankY(0), z}), Piece{type, side});
            }
        }
    }
    return b;
}

// Classic arrangement without queens, on 7 files and 7 levels. Back rank R N B K B N R (the king's file is
// the middle one, x = 3); the middle file holds the standard set across the levels, from level -3 to +3:
// R N B K B N R, the king on level 0. Pawns on rank 2 on every level; castling as in the classic game.
Board sevenClassicPosition() {
    constexpr PieceType kMiddleFile[kSevenSize] = {
        PieceType::Rook, PieceType::Knight, PieceType::Bishop, PieceType::King,
        PieceType::Bishop, PieceType::Knight, PieceType::Rook,
    };
    constexpr PieceType kBackRank[kSevenSize] = {
        PieceType::Rook, PieceType::Knight, PieceType::Bishop, PieceType::King /* middle file */,
        PieceType::Bishop, PieceType::Knight, PieceType::Rook,
    };

    Board b(kSevenSize);
    const int n = b.size();
    for (Color side : {Color::White, Color::Black}) {
        const bool white = side == Color::White;
        auto rankY = [&](int fromEdge) { return white ? fromEdge : n - 1 - fromEdge; };
        for (int z = 0; z < n; ++z) {
            for (int x = 0; x < n; ++x) {
                b.set(b.indexOf({x, rankY(1), z}), Piece{PieceType::Pawn, side});
                const PieceType type = (x == n / 2) ? kMiddleFile[z] : kBackRank[x];
                b.set(b.indexOf({x, rankY(0), z}), Piece{type, side});
            }
        }
    }
    b.setCastleRights(kWhiteKingSide | kWhiteQueenSide | kBlackKingSide | kBlackQueenSide);
    return b;
}

}  // namespace

Board::Board(int size) : size_(size), cells_(static_cast<std::size_t>(size * size * size)) {}

Board Board::initialPosition(Variant variant) {
    switch (variant) {
        case Variant::Seven: return sevenPosition();
        case Variant::SevenClassic: return sevenClassicPosition();
        case Variant::Classic: break;
    }
    return classicPosition();
}

std::vector<int> Board::attackTargets(int from) const {
    std::vector<int> out;
    const auto& piece = cells_[static_cast<std::size_t>(from)];
    if (!piece) return out;

    const Coord c = coordOf(from);

    auto slide = [&](const Vec3i& d) {
        int x = c.x + d.x, y = c.y + d.y, z = c.z + d.z;
        while (inBounds(x, y, z)) {
            const int idx = indexOf({x, y, z});
            out.push_back(idx);
            if (cells_[static_cast<std::size_t>(idx)]) break;  // slide stops at the first piece
            x += d.x;
            y += d.y;
            z += d.z;
        }
    };
    auto step = [&](const Vec3i& d) {
        const int x = c.x + d.x, y = c.y + d.y, z = c.z + d.z;
        if (inBounds(x, y, z)) out.push_back(indexOf({x, y, z}));
    };

    switch (piece->type) {
        case PieceType::Rook:
            for (const auto& d : kAxisDirs) slide(d);
            break;
        case PieceType::Bishop:
            for (const auto& d : kDiag2Dirs) slide(d);
            break;
        case PieceType::Queen:
            for (const auto& d : kAllDirs) slide(d);
            break;
        case PieceType::King:
            for (const auto& d : kAllDirs) step(d);
            break;
        case PieceType::Knight:
            for (const auto& d : kKnightJumps) step(d);
            break;
        case PieceType::Pawn: {
            // Captures: one step forward along y plus a lateral step along x, z, or both (the eight cells
            // ahead of the pawn that are not straight ahead). Diagonals across levels are included.
            const int dy = forwardDy(piece->color);
            for (int dx : {-1, 0, 1}) {
                for (int dz : {-1, 0, 1}) {
                    if (dx == 0 && dz == 0) continue;
                    step({dx, dy, dz});
                }
            }
            break;
        }
    }
    return out;
}

void Board::pseudoMoves(int from, std::vector<Move>& out) const {
    const auto& piece = cells_[static_cast<std::size_t>(from)];
    if (!piece) return;
    const Color side = piece->color;

    if (piece->type == PieceType::Pawn) {
        const Coord c = coordOf(from);
        const int dy = forwardDy(side);
        const int y1 = c.y + dy;
        if (inBounds(c.x, y1, c.z) && !cells_[static_cast<std::size_t>(indexOf({c.x, y1, c.z}))]) {
            out.push_back({from, indexOf({c.x, y1, c.z}), false, y1 == lastRank(side, size_)});
            const int y2 = c.y + 2 * dy;
            if (c.y == startRank(side, size_) && inBounds(c.x, y2, c.z) &&
                !cells_[static_cast<std::size_t>(indexOf({c.x, y2, c.z}))]) {
                out.push_back({from, indexOf({c.x, y2, c.z}), false, false});
            }
        }
        for (int target : attackTargets(from)) {
            const auto& victim = cells_[static_cast<std::size_t>(target)];
            if (victim && victim->color != side) {
                out.push_back({from, target, true, coordOf(target).y == lastRank(side, size_)});
            }
        }
        // En passant: the target square is empty and the pawn next to it just double-stepped.
        if (epTarget_ >= 0 && epPawn_ >= 0 && !cells_[static_cast<std::size_t>(epTarget_)]) {
            const auto& passed = cells_[static_cast<std::size_t>(epPawn_)];
            for (int target : attackTargets(from)) {
                if (target == epTarget_ && passed && passed->type == PieceType::Pawn && passed->color != side) {
                    out.push_back({from, target, true, false, false, true});
                }
            }
        }
        return;
    }

    for (int target : attackTargets(from)) {
        const auto& victim = cells_[static_cast<std::size_t>(target)];
        if (!victim || victim->color != side) {
            out.push_back({from, target, victim.has_value(), false});
        }
    }
    if (piece->type == PieceType::King) addCastling(from, side, out);
}

void Board::addCastling(int from, Color side, std::vector<Move>& out) const {
    if (castleRights_ == 0) return;  // no castling rights (for example in the seven-level variant)
    const int n = size_;
    const int c = center();
    const int homeY = side == Color::White ? 0 : n - 1;
    const Coord k = coordOf(from);
    if (k.x != c || k.y != homeY || k.z != c) return;  // the king must stand on its home square
    const Color enemy = opposite(side);
    if (isSquareAttacked(from, enemy)) return;         // no castling out of check

    for (bool kingSide : {true, false}) {
        std::uint8_t bit = 0;
        if (side == Color::White) bit = kingSide ? kWhiteKingSide : kWhiteQueenSide;
        else bit = kingSide ? kBlackKingSide : kBlackQueenSide;
        if (!(castleRights_ & bit)) continue;

        const int rookX = kingSide ? n - 1 : 0;
        const auto& rook = cells_[static_cast<std::size_t>(indexOf({rookX, homeY, c}))];
        if (!rook || rook->type != PieceType::Rook || rook->color != side) continue;

        bool clear = true;
        for (int x = std::min(c, rookX) + 1; x < std::max(c, rookX); ++x) {
            if (cells_[static_cast<std::size_t>(indexOf({x, homeY, c}))]) clear = false;
        }
        const int step = kingSide ? 1 : -1;
        const int dest = c + 2 * step;
        // The king may not pass through or land on an attacked square.
        for (int x : {c + step, dest}) {
            if (isSquareAttacked(indexOf({x, homeY, c}), enemy)) clear = false;
        }
        if (clear) out.push_back({from, indexOf({dest, homeY, c}), false, false, true, false});
    }
}

void Board::makeRawMove(const Move& m) {
    auto moving = cells_[static_cast<std::size_t>(m.from)];
    if (!moving) return;

    if (m.enPassant && epPawn_ >= 0) cells_[static_cast<std::size_t>(epPawn_)].reset();

    if (m.castle) {
        const Coord k = coordOf(m.from);
        const Coord t = coordOf(m.to);
        const bool kingSide = t.x > k.x;
        const int rookFrom = indexOf({kingSide ? size_ - 1 : 0, k.y, k.z});
        const int rookTo = indexOf({kingSide ? t.x - 1 : t.x + 1, k.y, k.z});
        cells_[static_cast<std::size_t>(rookTo)] = cells_[static_cast<std::size_t>(rookFrom)];
        cells_[static_cast<std::size_t>(rookFrom)].reset();
    }

    if (m.promotion) moving->type = PieceType::Queen;
    cells_[static_cast<std::size_t>(m.to)] = moving;
    cells_[static_cast<std::size_t>(m.from)].reset();

    // A king move ends both of its side's castling rights.
    if (moving->type == PieceType::King) {
        const std::uint8_t mask = moving->color == Color::White
                                      ? static_cast<std::uint8_t>(kWhiteKingSide | kWhiteQueenSide)
                                      : static_cast<std::uint8_t>(kBlackKingSide | kBlackQueenSide);
        castleRights_ &= static_cast<std::uint8_t>(~mask);
    }
    // A move from or to a rook's home corner ends that rook's castling right.
    const int c = center();
    for (int sq : {m.from, m.to}) {
        if (sq == indexOf({size_ - 1, 0, c})) castleRights_ &= static_cast<std::uint8_t>(~kWhiteKingSide);
        if (sq == indexOf({0, 0, c})) castleRights_ &= static_cast<std::uint8_t>(~kWhiteQueenSide);
        if (sq == indexOf({size_ - 1, size_ - 1, c})) castleRights_ &= static_cast<std::uint8_t>(~kBlackKingSide);
        if (sq == indexOf({0, size_ - 1, c})) castleRights_ &= static_cast<std::uint8_t>(~kBlackQueenSide);
    }
}

// Reverse lookup: walk outwards from the target square instead of generating every
// enemy piece's attacks. The offset sets are symmetric, so the rays match attackTargets().
bool Board::isSquareAttacked(int idx, Color by) const {
    const Coord t = coordOf(idx);
    auto pieceAt = [&](int x, int y, int z) -> const std::optional<Piece>* {
        if (!inBounds(x, y, z)) return nullptr;
        return &cells_[static_cast<std::size_t>(indexOf({x, y, z}))];
    };
    auto isEnemy = [&](const std::optional<Piece>* p, PieceType type) {
        return p && *p && (*p)->color == by && (*p)->type == type;
    };

    // Knights.
    for (const auto& j : kKnightJumps) {
        if (isEnemy(pieceAt(t.x + j.x, t.y + j.y, t.z + j.z), PieceType::Knight)) return true;
    }
    // King and pawns (one step away).
    for (const auto& d : kAllDirs) {
        if (isEnemy(pieceAt(t.x + d.x, t.y + d.y, t.z + d.z), PieceType::King)) return true;
    }
    const int dy = forwardDy(by);
    for (int dx : {-1, 0, 1}) {
        for (int dz : {-1, 0, 1}) {
            if (dx == 0 && dz == 0) continue;
            // A pawn at p attacks t when t = p + (dx, dy, dz), so p = t - (dx, dy, dz).
            if (isEnemy(pieceAt(t.x - dx, t.y - dy, t.z - dz), PieceType::Pawn)) return true;
        }
    }
    // Sliding pieces: the first piece met along each ray decides.
    for (const auto& d : kAllDirs) {
        const int n = nonZeroCount(d.x, d.y, d.z);
        int x = t.x + d.x, y = t.y + d.y, z = t.z + d.z;
        while (inBounds(x, y, z)) {
            const auto& p = cells_[static_cast<std::size_t>(indexOf({x, y, z}))];
            if (p) {
                if (p->color == by) {
                    if (p->type == PieceType::Queen) return true;
                    if (n == 1 && p->type == PieceType::Rook) return true;
                    if (n == 2 && p->type == PieceType::Bishop) return true;
                }
                break;
            }
            x += d.x;
            y += d.y;
            z += d.z;
        }
    }
    return false;
}

int Board::findKing(Color c) const {
    for (int s = 0; s < cellCount(); ++s) {
        const auto& p = cells_[static_cast<std::size_t>(s)];
        if (p && p->type == PieceType::King && p->color == c) return s;
    }
    return -1;
}

bool Board::isInCheck(Color c) const {
    const int king = findKing(c);
    if (king < 0) return false;
    return isSquareAttacked(king, opposite(c));
}

std::vector<Move> Board::legalMovesFrom(int from) const {
    std::vector<Move> out;
    const auto& piece = cells_[static_cast<std::size_t>(from)];
    if (!piece) return out;

    std::vector<Move> pseudo;
    pseudoMoves(from, pseudo);
    for (const Move& m : pseudo) {
        Board after = *this;
        after.makeRawMove(m);
        if (!after.isInCheck(piece->color)) out.push_back(m);
    }
    return out;
}

std::vector<Move> Board::legalMoves(Color c) const {
    std::vector<Move> out;
    for (int s = 0; s < cellCount(); ++s) {
        const auto& p = cells_[static_cast<std::size_t>(s)];
        if (!p || p->color != c) continue;
        auto moves = legalMovesFrom(s);
        out.insert(out.end(), moves.begin(), moves.end());
    }
    return out;
}

void Board::applyMove(const Move& m) {
    const auto& moved = cells_[static_cast<std::size_t>(m.from)];
    const bool doublePush = moved && moved->type == PieceType::Pawn &&
                            std::abs(coordOf(m.to).y - coordOf(m.from).y) == 2;

    makeRawMove(m);

    // En passant is available only for the reply right after a double step.
    epTarget_ = -1;
    epPawn_ = -1;
    if (doublePush) {
        const Coord f = coordOf(m.from);
        const Coord t = coordOf(m.to);
        epTarget_ = indexOf({f.x, (f.y + t.y) / 2, f.z});
        epPawn_ = m.to;
    }
    toMove_ = opposite(toMove_);
}

GameState Board::state() const {
    const bool check = isInCheck(toMove_);
    const bool hasMove = !legalMoves(toMove_).empty();
    if (!hasMove) return check ? GameState::Checkmate : GameState::Stalemate;
    return check ? GameState::Check : GameState::Playing;
}

std::string coordName(const Board& board, int idx) {
    const Coord c = board.coordOf(idx);
    const int level = c.z - board.center();  // level 0 is the king's level
    return std::string{static_cast<char>('a' + c.x), static_cast<char>('1' + c.y)} + "/" +
           (level > 0 ? "+" : "") + std::to_string(level);
}

std::string pieceNameRu(PieceType type) {
    switch (type) {
        case PieceType::King: return "Король";
        case PieceType::Queen: return "Ферзь";
        case PieceType::Rook: return "Ладья";
        case PieceType::Bishop: return "Офицер";
        case PieceType::Knight: return "Конь";
        case PieceType::Pawn: return "Пешка";
    }
    return "?";
}

std::string moveText(const Board& before, const Move& m) {
    const auto& p = before.at(m.from);
    std::string text = p ? pieceNameRu(p->type) : std::string("?");
    text += " " + coordName(before, m.from) + " → " + coordName(before, m.to);
    if (m.castle) text += " (рокировка)";
    else if (m.enPassant) text += " (взятие на проходе)";
    else if (m.capture) text += " (взятие)";
    if (m.promotion) text += " (превращение в ферзя)";
    return text;
}

}  // namespace chess3d
