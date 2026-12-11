#pragma once

#include "board.hpp"

#include <QMatrix4x4>
#include <QOpenGLBuffer>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLWidget>
#include <QPointF>
#include <QVector3D>

#ifdef Q_OS_WASM
#include <QOpenGLExtraFunctions>  // WebGL 2 in the browser build: the ES 3.x set
using ChessGlFunctions = QOpenGLExtraFunctions;
#else
#include <QOpenGLFunctions_3_3_Core>
using ChessGlFunctions = QOpenGLFunctions_3_3_Core;
#endif

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

class QOpenGLShaderProgram;
class QOpenGLTexture;

struct ChessColorVertex {
    float x, y, z;
    float r, g, b, a;
};

// A corner of a camera-facing quad: the quad's centre, the corner's offset along the camera's right and up
// axes (the vertex shader turns it to the camera), and the texture coordinate.
struct ChessBillboardVertex {
    float cx, cy, cz;
    float ox, oy;
    float u, v;
};

// OpenGL 3.3 core view of the cube as a stack of parallel sections. A view shows one family of parallel planes
// (the normal of its boards is the family's direction); the boards are stacked upward and drawn back to front
// together with their pieces. Axis families are the cube's own planes: n boards of n x n squares. Diagonal
// families are the planes x + y = s, x + z = s, y + z = s: 2n - 1 boards whose widths run from 1 to n.
// Projections: Perspective and Isometric orbit the stack (fixed scale); Level shows one board from above.
// Two styles: wire (A: grid lines, squares only when highlighted) and solid (B: opaque checkered boards).
// The left drag orbits and the right drag moves the pivot (the centre of the lowest board, or the top view's focused
// board). The pitch runs from the floor (0: the eye at the lowest
// board's height, looking along it, so no underside is ever visible) to straight down. The eye never gets closer
// than the stack's radius. Cells are picked with a ray: the nearest piece or board square along the ray wins.
// The geometry is built once per change of the position or the view settings, not per frame: pieces and labels
// are billboards that the vertex shader turns to the camera.
class ChessView : public QOpenGLWidget, protected ChessGlFunctions {
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(ChessView)

public:
    enum class Projection : std::uint8_t { Perspective, Isometric, Level };
    // Wire (A): boards are grid lines only, squares show when highlighted. Solid (B): opaque checkered boards.
    enum class BoardStyle : std::uint8_t { Wire, Solid };
    // The family of parallel sections a view shows. X, Y, Z: planes x = const, y = const, z = const. The diagonal
    // sums: x+y = s, x+z = s, y+z = s (the differences are mirror images of these and are not shown). These are the
    // code's names; the UI shows the level axis (code z) as x and the file axis (code x) as z, see main_window.cpp.
    enum class Family : std::uint8_t { X, Y, Z, XPlusY, XPlusZ, YPlusZ };
    static constexpr int kFamilyCount = 6;
    // True for the diagonal sums x+y, x+z, y+z; false for the three planes of the cube.
    static bool isDiagonal(Family family);
    static constexpr int kProjectionCount = 3;
    static constexpr int kBoardStyleCount = 2;

    // How a cell is painted besides its own colour.
    enum class Highlight : std::uint8_t { None, Selected, Quiet, Capture, LastMove };

    // What every view shows. One instance is shared by all views (see setViewState).
    struct ViewState {
        chess3d::Board board;
        int selected = -1;                   // selected cell index or -1
        std::vector<chess3d::Move> targets;  // legal moves of the selected piece
        int lastFrom = -1;                   // last move, for highlighting
        int lastTo = -1;
        std::vector<Highlight> highlight;  // per cell, filled by updateHighlights()

        // Fills `highlight` from the selection, the targets and the last move.
        void updateHighlights();
    };

    explicit ChessView(QWidget* parent = nullptr, Family family = Family::Z);
    ~ChessView() override;

    // Number of boards of a family in a cube of the given size, and the board that is focused by default
    // (the centre one: the king's level for the axis families, the plane through the centre for the diagonals).
    [[nodiscard]] static int boardCount(Family family, int size);
    [[nodiscard]] static int defaultBoard(Family family, int size);

    void setViewState(std::shared_ptr<const ViewState> state);
    void setProjection(Projection projection);
    void setBoardStyle(BoardStyle style);
    void setShowWalls(bool show);   // side walls of the boards (the slab's thickness); on by default
    void setExplode(float gap);     // vertical gap between boards in cell units, 0 = solid stack
    void setFocusBoard(int index);  // board index 0..boardCount-1, used by Projection::Level

signals:
    void cellClicked(int index);
    void focusBoardChanged(int index);  // emitted when keys change the focused board

protected:
    void initializeGL() override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    // A slice of a vertex buffer.
    struct Range {
        int first = 0;
        int count = 0;
    };
    // Where one board's geometry lies in the vertex buffers.
    struct BoardRanges {
        Range board;   // squares, grid, frame, walls and contact shadows (colour buffer)
        Range labels;  // edge labels and the plane mark (billboard buffer, label atlas)
        Range pieces;  // pieces (billboard buffer, piece atlas)
    };

