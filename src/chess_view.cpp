#include "chess_view.hpp"

#include "piece_art.hpp"

#include <QDebug>
#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLShaderProgram>
#include <QOpenGLTexture>
#include <QPainter>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>

using chess3d::Color;
using chess3d::PieceType;

namespace {

struct Rgba {
    float r, g, b, a;
};

constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kGridHalf = 0.016f;    // half width of a grid line, in cell units
constexpr float kBorderHalf = 0.045f;  // half width of the board frame
constexpr float kPieceRadius = 0.36f;  // billboard half-size in cell units
constexpr float kPieceLift =
    0.29f;  // piece centre above its board: the sprite's base (0.95 of its box) touches the square
constexpr float kShadowRadius = 0.30f;  // contact shadow under a piece, in cell units
constexpr int kShadowSegments = 24;
constexpr float kPickRadius = 0.42f;      // piece pick radius in cell units
constexpr float kBoardThickness = 0.14f;  // a board is a slab: its side walls hang this far below the squares
constexpr float kLabelLift = 0.004f;      // edge labels sit just above the board face (no z-fighting)
constexpr float kLabelOffset = 0.40f;     // label centre distance from the board edge, in cell units
constexpr float kLabelSize = 0.56f;       // label quad size in cell units
constexpr float kMaxPitch = 1.5707963f;   // straight down (90 degrees); the up vector is chosen so it never degenerates
constexpr float kOrthoReferenceDistance = 24.0f;  // zoom reference: the orthographic frame scales with distance / this
constexpr float kFrameMargin = 1.01f;             // the stack fills the frame up to a 1% border
constexpr float kMinZoom = 0.5f;                  // isometric and perspective zoom limits (1 = fitted frame)
constexpr float kMaxZoom = 4.0f;
constexpr float kMaxLevelDistance = 45.0f;  // the top view's wheel stops here
constexpr float kRotateSpeed = 0.008f;      // radians per pixel of drag
constexpr qreal kDragThreshold = 4.0;       // pixels the mouse may move before a click becomes a drag
// Default orbit angles per projection. The frame is fitted at these angles, so rotating does not refit it.
// The default camera stands on the white side (the -x, -y corner), so the files read a..h from left to right.
constexpr float kIsometricYaw = -2.35619449f;  // -3/4 pi
constexpr float kIsometricPitch = 0.6155f;     // atan(1 / sqrt 2)
constexpr float kPerspectiveYaw = -2.4416f;    // same side as the isometric view
constexpr float kPerspectivePitch = 0.55f;

constexpr int kTile = 128;        // atlas tile size in pixels
constexpr int kAtlasColumns = 6;  // K Q R B N P
constexpr int kAtlasRows = 2;     // white, black
constexpr int kGlyphPixels = 64;  // one edge label glyph in the label atlas

// The label atlas holds one picture per text: file letters a..h, numbers 1..14 (ranks and sum constants), and
// signed numbers -7..+7 (levels, "0" included).
constexpr int kLetterGlyphs = 8;
constexpr int kNumberGlyphs = 14;
constexpr int kSignedGlyphs = 15;
constexpr int kGlyphCount = kLetterGlyphs + kNumberGlyphs + kSignedGlyphs;
constexpr int letterGlyph(int index) { return index; }
constexpr int numberGlyph(int value) { return kLetterGlyphs + value - 1; }                  // value 1..14
constexpr int signedGlyph(int value) { return kLetterGlyphs + kNumberGlyphs + value + 7; }  // value -7..7

// The camera frame for one orbit angle: direction to the eye, view direction, screen axes and the up hint for lookAt.
struct CameraFrame {
    QVector3D toEye;
    QVector3D forward;
    QVector3D right;
    QVector3D up;
    QVector3D hint;
};

CameraFrame orbitFrame(float yaw, float pitch) {
    const float cp = std::cos(pitch);
    const float sp = std::sin(pitch);
    const float cy = std::cos(yaw);
    const float sy = std::sin(yaw);
    CameraFrame f;
    f.toEye = QVector3D(cp * cy, cp * sy, sp);
    // Up hint: perpendicular to the view direction at every pitch. It equals z at horizontal and points away from
    // the eye when looking straight down, so 90 degrees is safe.
    f.hint = QVector3D(-sp * cy, -sp * sy, cp);
    f.forward = -f.toEye;
    f.right = QVector3D::crossProduct(f.forward, f.hint).normalized();
    f.up = QVector3D::crossProduct(f.right, f.forward).normalized();
    return f;
}

// The top view: straight down, with the first rank at the top of the screen.
CameraFrame topFrame() {
    CameraFrame f;
    f.toEye = QVector3D(0.0f, 0.0f, 1.0f);
    f.hint = QVector3D(0.0f, 1.0f, 0.0f);
    f.forward = -f.toEye;
    f.right = QVector3D::crossProduct(f.forward, f.hint).normalized();
    f.up = QVector3D::crossProduct(f.right, f.forward).normalized();
    return f;
}

// GLSL header for the shaders below: desktop OpenGL 3.3 core, or OpenGL ES 3.0 (WebGL 2) in the browser build.
QByteArray glslHeader() {
#ifdef Q_OS_WASM
    return "#version 300 es\nprecision highp float;\n";
#else
    return "#version 330 core\n";
#endif
}

constexpr char kColorVs[] = R"(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec4 aColor;
uniform mat4 uVP;
out vec4 vColor;
void main() {
    gl_Position = uVP * vec4(aPos, 1.0);
    vColor = aColor;
}
)";

constexpr char kColorFs[] = R"(
in vec4 vColor;
out vec4 fragColor;
void main() {
    fragColor = vColor;
}
)";

// Billboards: the quad's corner is its centre moved along the camera's right and up axes.
constexpr char kBillboardVs[] = R"(
layout(location = 0) in vec3 aCenter;
layout(location = 1) in vec2 aOffset;
layout(location = 2) in vec2 aUv;
uniform mat4 uVP;
uniform vec3 uRight;
uniform vec3 uUp;
out vec2 vUv;
void main() {
    vec3 p = aCenter + uRight * aOffset.x + uUp * aOffset.y;
    gl_Position = uVP * vec4(p, 1.0);
    vUv = aUv;
}
)";

