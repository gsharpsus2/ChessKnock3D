#include "main_window.hpp"

#include "chess_view.hpp"
#include "move_planes.hpp"

#include <QAction>
#include <QComboBox>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QListWidget>
#include <QFrame>
#include <QPushButton>
#include <QRandomGenerator>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QVBoxLayout>

using chess3d::Board;
using chess3d::Color;
using chess3d::GameState;
using chess3d::Move;

namespace {

// Russian names and move texts, as the rules library had them before the text moved to the UI (move_text.*).
std::string pieceNameRu(chess3d::PieceType type) {
    switch (type) {
        case chess3d::PieceType::King: return "Король";
        case chess3d::PieceType::Queen: return "Ферзь";
        case chess3d::PieceType::Rook: return "Ладья";
        case chess3d::PieceType::Bishop: return "Офицер";
        case chess3d::PieceType::Knight: return "Конь";
        case chess3d::PieceType::Pawn: return "Пешка";
    }
    return "?";
}

std::string moveText(const Board& before, const Move& m) {
    const auto& p = before.at(m.from);
    std::string text = p ? pieceNameRu(p->type) : std::string("?");
    text += " " + chess3d::coordName(before, m.from) + " → " + chess3d::coordName(before, m.to);
    if (m.castle) text += " (рокировка)";
    else if (m.enPassant) text += " (взятие на проходе)";
    else if (m.capture) text += " (взятие)";
    if (m.promotion) text += " (превращение в ферзя)";
    return text;
}

constexpr int kPanelWidth = 580;  // the move planes need 4 x 128 px plus gaps

// Z axis shown as -4..+3; the view itself counts levels as indices 0..7.
QString levelName(int level) {
    return level > 0 ? QStringLiteral("+%1").arg(level) : QString::number(level);
}

}  // namespace

