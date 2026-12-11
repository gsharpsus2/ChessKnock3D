#include "main_window.hpp"

#include "move_text.hpp"
#include "piece_art.hpp"

#include <QAction>
#include <QActionGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCursor>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeySequence>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QRandomGenerator>
#include <QScreen>
#include <QSignalBlocker>
#include <QSlider>
#include <QSplitter>
#include <QStringList>
#include <QTextStream>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidgetAction>

#include <algorithm>
#include <memory>

using chess3d::Board;
using chess3d::Color;
using chess3d::GameState;
using chess3d::Move;
using chess3d::Variant;

namespace {

using Family = ChessView::Family;
using Projection = ChessView::Projection;
using BoardStyle = ChessView::BoardStyle;

// The axes are named differently in the UI than in the code: the level axis (code z) is shown as x,
// and the file axis (code x) as z. Only the names change; the planes themselves are the same.
// The views run in the order of these UI names: x = const (levels) first.
constexpr Family kSlotFamily[ChessView::kFamilyCount] = {Family::Z,      Family::Y,      Family::X,
                                                         Family::XPlusY, Family::XPlusZ, Family::YPlusZ};

constexpr Projection kProjections[ChessView::kProjectionCount] = {Projection::Perspective, Projection::Isometric,
                                                                  Projection::Level};
constexpr BoardStyle kBoardStyles[ChessView::kBoardStyleCount] = {BoardStyle::Wire, BoardStyle::Solid};
constexpr float kDefaultIsometricExplode = 1.0f;  // cell units
constexpr int kExplodeSliderScale = 10;           // slider steps per cell unit
constexpr int kExplodeSliderMax = 40;

// "−4", "+3", "0": a signed number with a true minus sign.
QString signedText(int value) {
    if (value == 0) return QStringLiteral("0");
    return (value > 0 ? QStringLiteral("+") : QStringLiteral("−")) + QString::number(value > 0 ? value : -value);
}

// The caption above a view: the family as its planes are named in the UI.
QString familyCaption(Family family) {
    using ui::Id;
    switch (family) {
        case Family::X: return ui::text(Id::CapZConst);
        case Family::Y: return ui::text(Id::CapYConst);
        case Family::Z: return ui::text(Id::CapXLevels);
        case Family::XPlusY: return ui::text(Id::CapZPlusYS);
        case Family::XPlusZ: return ui::text(Id::CapZPlusXS);
        case Family::YPlusZ: return ui::text(Id::CapYPlusXS);
    }
    return {};
}

// The section a view shows, for board k of a cube of size n: the level number, the file, the rank or the constant.
QString sectionText(Family family, int k, int n) {
    using ui::Id;
    switch (family) {
        case Family::X: return ui::text(Id::SecZ).arg(QChar(static_cast<char16_t>(u'a' + k)));
        case Family::Y: return ui::text(Id::SecY).arg(k + 1);
        case Family::Z: return ui::text(Id::SecLevel).arg(signedText(k - n / 2));
        case Family::XPlusY: return ui::text(Id::SecZPlusY).arg(k);
        case Family::XPlusZ: return ui::text(Id::SecZPlusX).arg(k);
        case Family::YPlusZ: return ui::text(Id::SecYPlusX).arg(k);
    }
    return {};
}

QString variantTitle(Variant variant) {
    using ui::Id;
    switch (variant) {
        case Variant::Classic: return ui::text(Id::VariantClassic);
        case Variant::Seven: return ui::text(Id::VariantSeven);
        case Variant::SevenClassic: return ui::text(Id::VariantSevenClassic);
    }
    return {};
}

// The sizes of the visible children of a splitter, keyed by the child, as the user has left them.
using SplitterShares = QHash<const QWidget*, int>;

SplitterShares sharesOf(const QSplitter* splitter) {
    SplitterShares shares;
    const QList<int> sizes = splitter->sizes();
    for (int i = 0; i < splitter->count(); ++i) {
        if (!splitter->widget(i)->isHidden()) shares.insert(splitter->widget(i), sizes.at(i));
    }
    return shares;
}

// Sets the sizes of the visible children after the views have moved. A child that was already there keeps its share
// of the length, as the user dragged it, and the others give up or take the difference; a child that has just
// appeared gets an equal share. Returns false while the splitter has no length yet.
bool restoreShares(QSplitter* splitter, const SplitterShares& before) {
    const bool vertical = splitter->orientation() == Qt::Vertical;
    QList<const QWidget*> shown;
    for (int i = 0; i < splitter->count(); ++i) {
        if (!splitter->widget(i)->isHidden()) shown.push_back(splitter->widget(i));
    }
    if (shown.isEmpty()) return true;
    const int length = vertical ? splitter->height() : splitter->width();
    if (length <= 0) return false;
    const int room = length - (static_cast<int>(shown.size()) - 1) * splitter->handleWidth();
    const int equal = room / static_cast<int>(shown.size());

    int kept = 0;  // the length the children that were there before had
    int newcomers = static_cast<int>(shown.size());
    for (const QWidget* w : shown) {
        if (before.contains(w)) {
            kept += before.value(w);
            --newcomers;
        }
    }
    const bool keepShares = kept > 0;
    const double scale = keepShares ? static_cast<double>(room - newcomers * equal) / kept : 0.0;

    QList<int> sizes;
    for (int i = 0; i < splitter->count(); ++i) {
        const QWidget* w = splitter->widget(i);
        if (w->isHidden()) {
            sizes << 0;
        } else if (keepShares && before.contains(w)) {
            sizes << static_cast<int>(before.value(w) * scale);
        } else {
            sizes << equal;
        }
    }
    splitter->setSizes(sizes);
    return true;
}

QString sideName(Color c) { return ui::text(c == Color::White ? ui::Id::SideWhite : ui::Id::SideBlack); }

// "03:12.4": minutes, seconds and tenths of a second.
QString clockText(std::int64_t ms) {
    const std::int64_t tenths = ms / 100;
    return QStringLiteral("%1:%2.%3")
        .arg(tenths / 600, 2, 10, QLatin1Char('0'))
        .arg((tenths / 10) % 60, 2, 10, QLatin1Char('0'))
        .arg(tenths % 10);
}

// The pieces of the promotion row: a 56 px icon, and the gap between the row and the clicked cell.
constexpr int kPromotionIconSize = 56;
constexpr int kPromotionGap = 16;

// A piece drawn as an icon, with the same artwork as the board.
QIcon pieceIcon(chess3d::PieceType type, Color color) {
    QPixmap pixmap(kPromotionIconSize, kPromotionIconSize);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    drawPieceArt(painter, QRectF(0, 0, kPromotionIconSize, kPromotionIconSize), type, color);
    return QIcon(pixmap);
}

// One line of the move list and of the saved game: "1. белые: Пешка e2/0 → e4/0  (3.2 с)".
QString moveLine(std::size_t i, const QString& text, std::int64_t ms) {
    return ui::text(ui::Id::MoveLine)
        .arg(static_cast<qulonglong>(i) + 1)
        .arg(sideName(i % 2 == 0 ? Color::White : Color::Black), text,
             QString::number(static_cast<double>(ms) / 1000.0, 'f', 1));
}

}  // namespace

