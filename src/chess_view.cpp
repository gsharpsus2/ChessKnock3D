#include "chess_view.hpp"

#include "piece_art.hpp"

#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QOpenGLShaderProgram>
#include <QPainter>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

using chess3d::Color;
using chess3d::PieceType;

namespace {

using Vec3 = std::array<float, 3>;

struct Rgba {
    float r, g, b, a;
};

constexpr float kPi = 3.14159265358979f;
constexpr float kGridHalf = 0.016f;    // half width of a grid line, in cell units
constexpr float kBorderHalf = 0.045f;  // half width of the board frame
constexpr float kPieceRadius = 0.36f;  // billboard half-size in cell units
constexpr float kPieceLift = 0.36f;    // piece centre above its board: the base of the sprite touches the square
constexpr float kShadowRadius = 0.30f; // contact shadow under a piece, in cell units
constexpr float kPickRadius = 0.42f;   // piece pick radius in cell units
constexpr float kBoardThickness = 0.14f;  // a board is a slab: its side walls hang this far below the squares
constexpr float kLabelLift = 0.004f;   // edge labels sit just above the board face (no z-fighting)
constexpr float kLabelOffset = 0.40f;  // label centre distance from the board edge, in cell units
constexpr float kLabelSize = 0.56f;    // label quad size in cell units
constexpr float kMaxPitch = 1.5707963f;  // straight down (90 degrees); the up vector is chosen so it never degenerates
constexpr int kTile = 128;             // atlas tile size in pixels
constexpr int kAtlasColumns = 6;       // K Q R B N P
constexpr int kAtlasRows = 2;          // white, black
constexpr int kGlyphPixels = 64;       // one edge label glyph in the label atlas
constexpr const char* kGlyphs = "abcdefgh12345678";  // file letters, then rank digits (16 glyphs)

// GLSL header for the shaders below: desktop OpenGL 3.3 core, or OpenGL ES 3.0 (WebGL 2) in the browser build.
QByteArray glslHeader() {
#ifdef Q_OS_WASM
    return "#version 300 es\nprecision highp float;\n";
#else
    return "#version 330 core\n";
#endif
}

const char* kColorVs = R"(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec4 aColor;
uniform mat4 uVP;
out vec4 vColor;
void main() {
    gl_Position = uVP * vec4(aPos, 1.0);
    vColor = aColor;
}
)";

const char* kColorFs = R"(
in vec4 vColor;
out vec4 fragColor;
void main() {
    fragColor = vColor;
}
)";

const char* kTexVs = R"(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUv;
uniform mat4 uVP;
out vec2 vUv;
void main() {
    gl_Position = uVP * vec4(aPos, 1.0);
    vUv = aUv;
}
)";

const char* kTexFs = R"(
in vec2 vUv;
uniform sampler2D uAtlas;
out vec4 fragColor;
void main() {
    vec4 c = texture(uAtlas, vUv);
    if (c.a < 0.1) discard;  // transparent background only; soft edges stay blended
    fragColor = c;
}
)";

void pushVertex(std::vector<ChessColorVertex>& out, const Vec3& p, const Rgba& c) {
    out.push_back({p[0], p[1], p[2], c.r, c.g, c.b, c.a});
}

// Two triangles for a quad given in order around its boundary.
void pushQuad(std::vector<ChessColorVertex>& out, const std::array<Vec3, 4>& q, const Rgba& c) {
    pushVertex(out, q[0], c);
    pushVertex(out, q[1], c);
    pushVertex(out, q[2], c);
    pushVertex(out, q[0], c);
    pushVertex(out, q[2], c);
    pushVertex(out, q[3], c);
}

// Soft dark disc on the square under a piece: the piece reads as standing on the board, not floating.
void pushContactShadow(std::vector<ChessColorVertex>& out, float cx, float cy, float z) {
    constexpr int kSegments = 24;
    const Rgba shadow{0.0f, 0.0f, 0.0f, 0.35f};
    for (int i = 0; i < kSegments; ++i) {
        const float a0 = 2.0f * kPi * static_cast<float>(i) / kSegments;
        const float a1 = 2.0f * kPi * static_cast<float>(i + 1) / kSegments;
        pushVertex(out, {cx, cy, z}, shadow);
        pushVertex(out, {cx + kShadowRadius * std::cos(a0), cy + kShadowRadius * std::sin(a0), z}, shadow);
        pushVertex(out, {cx + kShadowRadius * std::cos(a1), cy + kShadowRadius * std::sin(a1), z}, shadow);
    }
}

