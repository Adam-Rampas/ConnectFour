#include "server.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

int create_server_socket(const char *ip, int port){
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if(fd < 0){
        perror("socket");
        exit(EXIT_FAILURE);
    }

    int opt = 1;
    if(setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0){
        perror("setsockopt");
        exit(EXIT_FAILURE);
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if(inet_pton(AF_INET, ip, &addr.sin_addr) <= 0){
        perror("inet_pton");
        exit(EXIT_FAILURE);
    }

    if(bind(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0){
        perror("bind");
        exit(EXIT_FAILURE);
    }

    if(listen(fd, 32) < 0){
        perror("listen");
        exit(EXIT_FAILURE);
    }

    return fd;
}

void client_init(Client *client, int fd){
    memset(client, 0, sizeof(Client));
    int flags = fcntl(fd, F_GETFL, 0);
    if(flags >= 0){
        fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
    client->fd = fd;
    client->state = STATE_CONNECTED_RAW;
    client->room_id = -1;
    client->rx_len = 0;
    client->tx_len = 0;
    client->line_too_long = false;
    client->last_activity = time(NULL);
    client->invalid_msg_count = 0;
}

void client_reset(Client *client){
    if(client->fd >= 0){
        close(client->fd);
        client->fd = -1;
    }
    client->state = STATE_FREE;
    client->nickname[0] = '\0';
    client->token[0] = '\0';
    client->room_id = -1;
    client->rx_len = 0;
    client->tx_len = 0;
    client->line_too_long = false;
    client->last_activity = 0;
    client->invalid_msg_count = 0;
}

bool client_read_data(Client *client){
    if(client->fd < 0){
        return false;
    }

    int space_left = (int)sizeof(client->rx_buffer) - client->rx_len;
    if(space_left <= 0){
        return false; 
    }

    ssize_t bytes_read = recv(client->fd, client->rx_buffer + client->rx_len, (size_t)space_left, 0);

    if(bytes_read > 0){
        client->rx_len += (int)bytes_read;
        return true;
    } else if(bytes_read == 0){
        return false;
    } else {
        if(errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK){
            return true;
        }
        return false;
    }
}

bool client_extract_line(Client *client, char *line, size_t max_len){
    client->line_too_long = false;

    int newline_index = -1;

    for(int i = 0; i < client->rx_len; i++){
        if(client->rx_buffer[i] == '\n'){
            newline_index = i;
            break;
        }
    }

    if(newline_index == -1){
        if(client->rx_len >= (int)max_len){
            client->line_too_long = true;
        }
        return false;
    }

    int copy_len = newline_index;
    if(copy_len > 0 && client->rx_buffer[copy_len - 1] == '\r'){
        copy_len--;
    }

    if((size_t)copy_len >= max_len){
        client->line_too_long = true;

        int remaining_len = client->rx_len - (newline_index + 1);
        if(remaining_len > 0){
            memmove(client->rx_buffer, client->rx_buffer + newline_index + 1, (size_t)remaining_len);
        }
        client->rx_len = remaining_len;
        line[0] = '\0';
        return true;
    }

    memcpy(line, client->rx_buffer, (size_t)copy_len);
    line[copy_len] = '\0';

    int remaining_len = client->rx_len - (newline_index + 1);
    if(remaining_len > 0){
        memmove(client->rx_buffer, client->rx_buffer + newline_index + 1, (size_t)remaining_len);
    }
    client->rx_len = remaining_len; 

    return true;
}

void client_send(Client *client, const char *message){
    if(client->fd < 0 || message == NULL){
        return;
    }

    size_t msg_len = strlen(message);
    if(msg_len == 0 || client->tx_len < 0){
        return;
    }
    if((size_t)client->tx_len + msg_len >= sizeof(client->tx_buffer)){
        client_reset(client);
        return;
    }

    memcpy(client->tx_buffer + client->tx_len, message, msg_len);
    client->tx_len += (int)msg_len;
}

void client_flush_send(Client *client){
    if(client->fd < 0 || client->tx_len <= 0){
        return;
    }

    ssize_t sent = send(client->fd, client->tx_buffer, (size_t)client->tx_len, 0);
    if(sent > 0){
        int remaining = client->tx_len - (int)sent;
        if(remaining > 0){
            memmove(client->tx_buffer, client->tx_buffer + sent, (size_t)remaining);
        }
        client->tx_len = remaining;
    } else if(sent < 0 && errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK){
        client_reset(client);
    }
}