MainWindow::MainWindow() {
    // Menus and actions whose texts follow the language: each text is registered with bindText().
    auto menuOf = [this](auto* parent, ui::Id id) {
        QMenu* menu = parent->addMenu(QString());
        bindText([menu, id] { menu->setTitle(ui::text(id)); });
        return menu;
    };
    auto actionOf = [this](QMenu* menu, ui::Id id) {
        QAction* action = menu->addAction(QString());
        bindText([action, id] { action->setText(ui::text(id)); });
        return action;
    };

    // Left half: status, clocks, the main view, the move list and hints.
    auto* left = new QWidget(this);
    auto* leftLayout = new QVBoxLayout(left);

    status_ = new QLabel(left);
    status_->setWordWrap(true);
    QFont statusFont = status_->font();
    statusFont.setPointSize(statusFont.pointSize() + 3);
    statusFont.setBold(true);
    status_->setFont(statusFont);
    leftLayout->addWidget(status_);

    moveClockLabel_ = new QLabel(left);
    totalClockLabel_ = new QLabel(left);
    leftLayout->addWidget(moveClockLabel_);
    leftLayout->addWidget(totalClockLabel_);

    // The main view sits above the move list, with a splitter between them. arrangeViews() puts the view into the
    // main host's layout.
    parkingLot_ = new QWidget(this);
    parkingLot_->hide();
    leftSplitter_ = new QSplitter(Qt::Vertical, left);
    leftSplitter_->setChildrenCollapsible(false);
    auto* mainHost = new QWidget(left);
    mainLayout_ = new QVBoxLayout(mainHost);
    mainLayout_->setContentsMargins(0, 0, 0, 0);
    moveList_ = new QListWidget(left);
    leftSplitter_->addWidget(mainHost);
    leftSplitter_->addWidget(moveList_);
    leftSplitter_->setStretchFactor(0, 2);
    leftSplitter_->setStretchFactor(1, 1);
    leftLayout->addWidget(leftSplitter_, 1);

    auto* hint = new QLabel(left);
    hint->setWordWrap(true);
    bindText([hint] {
        hint->setText(QStringList{ui::text(ui::Id::HintMainView), ui::text(ui::Id::HintCamera),
                                  ui::text(ui::Id::HintTop), ui::text(ui::Id::HintPick), ui::text(ui::Id::HintBorders)}
                          .join(QLatin1Char('\n')));
    });
    leftLayout->addWidget(hint);

    // The frames in one row: the left panel, the column of plane views, then each diagonal view. Splitters between
    // the frames let the user change their widths. Each view has its caption above it.
    viewSplitter_ = new QSplitter(Qt::Horizontal);
    viewSplitter_->setChildrenCollapsible(false);
    viewSplitter_->addWidget(left);
    stackSplitter_ = new QSplitter(Qt::Vertical);
    stackSplitter_->setChildrenCollapsible(false);
    viewSplitter_->addWidget(stackSplitter_);
    for (int f = 0; f < kViewCount; ++f) {
        auto* cell = new QWidget(parkingLot_);
        auto* column = new QVBoxLayout(cell);
        column->setContentsMargins(0, 0, 0, 0);
        titles_[f] = new QLabel(cell);
        titles_[f]->setAlignment(Qt::AlignCenter);
        QFont titleFont = titles_[f]->font();
        titleFont.setBold(true);
        titles_[f]->setFont(titleFont);
        views_[f] = new ChessView(cell, kSlotFamily[f]);
        column->addWidget(titles_[f]);
        column->addWidget(views_[f], 1);
        cells_[f] = cell;
    }
    // The diagonal views start hidden; Вид → Вьюпорты shows them.
    for (int s = 0; s < kViewCount; ++s) shown_[static_cast<std::size_t>(s)] = !ChessView::isDiagonal(kSlotFamily[s]);
    arrangeViews();

    setCentralWidget(viewSplitter_);

    // Файл
    auto* fileMenu = menuOf(menuBar(), ui::Id::MenuFile);
    auto* saveAction = actionOf(fileMenu, ui::Id::ActSave);
    saveAction->setShortcut(QKeySequence::Save);
    connect(saveAction, &QAction::triggered, this, &MainWindow::saveGame);
    fileMenu->addSeparator();
    auto* closeAction = actionOf(fileMenu, ui::Id::ActCloseGame);
    closeAction->setShortcut(QKeySequence::Quit);
    connect(closeAction, &QAction::triggered, this, &QWidget::close);

    // Игра
    auto* gameMenu = menuOf(menuBar(), ui::Id::MenuGame);
    auto* newGameAction = actionOf(gameMenu, ui::Id::ActNewGame);
    newGameAction->setShortcut(QKeySequence::New);
    connect(newGameAction, &QAction::triggered, this, &MainWindow::showNewGameDialog);

    // Правка
    auto* editMenu = menuOf(menuBar(), ui::Id::MenuEdit);
    undoAction_ = actionOf(editMenu, ui::Id::ActUndo);
    undoAction_->setShortcut(QKeySequence::Undo);
    connect(undoAction_, &QAction::triggered, this, &MainWindow::undo);

    // Вид
    auto* viewMenu = menuOf(menuBar(), ui::Id::MenuView);

    // The main view: a radio choice among the views; the current one is checked.
    auto* mainMenu = menuOf(viewMenu, ui::Id::MenuMainView);
    auto* mainGroup = new QActionGroup(this);
    mainGroup->setExclusive(true);
    for (int s = 0; s < kViewCount; ++s) {
        QAction* a = mainMenu->addAction(QString());
        bindText([a, family = kSlotFamily[s]] { a->setText(familyCaption(family)); });
        a->setCheckable(true);
        mainGroup->addAction(a);
        mainActions_[s] = a;
        connect(a, &QAction::triggered, this, [this, s] { setMainSlot(s); });
    }
    mainActions_[0]->setChecked(true);

    // Checkboxes in widget actions: the menu stays open while they are clicked. The main view is listed,
    // checked and disabled, since it is always shown.
    auto* viewsMenu = menuOf(viewMenu, ui::Id::MenuViews);
    for (int s = 0; s < kViewCount; ++s) {
        auto* check = new QCheckBox(viewsMenu);
        bindText([check, family = kSlotFamily[s]] { check->setText(familyCaption(family)); });
        check->setChecked(shown_[static_cast<std::size_t>(s)]);
        auto* item = new QWidgetAction(viewsMenu);
        item->setDefaultWidget(check);
        viewsMenu->addAction(item);
        viewChecks_[s] = check;
        connect(check, &QCheckBox::toggled, this, [this, s](bool on) {
            shown_[s] = on;
            arrangeViews();
        });
    }
    viewChecks_[0]->setEnabled(false);

    // The level gap: a slider inside the menu.
    auto* explodeMenu = menuOf(viewMenu, ui::Id::MenuLevelGap);
    auto* explodeItem = new QWidgetAction(explodeMenu);
    auto* explodeBox = new QWidget(explodeMenu);
    auto* explodeLayout = new QVBoxLayout(explodeBox);
    explodeLabel_ = new QLabel(explodeBox);
    explodeSlider_ = new QSlider(Qt::Horizontal, explodeBox);
    explodeSlider_->setRange(0, kExplodeSliderMax);
    explodeSlider_->setMinimumWidth(220);
    explodeLayout->addWidget(explodeLabel_);
    explodeLayout->addWidget(explodeSlider_);
    explodeItem->setDefaultWidget(explodeBox);
    explodeMenu->addAction(explodeItem);

    auto* cameraMenu = menuOf(viewMenu, ui::Id::MenuCamera);
    auto* cameraGroup = new QActionGroup(this);
    cameraGroup->setExclusive(true);
    const ui::Id cameraNames[ChessView::kProjectionCount] = {ui::Id::CamPerspective, ui::Id::CamIsometric,
                                                             ui::Id::CamTop};
    for (int m = 0; m < ChessView::kProjectionCount; ++m) {
        QAction* a = cameraMenu->addAction(QString());
        bindText([a, id = cameraNames[m]] { a->setText(ui::text(id)); });
        a->setCheckable(true);
        cameraGroup->addAction(a);
        projectionActions_[m] = a;
        connect(a, &QAction::triggered, this, [this, m] { applyProjection(kProjections[m]); });
    }

    auto* boardsMenu = menuOf(viewMenu, ui::Id::MenuBoards);
    auto* styleGroup = new QActionGroup(this);
    styleGroup->setExclusive(true);
    const ui::Id styleNames[ChessView::kBoardStyleCount] = {ui::Id::BoardGrid, ui::Id::BoardSolid};
    for (int s = 0; s < ChessView::kBoardStyleCount; ++s) {
        QAction* a = boardsMenu->addAction(QString());
        bindText([a, id = styleNames[s]] { a->setText(ui::text(id)); });
        a->setCheckable(true);
        styleGroup->addAction(a);
        boardStyleActions_[s] = a;
        connect(a, &QAction::triggered, this, [this, s] { applyBoardStyle(kBoardStyles[s]); });
    }
    boardStyleActions_[static_cast<std::size_t>(BoardStyle::Solid)]->setChecked(true);  // opaque boards by default

    // The language: two radio choices in the View menu.
    auto* languageMenu = menuOf(viewMenu, ui::Id::MenuLanguage);
    auto* languageGroup = new QActionGroup(this);
    languageGroup->setExclusive(true);
    for (ui::Lang lang : {ui::Lang::Russian, ui::Lang::English}) {
        QAction* a =
            languageMenu->addAction(ui::text(lang == ui::Lang::Russian ? ui::Id::LangRussian : ui::Id::LangEnglish));
        a->setCheckable(true);
        a->setChecked(lang == ui::language());
        languageGroup->addAction(a);
        connect(a, &QAction::triggered, this, [this, lang] { changeLanguage(lang); });
    }

    for (int f = 0; f < kViewCount; ++f) {
        connect(views_[f], &ChessView::cellClicked, this, &MainWindow::onCellClicked);
        // PageUp / PageDown in a view change its section; the caption above it follows.
        connect(views_[f], &ChessView::focusBoardChanged, this, [this, f](int index) {
            focus_[f] = index;
            updateTitle(f);
        });
    }

    connect(explodeSlider_, &QSlider::valueChanged, this, [this](int value) {
        const float gap = static_cast<float>(value) / kExplodeSliderScale;
        for (ChessView* v : views_) v->setExplode(gap);
        updateExplodeLabel();
    });
    updateExplodeLabel();

    ticker_ = new QTimer(this);
    ticker_->setInterval(100);
    connect(ticker_, &QTimer::timeout, this, &MainWindow::updateClocks);
    ticker_->start();

    newGame();
    // Isometric is the default view; selecting it also opens the level gap.
    applyProjection(Projection::Isometric);
}