// Filled rectangle x0..x1, y0..y1 lying in the plane z = z.
void pushRect(std::vector<ChessColorVertex>& out, float x0, float y0, float x1, float y1, float z,
              const Rgba& c) {
    pushQuad(out, {Vec3{x0, y0, z}, Vec3{x1, y0, z}, Vec3{x1, y1, z}, Vec3{x0, y1, z}}, c);
}

// Hit test of a ray against the board plane of height planeZ. Returns the distance along the ray,
// or +inf when the ray misses the 8x8 board; the cell under the hit point is written to cell.
float rayBoardHit(const Vec3& origin, const Vec3& dir, float planeZ, float boardSize, int cell[2]) {
    constexpr float kMiss = std::numeric_limits<float>::infinity();
    if (std::abs(dir[2]) < 1e-9f) return kMiss;
    const float t = (planeZ - origin[2]) / dir[2];
    if (t < 0.0f) return kMiss;
    const float x = origin[0] + t * dir[0];
    const float y = origin[1] + t * dir[1];
    if (x < 0.0f || y < 0.0f || x >= boardSize || y >= boardSize) return kMiss;
    cell[0] = static_cast<int>(x);
    cell[1] = static_cast<int>(y);
    return t;
}

}  // namespace

ChessView::ChessView(QWidget* parent) : QOpenGLWidget(parent) {
    setMinimumSize(640, 480);
    setFocusPolicy(Qt::StrongFocus);  // needed for the PageUp/PageDown level keys
}

ChessView::~ChessView() {
    makeCurrent();
    glDeleteBuffers(1, &colorVbo_);
    glDeleteVertexArrays(1, &colorVao_);
    glDeleteBuffers(1, &texVbo_);
    glDeleteVertexArrays(1, &texVao_);
    glDeleteTextures(1, &atlasTex_);
    glDeleteTextures(1, &labelTex_);
    doneCurrent();
}

void ChessView::setViewState(ViewState state) {
    state_ = std::move(state);
    size_ = state_.board.size();
    update();
}

void ChessView::setProjection(Projection projection) {
    projection_ = projection;
    // Standard isometric angles; perspective goes back to the default orbit.
    if (projection == Projection::Isometric) {
        yaw_ = kPi / 4.0f;
        pitch_ = 0.6155f;  // atan(1 / sqrt 2)
    } else if (projection == Projection::Perspective) {
        yaw_ = 0.7f;
        pitch_ = 0.55f;
    }
    update();
}

void ChessView::setBoardStyle(BoardStyle style) {
    boardStyle_ = style;
    update();
}

void ChessView::setExplode(float gap) {
    explode_ = std::max(0.0f, gap);
    update();
}

void ChessView::setFocusLevel(int index) {
    focusZ_ = std::clamp(index, 0, size_ - 1);
    update();
}

void ChessView::stepFocusLevel(int delta) {
    setFocusLevel(focusZ_ + delta);
    emit focusLevelChanged(focusZ_);
}

bool ChessView::levelVisible(int z) const {
    // The top view shows only the focused level; the cube views show every level.
    return projection_ != Projection::Level || z == focusZ_;
}

float ChessView::cellZ(int z) const {
    return static_cast<float>(z) * (1.0f + explode_);
}

float ChessView::minPitch() const {
    // Lowest pitch is horizontal: the floor then reads as a straight line along the bottom of the view.
    // updateCamera raises the look-at point at low pitch, so the eye never drops below the top board.
    return 0.0f;
}

void ChessView::clampPitch() {
    pitch_ = std::clamp(pitch_, minPitch(), kMaxPitch);
}

