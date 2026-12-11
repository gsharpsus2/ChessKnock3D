#pragma once

#include "board.hpp"

#include <QMatrix4x4>
#include <QOpenGLWidget>
#include <QPointF>
#include <QVector3D>

#ifdef Q_OS_WASM
#include <QOpenGLExtraFunctions>  // WebGL 2 in the browser build: VAOs come from the ES 3.x set
using ChessGlFunctions = QOpenGLExtraFunctions;
#else
#include <QOpenGLFunctions_3_3_Core>
using ChessGlFunctions = QOpenGLFunctions_3_3_Core;
#endif

#include <vector>

class QOpenGLShaderProgram;

struct ChessColorVertex {
    float x, y, z;
    float r, g, b, a;
};

struct ChessTexVertex {
    float x, y, z;
    float u, v;
};

// OpenGL 3.3 core view of the 8x8x8 cube with three projections:
//   Perspective - orbit camera, drag to rotate, wheel to zoom;
//   Isometric   - orthographic camera at the standard isometric angles (default);
//   Level       - one level as a flat 8x8 board seen from above (every cell visible).
// Each level is a thin slab with coordinates along its edges, drawn back to front together with the pieces
// of that level. Two styles: wire (A, default: grid lines, squares only when highlighted) and solid (B: opaque
// checkered boards). The camera pitch runs from horizontal to straight down; the eye never goes below the top board,
// so no underside is ever visible.
// Cells are picked with a ray: the nearest piece or board square along the ray wins.
class ChessView : public QOpenGLWidget, protected ChessGlFunctions {
    Q_OBJECT

public:
    enum class Projection { Perspective = 0, Isometric = 1, Level = 2 };
    // Wire (A): boards are grid lines only, squares show when highlighted. Solid (B): opaque checkered boards.
    enum class BoardStyle { Wire = 0, Solid = 1 };

    struct ViewState {
        chess3d::Board board;
        int selected = -1;                       // selected cell index or -1
        std::vector<chess3d::Move> targets;      // legal moves of the selected piece
        int lastFrom = -1;                       // last move, for highlighting
        int lastTo = -1;
    };

    explicit ChessView(QWidget* parent = nullptr);
    ~ChessView() override;

    void setViewState(ViewState state);
    void setProjection(Projection projection);
    void setBoardStyle(BoardStyle style);
    void setExplode(float gap);           // vertical gap between levels in cell units, 0 = solid cube
    void setFocusLevel(int index);        // level index 0..7 (level 0 is index 4), used by Projection::Level

signals:
    void cellClicked(int index);
    void focusLevelChanged(int index);    // emitted when keys change the focused level

protected:
    void initializeGL() override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    bool levelVisible(int z) const;
    float cellZ(int z) const;     // world z of the top face of level index z
    float minPitch() const;       // lowest camera pitch: horizontal (0)
    void clampPitch();
    void stepFocusLevel(int delta);
    void updateCamera();
    std::vector<int> visibleLevelsBackToFront() const;
    void buildBoardGeometry(std::vector<ChessColorVertex>& out, int z) const;
    void buildLabelGeometry(std::vector<ChessTexVertex>& out, int z) const;
    void buildPostGeometry(std::vector<ChessColorVertex>& out) const;
    void buildPieceGeometry(std::vector<ChessTexVertex>& out, int z) const;
    int pickCell(const QPointF& pos);
    void createAtlas();
    void createLabelAtlas();

    ViewState state_;
    Projection projection_ = Projection::Isometric;
    BoardStyle boardStyle_ = BoardStyle::Solid;  // default: opaque checkered boards (B)
    float explode_ = 0.0f;
    int size_ = chess3d::kClassicSize;  // board edge of the current position (copied in setViewState)
    int focusZ_ = 4;  // level 0

    // Camera. Defaults are the isometric angles.
    float yaw_ = 0.78539816f;
    float pitch_ = 0.6155f;
    float distance_ = 24.0f;
    QVector3D eye_;
    QVector3D forward_;
    QVector3D right_;   // camera basis used for billboards
    QVector3D up_;
    QMatrix4x4 view_;
    QMatrix4x4 proj_;

    // Mouse state.
    QPointF pressPos_;
    QPointF lastPos_;
    bool pressed_ = false;
    bool dragged_ = false;

    // GL objects.
    QOpenGLShaderProgram* colorProgram_ = nullptr;
    QOpenGLShaderProgram* texProgram_ = nullptr;
    unsigned int colorVao_ = 0, colorVbo_ = 0;
    unsigned int texVao_ = 0, texVbo_ = 0;
    unsigned int atlasTex_ = 0;
    unsigned int labelTex_ = 0;  // file letters and rank digits printed at the board edges
};