void MainWindow::arrangeViews() {
    // The shares the user has set are read before the views move: moving a view out of a splitter changes its children.
    const SplitterShares rowBefore = sharesOf(viewSplitter_);
    const SplitterShares columnBefore = sharesOf(stackSplitter_);

    // Park every view first: adding a widget to a splitter or layout moves it there, but a view that stays in its
    // old place would be listed twice, so each one is taken out of its container before it is placed again.
    for (QWidget* cell : cells_) cell->setParent(parkingLot_);
    mainLayout_->addWidget(cells_[mainSlot_], 1);

    // The shown views other than the main one. The plane views (x, y, z) are stacked one above another in the first
    // column, with splitters between them; the diagonal views stand side by side to the right of the stack.
    std::vector<int> stacked;
    std::vector<int> diagonal;
    for (int s = 0; s < kViewCount; ++s) {
        if (s != mainSlot_ && shown_[static_cast<std::size_t>(s)]) {
            (ChessView::isDiagonal(kSlotFamily[s]) ? diagonal : stacked).push_back(s);
        }
    }
    for (int s : stacked) stackSplitter_->addWidget(cells_[s]);
    for (int s : diagonal) viewSplitter_->addWidget(cells_[s]);
    stackSplitter_->setVisible(!stacked.empty());

    for (int s = 0; s < kViewCount; ++s) {
        const bool onGrid = s != mainSlot_ && shown_[static_cast<std::size_t>(s)];
        cells_[s]->setVisible(onGrid || s == mainSlot_);
    }
    restoreShares(viewSplitter_, rowBefore);
    restoreShares(stackSplitter_, columnBefore);
    // The splitters lay out the views that were just moved only when the event loop runs, and the window has no length
    // yet at startup: the shares are set again then, once the sizes are known.
    QTimer::singleShot(0, this, [this, rowBefore, columnBefore] {
        restoreShares(viewSplitter_, rowBefore);
        restoreShares(stackSplitter_, columnBefore);
    });
}