MainWindow::MainWindow() {
    view_ = new ChessView(this);

    auto* panel = new QWidget(this);
    panel->setFixedWidth(kPanelWidth);
    auto* layout = new QVBoxLayout(panel);

    status_ = new QLabel(panel);
    status_->setWordWrap(true);
    QFont statusFont = status_->font();
    statusFont.setPointSize(statusFont.pointSize() + 3);
    statusFont.setBold(true);
    status_->setFont(statusFont);
    layout->addWidget(status_);

    auto* buttons = new QHBoxLayout();
    auto* newButton = new QPushButton(QStringLiteral("Новая партия"), panel);
    auto* undoButton = new QPushButton(QStringLiteral("Отменить ход"), panel);
    undoButton_ = undoButton;
    buttons->addWidget(newButton);
    buttons->addWidget(undoButton);
    layout->addLayout(buttons);

    variantBox_ = new QComboBox(panel);
    variantBox_->addItems({QStringLiteral("Вариант: 8×8×8 (классика)"),
                           QStringLiteral("Вариант: 7×7×7 (кольца вокруг короля)"),
                           QStringLiteral("Вариант: 7×7×7 (классика без ферзей)")});
    layout->addWidget(variantBox_);

    projectionBox_ = new QComboBox(panel);
    projectionBox_->addItems({QStringLiteral("Перспектива"), QStringLiteral("Изометрия"),
                              QStringLiteral("Вид сверху")});
    layout->addWidget(projectionBox_);

    boardStyleBox_ = new QComboBox(panel);
    boardStyleBox_->addItems({QStringLiteral("Доски: сетка (A)"), QStringLiteral("Доски: сплошные (B)")});
    boardStyleBox_->setCurrentIndex(1);  // default: opaque boards (B), same as ChessView's default
    layout->addWidget(boardStyleBox_);

    opponentBox_ = new QComboBox(panel);
    opponentBox_->addItems({QStringLiteral("Компьютер: выключен"),
                            QStringLiteral("Компьютер играет чёрными"),
                            QStringLiteral("Компьютер играет белыми")});
    layout->addWidget(opponentBox_);

    explodeLabel_ = new QLabel(panel);
    layout->addWidget(explodeLabel_);
    explodeSlider_ = new QSlider(Qt::Horizontal, panel);
    explodeSlider_->setRange(0, 40);
    layout->addWidget(explodeSlider_);

    focusLabel_ = new QLabel(panel);
    focusLabel_->setVisible(false);
    layout->addWidget(focusLabel_);
    focusSlider_ = new QSlider(Qt::Horizontal, panel);
    focusSlider_->setVisible(false);  // only in the top-view mode; its range follows the board size in newGame()
    layout->addWidget(focusSlider_);

    planes_ = new MovePlanesView(panel);
    layout->addWidget(planes_);

    moveList_ = new QListWidget(panel);
    layout->addWidget(moveList_, 1);

    auto* hint = new QLabel(
        QStringLiteral("Перспектива: перетаскивание — вращение, колесо — масштаб.\n"
                       "Изометрия: перетаскивание — поворот, колесо — масштаб.\n"
                       "Вид сверху: PageUp / PageDown или ползунок — смена уровня.\n"
                       "Камера не опускается ниже верхней доски.\n"
                       "Клик по фигуре — выбрать, клик по подсвеченной клетке — ход.\n"
                       "Клетка: буква = x, цифра = y, «/уровень» = z (0 — плоскость короля)."),
        panel);
    hint->setWordWrap(true);
    layout->addWidget(hint);

    auto* central = new QWidget(this);
    auto* row = new QHBoxLayout(central);
    row->setContentsMargins(0, 0, 0, 0);
    // The side panel scrolls on low windows; the 3D view takes the rest of the width.
    auto* sideScroll = new QScrollArea(central);
    sideScroll->setWidget(panel);
    sideScroll->setWidgetResizable(true);
    sideScroll->setFrameShape(QFrame::NoFrame);
    sideScroll->setFixedWidth(kPanelWidth + sideScroll->verticalScrollBar()->sizeHint().width() + 4);
    row->addWidget(view_, 1);
    row->addWidget(sideScroll);
    setCentralWidget(central);

    // Ctrl+Z is the standard Undo shortcut.
    auto* undoAction = new QAction(this);
    undoAction->setShortcut(QKeySequence::Undo);
    connect(undoAction, &QAction::triggered, this, &MainWindow::undo);
    addAction(undoAction);

    connect(view_, &ChessView::cellClicked, this, &MainWindow::onCellClicked);
    connect(planes_, &MovePlanesView::cellClicked, this, &MainWindow::onCellClicked);
    connect(newButton, &QPushButton::clicked, this, &MainWindow::newGame);
    connect(undoButton, &QPushButton::clicked, this, &MainWindow::undo);
    connect(boardStyleBox_, &QComboBox::currentIndexChanged, this, [this](int index) {
        view_->setBoardStyle(static_cast<ChessView::BoardStyle>(index));
    });
    connect(variantBox_, &QComboBox::currentIndexChanged, this, [this](int index) {
        static constexpr chess3d::Variant kVariants[] = {chess3d::Variant::Classic, chess3d::Variant::Seven,
                                                         chess3d::Variant::SevenClassic};
        variant_ = kVariants[index];
        newGame();
    });
    connect(opponentBox_, &QComboBox::currentIndexChanged, this, [this] { refresh(); });

    connect(projectionBox_, &QComboBox::currentIndexChanged, this, [this](int index) {
        const auto mode = static_cast<ChessView::Projection>(index);
        view_->setProjection(mode);
        // A solid isometric cube stacks the piece columns on top of each other;
        // open the level gap by default, but keep any value the user has already chosen.
        if (mode == ChessView::Projection::Isometric && explodeSlider_->value() == 0) {
            explodeSlider_->setValue(10);  // 1.0 cell unit
        }
        const bool topView = mode == ChessView::Projection::Level;
        focusLabel_->setVisible(topView);
        focusSlider_->setVisible(topView);
        refresh();
    });
    connect(explodeSlider_, &QSlider::valueChanged, this, [this](int value) {
        view_->setExplode(value / 10.0f);
        explodeLabel_->setText(QStringLiteral("Разнесение уровней: %1").arg(value / 10.0, 0, 'f', 1));
    });
    connect(focusSlider_, &QSlider::valueChanged, this, [this](int value) {
        view_->setFocusLevel(value + board_.center());
        focusLabel_->setText(QStringLiteral("Уровень: %1").arg(levelName(value)));
    });
    // PageUp / PageDown in the view move the slider too.
    connect(view_, &ChessView::focusLevelChanged, this, [this](int index) {
        focusSlider_->setValue(index - board_.center());
    });

    explodeLabel_->setText(QStringLiteral("Разнесение уровней: 0.0"));
    focusLabel_->setText(QStringLiteral("Уровень: 0"));

    newGame();
    // Isometric is the default view; selecting it also opens the level gap (explode 1.8).
    projectionBox_->setCurrentIndex(static_cast<int>(ChessView::Projection::Isometric));
}

void MainWindow::newGame() {
    board_ = Board::initialPosition(variant_);
    history_.clear();
    clearSelection();
    state_ = board_.state();

    // The window title, the level slider and the view follow the board size.
    const int n = board_.size();
    const int c = board_.center();
    setWindowTitle(variant_ == chess3d::Variant::Classic
                       ? QStringLiteral("3D шахматы 8×8×8")
                       : variant_ == chess3d::Variant::Seven
                             ? QStringLiteral("3D шахматы 7×7×7 (кольца вокруг короля)")
                             : QStringLiteral("3D шахматы 7×7×7 (классика без ферзей)"));
    focusSlider_->setRange(-c, n - 1 - c);
    focusSlider_->setValue(0);  // level 0, the king's level
    view_->setFocusLevel(c);
    refresh();
}