constexpr char kBillboardFs[] = R"(
in vec2 vUv;
uniform sampler2D uAtlas;
out vec4 fragColor;
void main() {
    vec4 c = texture(uAtlas, vUv);
    if (c.a < 0.1) discard;  // transparent background only; soft edges stay blended
    fragColor = c;
}
)";

// Compiles and links a program; on failure logs the compiler's message and returns null.
std::unique_ptr<QOpenGLShaderProgram> buildProgram(const char* vs, const char* fs, const char* name) {
    auto program = std::make_unique<QOpenGLShaderProgram>();
    const QByteArray header = glslHeader();
    const bool ok = program->addShaderFromSourceCode(QOpenGLShader::Vertex, header + vs) &&
                    program->addShaderFromSourceCode(QOpenGLShader::Fragment, header + fs) && program->link();
    if (!ok) {
        qWarning().noquote() << "ChessView: the" << name << "shader program failed:\n" << program->log();
        return nullptr;
    }
    return program;
}

// A texture from a picture drawn with v = 0 at the top: OpenGL's row 0 is the bottom, so the image is flipped.
std::unique_ptr<QOpenGLTexture> makeTexture(const QImage& image) {
    auto texture = std::make_unique<QOpenGLTexture>(image.mirrored(), QOpenGLTexture::DontGenerateMipMaps);
    texture->setMinificationFilter(QOpenGLTexture::Linear);
    texture->setMagnificationFilter(QOpenGLTexture::Linear);
    texture->setWrapMode(QOpenGLTexture::ClampToEdge);
    return texture;
}

void pushVertex(std::vector<ChessColorVertex>& out, const QVector3D& p, const Rgba& c) {
    out.push_back({p.x(), p.y(), p.z(), c.r, c.g, c.b, c.a});
}

// Two triangles for a quad given in order around its boundary.
void pushQuad(std::vector<ChessColorVertex>& out, const std::array<QVector3D, 4>& q, const Rgba& c) {
    for (int i : {0, 1, 2, 0, 2, 3}) pushVertex(out, q[static_cast<std::size_t>(i)], c);
}

// A camera-facing quad of half size `s` around `center`, showing the atlas cell u0..u1, v0..v1.
void pushBillboard(std::vector<ChessBillboardVertex>& out, const QVector3D& center, float s, float u0, float u1,
                   float v0, float v1) {
    const ChessBillboardVertex corners[4] = {
        {center.x(), center.y(), center.z(), -s, -s, u0, v0},
        {center.x(), center.y(), center.z(), s, -s, u1, v0},
        {center.x(), center.y(), center.z(), s, s, u1, v1},
        {center.x(), center.y(), center.z(), -s, s, u0, v1},
    };
    for (int i : {0, 1, 2, 0, 2, 3}) out.push_back(corners[i]);
}

// Soft dark disc on the square under a piece: the piece reads as standing on the board, not floating.
void pushContactShadow(std::vector<ChessColorVertex>& out, float cx, float cy, float z) {
    // The circle's points, computed once.
    static const auto circle = [] {
        std::array<std::array<float, 2>, kShadowSegments + 1> points{};
        for (int i = 0; i <= kShadowSegments; ++i) {
            const float a = 2.0f * kPi * static_cast<float>(i) / kShadowSegments;
            points[static_cast<std::size_t>(i)] = {kShadowRadius * std::cos(a), kShadowRadius * std::sin(a)};
        }
        return points;
    }();
    const Rgba shadow{0.0f, 0.0f, 0.0f, 0.35f};
    for (std::size_t i = 0; i < kShadowSegments; ++i) {
        pushVertex(out, {cx, cy, z}, shadow);
        pushVertex(out, {cx + circle[i][0], cy + circle[i][1], z}, shadow);
        pushVertex(out, {cx + circle[i + 1][0], cy + circle[i + 1][1], z}, shadow);
    }
}

// Filled rectangle x0..x1, y0..y1 lying in the plane z = z.
void pushRect(std::vector<ChessColorVertex>& out, float x0, float y0, float x1, float y1, float z, const Rgba& c) {
    pushQuad(out, {QVector3D{x0, y0, z}, QVector3D{x1, y0, z}, QVector3D{x1, y1, z}, QVector3D{x0, y1, z}}, c);
}

// Where a ray crosses the plane z = planeZ: the distance along the ray and the crossing point's x and y.
struct PlaneHit {
    float t;
    float x;
    float y;
};
std::optional<PlaneHit> rayPlaneHit(const QVector3D& origin, const QVector3D& dir, float planeZ) {
    if (std::abs(dir.z()) < 1e-9f) return std::nullopt;  // parallel to the plane
    const float t = (planeZ - origin.z()) / dir.z();
    if (t < 0.0f) return std::nullopt;  // the plane is behind the ray
    return PlaneHit{t, origin.x() + t * dir.x(), origin.y() + t * dir.y()};
}

// Which cube coordinate runs along the front edge (axis i: the board's first index) and along the left edge
// (axis j). 0 = x, 1 = y, 2 = z.
struct EdgeAxes {
    int i;
    int j;
};
EdgeAxes edgeAxes(ChessView::Family family) {
    switch (family) {
        case ChessView::Family::X: return {2, 1};
        case ChessView::Family::Y: return {0, 2};
        case ChessView::Family::Z: return {0, 1};
        case ChessView::Family::XPlusY: return {0, 2};
        case ChessView::Family::XPlusZ: return {0, 1};
        case ChessView::Family::YPlusZ: return {1, 0};
    }
    return {0, 1};
}

int coordAt(const chess3d::Coord& c, int axis) { return axis == 0 ? c.x : (axis == 1 ? c.y : c.z); }