void MainWindow::setMainSlot(int slot) {
    mainSlot_ = slot;
    shown_[static_cast<std::size_t>(slot)] = true;  // the main view is always shown
    for (int s = 0; s < kViewCount; ++s) {
        QSignalBlocker blocker(viewChecks_[s]);  // the check follows the state; no extra arrangement from here
        viewChecks_[s]->setChecked(shown_[s]);
        viewChecks_[s]->setEnabled(s != slot);
    }
    mainActions_[static_cast<std::size_t>(slot)]->setChecked(true);
    arrangeViews();
}

void MainWindow::newGame() {
    board_ = Board::initialPosition(variant_);
    history_.clear();
    clearSelection();
    state_ = board_.state();
    finishedTotalMs_ = -1;
    finishedMoveMs_ = -1;
    pausedMs_ = 0;
    gameClock_.start();
    moveClock_.start();

    // The window title follows the board size.
    updateWindowTitle();

    // Views take the new board size first; then each starts at its default section (the centre one).
    refresh();
    const int n = board_.size();
    for (int f = 0; f < kViewCount; ++f) {
        focus_[f] = ChessView::defaultBoard(kSlotFamily[f], n);
        views_[f]->setFocusBoard(focus_[f]);
        updateTitle(f);
    }
    updateClocks();
}