    [[nodiscard]] int size() const { return state_ ? state_->board.size() : chess3d::kClassicSize; }
    [[nodiscard]] bool boardVisible(int k) const;
    [[nodiscard]] float cellZ(int k) const;   // world z of the top face of board k
    [[nodiscard]] float stackTop() const;     // top of the pieces on the highest board, above the lowest board
    [[nodiscard]] float stackRadius() const;  // radius of the sphere around the pivot that holds the whole stack
    [[nodiscard]] float stackMidZ() const;    // height of the stack's centre above the pivot
    void clampPitch();
    void clampPan();
    void stepFocusBoard(int delta);
    void updateCamera();
    [[nodiscard]] std::vector<int> visibleBoardsBackToFront() const;
    [[nodiscard]] int boardWidth(int k) const;    // squares along the board's first axis (narrow on diagonals)
    [[nodiscard]] int boardLo(int k) const;       // first cube coordinate on a diagonal board
    [[nodiscard]] float boardShift(int k) const;  // offset of board k in the n-wide frame
    [[nodiscard]] chess3d::Coord cellCoord(int k, int i, int j) const;  // cube coordinate of square (i, j) of k
    [[nodiscard]] int cellIndexOn(int k, int i, int j) const;           // board index of that square
    [[nodiscard]] int widestBoard() const;  // the board whose edges carry the square names (the first on a tie)
    void buildBoardGeometry(std::vector<ChessColorVertex>& out, int k) const;
    void buildLabelGeometry(std::vector<ChessBillboardVertex>& out, int k) const;
    void buildPieceGeometry(std::vector<ChessBillboardVertex>& out, int k) const;
    void buildPostGeometry(std::vector<ChessColorVertex>& out) const;
    void rebuildGeometry();  // all boards into the vertex buffers, when geometryDirty_
    void invalidateGeometry();
    [[nodiscard]] int pickCell(const QPointF& pos);
    void createAtlas();
    void createLabelAtlas();
    void cleanupGL();  // frees the GL objects; runs before the context goes away and in the destructor

    std::shared_ptr<const ViewState> state_;
    Family family_ = Family::Z;
    Projection projection_ = Projection::Isometric;
    BoardStyle boardStyle_ = BoardStyle::Solid;  // default: opaque checkered boards (B)
    bool showWalls_ = true;                      // side walls of the boards: shown by default
    float explode_ = 0.0f;
    int focusBoard_ = 0;

    // Camera. Defaults are the isometric angles.
    float yaw_ = -2.35619449f;  // the isometric default: the camera on the white side
    float pitch_ = 0.6155f;
    float distance_ = 24.0f;      // eye distance of the top view (the wheel changes it)
    float zoom_ = 1.0f;           // isometric and perspective: 1 is the fitted frame, larger is closer
    QVector3D pan_;               // the pivot's offset from the default pivot, moved by the right-button drag
    float unitsPerPixel_ = 0.0f;  // world units per screen pixel at the pivot, set by updateCamera()
    Qt::MouseButton pressButton_ = Qt::NoButton;  // the button that started the current mouse drag
    // Derived from the settings above by updateCamera().
    QVector3D eye_;
    QVector3D forward_;
    QVector3D right_;  // camera basis used for billboards
    QVector3D up_;
    QMatrix4x4 view_;
    QMatrix4x4 proj_;

    // Mouse state.
    QPointF pressPos_;
    QPointF lastPos_;
    bool pressed_ = false;
    bool dragged_ = false;

    // Cached geometry: ranges per board in the two vertex buffers.
    bool geometryDirty_ = true;
    std::vector<BoardRanges> boardRanges_;
    Range posts_;

    // GL objects (created in initializeGL, freed in cleanupGL).
    std::unique_ptr<QOpenGLShaderProgram> colorProgram_;
    std::unique_ptr<QOpenGLShaderProgram> billboardProgram_;
    QOpenGLVertexArrayObject colorVao_;
    QOpenGLVertexArrayObject billboardVao_;
    QOpenGLBuffer colorVbo_{QOpenGLBuffer::VertexBuffer};
    QOpenGLBuffer billboardVbo_{QOpenGLBuffer::VertexBuffer};
    std::unique_ptr<QOpenGLTexture> atlasTex_;
    std::unique_ptr<QOpenGLTexture> labelTex_;  // letters, rank digits and level numbers printed at the board edges
};