// "+3", "-2", "0": a signed number, with ASCII signs (the atlas is drawn with the ASCII glyphs).
QString signedNumber(int value) {
    if (value > 0) return QStringLiteral("+") + QString::number(value);
    return QString::number(value);
}

// The text drawn for each glyph of the label atlas.
QString glyphText(int glyph) {
    if (glyph < kLetterGlyphs) return {QChar(static_cast<char16_t>(u'a' + glyph))};
    if (glyph < kLetterGlyphs + kNumberGlyphs) return QString::number(glyph - kLetterGlyphs + 1);
    return signedNumber(glyph - kLetterGlyphs - kNumberGlyphs - 7);
}

// Edge label of a coordinate: a file letter, a rank number, or a level counted from the king's level.
int coordGlyph(int axis, int value, int n) {
    if (axis == 0) return letterGlyph(value);
    if (axis == 1) return numberGlyph(value + 1);
    return signedGlyph(value - n / 2);
}

// Mark of a board's plane: the third quantity, which the board's edges do not show.
int constantGlyph(ChessView::Family family, int k, int n) {
    switch (family) {
        case ChessView::Family::X: return letterGlyph(k);
        case ChessView::Family::Y: return numberGlyph(k + 1);
        case ChessView::Family::Z: return signedGlyph(k - n / 2);
        default: return k == 0 ? signedGlyph(0) : numberGlyph(k);  // the sum planes: x + y = s, ...
    }
}

}  // namespace

void ChessView::ViewState::updateHighlights() {
    highlight.assign(static_cast<std::size_t>(board.cellCount()), Highlight::None);
    auto mark = [this](int idx, Highlight h) {
        if (idx >= 0 && idx < board.cellCount()) highlight[static_cast<std::size_t>(idx)] = h;
    };
    // From the weakest to the strongest: the selection wins over a target, a target over the last move.
    mark(lastFrom, Highlight::LastMove);
    mark(lastTo, Highlight::LastMove);
    for (const auto& m : targets) mark(m.to, m.capture ? Highlight::Capture : Highlight::Quiet);
    mark(selected, Highlight::Selected);
}

ChessView::ChessView(QWidget* parent, Family family) : QOpenGLWidget(parent), family_(family) {
    setMinimumSize(160, 200);         // the side views share one row, so each one can be narrow
    setFocusPolicy(Qt::StrongFocus);  // needed for the PageUp/PageDown board keys
}

ChessView::~ChessView() { cleanupGL(); }

void ChessView::cleanupGL() {
    // Nothing to free when the GL side was never set up (the view was never shown) or is already gone.
    if (!colorVao_.isCreated()) return;
    makeCurrent();
    atlasTex_.reset();
    labelTex_.reset();
    colorProgram_.reset();
    billboardProgram_.reset();
    colorVbo_.destroy();
    billboardVbo_.destroy();
    colorVao_.destroy();
    billboardVao_.destroy();
    doneCurrent();
    geometryDirty_ = true;
}

// Families: the axis ones are the cube's own planes; the rest are the diagonal sums x+y, x+z, y+z (their mirror
// images x-y, x-z, y-z are not shown).
bool ChessView::isDiagonal(Family family) {
    switch (family) {
        case Family::X:
        case Family::Y:
        case Family::Z: return false;
        case Family::XPlusY:
        case Family::XPlusZ:
        case Family::YPlusZ: return true;
    }
    return false;
}

int ChessView::boardCount(Family family, int size) { return isDiagonal(family) ? 2 * size - 1 : size; }

int ChessView::defaultBoard(Family family, int size) { return isDiagonal(family) ? size - 1 : size / 2; }

void ChessView::setViewState(std::shared_ptr<const ViewState> state) {
    state_ = std::move(state);
    focusBoard_ = std::clamp(focusBoard_, 0, boardCount(family_, size()) - 1);
    invalidateGeometry();
}

void ChessView::setProjection(Projection projection) {
    projection_ = projection;
    // Standard isometric angles; perspective goes back to the default orbit.
    if (projection == Projection::Isometric) {
        yaw_ = kIsometricYaw;
        pitch_ = kIsometricPitch;
    } else if (projection == Projection::Perspective) {
        yaw_ = kPerspectiveYaw;
        pitch_ = kPerspectivePitch;
    }
    // Isometric and perspective start fitted (zoom 1); the wheel zooms them. The top view keeps its own distance.
    zoom_ = 1.0f;
    if (projection != Projection::Level) distance_ = kOrthoReferenceDistance;
    pan_ = QVector3D();    // a new projection starts centred on the stack
    invalidateGeometry();  // board placement and labels depend on the projection
}

void ChessView::setBoardStyle(BoardStyle style) {
    boardStyle_ = style;
    invalidateGeometry();
}

void ChessView::setShowWalls(bool show) {
    showWalls_ = show;
    invalidateGeometry();
}

void ChessView::setExplode(float gap) {
    explode_ = std::max(0.0f, gap);
    invalidateGeometry();
}

void ChessView::setFocusBoard(int index) {
    // Only which board is visible changes; the cached geometry holds every board.
    focusBoard_ = std::clamp(index, 0, boardCount(family_, size()) - 1);
    update();
}

void ChessView::invalidateGeometry() {
    geometryDirty_ = true;
    update();
}

void ChessView::stepFocusBoard(int delta) {
    setFocusBoard(focusBoard_ + delta);
    emit focusBoardChanged(focusBoard_);
}

bool ChessView::boardVisible(int k) const {
    // The top view shows only the focused board; the stacked views show every board.
    return projection_ != Projection::Level || k == focusBoard_;
}

float ChessView::cellZ(int k) const { return static_cast<float>(k) * (1.0f + explode_); }

int ChessView::boardLo(int k) const {
    // Axis boards start at 0. A diagonal board x + y = s starts at the first x with y = s - x still on the board.
    if (!isDiagonal(family_)) return 0;
    return std::max(0, k - (size() - 1));
}

