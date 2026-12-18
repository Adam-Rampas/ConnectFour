/**
 * protocol.h
 * Semestrální práce KIV/UPS: Connect Four (Čtyři v řadě)
 * 
 * Tento soubor definuje konstanty síťového protokolu, výchozí konfiguraci serveru,
 * limity vyrovnávacích pamětí a názvy příkazů a událostí.
 */

#ifndef PROTOCOL_H
#define PROTOCOL_H


#define DEFAULT_PORT            10000       // Výchozí port pro naslouchání
#define DEFAULT_IP              "0.0.0.0"   // Naslouchat na všech síťových rozhraních
#define DEFAULT_MAX_CLIENTS     64          // Výchozí maximální počet současně připojených klientů
#define DEFAULT_MAX_ROOMS       32          // Výchozí maximální počet herních místností


#define BUFFER_SIZE             2048        // Velikost TCP přijímacího bufferu pro jednoho klienta
#define MAX_LINE_LEN            512         // Maximální povolená délka jednoho řádku zprávy
#define MAX_LINES_PER_READ      64          // Maximální počet zpráv zpracovaných z jedné socketové události
#define MAX_NICK_LEN            32          // Maximální délka přezdívky hráče (včetně ukončovací '\0')
#define MAX_ROOM_NAME           32          // Maximální délka názvu místnosti
#define TOKEN_LEN               16          // Délka náhodného řetězce (tokenu) pro reconnect

#define RECONNECT_TIMEOUT_SEC   30          // Doba čekání na znovupřipojení hráče v sekundách
#define CLIENT_HEARTBEAT_TIMEOUT_SEC 10     // Doba bez zprávy klienta před označením za odpojeného
#define MAX_INVALID_ATTEMPTS    3           // Počet neplatných zpráv, po kterých je klient odpojen

#define BOARD_COLS              7           // Počet sloupců herní desky Connect Four (indexy 0..6)
#define BOARD_ROWS              6           // Počet řádků herní desky (indexy 0..5)
#define BOARD_TOTAL_CELLS       (BOARD_COLS * BOARD_ROWS) // 42 políček


#define CMD_LOGIN               "LOGIN"         // LOGIN <nick>
#define CMD_ROOMLIST            "ROOMLIST"      // ROOMLIST
#define CMD_CREATE              "ROOM_CREATE"   // ROOM_CREATE <nazev>
#define CMD_JOIN                "ROOM_JOIN"     // ROOM_JOIN <id_mistnosti>
#define CMD_LEAVE               "ROOM_LEAVE"    // ROOM_LEAVE
#define CMD_MOVE                "MOVE"          // MOVE <sloupec: 0..6>
#define CMD_RECONNECT           "RECONNECT"     // RECONNECT <token>
#define CMD_PING                "PING"          // PING


#define RSP_OK                  "OK"            // Úspěšné potvrzení operace
#define RSP_ERR                 "ERR"           // Chybová odpověď
#define RSP_PONG                "PONG\n"        // Odpověď na PING

#define EVT_GAME_START          "EVT GAME_START"            // EVT GAME_START <souper_nick> <YOU|OPPONENT>
#define EVT_OPPONENT_MOVE       "EVT OPPONENT_MOVE"         // EVT OPPONENT_MOVE <sloupec>
#define EVT_OPPONENT_DISC       "EVT OPPONENT_DISCONNECTED\n" // Soupeř ztratil spojení (začíná 30s limit)
#define EVT_OPPONENT_RECONN     "EVT OPPONENT_RECONNECTED\n"  // Soupeř se úspěšně vrátil zpět do hry
#define EVT_GAME_OVER           "EVT GAME_OVER"             // EVT GAME_OVER <WIN|LOSS|DRAW> <DUVOD>

#endif // PROTOCOL_H