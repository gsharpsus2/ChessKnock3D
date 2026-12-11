#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// 3D chess on a cube. Pure C++ (no Qt): rules, move generation, check and mate.
//
// Coordinates: x (file a.., 0..size-1), y (rank 1.., 0..size-1), z (level index 0..size-1).
// The vertical axis z is shown to the user as levels around the king's level: level = z - size/2,
// so the king's level is 0 (z = size/2). Cell colour: (x + y + z) % 2 == 0 -> light cell.
namespace chess3d {

inline constexpr int kClassicSize = 8;  // 8x8x8, standard set with queens
inline constexpr int kSevenSize = 7;    // 7x7x7, no queens at the start (a pawn may still promote to one)

// The rule sets the game can start from. Seven: rings around the king. SevenClassic: the classic
// arrangement without queens.
enum class Variant : unsigned char { Classic, Seven, SevenClassic };

enum class Color : unsigned char { White, Black };
enum class PieceType : unsigned char { King, Queen, Rook, Bishop, Knight, Pawn };

struct Piece {
    PieceType type;
    Color color;
};

struct Coord {
    int x;
    int y;
    int z;
};

constexpr bool isLightCell(Coord c) { return ((c.x + c.y + c.z) & 1) == 0; }

constexpr Color opposite(Color c) { return c == Color::White ? Color::Black : Color::White; }

// Castling rights, one bit per king side and per rook side.
inline constexpr std::uint8_t kWhiteKingSide = 1;
inline constexpr std::uint8_t kWhiteQueenSide = 2;
inline constexpr std::uint8_t kBlackKingSide = 4;
inline constexpr std::uint8_t kBlackQueenSide = 8;

struct Move {
    int from = -1;
    int to = -1;
    bool capture = false;
    bool promotion = false;   // pawn reached the last rank; becomes a queen
    bool castle = false;      // king move of castling; the rook move is implied
    bool enPassant = false;   // pawn captures the pawn that just double-stepped past it
};

enum class GameState { Playing, Check, Checkmate, Stalemate };

class Board {
public:
    // An empty board of the given edge length.
    explicit Board(int size = kClassicSize);
    // Starting position of a variant.
    static Board initialPosition(Variant variant = Variant::Classic);

    int size() const { return size_; }
    int center() const { return size_ / 2; }  // column, rank and level of the king in the start position
    int cellCount() const { return size_ * size_ * size_; }
    int indexOf(Coord c) const { return c.x + size_ * c.y + size_ * size_ * c.z; }
    Coord coordOf(int idx) const { return {idx % size_, (idx / size_) % size_, idx / (size_ * size_)}; }
    bool inBounds(int x, int y, int z) const {
        return x >= 0 && x < size_ && y >= 0 && y < size_ && z >= 0 && z < size_;
    }

    const std::optional<Piece>& at(int idx) const { return cells_[static_cast<std::size_t>(idx)]; }
    void set(int idx, std::optional<Piece> piece) { cells_[static_cast<std::size_t>(idx)] = piece; }

    Color sideToMove() const { return toMove_; }
    void setSideToMove(Color c) { toMove_ = c; }

    std::uint8_t castleRights() const { return castleRights_; }
    void setCastleRights(std::uint8_t rights) { castleRights_ = rights; }

    // Legal moves of the piece standing on `from` (empty if there is none).
    std::vector<Move> legalMovesFrom(int from) const;
    // All legal moves of side `c`.
    std::vector<Move> legalMoves(Color c) const;

    bool isInCheck(Color c) const;
    // True if any piece of colour `by` attacks square `idx`.
    bool isSquareAttacked(int idx, Color by) const;
    int findKing(Color c) const;  // -1 when there is no king

    // Makes the move and passes the turn.
    void applyMove(const Move& m);
    // State of the side to move: playing, check, checkmate or stalemate.
    GameState state() const;

private:
    // Squares the piece on `from` attacks (includes occupied squares where a slide stops).
    std::vector<int> attackTargets(int from) const;
    // Pseudo-legal moves: they may leave the own king in check.
    void pseudoMoves(int from, std::vector<Move>& out) const;
    // Castling moves for the king on `from` (checks rights, empty squares and attacked transit squares).
    void addCastling(int from, Color side, std::vector<Move>& out) const;
    // Moves the piece without changing the side to move.
    void makeRawMove(const Move& m);

    int size_ = kClassicSize;
    std::vector<std::optional<Piece>> cells_;
    Color toMove_ = Color::White;
    std::uint8_t castleRights_ = 0;
    // En passant: the square a double-stepping pawn skipped, and that pawn's square (-1 if none).
    int epTarget_ = -1;
    int epPawn_ = -1;
};

std::string coordName(const Board& board, int idx);  // e.g. "e2/+1": file e, rank 2, level +1
std::string pieceNameRu(PieceType type);             // "Ферзь", "Ладья", ...
std::string moveText(const Board& before, const Move& m);

}  // namespace chess3d
