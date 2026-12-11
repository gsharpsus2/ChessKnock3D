#pragma once

#include <QString>

// Every text the interface shows, by id. The list gives each id with its Russian and English text, in that order;
// the enum and the table are both built from it, so the two cannot drift apart. A new language is one more column.
// Placeholders are %1, %2, ... as in QString::arg().
#define CHESS3D_UI_TEXTS(X)                                                                                         \
    X(WindowTitle, "3D шахматы %1", "3D Chess %1")                                                                  \
    X(VariantClassic, "8×8×8 (классика)", "8×8×8 (classic)")                                                        \
    X(VariantSeven, "7×7×7 (кольца вокруг короля)", "7×7×7 (rings around the king)")                                \
    X(VariantSevenClassic, "7×7×7 (классика без ферзей)", "7×7×7 (classic without queens)")                         \
    X(MenuFile, "Файл", "File")                                                                                     \
    X(MenuGame, "Игра", "Game")                                                                                     \
    X(MenuEdit, "Правка", "Edit")                                                                                   \
    X(MenuView, "Вид", "View")                                                                                      \
    X(MenuLanguage, "Язык", "Language")                                                                             \
    X(ActSave, "Сохранить партию…", "Save game…")                                                                   \
    X(ActCloseGame, "Закрыть игру", "Close game")                                                                   \
    X(ActNewGame, "Новая игра…", "New game…")                                                                       \
    X(ActUndo, "Отменить ход", "Undo move")                                                                         \
    X(MenuMainView, "Главный вьюпорт", "Main viewport")                                                             \
    X(MenuViews, "Вьюпорты", "Viewports")                                                                           \
    X(MenuLevelGap, "Разнесение уровней", "Level spacing")                                                          \
    X(MenuCamera, "Камера", "Camera")                                                                               \
    X(CamPerspective, "Перспектива", "Perspective")                                                                 \
    X(CamIsometric, "Изометрия", "Isometric")                                                                       \
    X(CamTop, "Вид сверху", "Top view")                                                                             \
    X(MenuBoards, "Доски", "Boards")                                                                                \
    X(BoardGrid, "Сетка (A)", "Grid (A)")                                                                           \
    X(BoardSolid, "Сплошные (B)", "Solid (B)")                                                                      \
    X(LangRussian, "Русский", "Русский")                                                                            \
    X(LangEnglish, "English", "English")                                                                            \
    X(HintMainView, "Вид → Главный вьюпорт: какой вид слева. Вид → Вьюпорты: показать или скрыть остальные.",       \
      "View → Main viewport: the view on the left. View → Viewports: show or hide the others.")                     \
    X(HintCamera, "Перспектива и изометрия: ЛКМ — поворот, ПКМ — перемещение, колесо — приближение.",               \
      "Perspective and isometric: LMB — rotate, RMB — pan, wheel — zoom.")                                          \
    X(HintTop, "Вид сверху: ПКМ — перемещение, колесо — масштаб, PageUp / PageDown в нужном виде — смена сечения.", \
      "Top view: RMB — pan, wheel — scale, PageUp / PageDown in the chosen view — change the section.")             \
    X(HintPick, "Клик по фигуре — выбрать, клик по подсвеченной клетке — ход.",                                     \
      "Click a piece to select it, click a highlighted square to move.")                                            \
    X(HintBorders, "Границы между видами тянутся мышью: размеры вьюпортов меняются.",                               \
      "Drag the borders between the views with the mouse to resize them.")                                          \
    X(CapZConst, "z = const", "z = const")                                                                          \
    X(CapYConst, "y = const", "y = const")                                                                          \
    X(CapXLevels, "x = const (уровни)", "x = const (levels)")                                                       \
    X(CapZPlusYS, "z + y = s", "z + y = s")                                                                         \
    X(CapZPlusXS, "z + x = s", "z + x = s")                                                                         \
    X(CapYPlusXS, "y + x = s", "y + x = s")                                                                         \
    X(SecZ, "z = %1", "z = %1")                                                                                     \
    X(SecY, "y = %1", "y = %1")                                                                                     \
    X(SecLevel, "уровень %1", "level %1")                                                                           \
    X(SecZPlusY, "z + y = %1", "z + y = %1")                                                                        \
    X(SecZPlusX, "z + x = %1", "z + x = %1")                                                                        \
    X(SecYPlusX, "y + x = %1", "y + x = %1")                                                                        \
    X(StatusToMove, "Ход: %1", "To move: %1")                                                                       \
    X(StatusCheck, "Ход: %1 — ШАХ!", "To move: %1 — CHECK!")                                                        \
    X(StatusMate, "Мат! Победили %1", "Checkmate! %1 wins")                                                         \
    X(StatusStalemate, "Пат — ничья", "Stalemate — draw")                                                           \
    X(StatusRepetition, "Ничья: позиция повторилась трижды", "Draw: threefold repetition")                          \
    X(StatusFifty, "Ничья: 50 ходов без взятий и ходов пешками", "Draw: 50 moves without captures or pawn moves")   \
    X(StatusMaterial, "Ничья: ни у кого не хватает фигур для мата", "Draw: neither side has material to mate")      \
    X(MoveTime, "Время хода: %1", "Move time: %1")                                                                  \
    X(GameTime, "Вся партия: %1", "Game time: %1")                                                                  \
    X(LevelSpacing, "Разнесение уровней: %1", "Level spacing: %1")                                                  \
    X(SideWhite, "белые", "White")                                                                                  \
    X(SideBlack, "чёрные", "Black")                                                                                 \
    X(ColorWhite, "белыми", "White")                                                                                \
    X(ColorBlack, "чёрными", "Black")                                                                               \
    X(OppHuman, "человек", "human")                                                                                 \
    X(OppComputer, "компьютер", "computer")                                                                         \
    X(MoveLine, "%1. %2: %3  (%4 с)", "%1. %2: %3  (%4 s)")                                                         \
    X(MoveCastle, " (рокировка)", " (castling)")                                                                    \
    X(MoveEnPassant, " (взятие на проходе)", " (en passant)")                                                       \
    X(MoveCapture, " (взятие)", " (capture)")                                                                       \
    X(MovePromotion, " (превращение в %1)", " (promotion to %1)")                                                   \
    X(PieceKing, "Король", "King")                                                                                  \
    X(PieceQueen, "Ферзь", "Queen")                                                                                 \
    X(PieceRook, "Ладья", "Rook")                                                                                   \
    X(PieceBishop, "Офицер", "Bishop")                                                                              \
    X(PieceKnight, "Конь", "Knight")                                                                                \
    X(PiecePawn, "Пешка", "Pawn")                                                                                   \
    X(PieceKingAcc, "короля", "king")                                                                               \
    X(PieceQueenAcc, "ферзя", "queen")                                                                              \
    X(PieceRookAcc, "ладью", "rook")                                                                                \
    X(PieceBishopAcc, "офицера", "bishop")                                                                          \
    X(PieceKnightAcc, "коня", "knight")                                                                             \
    X(PiecePawnAcc, "пешку", "pawn")                                                                                \
    X(DlgNewGame, "Новая игра", "New game")                                                                         \
    X(LblVariant, "Вариант:", "Variant:")                                                                           \
    X(LblYouPlay, "Вы играете:", "You play:")                                                                       \
    X(LblOpponent, "Соперник:", "Opponent:")                                                                        \
    X(DlgSave, "Сохранить партию", "Save game")                                                                     \
    X(DefaultSaveName, "партия.txt", "game.txt")                                                                    \
    X(FileFilterText, "Текст (*.txt)", "Text (*.txt)")                                                              \
    X(SaveOpenError, "Не удалось открыть файл для записи:\n%1\n\n%2",                                               \
      "Could not open the file for writing:\n%1\n\n%2")                                                             \
    X(SaveWriteError, "Не удалось записать партию:\n%1\n\n%2", "Could not write the game:\n%1\n\n%2")               \
    X(SaveYouPlay, "Вы играете: %1", "You play: %1")                                                                \
    X(SaveOpponent, "Соперник: %1", "Opponent: %1")

namespace ui {

enum class Lang : unsigned char { Russian, English };

enum class Id : unsigned short {
#define CHESS3D_UI_ID(name, ru, en) name,
    CHESS3D_UI_TEXTS(CHESS3D_UI_ID)
#undef CHESS3D_UI_ID
        Count
};

// The language the texts are shown in. Russian at the start.
[[nodiscard]] Lang language();
void setLanguage(Lang lang);

// The text of `id` in the current language.
[[nodiscard]] QString text(Id id);

}  // namespace ui
