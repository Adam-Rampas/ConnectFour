#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <poll.h>
#include <errno.h>
#include <limits.h>
#include <time.h>
#include <sys/socket.h>
#include "protocol.h"
#include "server.h"
#include "game.h"
#include "room.h"

static volatile bool running = true;

/**
 * obsluha signálu ukonceni programu
 * @param signal signál
 */
static void handle_signal(int signal){
    (void)signal;
    running = false;
}

/**
 * vygeneruje náhodný token
 * @param token pole pro uložení tokenu
 */
static void generate_token(char *token){
    const char charset[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    for(size_t i = 0; i < TOKEN_LEN; i++){
        token[i] = charset[rand() % (sizeof(charset) - 1)];
    }
    token[TOKEN_LEN] = '\0';
}

/**
 * parsovalo celé číslo z řetězce
 * @param text řetězec obsahující číslo
 * @param value ukazatel na proměnnou pro uložení výsledku
 * @return true, pokud se parsování povedlo, jinak false
 */
static bool parse_int(const char *text, int *value){
    //odmítneme prázdný nebo neexistující vstup
    if(text == NULL || text[0] == '\0'){
        return false;
    }

    //připravíme kontrolu chyby
    errno = 0;
    char *end = NULL;
    //převedeme řetězec na long
    long parsed = strtol(text, &end, 10);
    //odmítneme neplatný převod
    if(errno == ERANGE || end == text || *end != '\0'){
        return false;
    }

    //ověříme, zda se číslo vejde do int
    if(parsed < INT_MIN || parsed > INT_MAX){
        return false;
    }

    //uložíme platnou hodnotu
    *value = (int)parsed;
    return true;
}

/**
 * vypíše použití programu
 * @param program název programu
 */
static void print_usage(const char *program){
    fprintf(stderr, "Pouziti: %s [-a adresa] [-p port] [-c max_klientu] [-r max_mistnosti]\n", program);
}

static void process_client_message(int client_idx, const char *cmd_line, Client *clients, int max_clients, Room *rooms, int max_rooms);

/**
 * najde první volný slot pro klienta
 * @param clients pole klientů
 * @param max_clients maximální počet klientů
 * @return index volného slotu, nebo -1, pokud není žádný volný slot
 */
static int find_free_client_slot(Client *clients, int max_clients){
    // projdeme všechny klienty a hledáme volný slot
    for(int i = 0; i < max_clients; i++){
        // pokud je stav klienta FREE, vrátíme jeho index
        if(clients[i].state == STATE_FREE){
            return i;
        }
    }
    return -1;
}

/**
 * přijme jedno nové spojení a připraví pro něho místo na serveru
 * @param server_fd popisovač serveru
 * @param clients pole klientů
 * @param max_clients maximální počet klientů
 */
static void accept_new_client(int server_fd, Client *clients, int max_clients){
    // přijmeme nové spojení
    int new_fd = accept(server_fd, NULL, NULL);
    if(new_fd < 0){
        return;
    }

    // najdeme volný slot pro nového klienta
    int slot = find_free_client_slot(clients, max_clients);
    // pokud není volný slot, zavřeme nové spojení
    if(slot < 0){
        printf("[CONNECT] Obsazeny sloty\n");
        close(new_fd);
        return;
    }

    // inicializujeme nového klienta
    client_init(&clients[slot], new_fd);
    printf("[CONNECT] Novy klient pripojen na slot %d\n", slot);
}

/**
 * zpracuje odpojení klienta
 * @param client_idx index klienta
 * @param clients pole klientů
 * @param rooms pole místností
 * @param max_rooms maximální počet místností
 */
static void handle_client_disconnect(int client_idx, Client *clients, Room *rooms, int max_rooms){
    // získáme klienta podle indexu
    Client *client = &clients[client_idx];
    printf("[DISCONNECT] klient %d odpojen\n", client_idx);

    // zavřeme socket, pokud je ještě otevřený
    if(client->fd >= 0){
        close(client->fd);
        client->fd = -1; //není aktivní socket
    }

    // pokud je klient ve hře, označíme ho jako odpojeného a zpracujeme odpojení v místnosti
    if(client->state == STATE_IN_GAME){
        client->state = STATE_DISCONNECTED;
        client->last_activity = time(NULL);
        room_handle_disconnect(rooms, max_rooms, client_idx, clients);
    }
    else{
        // pokud je klient v místnosti, opustíme ji
        if(client->state == STATE_IN_ROOM){
            room_leave(rooms, max_rooms, client->room_id, client_idx, clients);
        }
        // resetujeme klienta
        client_reset(client);
    }
}

/**
 * zkontroluje heartbeat klientů
 * @param clients pole klientů
 * @param max_clients maximální počet klientů
 * @param rooms pole místností
 * @param max_rooms maximální počet místností
 */
static void check_client_heartbeats(Client *clients, int max_clients, Room *rooms, int max_rooms){
    time_t now = time(NULL); // uložíme aktuální čas
    //projdeme všechny klientské sockety
    for(int i = 0; i < max_clients; i++){
        Client *client = &clients[i];
        //přeskočíme klienty, které nemáme kontrolovat
        if(client->state == STATE_FREE || client->state == STATE_DISCONNECTED || client->fd < 0){
            continue;
        }
        //porovnáme čas poslední aktivity s limitem a odpojíme klienta
        if(difftime(now, client->last_activity) >= CLIENT_HEARTBEAT_TIMEOUT_SEC){
            printf("[TIMEOUT] klient %d (%s) neodpovida na heartbeat\n",
                   i, client->nickname[0] ? client->nickname : "?");
            handle_client_disconnect(i, clients, rooms, max_rooms);
        }
    }
}


/**
 * zpracuje vstup od klienta
 * @param client_idx index klienta
 * @param poll_fd struktura pro poll
 * @param clients pole klientů
 * @param max_clients maximální počet klientů
 * @param rooms pole místností
 * @param max_rooms maximální počet místností
 */
static void handle_client_input(int client_idx, struct pollfd *poll_fd, Client *clients, int max_clients, Room *rooms, int max_rooms){
    Client *client = &clients[client_idx]; // získáme klienta podle indexu
    // pokud klient již selhal při odesílání, odpojíme ho
    if(client->send_failed){
        handle_client_disconnect(client_idx, clients, rooms, max_rooms);
        return;
    }
    // odešleme data klientovi, pokud je připraven k odeslání
    if(poll_fd->revents & POLLOUT){
        client_flush_send(client);
    }
    // pokud klient selhal při odesílání, odpojíme ho
    if(client->send_failed){
        handle_client_disconnect(client_idx, clients, rooms, max_rooms);
        return;
    }
    // pokud klient nemá aktivní socket nebo je ve stavu FREE, odpojíme ho
    if(client->fd < 0 || client->state == STATE_FREE){
        return;
    }
    // pokud je klient nastaven na odpojení po odeslání, zkontrolujeme, zda je buffer prázdný nebo došlo k chybě
    if(client->disconnect_after_send){
        if(client->tx_len == 0 || (poll_fd->revents & (POLLERR | POLLHUP))){
            handle_client_disconnect(client_idx, clients, rooms, max_rooms);
        }
        return;
    }

    //pokud socket nemá událost pro čtení ani chybu, uzavřeme ho
    if(!(poll_fd->revents & (POLLIN | POLLERR | POLLHUP))){
        return;
    }

    if(!client_read_data(client)){
        handle_client_disconnect(client_idx, clients, rooms, max_rooms);
        return;
    }

    // zpracujeme kompletní řádky, ale jeden flood nesmí zabrat celou iteraci serveru
    char line[MAX_LINE_LEN];
    int processed_lines = 0;
    while(processed_lines < MAX_LINES_PER_READ && client_extract_line(client, line, sizeof(line))){
        // pokud je řádek příliš dlouhý, odpojíme klienta
        if(client->line_too_long){
            printf("[DISCONNECT] klient %d poslal prilis dlouhou zpravu\n", client_idx);
            handle_client_disconnect(client_idx, clients, rooms, max_rooms);
            return;
        }
        processed_lines++;
        // zpracujeme příkaz od klienta a znovu kontrolujeme stav
        process_client_message(client_idx, line, clients, max_clients, rooms, max_rooms);
        if(client->send_failed){
            handle_client_disconnect(client_idx, clients, rooms, max_rooms);
            return;
        }
        if(client->fd < 0 || client->state == STATE_FREE){
            return;
        }
        if(client->invalid_msg_count >= MAX_INVALID_ATTEMPTS){
            printf("[DISCONNECT] Klient %d (%s) prekrocil limit neplatnych zprav.\n",
                   client_idx, client->nickname[0] ? client->nickname : "?");
            handle_client_disconnect(client_idx, clients, rooms, max_rooms);
            return;
        }
    }

    // Pokud je po limitu řádků v bufferu ještě vstup, odpojíme klienta.
    if(processed_lines >= MAX_LINES_PER_READ && client->rx_len > 0){
        printf("[DISCONNECT] klient %d poslal prilis mnoho zprav za jednu událost\n", client_idx);
        handle_client_disconnect(client_idx, clients, rooms, max_rooms);
    }
}

/**
 * vrátí očekávaný počet argumentů pro daný příkaz
 * @param cmd příkaz
 * @return očekávaný počet argumentů, nebo -1, pokud příkaz není podporován
 */
static int expected_argument_count(const char *cmd){
    if(strcmp(cmd, CMD_PING) == 0 ||
       strcmp(cmd, CMD_ROOMLIST) == 0 ||
       strcmp(cmd, CMD_LEAVE) == 0){
        return 0;
    }
    if(strcmp(cmd, CMD_LOGIN) == 0 ||
       strcmp(cmd, CMD_RECONNECT) == 0 ||
       strcmp(cmd, CMD_CREATE) == 0 ||
       strcmp(cmd, CMD_JOIN) == 0 ||
       strcmp(cmd, CMD_MOVE) == 0){
        return 1;
    }
    return -1;
}

/**
 * odmítnutí zprávy od klienta
 * @param client_idx index klienta
 * @param clients pole klientů
 * @param response odpověď, která se pošle klientovi
 */
static void reject_client_message(int client_idx, Client *clients, const char *response){
    Client *client = &clients[client_idx]; // získáme klienta podle indexu
    client_send(client, response); // zařadíme chybnou odpověď do fronty
    client->invalid_msg_count++;
}


/**
 * zpracuje zprávu od klienta
 * @param client_idx index klienta
 * @param cmd_line řádek s příkazem
 * @param clients pole klientů
 * @param max_clients maximální počet klientů
 * @param rooms pole místností
 * @param max_rooms maximální počet místností
 */
static void process_client_message(int client_idx, const char *cmd_line, Client *clients, int max_clients, Room *rooms, int max_rooms){
    Client *client = &clients[client_idx]; // získáme klienta podle indexu
    char cmd[32];
    char arg1[MAX_LINE_LEN];
    char extra[2];

    // aktualizujeme čas poslední aktivity klienta
    client->last_activity = time(NULL);
    int matched = sscanf(cmd_line, "%31s %511s %1s", cmd, arg1, extra);
    if(matched <= 0){
        reject_client_message(client_idx, clients, "ERR EMPTY_COMMAND\n");
        return;
    }


    printf("[CMD] Klient %d (%s): %s\n", client_idx, client->nickname[0] ? client->nickname : "?", cmd_line);

    //zpracujeme počet argumentů pro příkaz a odmítneme neznámé příkazy nebo nesprávný počet argumentů
    int expected_args = expected_argument_count(cmd);
    if(expected_args < 0){
        reject_client_message(client_idx, clients, "ERR UNKNOWN_COMMAND\n");
        return;
    }
    if(matched != expected_args + 1){
        reject_client_message(client_idx, clients, "ERR INVALID_ARGUMENTS\n");
        return;
    }

    // zpracujeme příkaz PING a vrátíme PONG
    if(strcmp(cmd, CMD_PING) == 0){
        client_send(client, RSP_PONG);
        return;
    }

    // zpracujeme příkaz LOGIN a ověříme přihlašovací údaje
    if(strcmp(cmd, CMD_LOGIN) == 0){
        if(client->state != STATE_CONNECTED_RAW){
            client_send(client, "ERR ALREADY_LOGGED_IN\n");
            return;
        }
        if(matched < 2 || strlen(arg1) == 0){
            client_send(client, "ERR INVALID_NICK\n");
            return;
        }

        for(int i = 0; i < max_clients; i++){
            if(i != client_idx && clients[i].state != STATE_FREE && strcmp(clients[i].nickname, arg1) == 0){
                client_send(client, "ERR NICK_TAKEN\n");
                return;
            }
        }


        strncpy(client->nickname, arg1, MAX_NICK_LEN - 1);
        client->nickname[MAX_NICK_LEN - 1] = '\0';
        generate_token(client->token);
        client->state = STATE_IN_LOBBY;

        char resp[128];
        snprintf(resp, sizeof(resp), "OK LOGIN %d %s\n", client_idx, client->token);
        client_send(client, resp);
        printf("[LOGIN] Hrac '%s' prihlasen s tokenem %s\n", client->nickname, client->token);
        return;
    }

    // zpracujeme příkaz RECONNECT a ověříme token pro obnovení spojení
    if(strcmp(cmd, CMD_RECONNECT) == 0){
        if(matched < 2){
            client_send(client, "ERR MISSING_TOKEN\n");
            return;
        }

        int old_client_idx = -1;
        for(int i = 0; i < max_clients; i++){
            if(clients[i].state == STATE_DISCONNECTED && strcmp(clients[i].token, arg1) == 0){
                old_client_idx = i;
                break;
            }
        }

        // pokud nenajdeme odpovídající token, odmítneme připojení
        if(old_client_idx == -1){
            client_send(client, "ERR INVALID_TOKEN\n");
            return;
        }

        // přeneseme stav a data z odpojeného klienta na nového klienta
        Client *old_client = &clients[old_client_idx];
        strncpy(client->nickname, old_client->nickname, MAX_NICK_LEN);
        strncpy(client->token, old_client->token, TOKEN_LEN + 1);
        client->state = old_client->state;
        client->room_id = old_client->room_id;
        client_reset(old_client); // resetujeme starého klienta, aby se uvolnil slot

        // pokud je klient ve hře, obnovíme jeho stav v místnosti
        Room *room = room_find(rooms, max_rooms, client->room_id);
        if(room != NULL && room->state == ROOM_PAUSED){
            if(room->player1_id == old_client_idx){
                room->player1_id = client_idx;
            }
            if(room->player2_id == old_client_idx){
                room->player2_id = client_idx;
            }

            room->state = ROOM_PLAYING;
            room->last_activity = 0;
            room->disconnected_player_id = -1;

            client->state = STATE_IN_GAME;

            int my_num = (room->player1_id == client_idx) ? CELL_PLAYER1 : CELL_PLAYER2;
            const char *turn_str = (room->game.current_player == my_num) ? "ME" : "OPPONENT";

            char board_str[BOARD_TOTAL_CELLS + 1];
            game_serialize(&room->game, board_str);

            char resp[BUFFER_SIZE];
            snprintf(resp, sizeof(resp), "OK RECONNECT %d %s %s\n", room->id, turn_str, board_str);
            client_send(client, resp);

            // oznámíme soupeři, že se hráč znovu připojil
            int opp_idx = (my_num == CELL_PLAYER1) ? room->player2_id : room->player1_id;
            if(opp_idx >= 0 && clients[opp_idx].state == STATE_IN_GAME){
                client_send(&clients[opp_idx], EVT_OPPONENT_RECONN);
            }
            // vypíšeme zprávu o úspěšném znovupřipojení
            printf("[RECONNECT] Hrac '%s' se znovu pripojil do hry v mistnosti %d\n", client->nickname, room->id);
            return;
        }
        
        // pokud místnost již není aktivní, oznámíme klientovi, že hra vypršela
        client_send(client, "ERR GAME_EXPIRED\n");
        client->state = STATE_IN_LOBBY;
        client->room_id = -1;
        return;
    }
    
    // pokud klient není přihlášen, odmítneme všechny ostatní příkazy kromě LOGIN a RECONNECT
    if(client->state == STATE_CONNECTED_RAW){
        client_send(client, "ERR NOT_LOGGED_IN\n");
        return;
    }

    // zpracujeme příkaz ROOMLIST a vrátíme seznam místností
    if(strcmp(cmd, CMD_ROOMLIST) == 0){
        char resp[BUFFER_SIZE];
        int offset = snprintf(resp, sizeof(resp), "OK ROOMLIST");
        // projdeme všechny místnosti a přidáme je do seznamu
        for(int i = 0; i < max_rooms; i++){
            // pokud je místnost ve stavu čekání nebo hraní, přidáme ji do seznamu
            if(rooms[i].state == ROOM_WAITING || rooms[i].state == ROOM_PLAYING){
                int count = (rooms[i].state == ROOM_WAITING) ? 1 : 2;
                int written = snprintf(resp + offset, sizeof(resp) - (size_t)offset,
                                       " %d:%s:%d", rooms[i].id, rooms[i].name, count);
                if(written < 0 || offset + written >= (int)sizeof(resp)){
                    break;
                }
                offset += written;
            }
        }
        if(offset >= (int)sizeof(resp) - 1){
            offset = (int)sizeof(resp) - 2;
        }
        resp[offset++] = '\n';
        resp[offset] = '\0';
        client_send(client, resp);
        return;
    }

    // zpracujeme příkaz CREATE a vytvoříme novou místnost
    if(strcmp(cmd, CMD_CREATE) == 0){
        // pokud klient není v lobby, odmítneme příkaz
        if(client->state != STATE_IN_LOBBY){
            client_send(client, "ERR MUST_BE_IN_LOBBY\n");
            return;
        }
        const char *rname = (matched >= 2) ? arg1 : "Room";
        int room_id = room_create(rooms, max_rooms, rname, client_idx);
        if(room_id < 0){
            client_send(client, "ERR NO_AVAILABLE_ROOM\n");
            return;
        }
        client->room_id = room_id;
        client->state = STATE_IN_ROOM;

        // oznámíme klientovi, že místnost byla vytvořena
        char resp[128];
        snprintf(resp, sizeof(resp), "OK ROOM_CREATE %d\n", room_id);
        client_send(client, resp);
        return;
    }

    // zpracujeme příkaz JOIN a připojíme klienta do existující místnosti
    if(strcmp(cmd, CMD_JOIN) == 0){
        // pokud klient není v lobby, odmítneme příkaz
        if(client->state != STATE_IN_LOBBY){
            client_send(client, "ERR MUST_BE_IN_LOBBY\n");
            return;
        }

        int room_id;
        // pokud není zadán platný ID místnosti, odmítneme příkaz
        if(matched < 2 || !parse_int(arg1, &room_id)){
            client_send(client, "ERR CANNOT_JOIN_ROOM\n");
            return;
        }
        // pokusíme se připojit klienta do místnosti
        int res = room_join(rooms, max_rooms, room_id, client_idx);
        if(res < 0){
            client_send(client, "ERR CANNOT_JOIN_ROOM\n");
            return;
        }

        // pokud se připojení podařilo, nastavíme stav klienta a oznámíme začátek hry oběma hráčům
        client->room_id = room_id;
        client->state = STATE_IN_GAME;

        // oznámíme začátek hry oběma hráčům
        for(int i = 0; i < max_rooms; i++){
            if(rooms[i].id == room_id){
                int p1 = rooms[i].player1_id;
                clients[p1].state = STATE_IN_GAME;

                char resp[64];
                snprintf(resp, sizeof(resp), "OK ROOM_JOIN %d\n", room_id);
                client_send(client, resp);

                char evt1[128];
                char evt2[128];
                snprintf(evt1, sizeof(evt1), "EVT GAME_START %s YOU\n", client->nickname);
                snprintf(evt2, sizeof(evt2), "EVT GAME_START %s OPPONENT\n", clients[p1].nickname);
                client_send(&clients[p1], evt1);
                client_send(client, evt2);
                break;
            }
        }
        return;
    }

    // zpracujeme příkaz LEAVE a odpojíme klienta z místnosti
    if(strcmp(cmd, CMD_LEAVE) == 0){
        if(client->state != STATE_IN_ROOM && client->state != STATE_IN_GAME){
            client_send(client, "ERR NOT_IN_ROOM\n");
            return;
        }

        // pokud je klient ve hře, oznámíme soupeři, že hráč opustil hru a ukončíme místnost
        room_leave(rooms, max_rooms, client->room_id, client_idx, clients);
        client->room_id = -1;
        client->state = STATE_IN_LOBBY;
        client_send(client, "OK ROOM_LEAVE\n");
        return;
    }

    // zpracujeme příkaz MOVE a provedeme tah hráče
    if(strcmp(cmd, CMD_MOVE) == 0){
        if(client->state != STATE_IN_GAME || client->room_id < 0){
            client_send(client, "ERR NOT_IN_GAME\n");
            return;
        }

        // zkontrolujeme, zda je zadán platný sloupec pro tah
        int col;
        if(matched < 2 || !parse_int(arg1, &col)){
            client_send(client, "ERR INVALID_MOVE\n");
            return;
        }
        // zkontrolujeme, zda je sloupec v platném rozsahu
        Room *room = room_find(rooms, max_rooms, client->room_id);
        if(room == NULL){
            client_send(client, "ERR GAME_NOT_ACTIVE\n");
            return;
        }
        if(room->state == ROOM_PAUSED){
            client_send(client, "ERR GAME_PAUSED\n");
            return;
        }
        if(room->state != ROOM_PLAYING){
            client_send(client, "ERR GAME_NOT_ACTIVE\n");
            return;
        }
        if(room->player1_id != client_idx && room->player2_id != client_idx){
            client_send(client, "ERR NOT_IN_GAME\n");
            return;
        }
        int player_num = (room->player1_id == client_idx) ? CELL_PLAYER1 : CELL_PLAYER2;
        int opp_idx = (player_num == CELL_PLAYER1) ? room->player2_id : room->player1_id;

        // zkontrolujeme, zda je na tahu správný hráč
        int row = game_make_move(&room->game, col, player_num);
        if(row < 0){
            client_send(client, "ERR INVALID_MOVE\n");
            return;
        }

        // oznámíme oběma hráčům, že byl proveden tah
        char resp[64];
        snprintf(resp, sizeof(resp), "OK MOVE %d\n", col);
        client_send(client, resp);

        char evt[64];
        snprintf(evt, sizeof(evt), "EVT OPPONENT_MOVE %d\n", col);
        client_send(&clients[opp_idx], evt);

        // zkontrolujeme, zda hra skončila výhrou nebo remízou
         if (game_check_win(&room->game, row, col)) {
            client_send(client, "EVT GAME_OVER WIN NORMAL\n");
            client_send(&clients[opp_idx], "EVT GAME_OVER LOSS NORMAL\n");
            client->state = STATE_IN_LOBBY;
            client->room_id = -1;
            clients[opp_idx].state = STATE_IN_LOBBY;
            clients[opp_idx].room_id = -1;
            room_reset(room);
        } else if (game_is_draw(&room->game)) {
            client_send(client, "EVT GAME_OVER DRAW NORMAL\n");
            client_send(&clients[opp_idx], "EVT GAME_OVER DRAW NORMAL\n");
            client->state = STATE_IN_LOBBY;
            client->room_id = -1;
            clients[opp_idx].state = STATE_IN_LOBBY;
            clients[opp_idx].room_id = -1;
            room_reset(room);
        }
        return;
    }
}

/**
 * Hlavní funkce serveru
 * @param argc počet argumentů příkazové řádky
 * @param argv pole argumentů příkazové řádky
 * @return 0 v případě úspěchu, 1 v případě chyby
 */
int main(int argc, char *argv[]){
    srand(time(NULL));

    char listen_ip[32] = DEFAULT_IP;
    int listen_port = DEFAULT_PORT;
    int max_clients = DEFAULT_MAX_CLIENTS;
    int max_rooms = DEFAULT_MAX_ROOMS;

    int opt;
    // zpracujeme argumenty příkazové řádky
    while((opt = getopt(argc, argv, "a:p:c:r:h")) != -1){
        switch(opt){
            case 'a': //nastavení IP adresy pro naslouchání
                strncpy(listen_ip, optarg, sizeof(listen_ip) - 1);
                listen_ip[sizeof(listen_ip) - 1] = '\0';
                break;
            case 'p': //nastavení portu pro naslouchání
                if(!parse_int(optarg, &listen_port) || listen_port < 1 || listen_port > 65535){
                    fprintf(stderr, "Neplatny port: %s\n", optarg);
                    print_usage(argv[0]);
                    return 1;
                }
                break;
            case 'c': //nastavení maximálního počtu klientů
                if(!parse_int(optarg, &max_clients) || max_clients < 1 || max_clients > 1024){
                    fprintf(stderr, "Neplatny pocet klientu: %s\n", optarg);
                    print_usage(argv[0]);
                    return 1;
                }
                break;
            case 'r': //nastavení maximálního počtu místností
                if(!parse_int(optarg, &max_rooms) || max_rooms < 1 || max_rooms > 1024){
                    fprintf(stderr, "Neplatny pocet mistnosti: %s\n", optarg);
                    print_usage(argv[0]);
                    return 1;
                }
                break;
            case 'h': //zobrazení nápovědy
                print_usage(argv[0]);
                return 0;
            default:
                print_usage(argv[0]);
                return 1;
        }
    }

    //nastavení signálů pro ignorování SIGPIPE a zpracování SIGINT a SIGTERM
    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);

    // vytvoření serverového socketu
    int server_fd = create_server_socket(listen_ip, listen_port);
    // pokud se nepodařilo vytvořit socket, vypíšeme chybu a ukončíme program
    if(server_fd < 0){
        fprintf(stderr, "Chyba pri vytvareni serveroveho socketu.\n");
        return 1;
    }

    printf("Server naslouchá na %s:%d, max klientů: %d, max místností: %d\n", listen_ip, listen_port, max_clients, max_rooms);

    // alokace paměti pro klienty a místnosti
    Client *clients = calloc((size_t)max_clients, sizeof(Client));
    Room *rooms = calloc((size_t)max_rooms, sizeof(Room));
    rooms_init(rooms, max_rooms); //inicializace místností

    // vytvoření pole pro poll
    struct pollfd *poll_fds = calloc((size_t)(max_clients + 1), sizeof(struct pollfd));
    // hlavní smyčka serveru
    while(running){
        poll_fds[0].fd = server_fd;
        poll_fds[0].events = POLLIN;
        poll_fds[0].revents = 0;

        for(int i = 0; i < max_clients; i++){
            poll_fds[i + 1].fd = (clients[i].state != STATE_FREE) ? clients[i].fd : -1;
            poll_fds[i + 1].events = clients[i].disconnect_after_send ? 0 : POLLIN;
            if(clients[i].tx_len > 0){
                poll_fds[i + 1].events |= POLLOUT;
            }
            poll_fds[i + 1].revents = 0;
        }

        // čekáme na události na socketu s timeoutem 1000 ms
        int activity = poll(poll_fds, max_clients + 1, 1000);
        if(activity < 0 && errno != EINTR){
            perror("poll");
            break;
        }

        // zkontrolujeme časové limity místností a odpojíme klienty, kteří neodpovídají na heartbeat
        room_check_timeouts(rooms, max_rooms, clients);

        // pokud je na serverovém socketu událost pro čtení, přijmeme nové spojení
        if(poll_fds[0].revents & POLLIN){
            accept_new_client(server_fd, clients, max_clients);
        }
        
        for(int i = 0; i < max_clients; i++){
            if(clients[i].state == STATE_FREE || clients[i].fd < 0){
                continue;
            }
            handle_client_input(i, &poll_fds[i + 1], clients, max_clients, rooms, max_rooms);
        }

        // zkontrolujeme heartbeat klientů a odpojíme ty, kteří neodpovídají
        check_client_heartbeats(clients, max_clients, rooms, max_rooms);
    }

    // uvolníme všechny zdroje a ukončíme server
    printf("Server se vypina...\n");
    close(server_fd);
    for(int i = 0; i < max_clients; i++){
        if(clients[i].fd >= 0){
            close(clients[i].fd);
        }
    }
    free(clients);
    free(rooms);
    free(poll_fds);
    printf("Server ukoncen.\n");
    return 0;
}