int ChessView::boardWidth(int k) const {
    const int n = size();
    if (!isDiagonal(family_)) return n;
    return std::min(k, 2 * n - 2 - k) + 1;  // x + y = s: 1, 2, ..., n, ..., 1
}

float ChessView::boardShift(int k) const {
    // Stacked diagonal boards sit at their true cube coordinate: their first square's a, which is also the board's
    // first column. The stack then leans, a parallelogram instead of a centred diamond. The top view centres its
    // one board, since it looks at the middle of the cube.
    if (isDiagonal(family_) && projection_ != Projection::Level) return static_cast<float>(boardLo(k));
    return (static_cast<float>(size()) - static_cast<float>(boardWidth(k))) * 0.5f;
}

int ChessView::widestBoard() const {
    const int count = boardCount(family_, size());
    int best = 0;
    for (int k = 1; k < count; ++k) {
        if (boardWidth(k) > boardWidth(best)) best = k;
    }
    return best;
}

chess3d::Coord ChessView::cellCoord(int k, int i, int j) const {
    const int a = boardLo(k) + i;  // the first cube coordinate on a diagonal board
    const int s = k;               // constant of the sum planes
    switch (family_) {
        case Family::X: return {k, j, i};
        case Family::Y: return {i, k, size() - 1 - j};  // the levels run in the mirrored order: the view is flipped
        case Family::Z: return {i, j, k};
        case Family::XPlusY: return {a, s - a, j};
        case Family::XPlusZ: return {a, j, s - a};
        case Family::YPlusZ: return {j, a, s - a};
    }
    return {i, j, k};
}

int ChessView::cellIndexOn(int k, int i, int j) const { return state_->board.indexOf(cellCoord(k, i, j)); }

float ChessView::stackTop() const {
    // Top of the pieces on the highest board, measured from the top face of the lowest board.
    return cellZ(boardCount(family_, size()) - 1) + 1.0f - cellZ(0);
}

float ChessView::stackRadius() const {
    // The whole stack lies inside a sphere around the pivot (the centre of the lowest board): the far corner of
    // the board, room for the edge labels, and the top of the pieces. Keeping the eye outside this sphere means
    // the eye never enters the stack.
    const float mid = static_cast<float>(size()) / 2.0f;
    const float reach = mid + kLabelOffset + kLabelSize * 0.5f;
    const float rise = std::max(kBoardThickness, stackTop());
    return std::sqrt(2.0f * reach * reach + rise * rise);
}

float ChessView::stackMidZ() const {
    // Height of the stack's centre above the pivot: the stack runs from the underside of the lowest board
    // up to the top of the pieces on the highest board.
    return (stackTop() - kBoardThickness) * 0.5f;
}

void ChessView::clampPitch() {
    // 0 is the floor: the eye is at the height of the lowest board's top face, looking along it. Below that
    // the eye would see the underside of the boards, so the pitch never goes negative.
    pitch_ = std::clamp(pitch_, 0.0f, kMaxPitch);
}

void ChessView::initializeGL() {
    initializeOpenGLFunctions();
    // The context can go away before the widget does (for example when the widget moves to another window);
    // the GL objects must be freed while it still exists.
    connect(context(), &QOpenGLContext::aboutToBeDestroyed, this, &ChessView::cleanupGL, Qt::UniqueConnection);

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glClearColor(0.09f, 0.10f, 0.13f, 1.0f);

    colorProgram_ = buildProgram(kColorVs, kColorFs, "colour");
    billboardProgram_ = buildProgram(kBillboardVs, kBillboardFs, "billboard");

    colorVao_.create();
    {
        QOpenGLVertexArrayObject::Binder bind(&colorVao_);
        colorVbo_.create();
        colorVbo_.bind();
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(ChessColorVertex),
                              reinterpret_cast<const void*>(offsetof(ChessColorVertex, x)));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(ChessColorVertex),
                              reinterpret_cast<const void*>(offsetof(ChessColorVertex, r)));
    }
    billboardVao_.create();
    {
        QOpenGLVertexArrayObject::Binder bind(&billboardVao_);
        billboardVbo_.create();
        billboardVbo_.bind();
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(ChessBillboardVertex),
                              reinterpret_cast<const void*>(offsetof(ChessBillboardVertex, cx)));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(ChessBillboardVertex),
                              reinterpret_cast<const void*>(offsetof(ChessBillboardVertex, ox)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(ChessBillboardVertex),
                              reinterpret_cast<const void*>(offsetof(ChessBillboardVertex, u)));
    }

    createAtlas();
    createLabelAtlas();
    geometryDirty_ = true;
}

void ChessView::createLabelAtlas() {
    QImage img(kGlyphCount * kGlyphPixels, kGlyphPixels, QImage::Format_RGBA8888);
    img.fill(Qt::transparent);
    {
        QPainter p(&img);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        QFont font = p.font();
        font.setBold(true);
        font.setPixelSize(44);
        p.setFont(font);
        p.setPen(QColor(235, 235, 240));
        for (int i = 0; i < kGlyphCount; ++i) {
            p.drawText(QRect(i * kGlyphPixels, 0, kGlyphPixels, kGlyphPixels), Qt::AlignCenter, glyphText(i));
        }
    }
    labelTex_ = makeTexture(img);
}

void ChessView::createAtlas() {
    // Piece pictograms: row 0 = white pieces, row 1 = black pieces; columns K Q R B N P.
    QImage img(kAtlasColumns * kTile, kAtlasRows * kTile, QImage::Format_RGBA8888);
    img.fill(Qt::transparent);
    {
        constexpr PieceType types[kAtlasColumns] = {PieceType::King,   PieceType::Queen,  PieceType::Rook,
                                                    PieceType::Bishop, PieceType::Knight, PieceType::Pawn};
        QPainter p(&img);
        for (int row = 0; row < kAtlasRows; ++row) {
            const Color color = row == 0 ? Color::White : Color::Black;
            for (int col = 0; col < kAtlasColumns; ++col) {
                const QRectF r(col * kTile + 6, row * kTile + 6, kTile - 12, kTile - 12);
                drawPieceArt(p, r, types[col], color);
            }
        }
    }
    atlasTex_ = makeTexture(img);
}