void MainWindow::showNewGameDialog() {
    using ui::Id;
    QDialog dialog(this);
    dialog.setWindowTitle(ui::text(Id::DlgNewGame));
    auto* form = new QFormLayout(&dialog);

    auto* variantBox = new QComboBox(&dialog);
    for (Variant v : {Variant::Classic, Variant::Seven, Variant::SevenClassic}) {
        variantBox->addItem(variantTitle(v), QVariant::fromValue(static_cast<int>(v)));
    }
    variantBox->setCurrentIndex(variantBox->findData(static_cast<int>(variant_)));
    auto* colorBox = new QComboBox(&dialog);
    colorBox->addItem(ui::text(Id::ColorWhite), static_cast<int>(Color::White));
    colorBox->addItem(ui::text(Id::ColorBlack), static_cast<int>(Color::Black));
    colorBox->setCurrentIndex(colorBox->findData(static_cast<int>(humanColor_)));
    auto* opponentBox = new QComboBox(&dialog);
    opponentBox->addItem(ui::text(Id::OppHuman), false);
    opponentBox->addItem(ui::text(Id::OppComputer), true);
    opponentBox->setCurrentIndex(opponentBox->findData(computerOpponent_));

    form->addRow(ui::text(Id::LblVariant), variantBox);
    form->addRow(ui::text(Id::LblYouPlay), colorBox);
    form->addRow(ui::text(Id::LblOpponent), opponentBox);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    form->addRow(buttons);

    if (dialog.exec() != QDialog::Accepted) return;

    variant_ = static_cast<Variant>(variantBox->currentData().toInt());
    humanColor_ = static_cast<Color>(colorBox->currentData().toInt());
    computerOpponent_ = opponentBox->currentData().toBool();
    newGame();
}

