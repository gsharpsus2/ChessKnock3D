#pragma once

#include "board.hpp"

#include <QMainWindow>

#include <string>
#include <vector>

class ChessView;
class MovePlanesView;
class QComboBox;
class QLabel;
class QListWidget;
class QSlider;

// Game flow: click to select a piece, click a highlighted cell to move, undo, new game.
// The computer can take either colour; for now it plays a random legal move.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    MainWindow();

private:
    struct Record {
        chess3d::Board before;  // position before the move (for undo)
        chess3d::Move move;
        std::string text;
    };

    void newGame();
    void undo();
    void onCellClicked(int index);
    void selectCell(int index);
    void clearSelection();
    void playMove(const chess3d::Move& m);
    void refresh();
    bool computerTurn() const;  // true when the computer has to move now
    void computerPlay();

    chess3d::Board board_;
    chess3d::Variant variant_ = chess3d::Variant::Classic;  // rule set of the next new game
    QComboBox* variantBox_ = nullptr;
    chess3d::GameState state_ = chess3d::GameState::Playing;
    int selected_ = -1;
    std::vector<chess3d::Move> targets_;
    std::vector<Record> history_;

    ChessView* view_ = nullptr;
    QLabel* status_ = nullptr;
    QComboBox* projectionBox_ = nullptr;
    QComboBox* opponentBox_ = nullptr;   // 0 = off, 1 = computer plays Black, 2 = computer plays White
    QLabel* explodeLabel_ = nullptr;
    QSlider* explodeSlider_ = nullptr;
    QLabel* focusLabel_ = nullptr;
    QSlider* focusSlider_ = nullptr;
    QComboBox* boardStyleBox_ = nullptr;
    MovePlanesView* planes_ = nullptr;   // reachable cells of the selected piece, per level
    QListWidget* moveList_ = nullptr;
    QWidget* undoButton_ = nullptr;
};