void ChessView::updateCamera() {
    const float aspect =
        height() > 0 ? std::max(0.01f, static_cast<float>(width()) / static_cast<float>(height())) : 1.0f;
    const bool level = projection_ == Projection::Level;
    const bool perspective = projection_ == Projection::Perspective;
    const float tanHalfFov = std::tan(20.0f * kPi / 180.0f);  // vertical field of view 40 degrees
    const float mid = static_cast<float>(size()) / 2.0f;

    // The pivot is the centre of the lowest board (the top view looks at its focused board), moved by the pan.
    const QVector3D pivot = level ? QVector3D(mid, mid, cellZ(focusBoard_) + 0.5f) : QVector3D(mid, mid, cellZ(0));
    const QVector3D center = pivot + pan_;

    // The stack's box, relative to the pivot. Edge labels stand only on the front and the left edge, so the box
    // reaches further there: its centre sits towards the labels, and the lens centres the stack on that centre.
    const float labelReach = kLabelOffset + kLabelSize * 0.5f;
    const QVector3D stackRelative =
        level ? QVector3D() : QVector3D(-labelReach * 0.5f, -labelReach * 0.5f, stackMidZ());
    const QVector3D halfBox(mid + labelReach * 0.5f, mid + labelReach * 0.5f, (stackTop() + kBoardThickness) * 0.5f);

    // The frame is fitted once, at the default angle of the projection, so rotating does not change the scale; the
    // wheel zooms. The extent of the box along a screen axis is the sum of its half sizes weighted by that axis's
    // components: exact for a box.
    const CameraFrame ref =
        perspective ? orbitFrame(kPerspectiveYaw, kPerspectivePitch) : orbitFrame(kIsometricYaw, kIsometricPitch);
    auto extent = [&halfBox](const QVector3D& axis) {
        return halfBox.x() * std::abs(axis.x()) + halfBox.y() * std::abs(axis.y()) + halfBox.z() * std::abs(axis.z());
    };
    const float extentX = extent(ref.right);
    const float extentY = extent(ref.up);
    const float extentDepth = extent(ref.forward);
    const float refStackDepth = QVector3D::dotProduct(stackRelative, ref.forward);
    // Orthographic: half the frame's height holds the box's height, and its half width holds the box's width.
    const float fitHalf = std::max(extentY, extentX / aspect) * kFrameMargin;
    // Perspective: at depth z the frame's half width is tan * aspect * z. The box's nearest face must still fit.
    const float fitDistance =
        std::max(extentX / (tanHalfFov * aspect), extentY / tanHalfFov) * kFrameMargin + extentDepth - refStackDepth;

    // The current orbit. The pitch is clamped between the floor and straight down.
    if (!level) clampPitch();
    const CameraFrame cur = level ? topFrame() : orbitFrame(yaw_, pitch_);
    forward_ = cur.forward;
    right_ = cur.right;
    up_ = cur.up;

    // Eye distance. The top view keeps the wheel's distance. Perspective backs off, or comes in with zoom, so the
    // fitted frame holds. Orthographic keeps a fixed eye distance: its zoom is the frame's size. The eye never goes
    // inside the stack.
    float distance = 0.0f;
    if (level) {
        distance = std::max(distance_, stackRadius());
    } else if (perspective) {
        distance = std::max(stackRadius(), fitDistance / zoom_);
    } else {
        distance = std::max(kOrthoReferenceDistance, stackRadius());
    }

    eye_ = center + distance * cur.toEye;
    view_.setToIdentity();
    view_.lookAt(eye_, center, cur.hint);

    const float shiftX = QVector3D::dotProduct(stackRelative, right_);
    const float shiftY = QVector3D::dotProduct(stackRelative, up_);
    proj_.setToIdentity();
    if (perspective) {
        // Field of view 40 degrees; the near plane is shifted so the stack's centre sits in the middle.
        const float near = 1.0f;
        const float far = 200.0f;
        const float top = near * tanHalfFov;
        const float depth = QVector3D::dotProduct(center + stackRelative - eye_, forward_);
        const float ox = shiftX * near / depth;
        const float oy = shiftY * near / depth;
        proj_.frustum(-top * aspect + ox, top * aspect + ox, -top + oy, top + oy, near, far);
    } else {
        // Orthographic: the fitted frame, divided by the zoom (a larger zoom shows less).
        const float half = level ? distance * 0.3f : fitHalf / zoom_;
        proj_.ortho(shiftX - half * aspect, shiftX + half * aspect, shiftY - half, shiftY + half, 0.5f, 200.0f);
    }

    // Half the visible height at the pivot: one pixel of right-button drag moves the pivot by a matching distance.
    const float halfHeight = perspective ? distance * tanHalfFov : (level ? distance * 0.3f : fitHalf / zoom_);
    unitsPerPixel_ = height() > 0 ? 2.0f * halfHeight / static_cast<float>(height()) : 0.0f;
}

void ChessView::clampPan() {
    // The pivot may move across the cube and up its height, but not so far that the stack leaves the screen.
    const auto horizontal = static_cast<float>(size());
    const float vertical = stackTop() + horizontal;
    pan_.setX(std::clamp(pan_.x(), -horizontal, horizontal));
    pan_.setY(std::clamp(pan_.y(), -horizontal, horizontal));
    pan_.setZ(std::clamp(pan_.z(), -vertical, vertical));
}

std::vector<int> ChessView::visibleBoardsBackToFront() const {
    std::vector<int> boards;
    const int count = boardCount(family_, size());
    for (int k = 0; k < count; ++k) {
        if (boardVisible(k)) boards.push_back(k);
    }
    // Boards are drawn from the farthest to the nearest, so the nearer ones cover the farther ones.
    const float half = static_cast<float>(size()) / 2.0f;
    auto depth = [this, half](int k) {
        const QVector3D center(half, half, cellZ(k));
        return QVector3D::dotProduct(center - eye_, forward_);
    };
    std::ranges::stable_sort(boards, std::ranges::greater{}, depth);
    return boards;
}

