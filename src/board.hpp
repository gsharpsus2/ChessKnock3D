#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// 3D chess on a cube. Pure C++ (no Qt): rules, move generation, check, mate and draws.
//
// Coordinates: x (file a.., 0..size-1), y (rank 1.., 0..size-1), z (level index 0..size-1).
// The vertical axis z is shown to the user as levels around the king's level: level = z - size/2,
// so the king's level is 0 (z = size/2). Cell colour: (x + y + z) % 2 == 0 -> light cell.
namespace chess3d {

inline constexpr int kClassicSize = 8;  // 8x8x8, standard set with queens
inline constexpr int kSevenSize = 7;    // 7x7x7, no queens at the start (a pawn may still promote to one)
inline constexpr int kMaxSize = kClassicSize;
inline constexpr int kMaxCells = kMaxSize * kMaxSize * kMaxSize;

// The rule sets the game can start from. Seven: rings around the king. SevenClassic: the classic
// arrangement without queens.
enum class Variant : unsigned char { Classic, Seven, SevenClassic };

enum class Color : unsigned char { White, Black };
enum class PieceType : unsigned char { King, Queen, Rook, Bishop, Knight, Pawn };
inline constexpr int kPieceTypeCount = 6;

// What a pawn may become on the last rank, the strongest first.
inline constexpr std::array<PieceType, 4> kPromotionTypes = {PieceType::Queen, PieceType::Rook, PieceType::Bishop,
                                                             PieceType::Knight};

struct Piece {
    PieceType type;
    Color color;
    friend constexpr bool operator==(const Piece&, const Piece&) = default;
};

struct Coord {
    int x;
    int y;
    int z;
    friend constexpr bool operator==(const Coord&, const Coord&) = default;
};

[[nodiscard]] constexpr bool isLightCell(Coord c) { return ((c.x + c.y + c.z) & 1) == 0; }

[[nodiscard]] constexpr Color opposite(Color c) { return c == Color::White ? Color::Black : Color::White; }

// Castling. The king on its home square (the middle of its side's back plane) castles along one of eight lines of
// that plane: two horizontal (along x), two vertical (along z) and four diagonal, towards the corners. The rook is the
// piece at the far end of the line: on an edge or in a corner of the plane. Each side has eight rights, one per rook.
inline constexpr int kCastleDirCount = 8;
using CastleRights = std::uint16_t;
// The right of `side` along line `dir` (0..kCastleDirCount-1, in the order of kCastleSteps in board.cpp).
[[nodiscard]] constexpr CastleRights castleRight(Color side, int dir) {
    return static_cast<CastleRights>(1u << (static_cast<int>(side) * kCastleDirCount + dir));
}
// Line 0 is towards x = size-1 (king side), line 1 towards x = 0 (queen side): the horizontal pair.
inline constexpr CastleRights kWhiteKingSide = castleRight(Color::White, 0);
inline constexpr CastleRights kWhiteQueenSide = castleRight(Color::White, 1);
inline constexpr CastleRights kBlackKingSide = castleRight(Color::Black, 0);
inline constexpr CastleRights kBlackQueenSide = castleRight(Color::Black, 1);
inline constexpr CastleRights kAllCastleRights = 0xFFFF;

struct Move {
    int from = -1;
    int to = -1;
    bool capture = false;
    std::optional<PieceType> promotion{};  // the pawn reached the last rank and becomes this piece
    bool castle = false;                   // king move of castling; the rook move is implied
    bool enPassant = false;                // pawn captures the pawn that just double-stepped past it
    friend bool operator==(const Move&, const Move&) = default;
};

// Draw rules: the same position for the third time, 50 moves of each side without a capture or a pawn move,
// and material that can never mate (kings alone, or kings with a single bishop or knight).
inline constexpr int kFiftyMoveRulePlies = 100;

enum class GameState : std::uint8_t {
    Playing,
    Check,
    Checkmate,
    Stalemate,
    DrawRepetition,
    DrawFiftyMoves,
    DrawMaterial
};

[[nodiscard]] constexpr bool isGameOver(GameState s) { return s != GameState::Playing && s != GameState::Check; }

class Board {
public:
    // An empty board of the given edge length (1..kMaxSize).
    explicit Board(int size = kClassicSize);
    // Starting position of a variant.
    [[nodiscard]] static Board initialPosition(Variant variant = Variant::Classic);

