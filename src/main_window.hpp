#pragma once

#include "board.hpp"
#include "chess_view.hpp"
#include "ui_text.hpp"

#include <QElapsedTimer>
#include <QMainWindow>
#include <QString>

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

class QAction;
class QCheckBox;
class QLabel;
class QListWidget;
class QSlider;
class QSplitter;
class QTimer;
class QVBoxLayout;
class QWidget;

// Game flow: click to select a piece, click a highlighted cell to move, undo, new game.
// The window: on the left the main view and, under it, the move list; on the right the other views: the plane views
// stacked in one column, the diagonal ones (hidden by default) beside them.
// Menus: File, Game, Edit, View (in the chosen language: Файл, Игра, Правка, Вид).
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    MainWindow();

private:
    static constexpr int kViewCount = ChessView::kFamilyCount;

    struct Record {
        chess3d::Board before;  // position before the move (for undo); the move text is made from it
        chess3d::Move move;
        std::int64_t ms = 0;  // time the side spent on this move, in milliseconds
    };

    // Sets a text now and again whenever the language changes: every label, menu and action goes through here.
    void bindText(std::function<void()> apply);
    void changeLanguage(ui::Lang lang);
    void retranslate();
    void updateWindowTitle();
    void updateExplodeLabel();
    void newGame();
    void showNewGameDialog();
    void saveGame();
    void applyProjection(ChessView::Projection projection);
    void applyBoardStyle(ChessView::BoardStyle style);
    void setMainSlot(int slot);  // makes a view the main one; the old main view joins the grid
    void arrangeViews();         // puts the main view and the shown views into their places
    void undo();
    // How many history records stay after an undo; -1 when there is nothing to take back. Against the computer
    // the undo goes back to the last position where the human was to move.
    [[nodiscard]] int undoTarget() const;
    void onCellClicked(int index);
    void choosePromotion(const std::vector<chess3d::Move>& choices);
    void selectCell(int index);
    void clearSelection();
    void playMove(const chess3d::Move& m);
    void refresh();
    void updateTitle(int view);  // caption of a view; in the top view also the section it shows
    void updateClocks();
    [[nodiscard]] std::int64_t totalMs() const;  // game time without the time the clocks stood still
    [[nodiscard]] bool gameOver() const { return chess3d::isGameOver(state_); }
    [[nodiscard]] bool computerTurn() const;  // true when the computer has to move now
    void computerPlay();

    chess3d::Board board_;
    chess3d::Variant variant_ = chess3d::Variant::Classic;  // rule set of the game
    chess3d::Color humanColor_ = chess3d::Color::White;     // the colour the human plays
    bool computerOpponent_ = false;                         // true: the computer plays the other colour
    bool topView_ = false;                                  // the top view is on: captions show the section
    chess3d::GameState state_ = chess3d::GameState::Playing;
    int selected_ = -1;
    std::vector<chess3d::Move> targets_;
    std::vector<Record> history_;
    std::vector<std::function<void()>> texts_;  // the bindText() setters, run again on a language change

    // The views, in the order of kSlotFamily. Slot mainSlot_ is the main view; the others are shown or hidden.
    // Six views (ChessView::kFamilyCount): x, y, z planes and the diagonal sums x+y, x+z, y+z.
    std::array<ChessView*, kViewCount> views_{};
    std::array<QWidget*, kViewCount> cells_{};  // view with its caption
    std::array<QLabel*, kViewCount> titles_{};  // caption above each view, with the section number in the top view
    std::array<int, kViewCount> focus_{};       // the focused section of each view
    int mainSlot_ = 0;
    std::array<bool, kViewCount> shown_{};  // the Вид → Вьюпорты checkboxes (the main view is always shown)
    std::array<QCheckBox*, kViewCount> viewChecks_{};
    std::array<QAction*, kViewCount> mainActions_{};
    std::array<QAction*, ChessView::kProjectionCount> projectionActions_{};
    std::array<QAction*, ChessView::kBoardStyleCount> boardStyleActions_{};
    QVBoxLayout* mainLayout_ = nullptr;  // in the left half, under the move list: the main view
    // Splitters between the views: left, the main view over the move list; the row of frames (viewSplitter_: the left
    // panel, the plane column stackSplitter_, the diagonal views). The parking lot is a hidden parent for the views
    // that are not placed at the moment.
    QSplitter* leftSplitter_ = nullptr;
    QSplitter* viewSplitter_ = nullptr;
    QSplitter* stackSplitter_ = nullptr;
    QWidget* parkingLot_ = nullptr;

    QLabel* status_ = nullptr;
    QLabel* explodeLabel_ = nullptr;  // in Вид → Разнесение уровней
    QSlider* explodeSlider_ = nullptr;
    QLabel* moveClockLabel_ = nullptr;
    QLabel* totalClockLabel_ = nullptr;
    QListWidget* moveList_ = nullptr;
    QAction* undoAction_ = nullptr;
    QTimer* ticker_ = nullptr;

    // Clocks: the total game time and the time of the current move. Frozen when the game ends (-1 while running).
    // An undo after the end starts them again; the time they stood still is kept in pausedMs_.
    QElapsedTimer gameClock_;
    QElapsedTimer moveClock_;
    std::int64_t finishedTotalMs_ = -1;
    std::int64_t finishedMoveMs_ = -1;
    std::int64_t pausedMs_ = 0;
};
