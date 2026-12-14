#include "game.h"
#include <string.h>
#include <stdbool.h>

void game_init(ConnectFourGame *game){
    memset(game->board, CELL_EMPTY, sizeof(game->board));
    game->current_player = CELL_PLAYER1;
    game->moves_count = 0;
}

int game_make_move(ConnectFourGame *game, int col, int player){
    if(col < 0 || col >= BOARD_COLS){
        return -1;
    }   

    if(player != game->current_player){
        return -1;
    }

    for(int i = BOARD_ROWS - 1; i >= 0; i--){
        if(game->board[i][col] == CELL_EMPTY){
            game->board[i][col] = player;
            game->moves_count++;
            game->current_player = (player == CELL_PLAYER1) ? CELL_PLAYER2 : CELL_PLAYER1;
            return i;
        }
    }
    return -1;
}

static int check_direction(const ConnectFourGame *game, int start_row, int start_col, int delta_row, int delta_col, int player){
    int count = 0;
    int row = start_row + delta_row;
    int col = start_col + delta_col;

    while(row >= 0 && row < BOARD_ROWS && col >= 0 && col < BOARD_COLS){
        if(game->board[row][col] == player){
            count++;
            row += delta_row;
            col += delta_col;
        } else{
            break;
        }
    }
    return count;     
}


/*
    Kontroluje, zda hráč vyhrál po provedení tahu. Vrací true, pokud hráč vyhrál, jinak false.
    
*/
bool game_check_win(const ConnectFourGame *game, int row, int col){
    int player = game->board[row][col];
    if(player == CELL_EMPTY){
        return false;
    }

    int directions[4][2] = {
        {0,1},
        {1,0},
        {1,1},
        {1,-1}

    };

    for(int i = 0; i < 4; i++){
        int dr = directions[i][0];
        int dc = directions[i][1];

        int line = 1 + check_direction(game, row, col, dr, dc, player) + check_direction(game, row, col, -dr, -dc, player);

        if(line >= 4){
            return true;
        }
    }
    return false;
}

bool game_is_draw(const ConnectFourGame *game){
    return game->moves_count >= BOARD_ROWS * BOARD_COLS;
}

void game_serialize(const ConnectFourGame *game, char *buffer){
    int offset = 0;
    for(int i = 0; i < BOARD_ROWS; i++){
        for(int j = 0; j < BOARD_COLS; j++){
            buffer[offset++] = (char)('0' + game->board[i][j]);
        }
    }
    buffer[offset] = '\0';
}