    [[nodiscard]] int size() const { return size_; }
    [[nodiscard]] int center() const { return size_ / 2; }  // file, rank and level of the king at the start
    [[nodiscard]] int cellCount() const { return size_ * size_ * size_; }
    [[nodiscard]] int indexOf(Coord c) const { return c.x + size_ * c.y + size_ * size_ * c.z; }
    [[nodiscard]] Coord coordOf(int idx) const { return {idx % size_, (idx / size_) % size_, idx / (size_ * size_)}; }
    [[nodiscard]] bool inBounds(int x, int y, int z) const {
        return x >= 0 && x < size_ && y >= 0 && y < size_ && z >= 0 && z < size_;
    }

    [[nodiscard]] std::optional<Piece> at(int idx) const;
    void set(int idx, std::optional<Piece> piece);

    [[nodiscard]] Color sideToMove() const { return toMove_; }
    void setSideToMove(Color c);

    [[nodiscard]] CastleRights castleRights() const { return castleRights_; }
    void setCastleRights(CastleRights rights);

    // Plies since the last capture or pawn move (the fifty-move rule counts these).
    [[nodiscard]] int halfmoveClock() const { return halfmove_; }
    // Zobrist key of the position: pieces, side to move, castling rights and a capturable en passant square.
    [[nodiscard]] std::uint64_t positionKey() const;

    // Legal moves of the piece standing on `from` (empty if there is none).
    [[nodiscard]] std::vector<Move> legalMovesFrom(int from) const;
    // All legal moves of side `c`.
    [[nodiscard]] std::vector<Move> legalMoves(Color c) const;
    // True if side `c` has at least one legal move; stops at the first one.
    [[nodiscard]] bool hasLegalMove(Color c) const;

    [[nodiscard]] bool isInCheck(Color c) const;
    // True if any piece of colour `by` attacks square `idx`.
    [[nodiscard]] bool isSquareAttacked(int idx, Color by) const;
    [[nodiscard]] int findKing(Color c) const { return kings_[static_cast<std::size_t>(c)]; }  // -1: no king

    // Makes the move and passes the turn. The move must come from legalMoves().
    void applyMove(const Move& m);
    // State of the side to move: playing, check, checkmate, stalemate or one of the draws.
    [[nodiscard]] GameState state() const;

private:
    // A cell: 0 is empty, otherwise 1 + type + kPieceTypeCount * colour.
    using Cell = std::uint8_t;

    // What makeMove() changed, so unmakeMove() can put it back.
    struct Undo {
        Cell moved = 0;
        Cell captured = 0;
        int capturedAt = -1;
        CastleRights castleRights = 0;
        int epTarget = -1;
        int epPawn = -1;
        int halfmove = 0;
        std::uint64_t hash = 0;
    };

    [[nodiscard]] Cell& cell(int idx) { return cells_[static_cast<std::size_t>(idx)]; }
    [[nodiscard]] Cell cell(int idx) const { return cells_[static_cast<std::size_t>(idx)]; }
    void put(int idx, Cell c);  // sets a cell and keeps the hash and the king squares in step

    // Calls f(target) for every square the piece on `from` attacks (a slide stops at the first piece).
    template <class F>
    void forEachAttack(int from, const F& f) const;
    // Pseudo-legal moves: they may leave the own king in check.
    void pseudoMoves(int from, std::vector<Move>& out) const;
    // Castling moves for the king on `from` (checks rights, empty squares and attacked transit squares).
    void addCastling(int from, Color side, std::vector<Move>& out) const;
    // Moves the piece and passes the turn; unmakeMove() takes it back exactly.
    Undo makeMove(const Move& m);
    void unmakeMove(const Move& m, const Undo& u);
    // Appends the moves in `pseudo` that do not leave `side`'s king in check (this board is scratch space).
    void keepLegal(const std::vector<Move>& pseudo, Color side, std::vector<Move>& out);
    [[nodiscard]] bool epCapturable() const;  // a pawn of the side to move could take en passant
    [[nodiscard]] bool insufficientMaterial() const;

    int size_ = kClassicSize;
    std::array<Cell, kMaxCells> cells_{};
    Color toMove_ = Color::White;
    CastleRights castleRights_ = 0;
    // En passant: the square a double-stepping pawn skipped, and that pawn's square (-1 if none).
    int epTarget_ = -1;
    int epPawn_ = -1;
    int halfmove_ = 0;
    std::array<int, 2> kings_{-1, -1};
    std::uint64_t hash_ = 0;  // pieces, side and castling rights; positionKey() adds en passant
    // Keys of the earlier positions since the last capture or pawn move, for the repetition rule.
    std::vector<std::uint64_t> history_;
};

// "e2/+1": file e, rank 2, level +1.
[[nodiscard]] std::string coordName(const Board& board, int idx);

}  // namespace chess3d