void ChessView::initializeGL() {
    initializeOpenGLFunctions();
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glClearColor(0.09f, 0.10f, 0.13f, 1.0f);

    colorProgram_ = new QOpenGLShaderProgram(this);
    const QByteArray header = glslHeader();
    colorProgram_->addShaderFromSourceCode(QOpenGLShader::Vertex, (header + kColorVs).constData());
    colorProgram_->addShaderFromSourceCode(QOpenGLShader::Fragment, (header + kColorFs).constData());
    colorProgram_->link();

    texProgram_ = new QOpenGLShaderProgram(this);
    texProgram_->addShaderFromSourceCode(QOpenGLShader::Vertex, (header + kTexVs).constData());
    texProgram_->addShaderFromSourceCode(QOpenGLShader::Fragment, (header + kTexFs).constData());
    texProgram_->link();

    glGenVertexArrays(1, &colorVao_);
    glGenBuffers(1, &colorVbo_);
    glBindVertexArray(colorVao_);
    glBindBuffer(GL_ARRAY_BUFFER, colorVbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(ChessColorVertex),
                          reinterpret_cast<const void*>(offsetof(ChessColorVertex, x)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(ChessColorVertex),
                          reinterpret_cast<const void*>(offsetof(ChessColorVertex, r)));

    glGenVertexArrays(1, &texVao_);
    glGenBuffers(1, &texVbo_);
    glBindVertexArray(texVao_);
    glBindBuffer(GL_ARRAY_BUFFER, texVbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(ChessTexVertex),
                          reinterpret_cast<const void*>(offsetof(ChessTexVertex, x)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(ChessTexVertex),
                          reinterpret_cast<const void*>(offsetof(ChessTexVertex, u)));
    glBindVertexArray(0);

    createAtlas();
    createLabelAtlas();
}

void ChessView::createLabelAtlas() {
    constexpr int glyphCount = 16;
    QImage img(glyphCount * kGlyphPixels, kGlyphPixels, QImage::Format_RGBA8888);
    img.fill(Qt::transparent);
    {
        QPainter p(&img);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        QFont font = p.font();
        font.setBold(true);
        font.setPixelSize(44);
        p.setFont(font);
        p.setPen(QColor(235, 235, 240));
        for (int i = 0; i < glyphCount; ++i) {
            p.drawText(QRect(i * kGlyphPixels, 0, kGlyphPixels, kGlyphPixels), Qt::AlignCenter,
                       QString(QChar::fromLatin1(kGlyphs[i])));
        }
    }
    const QImage flipped = img.mirrored();  // same convention as the piece atlas: v = 0 is the bottom

    glGenTextures(1, &labelTex_);
    glBindTexture(GL_TEXTURE_2D, labelTex_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, flipped.width(), flipped.height(), 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, flipped.constBits());
    glBindTexture(GL_TEXTURE_2D, 0);
}

void ChessView::createAtlas() {
    // Piece pictograms: row 0 = white pieces, row 1 = black pieces; columns K Q R B N P.
    QImage img(kAtlasColumns * kTile, kAtlasRows * kTile, QImage::Format_RGBA8888);
    img.fill(Qt::transparent);

    {
        constexpr PieceType types[kAtlasColumns] = {PieceType::King, PieceType::Queen, PieceType::Rook,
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

    // OpenGL texture row 0 is the bottom row, so flip the image vertically.
    const QImage flipped = img.mirrored();

    glGenTextures(1, &atlasTex_);
    glBindTexture(GL_TEXTURE_2D, atlasTex_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, flipped.width(), flipped.height(), 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, flipped.constBits());
    glBindTexture(GL_TEXTURE_2D, 0);
}

void ChessView::updateCamera() {
    const float aspect = height() > 0 ? static_cast<float>(width()) / static_cast<float>(height()) : 1.0f;
    const bool level = projection_ == Projection::Level;

    const float zMid = 0.5f * (cellZ(0) + cellZ(size_ - 1) + 1.0f);
    const float mid = static_cast<float>(size_) / 2.0f;
    QVector3D center = level ? QVector3D(mid, mid, cellZ(focusZ_) + 0.5f) : QVector3D(mid, mid, zMid);
    QVector3D worldUp(0.0f, 0.0f, 1.0f);
    if (level) {
        // Straight down onto the board, with rank 8 at the top of the screen.
        eye_ = center + QVector3D(0.0f, 0.0f, distance_);
        worldUp = QVector3D(0.0f, 1.0f, 0.0f);
    } else {
        clampPitch();  // between horizontal and straight down
        // The eye stays above the top board: at low pitch the look-at point is raised together with it.
        const float eyeFloor = cellZ(size_ - 1) + 0.2f;
        center.setZ(std::max(zMid, eyeFloor - distance_ * std::sin(pitch_)));
        const float cp = std::cos(pitch_);
        const float sp = std::sin(pitch_);
        const float cy = std::cos(yaw_);
        const float sy = std::sin(yaw_);
        eye_ = center + distance_ * QVector3D(cp * cy, cp * sy, sp);
        // Up vector of the camera: perpendicular to the view direction at every pitch. It equals z at
        // horizontal and points away from the eye when looking straight down, so 90 degrees is safe.
        worldUp = QVector3D(-sp * cy, -sp * sy, cp);
    }

    forward_ = (center - eye_).normalized();
    right_ = QVector3D::crossProduct(forward_, worldUp).normalized();
    up_ = QVector3D::crossProduct(right_, forward_).normalized();

    view_.setToIdentity();
    view_.lookAt(eye_, center, worldUp);

    proj_.setToIdentity();
    if (projection_ == Projection::Perspective) {
        proj_.perspective(40.0f, aspect, 1.0f, 200.0f);
    } else {
        // Orthographic half-height: the whole stack of eight levels fits; a single board is framed closer.
        const float half = distance_ * (level ? 0.3f : 0.55f);
        proj_.ortho(-half * aspect, half * aspect, -half, half, 0.5f, 200.0f);
    }
}

std::vector<int> ChessView::visibleLevelsBackToFront() const {
    std::vector<int> levels;
    for (int z = 0; z < size_; ++z) {
        if (levelVisible(z)) levels.push_back(z);
    }
    // Boards are drawn from the farthest to the nearest, so the nearer ones cover the farther ones.
    const float half = static_cast<float>(size_) / 2.0f;
    auto depth = [this, half](int z) {
        const QVector3D center(half, half, cellZ(z));
        return QVector3D::dotProduct(center - eye_, forward_);
    };
    std::stable_sort(levels.begin(), levels.end(), [&](int a, int b) { return depth(a) > depth(b); });
    return levels;
}

// One flat checkered board for level z: 64 squares, grid lines and a frame.
void ChessView::buildBoardGeometry(std::vector<ChessColorVertex>& out, int z) const {
    // Solid boards (B) and the top view paint every square; wire boards (A) paint only the highlighted squares.
    const bool solid = boardStyle_ == BoardStyle::Solid || projection_ == Projection::Level;
    const float bottom = cellZ(z);
    const float bs = static_cast<float>(size_);  // board edge in cell units

    const Rgba light{0.93f, 0.87f, 0.73f, 1.0f};
    const Rgba dark{0.40f, 0.34f, 0.55f, 1.0f};
    const Rgba selected{1.00f, 0.85f, 0.20f, 0.95f};
    const Rgba capture{1.00f, 0.25f, 0.20f, 0.92f};
    const Rgba quiet{0.20f, 0.90f, 0.40f, 0.90f};
    const Rgba last{0.35f, 0.60f, 1.00f, 0.90f};
    // Grid: dark on the checkered boards, light on the wire boards (which are drawn over the dark background).
    const Rgba grid = solid ? Rgba{0.12f, 0.11f, 0.16f, 0.85f} : Rgba{0.62f, 0.64f, 0.74f, 0.90f};
    const Rgba frame{0.95f, 0.95f, 0.98f, 0.95f};

    for (int y = 0; y < size_; ++y) {
        for (int x = 0; x < size_; ++x) {
            const int idx = state_.board.indexOf({x, y, z});
            Rgba fill = chess3d::isLightCell({x, y, z}) ? light : dark;

            const chess3d::Move* target = nullptr;
            for (const auto& m : state_.targets) {
                if (m.to == idx) {
                    target = &m;
                    break;
                }
            }

            const bool highlighted = idx == state_.selected || target != nullptr ||
                                     idx == state_.lastFrom || idx == state_.lastTo;
            if (idx == state_.selected) {
                fill = selected;
            } else if (target) {
                fill = target->capture ? capture : quiet;
            } else if (idx == state_.lastFrom || idx == state_.lastTo) {
                fill = last;
            }
            if (solid || highlighted) pushRect(out, x, y, x + 1.0f, y + 1.0f, bottom, fill);
            if (state_.board.at(idx)) {
                pushContactShadow(out, x + 0.5f, y + 0.5f, bottom);
            }
        }
    }

    // Grid lines are opaque and drawn over the squares, so every cell edge reads clearly.
    for (int i = 1; i < size_; ++i) {
        const float f = static_cast<float>(i);
        pushRect(out, f - kGridHalf, 0.0f, f + kGridHalf, bs, bottom, grid);
        pushRect(out, 0.0f, f - kGridHalf, bs, f + kGridHalf, bottom, grid);
    }
    const float b = kBorderHalf;
    pushRect(out, -b, -b, bs + b, b, bottom, frame);
    pushRect(out, -b, bs - b, bs + b, bs + b, bottom, frame);
    pushRect(out, -b, -b, b, bs + b, bottom, frame);
    pushRect(out, bs - b, -b, bs + b, bs + b, bottom, frame);

    // Thickness: the four side walls hang below the top face, so each board is a slab.
    const float low = bottom - kBoardThickness;
    const Rgba wall = solid ? Rgba{0.36f, 0.28f, 0.20f, 1.0f} : Rgba{0.62f, 0.64f, 0.74f, 0.35f};
    pushQuad(out, {Vec3{0.0f, 0.0f, bottom}, Vec3{bs, 0.0f, bottom}, Vec3{bs, 0.0f, low}, Vec3{0.0f, 0.0f, low}}, wall);
    pushQuad(out, {Vec3{0.0f, bs, bottom}, Vec3{bs, bs, bottom}, Vec3{bs, bs, low}, Vec3{0.0f, bs, low}}, wall);
    pushQuad(out, {Vec3{0.0f, 0.0f, bottom}, Vec3{0.0f, bs, bottom}, Vec3{0.0f, bs, low}, Vec3{0.0f, 0.0f, low}}, wall);
    pushQuad(out, {Vec3{bs, 0.0f, bottom}, Vec3{bs, bs, bottom}, Vec3{bs, bs, low}, Vec3{bs, 0.0f, low}}, wall);
}

// Edge labels of one board: file letters a..h along the front edge (y = 0), rank digits 1..8 along the
// left edge (x = 0). Each label is a billboard standing on the board edge and turned to the camera,
// like the pieces, so it stays readable from any angle.
void ChessView::buildLabelGeometry(std::vector<ChessTexVertex>& out, int z) const {
    const float base = cellZ(z) + kLabelLift;
    const float s = kLabelSize / 2.0f;
    auto label = [&](float cx, float cy, int glyph) {
        const float u0 = static_cast<float>(glyph) / 16.0f;
        const float u1 = static_cast<float>(glyph + 1) / 16.0f;
        const QVector3D c(cx, cy, base + s);  // centre: the bottom edge of the label rests on the board
        auto corner = [&](float sx, float sy) { return c + right_ * (sx * s) + up_ * (sy * s); };
        const QVector3D p00 = corner(-1, -1);
        const QVector3D p10 = corner(1, -1);
        const QVector3D p11 = corner(1, 1);
        const QVector3D p01 = corner(-1, 1);
        const ChessTexVertex v[4] = {
            {p00.x(), p00.y(), p00.z(), u0, 0.0f},
            {p10.x(), p10.y(), p10.z(), u1, 0.0f},
            {p11.x(), p11.y(), p11.z(), u1, 1.0f},
            {p01.x(), p01.y(), p01.z(), u0, 1.0f},
        };
        out.insert(out.end(), {v[0], v[1], v[2], v[0], v[2], v[3]});
    };
    for (int x = 0; x < size_; ++x) label(x + 0.5f, -kLabelOffset, x);
    for (int y = 0; y < size_; ++y) label(-kLabelOffset, y + 0.5f, 8 + y);
}

// Thin vertical posts at the corners of the stack, so the levels read as one cube.
void ChessView::buildPostGeometry(std::vector<ChessColorVertex>& out) const {
    if (projection_ == Projection::Level) return;
    const std::vector<int> levels = visibleLevelsBackToFront();
    if (levels.size() < 2) return;
    const float lo = cellZ(*std::min_element(levels.begin(), levels.end())) - kBoardThickness;
    const float hi = cellZ(*std::max_element(levels.begin(), levels.end())) + 1.0f;
    const Rgba post{0.85f, 0.85f, 0.90f, 0.35f};
    const float bs = static_cast<float>(size_);
    const float corners[4][2] = {{0.0f, 0.0f}, {bs, 0.0f}, {bs, bs}, {0.0f, bs}};
    for (const auto& c : corners) {
        pushVertex(out, {c[0], c[1], lo}, post);
        pushVertex(out, {c[0], c[1], hi}, post);
    }
}

void ChessView::buildPieceGeometry(std::vector<ChessTexVertex>& out, int z) const {
    const float s = kPieceRadius;
    for (int y = 0; y < size_; ++y) {
        for (int x = 0; x < size_; ++x) {
            const auto& piece = state_.board.at(state_.board.indexOf({x, y, z}));
            if (!piece) continue;

            const int col = static_cast<int>(piece->type);  // King..Pawn matches K Q R B N P
            const int row = piece->color == chess3d::Color::White ? 0 : 1;
            const float u0 = static_cast<float>(col) / kAtlasColumns;
            const float u1 = static_cast<float>(col + 1) / kAtlasColumns;
            const float vTop = 1.0f - 0.5f * row;
            const float vBottom = vTop - 0.5f;

            const QVector3D c(x + 0.5f, y + 0.5f, cellZ(z) + kPieceLift);
            auto corner = [&](float sx, float sy) {
                return c + right_ * (sx * s) + up_ * (sy * s);
            };
            const QVector3D p00 = corner(-1, -1);
            const QVector3D p10 = corner(1, -1);
            const QVector3D p11 = corner(1, 1);
            const QVector3D p01 = corner(-1, 1);

            const ChessTexVertex v[4] = {
                {p00.x(), p00.y(), p00.z(), u0, vBottom},
                {p10.x(), p10.y(), p10.z(), u1, vBottom},
                {p11.x(), p11.y(), p11.z(), u1, vTop},
                {p01.x(), p01.y(), p01.z(), u0, vTop},
            };
            out.insert(out.end(), {v[0], v[1], v[2], v[0], v[2], v[3]});
        }
    }
}

void ChessView::paintGL() {
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    updateCamera();
    const QMatrix4x4 vp = proj_ * view_;

    // Levels go from the farthest to the nearest: each board is blended over what is already drawn,
    // and the pieces of a level are drawn right after its board.
    const std::vector<int> levels = visibleLevelsBackToFront();
    std::vector<ChessColorVertex> boardVerts;
    std::vector<ChessTexVertex> labelVerts;
    std::vector<ChessTexVertex> pieceVerts;
    std::vector<ChessColorVertex> postVerts;
    buildPostGeometry(postVerts);

    colorProgram_->bind();
    colorProgram_->setUniformValue("uVP", vp);
    glBindVertexArray(colorVao_);
    glBindBuffer(GL_ARRAY_BUFFER, colorVbo_);
    texProgram_->bind();
    texProgram_->setUniformValue("uVP", vp);
    texProgram_->setUniformValue("uAtlas", GLint(0));
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, atlasTex_);

    for (int z : levels) {
        // 1) Translucent board: depth test on, depth writes off.
        boardVerts.clear();
        buildBoardGeometry(boardVerts, z);
        colorProgram_->bind();
        glBindVertexArray(colorVao_);
        glBindBuffer(GL_ARRAY_BUFFER, colorVbo_);
        glDepthMask(GL_FALSE);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(boardVerts.size() * sizeof(ChessColorVertex)),
                     boardVerts.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(boardVerts.size()));
        glDepthMask(GL_TRUE);

        // 2) Edge labels of this board, alpha-tested, drawn with the label atlas.
        labelVerts.clear();
        buildLabelGeometry(labelVerts, z);
        texProgram_->bind();
        glBindVertexArray(texVao_);
        glBindBuffer(GL_ARRAY_BUFFER, texVbo_);
        glBindTexture(GL_TEXTURE_2D, labelTex_);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(labelVerts.size() * sizeof(ChessTexVertex)),
                     labelVerts.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(labelVerts.size()));
        glBindTexture(GL_TEXTURE_2D, atlasTex_);

        // 3) Piece discs of this level as camera-facing billboards, alpha-tested, with depth writes.
        pieceVerts.clear();
        buildPieceGeometry(pieceVerts, z);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(pieceVerts.size() * sizeof(ChessTexVertex)),
                     pieceVerts.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(pieceVerts.size()));
    }

    // 4) Corner posts of the stack.
    colorProgram_->bind();
    glBindVertexArray(colorVao_);
    glBindBuffer(GL_ARRAY_BUFFER, colorVbo_);
    glDepthMask(GL_FALSE);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(postVerts.size() * sizeof(ChessColorVertex)),
                 postVerts.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(postVerts.size()));
    glDepthMask(GL_TRUE);

    glBindVertexArray(0);
    colorProgram_->release();
    texProgram_->release();
}

