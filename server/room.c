#include "room.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

void room_reset(Room *room){
    room->state = ROOM_FREE;
    room->name[0] = '\0';
    room->player1_id = -1;
    room->player2_id = -1;
    room->last_activity = 0;
    room->disconnected_player_id = -1;
    game_init(&room->game);
}

void rooms_init(Room *rooms, int max_rooms){
    for(int i = 0; i < max_rooms; i++){
        rooms[i].id = i + 1;
        room_reset(&rooms[i]);
    }
}

int room_create(Room *rooms, int max_rooms, const char *name, int player_id){
    for(int i = 0; i < max_rooms; i++){
        if(rooms[i].state == ROOM_FREE){
            rooms[i].state = ROOM_WAITING;
            strncpy(rooms[i].name, name, MAX_ROOM_NAME - 1);
            rooms[i].name[MAX_ROOM_NAME - 1] = '\0';
            rooms[i].player1_id = player_id;
            rooms[i].player2_id = -1;
            rooms[i].last_activity = 0;
            rooms[i].disconnected_player_id = -1;
            game_init(&rooms[i].game);
            return rooms[i].id;
        }
    }
    return -1;
}

int room_join(Room *rooms, int max_rooms, int room_id, int player_id){
    Room *room = room_find(rooms, max_rooms, room_id);
    if(room != NULL && room->state == ROOM_WAITING && room->player2_id == -1){
        room->player2_id = player_id;
        room->state = ROOM_PLAYING;
        return room->id;
    }
    return -1;
}

Room *room_find(Room *rooms, int max_rooms, int room_id){
    for(int i = 0; i < max_rooms; i++){
        if(rooms[i].id == room_id && rooms[i].state != ROOM_FREE){
            return &rooms[i];
        }
    }
    return NULL;
}

void room_leave(Room *rooms, int max_rooms, int room_id, int player_id, Client *clients){
    Room *room = room_find(rooms, max_rooms, room_id);
    if(room == NULL){
        return;
    }

    if(room->state == ROOM_WAITING){
        room_reset(room);
        return;
    }

    if(room->state == ROOM_PAUSED){
        int disconnected_player_id = room->disconnected_player_id;
        if(disconnected_player_id >= 0){
            client_reset(&clients[disconnected_player_id]);
        }
        if(player_id >= 0 && clients[player_id].state != STATE_FREE){
            clients[player_id].state = STATE_IN_LOBBY;
            clients[player_id].room_id = -1;
        }
        room_reset(room);
        return;
    }

    int remaining_player_id = (room->player1_id == player_id) ? room->player2_id : room->player1_id;
    if(remaining_player_id >= 0 && clients[remaining_player_id].state != STATE_FREE){
        client_send(&clients[remaining_player_id], "EVT GAME_OVER WIN FORFEIT\n");
        clients[remaining_player_id].state = STATE_IN_LOBBY;
        clients[remaining_player_id].room_id = -1;
    }
    if(player_id >= 0 && clients[player_id].state != STATE_FREE){
        clients[player_id].state = STATE_IN_LOBBY;
        clients[player_id].room_id = -1;
    }
    room_reset(room);
}

void room_handle_disconnect(Room *rooms, int max_rooms, int player_id, Client *clients){
    int room_id = clients[player_id].room_id;
    if(room_id < 0){
        return;
    }

    Room *room = room_find(rooms, max_rooms, room_id);
    if(room == NULL){
        return;
    }
    if(room->state == ROOM_WAITING){
        room_reset(room);
        return;
    }
    if(room->state == ROOM_PLAYING){
        room->state = ROOM_PAUSED;
        room->last_activity = time(NULL);
        room->disconnected_player_id = player_id;

        int opponent_id = (room->player1_id == player_id) ? room->player2_id : room->player1_id;
        if(opponent_id >= 0 && clients[opponent_id].state != STATE_FREE){
            client_send(&clients[opponent_id], EVT_OPPONENT_DISC);
        }
    }
}

void room_check_timeouts(Room *rooms, int max_rooms, Client *clients){
    time_t current_time = time(NULL);
    for(int i = 0; i < max_rooms; i++){
        if(rooms[i].state == ROOM_PAUSED){
            if(difftime(current_time, rooms[i].last_activity) >= RECONNECT_TIMEOUT_SEC){
                int remaining_player_id = (rooms[i].disconnected_player_id == rooms[i].player1_id) ? rooms[i].player2_id : rooms[i].player1_id;
                if(remaining_player_id >= 0 && clients[remaining_player_id].state != STATE_FREE){
                    client_send(&clients[remaining_player_id], "EVT GAME_OVER WIN TIMEOUT\n");
                    clients[remaining_player_id].state = STATE_IN_LOBBY;
                    clients[remaining_player_id].room_id = -1;
                }

                int disconnected_player_id = rooms[i].disconnected_player_id;
                if(disconnected_player_id >= 0){
                    client_reset(&clients[disconnected_player_id]);
                }

                room_reset(&rooms[i]);
            }
        }
    }
}
