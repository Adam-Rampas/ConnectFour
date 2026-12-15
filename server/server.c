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

/**
 * vytvoří socket serveru
 * @param ip IP adresa serveru
 * @param port port serveru
 * @return file descriptor socketu
 */
int create_server_socket(const char *ip, int port){
    //vytvořříme TCP socket
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    //pokud se nevytvoří, vypíšeme chybu a ukončíme program
    if(fd < 0){
        perror("socket");
        exit(EXIT_FAILURE);
    }

    // nastavíme možnost znovupoužití adresy
    int opt = 1;
    if(setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0){
        perror("setsockopt");
        exit(EXIT_FAILURE);
    }

    //připravíme strukturu sockaddr_in pro bind
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port); //převedeme port na byte
    //převedeme text adresy na binární formát
    if(inet_pton(AF_INET, ip, &addr.sin_addr) <= 0){
        perror("inet_pton");
        exit(EXIT_FAILURE);
    }

    //návážeme socket na adresu a port
    if(bind(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0){
        perror("bind");
        exit(EXIT_FAILURE);
    }

    //začneme čekat na příchozí spojení
    if(listen(fd, 32) < 0){
        perror("listen");
        exit(EXIT_FAILURE);
    }

    return fd; //vrátíme file descriptor socketu
}

/**
 * inicializuje klienta
 * @param client klient, který se má inicializovat
 * @param fd socket klienta
 */