void MainWindow::saveGame() {
    using ui::Id;
    const QString path = QFileDialog::getSaveFileName(this, ui::text(Id::DlgSave), ui::text(Id::DefaultSaveName),
                                                      ui::text(Id::FileFilterText));
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, ui::text(Id::DlgSave),
                             ui::text(Id::SaveOpenError).arg(QDir::toNativeSeparators(path), file.errorString()));
        return;
    }

    QTextStream out(&file);
    out << windowTitle() << "\n";
    out << ui::text(Id::SaveYouPlay).arg(ui::text(humanColor_ == Color::White ? Id::ColorWhite : Id::ColorBlack))
        << "\n";
    out << ui::text(Id::SaveOpponent).arg(ui::text(computerOpponent_ ? Id::OppComputer : Id::OppHuman)) << "\n\n";
    for (std::size_t i = 0; i < history_.size(); ++i) {
        out << moveLine(i, moveText(history_[i].before, history_[i].move), history_[i].ms) << "\n";
    }
    out << "\n" << ui::text(Id::GameTime).arg(clockText(totalMs())) << "\n";
    out << status_->text() << "\n";
    out.flush();
    if (out.status() != QTextStream::Ok || !file.flush()) {
        QMessageBox::warning(this, ui::text(Id::DlgSave),
                             ui::text(Id::SaveWriteError).arg(QDir::toNativeSeparators(path), file.errorString()));
    }
}

void MainWindow::applyProjection(Projection projection) {
    for (ChessView* v : views_) v->setProjection(projection);
    projectionActions_[static_cast<std::size_t>(projection)]->setChecked(true);
    topView_ = projection == Projection::Level;
    // A solid isometric cube stacks the piece columns on top of each other;
    // open the level gap by default, but keep any value the user has already chosen.
    if (projection == Projection::Isometric && explodeSlider_->value() == 0) {
        explodeSlider_->setValue(static_cast<int>(kDefaultIsometricExplode * kExplodeSliderScale));
    }
    for (int f = 0; f < kViewCount; ++f) updateTitle(f);
    refresh();
}

