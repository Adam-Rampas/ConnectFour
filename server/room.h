#ifndef ROOM_H
#define ROOM_H

#include <stdbool.h>
#include <time.h>
#include "protocol.h"
#include "game.h"
#include "server.h"

typedef enum{
    ROOM_FREE = 0,
    ROOM_WAITING,
    ROOM_PLAYING,
    ROOM_PAUSED,
    ROOM_FINISHED
}RoomState;

typedef struct{
    int id;
    char name[32];
    RoomState state;
    int player1_id;
    int player2_id;
    ConnectFourGame game;
    time_t last_activity;
    int disconnected_player_id;
}Room;

void rooms_init(Room *rooms, int max_rooms);
void room_reset(Room *room);
int room_create(Room *rooms, int max_rooms, const char *name, int player_id);
int room_join(Room *rooms, int max_rooms, int room_id, int player_id);
Room *room_find(Room *rooms, int max_rooms, int room_id);
void room_leave(Room *rooms, int max_rooms, int room_id, int player_id, Client *clients);
void room_handle_disconnect(Room *rooms, int max_rooms, int player_id, Client *clients);
void room_check_timeouts(Room *rooms, int max_rooms, Client *clients);

#endif
    