// One flat checkered board: its squares, grid lines and a frame. Narrow diagonal boards are centred.
void ChessView::buildBoardGeometry(std::vector<ChessColorVertex>& out, int k) const {
    // Solid boards (B) and the top view paint every square; wire boards (A) paint only the highlighted squares.
    const bool solid = boardStyle_ == BoardStyle::Solid || projection_ == Projection::Level;
    const int n = size();
    const float bottom = cellZ(k);
    const int w = boardWidth(k);
    const float ox = boardShift(k);
    const Rgba light{0.93f, 0.87f, 0.73f, 1.0f};
    const Rgba dark{0.40f, 0.34f, 0.55f, 1.0f};
    const Rgba selected{1.00f, 0.85f, 0.20f, 0.95f};
    const Rgba capture{1.00f, 0.25f, 0.20f, 0.92f};
    const Rgba quiet{0.20f, 0.90f, 0.40f, 0.90f};
    const Rgba last{0.35f, 0.60f, 1.00f, 0.90f};
    // Grid: dark on the checkered boards, light on the wire boards (which are drawn over the dark background).
    const Rgba grid = solid ? Rgba{0.12f, 0.11f, 0.16f, 0.85f} : Rgba{0.62f, 0.64f, 0.74f, 0.90f};
    const Rgba frame{0.95f, 0.95f, 0.98f, 0.95f};
    const auto& highlights = state_->highlight;
    const bool hasHighlights = std::ssize(highlights) == state_->board.cellCount();

    for (int j = 0; j < n; ++j) {
        for (int i = 0; i < w; ++i) {
            const chess3d::Coord coord = cellCoord(k, i, j);
            const int idx = state_->board.indexOf(coord);
            const Highlight h = hasHighlights ? highlights[static_cast<std::size_t>(idx)] : Highlight::None;
            // The square colours are swapped: the cells that were light now take the dark colour and vice versa.
            Rgba fill = chess3d::isLightCell(coord) ? dark : light;
            switch (h) {
                case Highlight::None: break;
                case Highlight::Selected: fill = selected; break;
                case Highlight::Capture: fill = capture; break;
                case Highlight::Quiet: fill = quiet; break;
                case Highlight::LastMove: fill = last; break;
            }
            const float x = ox + static_cast<float>(i);
            const auto y = static_cast<float>(j);
            if (solid || h != Highlight::None) pushRect(out, x, y, x + 1.0f, y + 1.0f, bottom, fill);
            if (state_->board.at(idx)) pushContactShadow(out, x + 0.5f, y + 0.5f, bottom);
        }
    }

    // Each cell owns its left and bottom edge when a neighbour lies across it, so every shared edge is drawn once.
    // Grid bars are opaque and drawn over the squares. The edges without a neighbour are the outline: a frame bar and,
    // when walls are on, a wall hanging below the top face, so each board is a slab.
    const float b = kBorderHalf;
    const float low = bottom - kBoardThickness;
    const Rgba wall = solid ? Rgba{0.36f, 0.28f, 0.20f, 1.0f} : Rgba{0.62f, 0.64f, 0.74f, 0.35f};
    // A bar along one edge, widened by `half` on each side so the bars meet at the corners.
    auto bar = [&](float xa, float ya, float xb, float yb, float half, const Rgba& c) {
        pushRect(out, std::min(xa, xb) - half, std::min(ya, yb) - half, std::max(xa, xb) + half,
                 std::max(ya, yb) + half, bottom, c);
    };
    auto hang = [&](float xa, float ya, float xb, float yb) {
        pushQuad(out,
                 {QVector3D{xa, ya, bottom}, QVector3D{xb, yb, bottom}, QVector3D{xb, yb, low}, QVector3D{xa, ya, low}},
                 wall);
    };

    for (int j = 0; j < n; ++j) {
        for (int i = 0; i < w; ++i) {
            const float x0 = ox + static_cast<float>(i);
            const auto y0 = static_cast<float>(j);
            const float x1c = x0 + 1.0f;
            const float y1c = y0 + 1.0f;
            const bool left = i >= 1;
            const bool right = i + 1 < w;
            const bool below = j >= 1;
            const bool above = j + 1 < n;

            if (left) bar(x0, y0, x0, y1c, kGridHalf, grid);
            if (below) bar(x0, y0, x1c, y0, kGridHalf, grid);
            if (!left) {
                bar(x0, y0, x0, y1c, b, frame);
                if (showWalls_) hang(x0, y0, x0, y1c);
            }
            if (!right) {
                bar(x1c, y0, x1c, y1c, b, frame);
                if (showWalls_) hang(x1c, y0, x1c, y1c);
            }
            if (!below) {
                bar(x0, y0, x1c, y0, b, frame);
                if (showWalls_) hang(x0, y0, x1c, y0);
            }
            if (!above) {
                bar(x0, y1c, x1c, y1c, b, frame);
                if (showWalls_) hang(x0, y1c, x1c, y1c);
            }
        }
    }
}