void MainWindow::applyBoardStyle(BoardStyle style) {
    for (ChessView* v : views_) v->setBoardStyle(style);
}

void MainWindow::updateTitle(int view) {
    const Family family = kSlotFamily[view];
    QString text = familyCaption(family);
    if (topView_) text += QStringLiteral("  →  ") + sectionText(family, focus_[view], board_.size());
    titles_[view]->setText(text);
}

int MainWindow::undoTarget() const {
    if (history_.empty()) return -1;
    if (!computerOpponent_) return static_cast<int>(history_.size()) - 1;
    // The last record made from a position where the human was to move.
    for (int i = static_cast<int>(history_.size()) - 1; i >= 0; --i) {
        if (history_[static_cast<std::size_t>(i)].before.sideToMove() == humanColor_) return i;
    }
    return -1;  // only the computer has moved: there is nothing of the human's to take back
}

void MainWindow::undo() {
    const int keep = undoTarget();
    if (keep < 0) return;
    board_ = history_[static_cast<std::size_t>(keep)].before;
    history_.resize(static_cast<std::size_t>(keep));
    state_ = board_.state();
    clearSelection();
    // A finished game goes on: the clocks run again, without the time they stood still.
    if (finishedTotalMs_ >= 0) pausedMs_ = gameClock_.elapsed() - finishedTotalMs_;
    finishedTotalMs_ = -1;
    finishedMoveMs_ = -1;
    moveClock_.restart();
    refresh();
}

bool MainWindow::computerTurn() const { return computerOpponent_ && !gameOver() && board_.sideToMove() != humanColor_; }

void MainWindow::computerPlay() {
    if (!computerTurn()) return;
    const auto moves = board_.legalMoves(board_.sideToMove());
    if (moves.empty()) return;
    // Placeholder engine: any legal move. A real search will replace this choice.
    const int pick = QRandomGenerator::global()->bounded(static_cast<int>(moves.size()));
    playMove(moves[static_cast<std::size_t>(pick)]);
}

void MainWindow::onCellClicked(int index) {
    if (gameOver() || computerTurn()) return;  // the human must wait for the computer's move

    if (selected_ >= 0) {
        std::vector<Move> moves;
        for (const Move& m : targets_) {
            if (m.to == index) moves.push_back(m);
        }
        if (moves.size() == 1) {
            playMove(moves.front());
            return;
        }
        if (moves.size() > 1) {  // a promotion: one move per piece the pawn may become
            choosePromotion(moves);
            return;
        }
    }

    const auto piece = board_.at(index);
    if (index != selected_ && piece && piece->color == board_.sideToMove()) {
        selectCell(index);
    } else {
        clearSelection();
    }
    refresh();
}

void MainWindow::choosePromotion(const std::vector<Move>& choices) {
    // The choice is a row of the piece icons, in a small popup just above the clicked cell: the pointer is still on
    // that cell when the click ends. It is not a menu: it closes when a piece is picked or the click lands elsewhere.
    // It opens above the pointer, so no icon is under the pointer when it appears (the queen first would be).
    auto* popup = new QFrame(this, Qt::Popup);
    popup->setAttribute(Qt::WA_DeleteOnClose);
    popup->setFrameShape(QFrame::StyledPanel);
    auto* row = new QHBoxLayout(popup);
    row->setContentsMargins(6, 6, 6, 6);
    row->setSpacing(6);
    const Color side = board_.sideToMove();  // the pawn's side: the side to move before its move
    for (const Move& m : choices) {
        auto* button = new QToolButton(popup);
        button->setIcon(pieceIcon(*m.promotion, side));
        button->setIconSize(QSize(kPromotionIconSize, kPromotionIconSize));
        button->setAutoRaise(true);
        button->setToolTip(pieceName(*m.promotion));
        row->addWidget(button);
        connect(button, &QToolButton::clicked, popup, [this, popup, m] {
            popup->close();
            if (!gameOver() && !computerTurn()) playMove(m);
        });
    }
    popup->adjustSize();
    const QPoint cursor = QCursor::pos();
    QPoint at(cursor.x() - popup->width() / 2, cursor.y() - popup->height() - kPromotionGap);
    if (const QScreen* screen = QGuiApplication::screenAt(cursor)) {
        const QRect area = screen->availableGeometry();
        if (at.y() < area.top()) at.setY(cursor.y() + kPromotionGap);  // no room above: open below the cell
        at.setX(std::clamp(at.x(), area.left(), std::max(area.left(), area.right() - popup->width())));
    }
    popup->move(at);
    popup->show();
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
    // The move's time is the time since the previous move (or since the game started).
    const auto ms = static_cast<std::int64_t>(moveClock_.restart());
    history_.push_back(Record{board_, m, ms});
    board_.applyMove(m);
    clearSelection();
    state_ = board_.state();
    refresh();
}

