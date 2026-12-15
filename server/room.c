#include "room.h"
#include <stdio.h>
#include <string.h>
#include <time.h>


/**
 * resetuje místnost
 * @param room místnost, která se má resetovat
 */
void room_reset(Room *room){
    room->state = ROOM_FREE;
    room->name[0] = '\0';
    room->player1_id = -1;
    room->player2_id = -1;
    room->last_activity = 0;
    room->disconnected_player_id = -1;
    game_init(&room->game);
}

/**
 * inicializuje místnosti
 * @param rooms pole místností
 * @param max_rooms maximální počet místností
 */
void rooms_init(Room *rooms, int max_rooms){
    for(int i = 0; i < max_rooms; i++){
        rooms[i].id = i + 1;
        room_reset(&rooms[i]);
    }
}

/**
 * vytvoří novou místnost
 * @param rooms pole místností
 * @param max_rooms maximální počet místností
 * @param name název místnosti
 * @param player_id ID hráče, který vytváří místnost
 * @return ID vytvořené místnosti, nebo -1, pokud se nepodaří vytvořit
 */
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
/**
 * připojí hráče do místnosti
 * @param rooms pole místností
 * @param max_rooms maximální počet místností
 * @param room_id ID místnosti
 * @param player_id ID hráče
 * @return ID místnosti, nebo -1, pokud se nepodaří připojit
 */
int room_join(Room *rooms, int max_rooms, int room_id, int player_id){
    Room *room = room_find(rooms, max_rooms, room_id); // najdeme místnost podle ID
    //pokud se místnost našla a je ve stavu čekání a druhý hráč není připojen, připojíme hráče
    if(room != NULL && room->state == ROOM_WAITING && room->player2_id == -1){
        room->player2_id = player_id;
        room->state = ROOM_PLAYING;
        return room->id;
    }
    //pokud se nenašla, vracíme -1
    return -1;
}

/**
 * najde místnost podle ID
 * @param rooms pole místností
 * @param max_rooms maximální počet místností
 * @param room_id ID místnosti
 * @return pointer na místnost, nebo NULL, pokud se nenajde
 */
Room *room_find(Room *rooms, int max_rooms, int room_id){
    //projdeme všechny místnosti a hledáme podle ID
    for(int i = 0; i < max_rooms; i++){
        //pokud se ID shoduje a místnost není volná, vrátíme pointer na místnost
        if(rooms[i].id == room_id && rooms[i].state != ROOM_FREE){
            return &rooms[i];
        }
    }
    //pokud se nenašla, vracíme NULL
    return NULL;
}
/**
 * opustí místnost
 * @param rooms pole místností
 * @param max_rooms maximální počet místností
 * @param room_id ID místnosti
 * @param player_id ID hráče
 * @param clients pole klientů
 */
void room_leave(Room *rooms, int max_rooms, int room_id, int player_id, Client *clients){
    // najdeme místnost podle ID
    Room *room = room_find(rooms, max_rooms, room_id);
    if(room == NULL){
        return;
    }

    // pokud je místnost ve stavu čekání, resetujeme ji
    if(room->state == ROOM_WAITING){
        room_reset(room);
        return;
    }

    // pokud je místnost ve stavu pozastavení, zpracujeme odpojení
    if(room->state == ROOM_PAUSED){
        //zapamatujeme si id odpojeného hráče
        int disconnected_player_id = room->disconnected_player_id;
        // uvolníme jeho záznam, pokud id existuje
        if(disconnected_player_id >= 0){
            client_reset(&clients[disconnected_player_id]);
        }
        // vrátíme odcházenícího hráče do lobby
        if(player_id >= 0 && clients[player_id].state != STATE_FREE){
            clients[player_id].state = STATE_IN_LOBBY;
            clients[player_id].room_id = -1;
        }
        //zrušíme místnost
        room_reset(room);
        return;
    }

    // pokud je místnost ve stavu hraní, ukončíme hru a vrátíme zbývajícího hráče do lobby
    int remaining_player_id = (room->player1_id == player_id) ? room->player2_id : room->player1_id;
    if(remaining_player_id >= 0 && clients[remaining_player_id].state != STATE_FREE){
        // oznámíme zbývajícímu hráči, že vyhrál hru
        client_send(&clients[remaining_player_id], "EVT GAME_OVER WIN FORFEIT\n");
        // vrátíme zbývajícího hráče do lobby
        clients[remaining_player_id].state = STATE_IN_LOBBY;
        clients[remaining_player_id].room_id = -1;
    }
    // vrátíme odcházejícího hráče do lobby
    if(player_id >= 0 && clients[player_id].state != STATE_FREE){
        clients[player_id].state = STATE_IN_LOBBY;
        clients[player_id].room_id = -1;
    }
    // zrušíme místnost
    room_reset(room);
}

