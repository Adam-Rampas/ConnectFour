#include "game.h"
#include <string.h>
#include <stdbool.h>

/**
 * Inicializuje hru
 * @param game ukazatel na strukturu hry
 */
void game_init(ConnectFourGame *game){
    memset(game->board, CELL_EMPTY, sizeof(game->board));
    game->current_player = CELL_PLAYER1;
    game->moves_count = 0;
}
/**
 * Provede tah ve hře
 * @param game ukazatel na strukturu hry
 * @param col sloupec, do kterého se má tah provést
 * @param player hráč, který provede tah
 * @return řádek, na kterém byl tah proveden, nebo -1 v případě chyby
 */
int game_make_move(ConnectFourGame *game, int col, int player){
    if(col < 0 || col >= BOARD_COLS){
        return -1;
    }   
    // zkontrolujeme, zda je na tahu správný hráč
    if(player != game->current_player){
        return -1;
    }

    // najdeme první volný řádek ve sloupci a provedeme tah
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
/**
 * Zkontroluje směr v hře
 * @param game ukazatel na strukturu hry
 * @param start_row počáteční řádek
 * @param start_col počáteční sloupec
 * @param delta_row změna řádku
 * @param delta_col změna sloupce
 * @param player hráč, kterého se týká kontrola
 * @return počet sousedních buněk stejného hráče
 */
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
/**
 * Zkontroluje, zda hráč vyhrál
 * @param game ukazatel na strukturu hry
 * @param row řádek, na kterém je kontrola
 * @param col sloupec, na kterém je kontrola
 * @return true, pokud hráč vyhrál, jinak false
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

    // zkontrolujeme všechny směry a zjistíme, zda hráč vyhrál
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

/**
 * Zkontroluje, zda došlo k remíze
 * @param game ukazatel na strukturu hry
 * @return true, pokud došlo k remíze, jinak false
 */
bool game_is_draw(const ConnectFourGame *game){
    return game->moves_count >= BOARD_ROWS * BOARD_COLS;
}

/**
 * Serializuje hru do řetězce
 * @param game ukazatel na strukturu hry
 * @param buffer ukazatel na buffer pro uložení serializované hry
 */
void game_serialize(const ConnectFourGame *game, char *buffer){
    int offset = 0;
    // zkopírujeme stav hry do bufferu jako řetězec
    for(int i = 0; i < BOARD_ROWS; i++){
        // zkopírujeme každý řádek do bufferu
        for(int j = 0; j < BOARD_COLS; j++){
            buffer[offset++] = (char)('0' + game->board[i][j]);
        }
    }
    buffer[offset] = '\0';
}