void MainWindow::undo() {
    if (history_.empty()) return;
    // If the computer is to move again after the undo, take back its reply too.
    do {
        board_ = history_.back().before;
        history_.pop_back();
        state_ = board_.state();
    } while (!history_.empty() && computerTurn());
    clearSelection();
    refresh();
}

bool MainWindow::computerTurn() const {
    if (state_ == GameState::Checkmate || state_ == GameState::Stalemate) return false;
    const int mode = opponentBox_->currentIndex();
    if (mode == 0) return false;
    const Color computer = mode == 1 ? Color::Black : Color::White;
    return board_.sideToMove() == computer;
}

void MainWindow::computerPlay() {
    if (!computerTurn()) return;
    const auto moves = board_.legalMoves(board_.sideToMove());
    if (moves.empty()) return;
    // Placeholder engine: any legal move. A real search will replace this choice.
    const int pick = QRandomGenerator::global()->bounded(static_cast<int>(moves.size()));
    playMove(moves[static_cast<std::size_t>(pick)]);
}

void MainWindow::onCellClicked(int index) {
    if (state_ == GameState::Checkmate || state_ == GameState::Stalemate) return;
    if (computerTurn()) return;  // the human must wait for the computer's move

    if (selected_ >= 0) {
        for (const Move& m : targets_) {
            if (m.to == index) {
                playMove(m);
                return;
            }
        }
    }

    const auto& piece = board_.at(index);
    if (index == selected_) {
        clearSelection();
    } else if (piece && piece->color == board_.sideToMove()) {
        selectCell(index);
    } else {
        clearSelection();
    }
    refresh();
}

void MainWindow::selectCell(int index) {
    selected_ = index;
    targets_ = board_.legalMovesFrom(index);
}

void MainWindow::clearSelection() {
    selected_ = -1;
    targets_.clear();
}

void MainWindow::playMove(const Move& m) {
    history_.push_back(Record{board_, m, moveText(board_, m)});
    board_.applyMove(m);
    clearSelection();
    state_ = board_.state();
    refresh();
}

void MainWindow::refresh() {
    ChessView::ViewState s;
    s.board = board_;
    s.selected = selected_;
    s.targets = targets_;
    if (!history_.empty()) {
        s.lastFrom = history_.back().move.from;
        s.lastTo = history_.back().move.to;
    }
    view_->setViewState(std::move(s));

    const QString side = board_.sideToMove() == Color::White ? QStringLiteral("белые")
                                                              : QStringLiteral("чёрные");
    const QString winner = board_.sideToMove() == Color::White ? QStringLiteral("чёрные")
                                                                : QStringLiteral("белые");
    switch (state_) {
        case GameState::Playing:
            status_->setText(QStringLiteral("Ход: ") + side);
            break;
        case GameState::Check:
            status_->setText(QStringLiteral("Ход: %1 — ШАХ!").arg(side));
            break;
        case GameState::Checkmate:
            status_->setText(QStringLiteral("Мат! Победили %1").arg(winner));
            break;
        case GameState::Stalemate:
            status_->setText(QStringLiteral("Пат — ничья"));
            break;
    }

    moveList_->clear();
    for (std::size_t i = 0; i < history_.size(); ++i) {
        const QString who = (i % 2 == 0) ? QStringLiteral("белые") : QStringLiteral("чёрные");
        moveList_->addItem(QStringLiteral("%1. %2: %3")
                               .arg(static_cast<int>(i) + 1)
                               .arg(who)
                               .arg(QString::fromUtf8(history_[i].text.c_str())));
    }
    moveList_->scrollToBottom();

    undoButton_->setEnabled(!history_.empty());

    QString planesTitle;
    if (selected_ >= 0) {
        if (const auto& piece = board_.at(selected_)) {
            planesTitle = QString::fromUtf8(pieceNameRu(piece->type).c_str()) + QStringLiteral(" ") +
                          QString::fromUtf8(chess3d::coordName(board_, selected_).c_str());
        }
    }
    planes_->setPosition(board_, selected_, planesTitle, targets_);

    // The computer replies at once. Its move calls refresh() again, which then finds the human's turn and stops.
    // A timer would delay the reply, but in the browser build timer-driven updates do not repaint the side panel.
    if (computerTurn()) computerPlay();
}
