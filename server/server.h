#ifndef SERVER_H
#define SERVER_H

#include <stdbool.h>
#include <stddef.h>
#include <time.h>
#include "protocol.h"

typedef enum{
    STATE_FREE = 0,
    STATE_CONNECTED_RAW,
    STATE_IN_LOBBY,
    STATE_IN_ROOM,
    STATE_IN_GAME,
    STATE_DISCONNECTED,
}ClientState;

typedef struct{
    int fd;
    ClientState state;
    char nickname[MAX_NICK_LEN];
    char token[TOKEN_LEN + 1];
    int room_id;
    char rx_buffer[BUFFER_SIZE];
    int rx_len;
    char tx_buffer[BUFFER_SIZE];
    int tx_len;
    bool line_too_long;
    bool disconnect_after_send;
    bool send_failed;
    time_t last_activity;
    int invalid_msg_count;
}Client;

int create_server_socket(const char *ip, int port);
void client_init(Client *client, int fd);
void client_reset(Client *client);
bool client_read_data(Client *client);
bool client_extract_line(Client *client, char *line, size_t max_len);
void client_send(Client *client, const char *message);
void client_flush_send(Client *client);

#endif // SERVER_H