// Edge labels of one board: the coordinates of its squares along the front and the left edge, and its plane's
// constant at the right edge. Each label is a billboard standing on the board and turned to the camera, like the
// pieces.
void ChessView::buildLabelGeometry(std::vector<ChessBillboardVertex>& out, int k) const {
    const int n = size();
    const int w = boardWidth(k);
    const float ox = boardShift(k);
    const float base = cellZ(k) + kLabelLift;
    const float s = kLabelSize / 2.0f;
    auto label = [&](float cx, float cy, int glyph) {
        const float u0 = static_cast<float>(glyph) / static_cast<float>(kGlyphCount);
        const float u1 = static_cast<float>(glyph + 1) / static_cast<float>(kGlyphCount);
        // Centre: the bottom edge of the label rests on the board.
        pushBillboard(out, QVector3D(cx, cy, base + s), s, u0, u1, 0.0f, 1.0f);
    };
    const EdgeAxes axes = edgeAxes(family_);
    // The square names run along the edges of the widest board only (the one focused board in the top view);
    // the other boards would only repeat them. Every board keeps its constant at the right edge.
    if (projection_ == Projection::Level || k == widestBoard()) {
        for (int i = 0; i < w; ++i) {  // front edge
            const int value = coordAt(cellCoord(k, i, 0), axes.i);
            label(ox + static_cast<float>(i) + 0.5f, -kLabelOffset, coordGlyph(axes.i, value, n));
        }
        for (int j = 0; j < n; ++j) {  // left edge
            const int value = coordAt(cellCoord(k, 0, j), axes.j);
            label(ox - kLabelOffset, static_cast<float>(j) + 0.5f, coordGlyph(axes.j, value, n));
        }
    }
    // The plane's constant, the third quantity, beyond the right end of the board at the middle of its height.
    label(ox + static_cast<float>(w) + kLabelOffset, static_cast<float>(n) / 2.0f, constantGlyph(family_, k, n));
}

// Thin vertical posts at the corners of the stack, so the boards read as one cube.
void ChessView::buildPostGeometry(std::vector<ChessColorVertex>& out) const {
    if (projection_ == Projection::Level) return;
    const int count = boardCount(family_, size());
    if (count < 2) return;
    const float lo = cellZ(0) - kBoardThickness;
    const float hi = cellZ(count - 1) + 1.0f;
    const Rgba post{0.85f, 0.85f, 0.90f, 0.35f};
    const auto bs = static_cast<float>(size());
    const float corners[4][2] = {{0.0f, 0.0f}, {bs, 0.0f}, {bs, bs}, {0.0f, bs}};
    for (const auto& c : corners) {
        pushVertex(out, {c[0], c[1], lo}, post);
        pushVertex(out, {c[0], c[1], hi}, post);
    }
}

void ChessView::buildPieceGeometry(std::vector<ChessBillboardVertex>& out, int k) const {
    const int w = boardWidth(k);
    const float ox = boardShift(k);
    for (int j = 0; j < size(); ++j) {
        for (int i = 0; i < w; ++i) {
            const auto piece = state_->board.at(cellIndexOn(k, i, j));
            if (!piece) continue;

            const int col = static_cast<int>(piece->type);  // King..Pawn matches K Q R B N P
            const int row = piece->color == Color::White ? 0 : 1;
            const float u0 = static_cast<float>(col) / kAtlasColumns;
            const float u1 = static_cast<float>(col + 1) / kAtlasColumns;
            const float vTop = 1.0f - 0.5f * static_cast<float>(row);
            const float vBottom = vTop - 0.5f;
            const QVector3D c(ox + static_cast<float>(i) + 0.5f, static_cast<float>(j) + 0.5f, cellZ(k) + kPieceLift);
            pushBillboard(out, c, kPieceRadius, u0, u1, vBottom, vTop);
        }
    }
}

void ChessView::rebuildGeometry() {
    std::vector<ChessColorVertex> colors;
    std::vector<ChessBillboardVertex> billboards;
    const int count = boardCount(family_, size());
    boardRanges_.assign(static_cast<std::size_t>(count), {});
    auto mark = [](auto& buffer, Range& range, auto&& build) {
        range.first = static_cast<int>(buffer.size());
        build();
        range.count = static_cast<int>(buffer.size()) - range.first;
    };
    for (int k = 0; k < count; ++k) {
        auto& r = boardRanges_[static_cast<std::size_t>(k)];
        mark(colors, r.board, [&] { buildBoardGeometry(colors, k); });
        mark(billboards, r.labels, [&] { buildLabelGeometry(billboards, k); });
        mark(billboards, r.pieces, [&] { buildPieceGeometry(billboards, k); });
    }
    mark(colors, posts_, [&] { buildPostGeometry(colors); });

    colorVbo_.bind();
    colorVbo_.allocate(colors.data(), static_cast<int>(colors.size() * sizeof(ChessColorVertex)));
    billboardVbo_.bind();
    billboardVbo_.allocate(billboards.data(), static_cast<int>(billboards.size() * sizeof(ChessBillboardVertex)));
    billboardVbo_.release();
    geometryDirty_ = false;
}

void ChessView::paintGL() {
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (!state_ || !colorProgram_ || !billboardProgram_) return;
    updateCamera();
    if (geometryDirty_) rebuildGeometry();
    const QMatrix4x4 vp = proj_ * view_;

    colorProgram_->bind();
    colorProgram_->setUniformValue("uVP", vp);
    billboardProgram_->bind();
    billboardProgram_->setUniformValue("uVP", vp);
    billboardProgram_->setUniformValue("uRight", right_);
    billboardProgram_->setUniformValue("uUp", up_);
    billboardProgram_->setUniformValue("uAtlas", GLint(0));
    glActiveTexture(GL_TEXTURE0);

    auto draw = [this](GLenum mode, const Range& r) {
        if (r.count > 0) glDrawArrays(mode, r.first, r.count);
    };

    // Boards go from the farthest to the nearest: each board is blended over what is already drawn,
    // and the pieces of a board are drawn right after it.
    for (int k : visibleBoardsBackToFront()) {
        const BoardRanges& r = boardRanges_[static_cast<std::size_t>(k)];
        // 1) Translucent board: depth test on, depth writes off.
        colorProgram_->bind();
        colorVao_.bind();
        glDepthMask(GL_FALSE);
        draw(GL_TRIANGLES, r.board);
        glDepthMask(GL_TRUE);

        // 2) The edge labels of this board and its plane mark; 3) its pieces, alpha-tested, with depth writes.
        billboardProgram_->bind();
        billboardVao_.bind();
        labelTex_->bind();
        draw(GL_TRIANGLES, r.labels);
        atlasTex_->bind();
        draw(GL_TRIANGLES, r.pieces);
    }

    // 4) Corner posts of the stack.
    colorProgram_->bind();
    colorVao_.bind();
    glDepthMask(GL_FALSE);
    draw(GL_LINES, posts_);
    glDepthMask(GL_TRUE);

    colorVao_.release();
    colorProgram_->release();
}

