#ifndef GAME_H
#define GAME_H

#include <stdbool.h>
#include "protocol.h"

#define CELL_EMPTY 0
#define CELL_PLAYER1 1
#define CELL_PLAYER2 2

typedef struct{
    int board[BOARD_ROWS][BOARD_COLS];
    int current_player;
    int moves_count;
}ConnectFourGame;

void game_init(ConnectFourGame *game);
int game_make_move(ConnectFourGame *game, int col, int player);
bool game_check_win(const ConnectFourGame *game, int row, int col);
bool game_is_draw(const ConnectFourGame *game);
void game_serialize(const ConnectFourGame *game, char *output);



#endif // GAME_H