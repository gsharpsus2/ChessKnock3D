#include "board.hpp"

#include <algorithm>
#include <format>
#include <stdexcept>
#include <utility>

namespace chess3d {
namespace {

struct Vec3i {
    int x;
    int y;
    int z;
};

constexpr int absInt(int v) { return v < 0 ? -v : v; }
constexpr int nonZeroCount(int x, int y, int z) { return (x != 0) + (y != 0) + (z != 0); }

// Every offset (x, y, z) in [-range, range]^3 that satisfies `pred`, in a fixed order. N must be the exact count:
// a wrong N stops the compilation.
template <std::size_t N, class Pred>
consteval std::array<Vec3i, N> collectDirs(int range, Pred pred) {
    std::array<Vec3i, N> out{};
    std::size_t k = 0;
    for (int x = -range; x <= range; ++x)
        for (int y = -range; y <= range; ++y)
            for (int z = -range; z <= range; ++z)
                if (pred(x, y, z)) {
                    if (k == N) throw "too many directions";
                    out[k++] = {x, y, z};
                }
    if (k != N) throw "too few directions";
    return out;
}

// Rook: 6 straight directions.
constexpr auto kAxisDirs = collectDirs<6>(1, [](int x, int y, int z) { return nonZeroCount(x, y, z) == 1; });
// Bishop: 12 diagonals inside one plane.
constexpr auto kDiag2Dirs = collectDirs<12>(1, [](int x, int y, int z) { return nonZeroCount(x, y, z) == 2; });
// Queen and king: all 26 neighbours.
constexpr auto kAllDirs = collectDirs<26>(1, [](int x, int y, int z) { return nonZeroCount(x, y, z) > 0; });
// Knight: offsets whose absolute values are a permutation of (0, 1, 2).
constexpr auto kKnightJumps = collectDirs<24>(2, [](int x, int y, int z) {
    const int a = absInt(x), b = absInt(y), c = absInt(z);
    return a + b + c == 3 && a * b * c == 0 && (a == 2 || b == 2 || c == 2);
});
// Pawn captures: one step forward along y plus a lateral step along x, z, or both (the eight cells ahead of the
// pawn that are not straight ahead). Diagonals across levels are included.
constexpr auto kWhitePawnCaptures = collectDirs<8>(1, [](int x, int y, int z) { return y == 1 && (x != 0 || z != 0); });
constexpr auto kBlackPawnCaptures =
    collectDirs<8>(1, [](int x, int y, int z) { return y == -1 && (x != 0 || z != 0); });

// Pawns advance along y (rank): white towards the last rank, black towards rank 1.
constexpr int forwardDy(Color c) { return c == Color::White ? 1 : -1; }
constexpr int startRank(Color c, int n) { return c == Color::White ? 1 : n - 2; }
constexpr int lastRank(Color c, int n) { return c == Color::White ? n - 1 : 0; }
constexpr const std::array<Vec3i, 8>& pawnCaptures(Color c) {
    return c == Color::White ? kWhitePawnCaptures : kBlackPawnCaptures;
}

// A step in the back plane (x, z); the king's castling lines are the eight steps, in the order of castleRight().
struct PlaneStep {
    int x;
    int z;
};
// Horizontal pair (king side first), vertical pair, then the four diagonals towards the corners.
constexpr std::array<PlaneStep, kCastleDirCount> kCastleSteps = {
    {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, -1}, {1, -1}, {-1, 1}}};

// The rook of castling line `s` from `king`: in the corner of the back plane for a diagonal line, and on the edge at
// the end of a horizontal or vertical line.
Coord castleRookHome(Coord king, PlaneStep s, int n) {
    if (s.x != 0 && s.z != 0) return {s.x > 0 ? n - 1 : 0, king.y, s.z > 0 ? n - 1 : 0};
    int x = king.x;
    int z = king.z;
    while (x + s.x >= 0 && x + s.x < n && z + s.z >= 0 && z + s.z < n) {
        x += s.x;
        z += s.z;
    }
    return {x, king.y, z};
}

// Every castling right of one side.
constexpr CastleRights sideCastleMask(Color side) {
    return static_cast<CastleRights>(0xFFu << (kCastleDirCount * static_cast<int>(side)));
}

// Cell codes: 0 is empty, otherwise 1 + type + kPieceTypeCount * colour.
constexpr int kCellCodes = 1 + 2 * kPieceTypeCount;
constexpr std::uint8_t encode(Piece p) {
    return static_cast<std::uint8_t>(1 + static_cast<int>(p.type) + kPieceTypeCount * static_cast<int>(p.color));
}
constexpr PieceType typeOf(std::uint8_t c) { return static_cast<PieceType>((c - 1) % kPieceTypeCount); }
// Cells hold codes 1..2*kPieceTypeCount; the mask only keeps the value inside Color for any byte.
constexpr Color colorOf(std::uint8_t c) { return static_cast<Color>(((c - 1) / kPieceTypeCount) & 1); }
constexpr bool isPiece(std::uint8_t c, PieceType type, Color color) { return c != 0 && c == encode({type, color}); }

// Zobrist keys, fixed for every run (splitmix64 from a constant seed).
struct Zobrist {
    std::array<std::array<std::uint64_t, kCellCodes>, kMaxCells> piece{};
    std::array<std::uint64_t, 16> castle{};
    std::array<std::uint64_t, kMaxCells> ep{};
    std::uint64_t side = 0;
};

const Zobrist& zobrist() {
    static const Zobrist z = [] {
        Zobrist k;
        std::uint64_t state = 0x3D3D3D3D12345678ull;
        auto next = [&state] {
            std::uint64_t v = (state += 0x9E3779B97F4A7C15ull);
            v = (v ^ (v >> 30)) * 0xBF58476D1CE4E5B9ull;
            v = (v ^ (v >> 27)) * 0x94D049BB133111EBull;
            return v ^ (v >> 31);
        };
        for (auto& cell : k.piece)
            for (std::size_t c = 1; c < cell.size(); ++c) cell[c] = next();
        for (auto& v : k.castle) v = next();
        for (auto& v : k.ep) v = next();
        k.side = next();
        return k;
    }();
    return z;
}

// Zobrist part of the castling rights: one key per right, XOR-ed together, so no rights give 0.
std::uint64_t castleHash(CastleRights rights) {
    const auto& keys = zobrist().castle;
    std::uint64_t h = 0;
    for (std::size_t i = 0; i < keys.size(); ++i) {
        if (rights & (1u << i)) h ^= keys[i];
    }
    return h;
}

// Classic 8x8x8: on every level the back rank holds a rook, knight, bishop, queen, king (e file), bishop,
// knight, rook; the e file holds the standard set along the levels: K on level 0, Q on -1, B on +1, and so on.
Board classicPosition() {
    using enum PieceType;
    constexpr PieceType kEFile[kClassicSize] = {
        Rook,    // level -4
        Knight,  // level -3
        Bishop,  // level -2
        Queen,   // level -1
        King,    // level  0
        Bishop,  // level +1
        Knight,  // level +2
        Rook,    // level +3
    };
    constexpr PieceType kBackRank[kClassicSize] = {
        Rook, Knight, Bishop, Queen, King /* e file, replaced by kEFile */, Bishop, Knight, Rook,
    };

    Board b(kClassicSize);
    const int n = b.size();
    for (Color side : {Color::White, Color::Black}) {
        const bool white = side == Color::White;
        // Row 0 of the layout is the back rank and row 1 the pawn rank, counted from the side's own edge.
        auto rankY = [&](int fromEdge) { return white ? fromEdge : n - 1 - fromEdge; };

        for (int z = 0; z < n; ++z) {
            for (int x = 0; x < n; ++x) {
                b.set(b.indexOf({x, rankY(1), z}), Piece{Pawn, side});  // pawns on rank 2 / rank 7
                const PieceType type = (x == n / 2) ? kEFile[z] : kBackRank[x];
                b.set(b.indexOf({x, rankY(0), z}), Piece{type, side});
            }
        }
    }
    b.setCastleRights(kAllCastleRights);
    return b;
}

// Seven: no queens and no castling. Rank 1 of each side is a ring around the king in its (x, z) plane:
// the king in the centre, bishops on the first ring around it, knights on the second, rooks on the outer ring.
// Rank 2 is all pawns.
Board sevenPosition() {
    using enum PieceType;
    Board b(kSevenSize);
    const int n = b.size();
    const int c = b.center();
    for (Color side : {Color::White, Color::Black}) {
        const bool white = side == Color::White;
        auto rankY = [&](int fromEdge) { return white ? fromEdge : n - 1 - fromEdge; };

        for (int z = 0; z < n; ++z) {
            for (int x = 0; x < n; ++x) {
                b.set(b.indexOf({x, rankY(1), z}), Piece{Pawn, side});
                const int ring = std::max(absInt(x - c), absInt(z - c));
                const PieceType type = ring == 0 ? King : ring == 1 ? Bishop : ring == 2 ? Knight : Rook;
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
    using enum PieceType;
    constexpr PieceType kMiddleFile[kSevenSize] = {Rook, Knight, Bishop, King, Bishop, Knight, Rook};
    constexpr PieceType kBackRank[kSevenSize] = {Rook, Knight, Bishop, King /* middle file */, Bishop, Knight, Rook};

    Board b(kSevenSize);
    const int n = b.size();
    for (Color side : {Color::White, Color::Black}) {
        const bool white = side == Color::White;
        auto rankY = [&](int fromEdge) { return white ? fromEdge : n - 1 - fromEdge; };
        for (int z = 0; z < n; ++z) {
            for (int x = 0; x < n; ++x) {
                b.set(b.indexOf({x, rankY(1), z}), Piece{Pawn, side});
                const PieceType type = (x == n / 2) ? kMiddleFile[z] : kBackRank[x];
                b.set(b.indexOf({x, rankY(0), z}), Piece{type, side});
            }
        }
    }
    b.setCastleRights(kAllCastleRights);
    return b;
}

}  // namespace

Board::Board(int size) : size_(size) {
    if (size < 1 || size > kMaxSize) throw std::invalid_argument("chess3d::Board: size must be 1..kMaxSize");
}

Board Board::initialPosition(Variant variant) {
    switch (variant) {
        case Variant::Seven: return sevenPosition();
        case Variant::SevenClassic: return sevenClassicPosition();
        case Variant::Classic: break;
    }
    return classicPosition();
}

std::optional<Piece> Board::at(int idx) const {
    const Cell c = cell(idx);
    if (!c) return std::nullopt;
    return Piece{typeOf(c), colorOf(c)};
}

void Board::set(int idx, std::optional<Piece> piece) { put(idx, piece ? encode(*piece) : Cell{0}); }

void Board::put(int idx, Cell c) {
    const auto& z = zobrist().piece[static_cast<std::size_t>(idx)];
    if (const Cell old = cell(idx)) {
        hash_ ^= z[old];
        auto& king = kings_[static_cast<std::size_t>(colorOf(old))];
        if (typeOf(old) == PieceType::King && king == idx) king = -1;
    }
    cell(idx) = c;
    if (c) {
        hash_ ^= z[c];
        if (typeOf(c) == PieceType::King) kings_[static_cast<std::size_t>(colorOf(c))] = idx;
    }
}

void Board::setSideToMove(Color c) {
    if (c != toMove_) hash_ ^= zobrist().side;
    toMove_ = c;
}

void Board::setCastleRights(CastleRights rights) {
    hash_ ^= castleHash(castleRights_) ^ castleHash(rights);
    castleRights_ = rights;
}

template <class F>
void Board::forEachAttack(int from, const F& f) const {
    const Cell piece = cell(from);
    if (!piece) return;
    const Coord c = coordOf(from);

    auto slide = [&](const auto& dirs) {
        for (const Vec3i& d : dirs) {
            int x = c.x + d.x, y = c.y + d.y, z = c.z + d.z;
            while (inBounds(x, y, z)) {
                const int idx = indexOf({x, y, z});
                f(idx);
                if (cell(idx)) break;  // a slide stops at the first piece
                x += d.x;
                y += d.y;
                z += d.z;
            }
        }
    };
    auto step = [&](const auto& dirs) {
        for (const Vec3i& d : dirs) {
            const int x = c.x + d.x, y = c.y + d.y, z = c.z + d.z;
            if (inBounds(x, y, z)) f(indexOf({x, y, z}));
        }
    };

    using enum PieceType;
    switch (typeOf(piece)) {
        case Rook: slide(kAxisDirs); break;
        case Bishop: slide(kDiag2Dirs); break;
        case Queen: slide(kAllDirs); break;
        case King: step(kAllDirs); break;
        case Knight: step(kKnightJumps); break;
        case Pawn: step(pawnCaptures(colorOf(piece))); break;
    }
}

void Board::pseudoMoves(int from, std::vector<Move>& out) const {
    const Cell piece = cell(from);
    if (!piece) return;
    const Color side = colorOf(piece);

    if (typeOf(piece) == PieceType::Pawn) {
        const int last = lastRank(side, size_);
        // A pawn that reaches the last rank offers one move per promotion piece.
        auto add = [&](int to, bool capture, bool enPassant) {
            if (coordOf(to).y == last) {
                for (PieceType type : kPromotionTypes) {
                    out.push_back({.from = from, .to = to, .capture = capture, .promotion = type});
                }
            } else {
                out.push_back({.from = from, .to = to, .capture = capture, .enPassant = enPassant});
            }
        };
        const Coord c = coordOf(from);
        const int dy = forwardDy(side);
        const int y1 = c.y + dy;
        if (inBounds(c.x, y1, c.z) && !cell(indexOf({c.x, y1, c.z}))) {
            add(indexOf({c.x, y1, c.z}), false, false);
            const int y2 = c.y + 2 * dy;
            if (c.y == startRank(side, size_) && inBounds(c.x, y2, c.z) && !cell(indexOf({c.x, y2, c.z}))) {
                add(indexOf({c.x, y2, c.z}), false, false);
            }
        }
        forEachAttack(from, [&](int target) {
            const Cell victim = cell(target);
            if (victim) {
                if (colorOf(victim) != side) add(target, true, false);
            } else if (target == epTarget_ && epPawn_ >= 0 && isPiece(cell(epPawn_), PieceType::Pawn, opposite(side))) {
                // En passant: the target square is empty and the pawn next to it just double-stepped.
                add(target, true, true);
            }
        });
        return;
    }

    forEachAttack(from, [&](int target) {
        const Cell victim = cell(target);
        if (!victim || colorOf(victim) != side) out.push_back({.from = from, .to = target, .capture = victim != 0});
    });
    if (typeOf(piece) == PieceType::King) addCastling(from, side, out);
}

void Board::addCastling(int from, Color side, std::vector<Move>& out) const {
    if (castleRights_ == 0) return;  // no castling rights (for example in the seven-level variant)
    const int n = size_;
    const int c = center();
    const int homeY = side == Color::White ? 0 : n - 1;
    const Coord k = coordOf(from);
    if (k.x != c || k.y != homeY || k.z != c) return;  // the king must stand on its home square
    const Color enemy = opposite(side);
    if (isSquareAttacked(from, enemy)) return;  // no castling out of check

    for (int d = 0; d < kCastleDirCount; ++d) {
        if (!(castleRights_ & castleRight(side, d))) continue;

        const PlaneStep s = kCastleSteps[static_cast<std::size_t>(d)];
        const Coord rook = castleRookHome(k, s, n);
        if (!isPiece(cell(indexOf(rook)), PieceType::Rook, side)) continue;

        // The squares the king crosses are empty. A horizontal or vertical castling also needs the squares between
        // the king and the rook empty. A diagonal rook runs from its corner along the edge of the back plane, first
        // along x and then along z, to the square the king crossed; every square of that run must be empty too.
        const bool diagonal = s.x != 0 && s.z != 0;
        const int reach = std::max(absInt(rook.x - c), absInt(rook.z - c));
        bool clear = true;
        if (diagonal) {
            const int landX = c + s.x;
            const int landZ = c + s.z;
            const int dirX = landX > rook.x ? 1 : -1;
            for (int x = rook.x + dirX; clear; x += dirX) {
                if (cell(indexOf({x, homeY, rook.z}))) clear = false;
                if (x == landX) break;
            }
            const int dirZ = landZ > rook.z ? 1 : -1;
            for (int z = rook.z + dirZ; clear; z += dirZ) {
                if (cell(indexOf({landX, homeY, z}))) clear = false;
                if (z == landZ) break;
            }
        } else {
            for (int step = 1; step < reach && clear; ++step) {
                if (cell(indexOf({c + s.x * step, homeY, c + s.z * step}))) clear = false;
            }
        }
        if (diagonal && cell(indexOf({c + 2 * s.x, homeY, c + 2 * s.z}))) clear = false;  // the king's landing square
        // The king may not pass through or land on an attacked square: its two steps towards the rook.
        for (int step = 1; step <= 2 && clear; ++step) {
            if (isSquareAttacked(indexOf({c + s.x * step, homeY, c + s.z * step}), enemy)) clear = false;
        }
        if (clear) out.push_back({.from = from, .to = indexOf({c + 2 * s.x, homeY, c + 2 * s.z}), .castle = true});
    }
}

Board::Undo Board::makeMove(const Move& m) {
    Undo u{.moved = cell(m.from),
           .castleRights = castleRights_,
           .epTarget = epTarget_,
           .epPawn = epPawn_,
           .halfmove = halfmove_,
           .hash = hash_};
    const Cell moving = u.moved;
    if (!moving) return u;
    const PieceType type = typeOf(moving);
    const Color side = colorOf(moving);
    const Coord from = coordOf(m.from);
    const Coord to = coordOf(m.to);

    const int capturedAt = m.enPassant ? epPawn_ : m.to;
    if (capturedAt >= 0 && cell(capturedAt)) {
        u.captured = cell(capturedAt);
        u.capturedAt = capturedAt;
        put(capturedAt, 0);
    }
    if (m.castle) {
        // The king moved two squares along a castling line; the rook jumps from the end of that line to the square
        // the king passed.
        const PlaneStep s{(to.x - from.x) / 2, (to.z - from.z) / 2};
        const int rookFrom = indexOf(castleRookHome(from, s, size_));
        const int rookTo = indexOf({from.x + s.x, from.y, from.z + s.z});
        const Cell rook = cell(rookFrom);
        put(rookFrom, 0);
        put(rookTo, rook);
    }
    put(m.from, 0);
    put(m.to, m.promotion ? encode({*m.promotion, side}) : moving);

    // A king move ends every castling right of its side. A move from or to a rook's home square ends that rook's
    // right. The home squares lie on the two back planes only, so other moves skip the search.
    CastleRights rights = castleRights_;
    if (type == PieceType::King) rights &= static_cast<CastleRights>(~sideCastleMask(side));
    for (const Coord p : {from, to}) {
        if (p.y != 0 && p.y != size_ - 1) continue;
        const int sq = indexOf(p);
        for (Color owner : {Color::White, Color::Black}) {
            const int homeY = owner == Color::White ? 0 : size_ - 1;
            for (int d = 0; d < kCastleDirCount; ++d) {
                const Coord home =
                    castleRookHome({center(), homeY, center()}, kCastleSteps[static_cast<std::size_t>(d)], size_);
                if (sq == indexOf(home)) rights &= static_cast<CastleRights>(~castleRight(owner, d));
            }
        }
    }
    if (rights != castleRights_) setCastleRights(rights);

    // En passant is available only for the reply right after a double step.
    epTarget_ = -1;
    epPawn_ = -1;
    if (type == PieceType::Pawn && absInt(to.y - from.y) == 2) {
        epTarget_ = indexOf({from.x, (from.y + to.y) / 2, from.z});
        epPawn_ = m.to;
    }
    halfmove_ = (type == PieceType::Pawn || u.captured) ? 0 : halfmove_ + 1;
    setSideToMove(opposite(toMove_));
    return u;
}

void Board::unmakeMove(const Move& m, const Undo& u) {
    if (!u.moved) return;
    put(m.to, 0);
    put(m.from, u.moved);
    if (m.castle) {
        const Coord from = coordOf(m.from);
        const Coord to = coordOf(m.to);
        const PlaneStep s{(to.x - from.x) / 2, (to.z - from.z) / 2};
        const int rookFrom = indexOf(castleRookHome(from, s, size_));
        const int rookTo = indexOf({from.x + s.x, from.y, from.z + s.z});
        const Cell rook = cell(rookTo);
        put(rookTo, 0);
        put(rookFrom, rook);
    }
    if (u.capturedAt >= 0) put(u.capturedAt, u.captured);
    castleRights_ = u.castleRights;
    epTarget_ = u.epTarget;
    epPawn_ = u.epPawn;
    halfmove_ = u.halfmove;
    toMove_ = opposite(toMove_);
    hash_ = u.hash;
}

// Reverse lookup: walk outwards from the target square instead of generating every
// enemy piece's attacks. The offset sets are symmetric, so the rays match forEachAttack().
bool Board::isSquareAttacked(int idx, Color by) const {
    const Coord t = coordOf(idx);
    auto enemyAt = [&](int x, int y, int z, PieceType type) {
        return inBounds(x, y, z) && isPiece(cell(indexOf({x, y, z})), type, by);
    };

    for (const auto& j : kKnightJumps) {
        if (enemyAt(t.x + j.x, t.y + j.y, t.z + j.z, PieceType::Knight)) return true;
    }
    for (const auto& d : kAllDirs) {
        if (enemyAt(t.x + d.x, t.y + d.y, t.z + d.z, PieceType::King)) return true;
    }
    // A pawn at p attacks t when t = p + d, so p = t - d.
    for (const auto& d : pawnCaptures(by)) {
        if (enemyAt(t.x - d.x, t.y - d.y, t.z - d.z, PieceType::Pawn)) return true;
    }
    // Sliding pieces: the first piece met along each ray decides.
    for (const auto& d : kAllDirs) {
        const int n = nonZeroCount(d.x, d.y, d.z);
        int x = t.x + d.x, y = t.y + d.y, z = t.z + d.z;
        while (inBounds(x, y, z)) {
            if (const Cell p = cell(indexOf({x, y, z}))) {
                if (colorOf(p) == by) {
                    const PieceType type = typeOf(p);
                    if (type == PieceType::Queen) return true;
                    if (n == 1 && type == PieceType::Rook) return true;
                    if (n == 2 && type == PieceType::Bishop) return true;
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

bool Board::isInCheck(Color c) const {
    const int king = findKing(c);
    return king >= 0 && isSquareAttacked(king, opposite(c));
}

void Board::keepLegal(const std::vector<Move>& pseudo, Color side, std::vector<Move>& out) {
    for (const Move& m : pseudo) {
        const Undo u = makeMove(m);
        const bool legal = !isInCheck(side);
        unmakeMove(m, u);
        if (legal) out.push_back(m);
    }
}

std::vector<Move> Board::legalMovesFrom(int from) const {
    std::vector<Move> out;
    const Cell piece = cell(from);
    if (!piece) return out;
    std::vector<Move> pseudo;
    pseudoMoves(from, pseudo);
    Board scratch = *this;  // make/unmake runs on a copy, so this method stays const
    scratch.keepLegal(pseudo, colorOf(piece), out);
    return out;
}

std::vector<Move> Board::legalMoves(Color c) const {
    std::vector<Move> out;
    std::vector<Move> pseudo;
    Board scratch = *this;
    for (int s = 0; s < cellCount(); ++s) {
        const Cell p = cell(s);
        if (!p || colorOf(p) != c) continue;
        pseudo.clear();
        pseudoMoves(s, pseudo);
        scratch.keepLegal(pseudo, c, out);
    }
    return out;
}

bool Board::hasLegalMove(Color c) const {
    std::vector<Move> pseudo;
    Board scratch = *this;
    for (int s = 0; s < cellCount(); ++s) {
        const Cell p = cell(s);
        if (!p || colorOf(p) != c) continue;
        pseudo.clear();
        pseudoMoves(s, pseudo);
        for (const Move& m : pseudo) {
            const Undo u = scratch.makeMove(m);
            const bool legal = !scratch.isInCheck(c);
            scratch.unmakeMove(m, u);
            if (legal) return true;
        }
    }
    return false;
}

bool Board::epCapturable() const {
    if (epTarget_ < 0) return false;
    const Coord t = coordOf(epTarget_);
    for (const auto& d : pawnCaptures(toMove_)) {
        const int x = t.x - d.x, y = t.y - d.y, z = t.z - d.z;
        if (inBounds(x, y, z) && isPiece(cell(indexOf({x, y, z})), PieceType::Pawn, toMove_)) return true;
    }
    return false;
}

std::uint64_t Board::positionKey() const {
    return epCapturable() ? hash_ ^ zobrist().ep[static_cast<std::size_t>(epTarget_)] : hash_;
}

bool Board::insufficientMaterial() const {
    int others = 0;
    bool minorOnly = true;
    for (int s = 0; s < cellCount(); ++s) {
        const Cell p = cell(s);
        if (!p || typeOf(p) == PieceType::King) continue;
        ++others;
        if (typeOf(p) != PieceType::Bishop && typeOf(p) != PieceType::Knight) minorOnly = false;
        if (others > 1) return false;
    }
    return others == 0 || minorOnly;
}

void Board::applyMove(const Move& m) {
    history_.push_back(positionKey());
    makeMove(m);
    if (halfmove_ == 0) history_.clear();  // a capture or a pawn move: no earlier position can repeat
}

GameState Board::state() const {
    const bool check = isInCheck(toMove_);
    if (!hasLegalMove(toMove_)) return check ? GameState::Checkmate : GameState::Stalemate;
    if (insufficientMaterial()) return GameState::DrawMaterial;
    if (halfmove_ >= kFiftyMoveRulePlies) return GameState::DrawFiftyMoves;
    if (std::count(history_.begin(), history_.end(), positionKey()) >= 2) return GameState::DrawRepetition;
    return check ? GameState::Check : GameState::Playing;
}

std::string coordName(const Board& board, int idx) {
    const Coord c = board.coordOf(idx);
    const int level = c.z - board.center();  // level 0 is the king's level
    return std::format("{}{}/{}{}", static_cast<char>('a' + c.x), c.y + 1, level > 0 ? "+" : "", level);
}

}  // namespace chess3d