void client_init(Client *client, int fd){
    // vymažeme data ve strukruře klienta
    memset(client, 0, sizeof(Client));
    // nastavíme socket a stav klienta
    int flags = fcntl(fd, F_GETFL, 0);
    if(flags >= 0){
        fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
    // nastavíme výchozí hodnoty pro klienta
    client->fd = fd;
    client->state = STATE_CONNECTED_RAW;
    client->room_id = -1;
    client->rx_len = 0;
    client->tx_len = 0;
    client->line_too_long = false;
    client->disconnect_after_send = false;
    client->send_failed = false;
    client->last_activity = time(NULL);
    client->invalid_msg_count = 0;
}

/**
 * resetuje klienta
 * @param client klient, který se má resetovat
 */
void client_reset(Client *client){
    // zavřeme socket, pokud je otevřený
    if(client->fd >= 0){
        close(client->fd);
        client->fd = -1;
    }
    // resetujeme stav klienta a vymažeme jeho data
    client->state = STATE_FREE;
    client->nickname[0] = '\0';
    client->token[0] = '\0';
    client->room_id = -1;
    client->rx_len = 0;
    client->tx_len = 0;
    client->line_too_long = false;
    client->disconnect_after_send = false;
    client->send_failed = false;
    client->last_activity = 0;
    client->invalid_msg_count = 0;
}

/**
 * čte data z klienta
 * @param client klient, ze kterého se mají číst data
 * @return true, pokud se data podařilo přečíst, jinak false
 */
bool client_read_data(Client *client){
    // pokud není platný socket, vrátíme false
    if(client->fd < 0){
        return false;
    }

    // zjistíme, kolik místa je ještě v bufferu
    int space_left = (int)sizeof(client->rx_buffer) - client->rx_len;
    // pokud není místo, vrátíme false
    if(space_left <= 0){
        return false; 
    }

    // přečteme data ze socketu do bufferu
    ssize_t bytes_read = recv(client->fd, client->rx_buffer + client->rx_len, (size_t)space_left, 0);

    // pokud se podařilo přečíst data, aktualizujeme délku bufferu a vrátíme true
    if(bytes_read > 0){
        client->rx_len += (int)bytes_read;
        return true;
    // pokud došlo k chybě, vrátíme false
    } else if(bytes_read == 0){
        return false;
    } else {
        if(errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK){
            return true;
        }
        return false;
    }
}

/**
 * extrahuje řádek z přijímacího bufferu klienta
 * @param client klient, ze kterého se má řádek extrahovat
 * @param line výstupní řádek
 * @param max_len maximální délka výstupního řádku
 * @return true, pokud se řádek podařilo extrahovat, jinak false
 */
bool client_extract_line(Client *client, char *line, size_t max_len){
    // resetujeme příznak příliš dlouhého řádku
    client->line_too_long = false;

    int newline_index = -1;

    // hledáme konec řádku v bufferu
    for(int i = 0; i < client->rx_len; i++){
        if(client->rx_buffer[i] == '\n'){
            newline_index = i;
            break;
        }
    }

    // pokud nenalezneme konec řádku a nastavíme příznak dlouhého řádku
    if(newline_index == -1){
        if(client->rx_len >= (int)max_len){
            client->line_too_long = true;
        }
        return false;
    }

    // určíme délku řádku k zkopírování a odstraníme \r
    int copy_len = newline_index;
    if(copy_len > 0 && client->rx_buffer[copy_len - 1] == '\r'){
        copy_len--;
    }

    // odmítneme rádek, který se nevejde do bufferu
    if((size_t)copy_len >= max_len){
        client->line_too_long = true;

        // spočítáme zbylou délku a přesuneme zbytek bufferu
        int remaining_len = client->rx_len - (newline_index + 1);
        if(remaining_len > 0){
            memmove(client->rx_buffer, client->rx_buffer + newline_index + 1, (size_t)remaining_len);
        }
        client->rx_len = remaining_len;
        line[0] = '\0';
        return true;
    }

    // zkopírujeme řádek do výstupního bufferu a přidáme ukončovací znak
    memcpy(line, client->rx_buffer, (size_t)copy_len);
    line[copy_len] = '\0';

    // spočítáme zbylou délku a přesuneme zbytek bufferu
    int remaining_len = client->rx_len - (newline_index + 1);
    if(remaining_len > 0){
        memmove(client->rx_buffer, client->rx_buffer + newline_index + 1, (size_t)remaining_len);
    }
    client->rx_len = remaining_len; 

    // úspěšně jsme extrahovali řádek
    return true;
}

/**
 * přidá zprávu do odesílacího bufferu klienta
 * @param client klient, kterému se má zpráva odeslat
 * @param message zpráva, která se má odeslat
 */
void client_send(Client *client, const char *message){
    // zjistíme, zda lze zprávu zařadit
    if(client->fd < 0 || client->send_failed || message == NULL){
        return;
    }

    // zkontrolujeme, zda zpráva není prázdná
    size_t msg_len = strlen(message);
    if(msg_len == 0 || client->tx_len < 0){
        return;
    }
    // zkontrolujeme, zda se zpráva vejde do bufferu
    if((size_t)client->tx_len + msg_len >= sizeof(client->tx_buffer)){
        client->send_failed = true;
        return;
    }

    // zkopírujeme zprávu na konec fronty a aktualizujeme délku
    memcpy(client->tx_buffer + client->tx_len, message, msg_len);
    client->tx_len += (int)msg_len;
}

/**
 * odeslat zprávy z odesílacího bufferu klienta
 * @param client klient, kterému se mají zprávy odeslat
 */
void client_flush_send(Client *client){
    // zkontrolujeme, jestli je co odeslat
    if(client->fd < 0 || client->send_failed || client->tx_len <= 0){
        return;
    }

    // předáme data k odeslání
    ssize_t sent = send(client->fd, client->tx_buffer, (size_t)client->tx_len, 0);
    // pokud se podařilo odeslat alespoň část, posuneme buffer a aktualizujeme délku
    if(sent > 0){
        int remaining = client->tx_len - (int)sent;
        if(remaining > 0){
            //přesuneme neodeslaná data na začátek bufferu
            memmove(client->tx_buffer, client->tx_buffer + sent, (size_t)remaining);
        }
        client->tx_len = remaining;
    // pokud se nepodařilo odeslat, nastavíme příznak chyby
    } else if(sent == 0 || (sent < 0 && errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK)){
        client->send_failed = true;
    }
}