/**
 * zpracuje odpojení hráče z místnosti při výpadku spojení
 * @param rooms pole místností
 * @param max_rooms maximální počet místností
 * @param player_id ID hráče
 * @param clients pole klientů
 */
void room_handle_disconnect(Room *rooms, int max_rooms, int player_id, Client *clients){
    // najdeme místnost, ve které je hráč
    int room_id = clients[player_id].room_id;
    if(room_id < 0){
        return;
    }

    // najdeme místnost podle ID
    Room *room = room_find(rooms, max_rooms, room_id);
    if(room == NULL){
        return;
    }

    // pokud je místnost ve stavu čekání, resetujeme ji
    if(room->state == ROOM_WAITING){
        room_reset(room);
        return;
    }
    //pokud je místnost ve stavu hraní, pozastavíme ji a oznámíme zbývajícímu hráči, že soupeř se odpojil
    if(room->state == ROOM_PLAYING){
        room->state = ROOM_PAUSED;
        room->last_activity = time(NULL);
        room->disconnected_player_id = player_id;

        // oznámíme zbývajícímu hráči, že soupeř se odpojil
        int opponent_id = (room->player1_id == player_id) ? room->player2_id : room->player1_id;
        if(opponent_id >= 0 && clients[opponent_id].state != STATE_FREE){
            client_send(&clients[opponent_id], EVT_OPPONENT_DISC); 
        }
    }
}

/**
 * zkontroluje časové limity pro pozastavené místnosti a ukončí je, pokud hráč se nepřipojí zpět
 * @param rooms pole místností
 * @param max_rooms maximální počet místností
 * @param clients pole klientů
 */
void room_check_timeouts(Room *rooms, int max_rooms, Client *clients){
    time_t current_time = time(NULL); // získáme aktuální čas
    // projdeme všechny místnosti a kontrolujeme ty pozastavené
    for(int i = 0; i < max_rooms; i++){
        if(rooms[i].state == ROOM_PAUSED){
            //kontrolujeme, zda uplynul časový limit pro znovupřipojení hráče
            if(difftime(current_time, rooms[i].last_activity) >= RECONNECT_TIMEOUT_SEC){
                //najdeme hráče, který zůstal připojený a oznámíme mu, že vyhrál hru
                int remaining_player_id = (rooms[i].disconnected_player_id == rooms[i].player1_id) ? rooms[i].player2_id : rooms[i].player1_id;
                if(remaining_player_id >= 0 && clients[remaining_player_id].state != STATE_FREE){
                    client_send(&clients[remaining_player_id], "EVT GAME_OVER WIN TIMEOUT\n");
                    // vrátíme zbývajícího hráče do lobby
                    clients[remaining_player_id].state = STATE_IN_LOBBY;
                    clients[remaining_player_id].room_id = -1;
                }

                // pokud je odpojený hráč stále v seznamu klientů, resetujeme jeho záznam
                int disconnected_player_id = rooms[i].disconnected_player_id;
                if(disconnected_player_id >= 0){
                    client_reset(&clients[disconnected_player_id]);
                }

                // resetujeme místnost
                room_reset(&rooms[i]);
            }
        }
    }
}