void MainWindow::refresh() {
    auto view = std::make_shared<ChessView::ViewState>();
    view->board = board_;
    view->selected = selected_;
    view->targets = targets_;
    if (!history_.empty()) {
        view->lastFrom = history_.back().move.from;
        view->lastTo = history_.back().move.to;
    }
    view->updateHighlights();
    const std::shared_ptr<const ChessView::ViewState> shared = std::move(view);
    for (ChessView* v : views_) v->setViewState(shared);

    using ui::Id;
    const QString side = sideName(board_.sideToMove());
    switch (state_) {
        case GameState::Playing: status_->setText(ui::text(Id::StatusToMove).arg(side)); break;
        case GameState::Check: status_->setText(ui::text(Id::StatusCheck).arg(side)); break;
        case GameState::Checkmate:
            status_->setText(ui::text(Id::StatusMate).arg(sideName(chess3d::opposite(board_.sideToMove()))));
            break;
        case GameState::Stalemate: status_->setText(ui::text(Id::StatusStalemate)); break;
        case GameState::DrawRepetition: status_->setText(ui::text(Id::StatusRepetition)); break;
        case GameState::DrawFiftyMoves: status_->setText(ui::text(Id::StatusFifty)); break;
        case GameState::DrawMaterial: status_->setText(ui::text(Id::StatusMaterial)); break;
    }

    // The game ends: the clocks stop at their values.
    if (gameOver() && finishedTotalMs_ < 0) {
        finishedTotalMs_ = totalMs();
        finishedMoveMs_ = static_cast<std::int64_t>(moveClock_.elapsed());
    }

    moveList_->clear();
    for (std::size_t i = 0; i < history_.size(); ++i) {
        moveList_->addItem(moveLine(i, moveText(history_[i].before, history_[i].move), history_[i].ms));
    }
    moveList_->scrollToBottom();

    undoAction_->setEnabled(undoTarget() >= 0);
    updateClocks();

    // The computer replies from the event loop, after the human's move has been drawn.
    if (computerTurn()) QTimer::singleShot(0, this, &MainWindow::computerPlay);
}

std::int64_t MainWindow::totalMs() const {
    if (finishedTotalMs_ >= 0) return finishedTotalMs_;
    return static_cast<std::int64_t>(gameClock_.elapsed()) - pausedMs_;
}

void MainWindow::updateClocks() {
    const std::int64_t move = finishedMoveMs_ >= 0 ? finishedMoveMs_ : static_cast<std::int64_t>(moveClock_.elapsed());
    moveClockLabel_->setText(ui::text(ui::Id::MoveTime).arg(clockText(move)));
    totalClockLabel_->setText(ui::text(ui::Id::GameTime).arg(clockText(totalMs())));
}

void MainWindow::bindText(std::function<void()> apply) {
    apply();
    texts_.push_back(std::move(apply));
}

void MainWindow::changeLanguage(ui::Lang lang) {
    if (ui::language() == lang) return;
    ui::setLanguage(lang);
    retranslate();
}

void MainWindow::retranslate() {
    for (const auto& apply : texts_) apply();
    updateWindowTitle();
    for (int f = 0; f < kViewCount; ++f) updateTitle(f);
    updateExplodeLabel();
    refresh();  // the status line and the move list
    updateClocks();
}

void MainWindow::updateWindowTitle() { setWindowTitle(ui::text(ui::Id::WindowTitle).arg(variantTitle(variant_))); }

void MainWindow::updateExplodeLabel() {
    const double gap = explodeSlider_->value() / static_cast<double>(kExplodeSliderScale);
    explodeLabel_->setText(ui::text(ui::Id::LevelSpacing).arg(gap, 0, 'f', 1));
}