int ChessView::pickCell(const QPointF& pos) {
    if (!state_ || width() <= 0 || height() <= 0) return -1;
    updateCamera();
    const QMatrix4x4 inv = (proj_ * view_).inverted();
    const auto nx = static_cast<float>(2.0 * pos.x() / width() - 1.0);
    const auto ny = static_cast<float>(1.0 - 2.0 * pos.y() / height());
    // The ray runs from the near-plane point to the far-plane point; this works for both projections.
    const QVector3D origin = (inv * QVector4D(nx, ny, -1.0f, 1.0f)).toVector3DAffine();
    const QVector3D farPoint = (inv * QVector4D(nx, ny, 1.0f, 1.0f)).toVector3DAffine();
    const QVector3D dir = (farPoint - origin).normalized();

    const int n = size();
    const int count = boardCount(family_, n);
    // 1) Pieces: the nearest piece sphere the ray enters, on the visible boards.
    float bestPiece = std::numeric_limits<float>::infinity();
    int pieceHit = -1;
    for (int k = 0; k < count; ++k) {
        if (!boardVisible(k)) continue;
        const int w = boardWidth(k);
        const float ox = boardShift(k);
        for (int j = 0; j < n; ++j) {
            for (int i = 0; i < w; ++i) {
                const int idx = cellIndexOn(k, i, j);
                if (!state_->board.at(idx)) continue;
                const QVector3D center(ox + static_cast<float>(i) + 0.5f, static_cast<float>(j) + 0.5f,
                                       cellZ(k) + kPieceLift);
                const QVector3D oc = origin - center;
                const float b = QVector3D::dotProduct(oc, dir);
                const float c = oc.lengthSquared() - kPickRadius * kPickRadius;
                const float disc = b * b - c;
                if (disc < 0.0f) continue;
                const float root = std::sqrt(disc);
                float t = -b - root;
                if (t < 0.0f) t = -b + root;
                if (t >= 0.0f && t < bestPiece) {
                    bestPiece = t;
                    pieceHit = idx;
                }
            }
        }
    }
    // 2) Board squares: the nearest square the ray crosses on any visible board. Boards are not solid
    //    for the mouse, so the square the user sees on top is the one that gets picked.
    float bestSquare = std::numeric_limits<float>::infinity();
    int squareHit = -1;
    for (int k = 0; k < count; ++k) {
        if (!boardVisible(k)) continue;
        const auto hit = rayPlaneHit(origin, dir, cellZ(k));
        if (!hit || hit->t >= bestSquare) continue;
        const int i = static_cast<int>(std::floor(hit->x - boardShift(k)));
        const int j = static_cast<int>(std::floor(hit->y));
        if (i >= 0 && i < boardWidth(k) && j >= 0 && j < n) {
            bestSquare = hit->t;
            squareHit = cellIndexOn(k, i, j);
        }
    }

    // 3) Whichever the ray meets first: a piece in front of the square, or the square itself.
    if (pieceHit >= 0 && bestPiece <= bestSquare) return pieceHit;
    return squareHit;
}

void ChessView::mousePressEvent(QMouseEvent* event) {
    // Left drag rotates, right drag moves the camera; a left click without a drag picks a cell.
    if (event->button() != Qt::LeftButton && event->button() != Qt::RightButton) return;
    pressed_ = true;
    pressButton_ = event->button();
    dragged_ = false;
    pressPos_ = event->position();
    lastPos_ = event->position();
}

void ChessView::mouseMoveEvent(QMouseEvent* event) {
    if (!pressed_) return;
    const QPointF delta = event->position() - lastPos_;
    lastPos_ = event->position();
    if ((event->position() - pressPos_).manhattanLength() > kDragThreshold) dragged_ = true;
    if (!dragged_) return;

    if (pressButton_ == Qt::RightButton) {
        // The pivot moves against the drag, so the stack follows the mouse. Works in every projection.
        const auto dx = static_cast<float>(delta.x());
        const auto dy = static_cast<float>(delta.y());
        pan_ += (-dx * right_ + dy * up_) * unitsPerPixel_;  // screen y grows downwards, up_ points up
        clampPan();
        update();
        return;
    }
    if (projection_ == Projection::Level) return;  // the top view stays flat

    yaw_ -= static_cast<float>(delta.x()) * kRotateSpeed;
    pitch_ += static_cast<float>(delta.y()) * kRotateSpeed;
    clampPitch();
    update();
}

void ChessView::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != pressButton_ || !pressed_) return;
    pressed_ = false;
    if (dragged_ || pressButton_ != Qt::LeftButton) return;
    const int idx = pickCell(event->position());
    if (idx >= 0) emit cellClicked(idx);
}

void ChessView::wheelEvent(QWheelEvent* event) {
    const float steps = static_cast<float>(event->angleDelta().y());
    if (projection_ == Projection::Level) {
        // Zoom changes only the distance; the angle is set by dragging and is not touched here.
        distance_ = std::clamp(distance_ * std::pow(0.999f, steps), stackRadius(), kMaxLevelDistance);
    } else {
        // Isometric and perspective: zoom scales the fitted frame, so the stack can be brought up to the edges.
        zoom_ = std::clamp(zoom_ * std::pow(1.001f, steps), kMinZoom, kMaxZoom);
    }
    update();
}

void ChessView::keyPressEvent(QKeyEvent* event) {
    if (projection_ == Projection::Level) {
        switch (event->key()) {
            case Qt::Key_PageUp:
            case Qt::Key_Up: stepFocusBoard(+1); return;
            case Qt::Key_PageDown:
            case Qt::Key_Down: stepFocusBoard(-1); return;
            default: break;
        }
    }
    QOpenGLWidget::keyPressEvent(event);
}
