#ifndef CARO_SESSION_H
#define CARO_SESSION_H

#include "protocol.h"
#include "game.h"
#include <time.h>

/* Client connection states */
typedef enum {
    STATE_DISCONNECTED     = 0,
    STATE_UNAUTHENTICATED  = 1,
    STATE_IN_LOBBY         = 3,
    STATE_IN_INVITE        = 4,
    STATE_IN_GAME          = 5
} client_state_t;

/* Challenge invite constants and structures */
#define SERVER_MAX_INVITES          32
#define DEFAULT_INVITE_TIMEOUT_SEC  30

typedef struct {
    uint32_t        invite_id;          /* Monotonic ID (>0) */
    uint32_t        req_id;             /* Challenger request_id for ERR 302 */
    int             challenger_idx;     /* Slot in srv->clients */
    uint32_t        challenger_gen;     /* Generation counter of challenger */
    int             target_idx;         /* Slot of target in srv->clients */
    uint32_t        target_gen;         /* Generation counter of target */
    int64_t         expires_at_ms;      /* Monotonic timestamp in ms for expiration */
    bool            active;             /* Slot currently in use */
} challenge_invite_t;

/* Per-client connection context */
typedef struct {
    int             fd;                         /* Socket file descriptor (-1 if empty slot) */
    uint32_t        generation;                 /* Monotonic generation counter to prevent stale async results */
    client_state_t  state;                      /* Connection state */
    char            ip_str[INET6_ADDRSTRLEN];   /* Client IP string */
    uint16_t        port;                       /* Client port */

    /* RX Buffer for accumulated framing stream */
    uint8_t         rx_buf[PROTO_MAX_FRAME_BUFFER];
    size_t          rx_len;                     /* Current unconsumed bytes in rx_buf */

    /* TX Buffer for outgoing framed data */
    uint8_t         tx_buf[PROTO_MAX_FRAME_BUFFER];
    size_t          tx_len;                     /* Current bytes queued in tx_buf */
    size_t          tx_offset;                  /* Current bytes already sent in tx_buf (partial write tracking) */

    /* Activity & Timeout */
    time_t          last_active_ts;             /* Last activity timestamp for frame timeout detection */

    /* User identity & session state */
    uint32_t        user_id;                    /* Authenticated account ID (0 if guest) */
    char            username[32];               /* Logged in username */
    uint32_t        current_game_id;            /* Active game ID (0 if none) */
    uint32_t        pending_invite_id;          /* Active invite ID if STATE_IN_INVITE (0 if none) */
} client_conn_t;
/* Per-user authentication throttling entry */
typedef struct {
    char            username[32];
    int             failed_attempts;
    time_t          lockout_until;
    time_t          last_attempt_ts;
} auth_throttle_entry_t;

/* Active match management slot */
typedef struct {
    game_t          game;               /* Pure Caro game engine instance */
    bool            active;             /* True if slot currently contains an ongoing match */
    bool            settled;            /* True if match has been concluded (idempotency flag) */
    bool            pending_create;     /* True while DB_REQ_CREATE_GAME is in flight */
    bool            pending_move;       /* True while DB_REQ_RECORD_MOVE is in flight */
    bool            pending_settle;     /* True while DB_REQ_SETTLE_GAME is in flight */
    int             player_x_idx;       /* Client slot index for Player X */
    int             player_o_idx;       /* Client slot index for Player O */
    uint32_t        player_x_gen;       /* Client generation for Player X */
    uint32_t        player_o_gen;       /* Client generation for Player O */
    /* Thời gian còn lại khi bắt đầu lượt, đơn vị mili giây. */
    uint32_t        x_ms, o_ms;
    int64_t         turn_since_ms;
    int64_t         timeout_retry_ms;
    /* CELL_EMPTY khi chưa có đề nghị; chỉ bên đối diện được trả lời. */
    caro_cell_t     draw_offered_by;
    /* Pending move details awaiting DB COMMIT */
    int             pending_move_idx;
    uint32_t        pending_move_gen;
    caro_cell_t     pending_move_stone;
    /* Freeze just this match while waiting for a second disconnect. */
    int             pending_disconnect_idx;
    int64_t         disconnect_deadline_ms;
    bool            both_disconnected;
    int             pending_resign_idx;
    /* Pending settlement metadata awaiting DB COMMIT */
    char            pending_outcome[16];
    char            pending_reason[32];
    uint32_t        pending_winner_uid;
    char            pending_winner_name[32];
} game_slot_t;

#endif