int ChessView::pickCell(const QPointF& pos) {
    updateCamera();
    const QMatrix4x4 inv = (proj_ * view_).inverted();
    const float nx = static_cast<float>(2.0 * pos.x() / width() - 1.0);
    const float ny = static_cast<float>(1.0 - 2.0 * pos.y() / height());
    // The ray runs from the near-plane point to the far-plane point; this works for both projections.
    const QVector3D nearQ = (inv * QVector4D(nx, ny, -1.0f, 1.0f)).toVector3DAffine();
    const QVector3D farQ = (inv * QVector4D(nx, ny, 1.0f, 1.0f)).toVector3DAffine();
    const QVector3D dirQ = (farQ - nearQ).normalized();

    const Vec3 origin{nearQ.x(), nearQ.y(), nearQ.z()};
    const Vec3 dir{dirQ.x(), dirQ.y(), dirQ.z()};

    const float bs = static_cast<float>(size_);
    // 1) Pieces: the nearest piece sphere the ray enters, on the visible levels.
    float bestPiece = std::numeric_limits<float>::infinity();
    int pieceHit = -1;
    for (int z = 0; z < size_; ++z) {
        if (!levelVisible(z)) continue;
        for (int y = 0; y < size_; ++y) {
            for (int x = 0; x < size_; ++x) {
                const int idx = state_.board.indexOf({x, y, z});
                if (!state_.board.at(idx)) continue;
                const Vec3 center{x + 0.5f, y + 0.5f, cellZ(z) + kPieceLift};
                const Vec3 oc{origin[0] - center[0], origin[1] - center[1], origin[2] - center[2]};
                const float b = oc[0] * dir[0] + oc[1] * dir[1] + oc[2] * dir[2];
                const float c = oc[0] * oc[0] + oc[1] * oc[1] + oc[2] * oc[2] - kPickRadius * kPickRadius;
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
    for (int z = 0; z < size_; ++z) {
        if (!levelVisible(z)) continue;
        int cell[2] = {-1, -1};
        const float t = rayBoardHit(origin, dir, cellZ(z), bs, cell);
        if (t < bestSquare) {
            bestSquare = t;
            squareHit = state_.board.indexOf({cell[0], cell[1], z});
        }
    }

    // 3) Whichever the ray meets first: a piece in front of the square, or the square itself.
    if (pieceHit >= 0 && bestPiece <= bestSquare) return pieceHit;
    return squareHit;
}

void ChessView::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    pressed_ = true;
    dragged_ = false;
    pressPos_ = event->position();
    lastPos_ = event->position();
}

void ChessView::mouseMoveEvent(QMouseEvent* event) {
    if (!pressed_) return;
    const QPointF delta = event->position() - lastPos_;
    lastPos_ = event->position();
    if ((event->position() - pressPos_).manhattanLength() > 4) dragged_ = true;
    if (!dragged_) return;
    if (projection_ == Projection::Level) return;  // the top view stays flat

    yaw_ -= static_cast<float>(delta.x()) * 0.008f;
    pitch_ += static_cast<float>(delta.y()) * 0.008f;
    clampPitch();
    update();
}

void ChessView::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || !pressed_) return;
    pressed_ = false;
    if (dragged_) return;
    const int idx = pickCell(event->position());
    if (idx >= 0) emit cellClicked(idx);
}

void ChessView::wheelEvent(QWheelEvent* event) {
    distance_ = std::clamp(distance_ * std::pow(0.999f, static_cast<float>(event->angleDelta().y())), 12.0f, 45.0f);
    clampPitch();  // pitch stays in range when the distance changes
    update();
}

void ChessView::keyPressEvent(QKeyEvent* event) {
    if (projection_ == Projection::Level) {
        switch (event->key()) {
            case Qt::Key_PageUp:
            case Qt::Key_Up:
                stepFocusLevel(+1);
                return;
            case Qt::Key_PageDown:
            case Qt::Key_Down:
                stepFocusLevel(-1);
                return;
            default:
                break;
        }
    }
    QOpenGLWidget::keyPressEvent(event);
}
