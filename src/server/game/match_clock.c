/* Đồng hồ tính trên server bằng CLOCK_MONOTONIC. Không tạo luồng riêng cho mỗi ván. */
#include "server_internal.h"

/* Chỉ đếm giờ khi bàn cờ đang nhận nước đi. */
static bool ticking(const game_slot_t *s) {
    return s && s->active && !s->pending_create && !s->settled &&
           !s->pending_move && !s->pending_settle && s->pending_disconnect_idx < 0 &&
           s->game.status == GAME_STATUS_IN_PROGRESS;
}

/* Tính quỹ còn lại của bên đang đi tại thời điểm now. */
static int64_t remaining(const game_slot_t *s, int64_t now) {
    uint32_t bank = s->game.current_turn == CELL_X ? s->x_ms : s->o_ms;
    return (int64_t)bank - (now - s->turn_since_ms);
}

/* Chỉ gửi mốc thời gian khi đổi trạng thái; client tự vẽ các giây ở giữa. */
static void publish(server_t *srv, const game_slot_t *s, char active) {
    char payload[80];
    snprintf(payload, sizeof(payload), "CLOCK\t%u\t%u\t%u\t%c\n",
             s->game.game_id, s->x_ms, s->o_ms, active);
    if (server_client_alive(srv, s->player_x_idx, s->player_x_gen))
        server_send_payload_str(srv, s->player_x_idx, payload);
    if (server_client_alive(srv, s->player_o_idx, s->player_o_gen))
        server_send_payload_str(srv, s->player_o_idx, payload);
}

/* Cấp quỹ bằng nhau cho X và O khi bắt đầu ván. */
void clock_start(server_t *srv, game_slot_t *s) {
    s->x_ms = s->o_ms = srv->player_time_ms;
    clock_resume(srv, s);
}

/* Đặt mốc đầu lượt và đồng bộ hai máy chơi. */
void clock_resume(server_t *srv, game_slot_t *s) {
    s->turn_since_ms = server_current_time_ms();
    publish(srv, s, s->game.current_turn == CELL_X ? 'X' : 'O');
}

/* Đóng băng quỹ khi chờ ghi nước đi hoặc chờ xử lý mất kết nối. */
void clock_pause(server_t *srv, game_slot_t *s, int64_t now) {
    int64_t left = remaining(s, now);
    uint32_t *bank = s->game.current_turn == CELL_X ? &s->x_ms : &s->o_ms;
    *bank = left > 0 ? (uint32_t)left : 0;
    publish(srv, s, '-');
}

/* Xử thua khi hết giờ và hạn chế tần suất thử lại nếu SQLite bận. */
bool clock_expired(server_t *srv, game_slot_t *s, int64_t now) {
    if (!ticking(s) || remaining(s, now) > 0) return false;
    /* Khi SQLite bận, ván vẫn hết giờ. Không nhận thêm nước đi trong lúc thử lại. */
    if (now < s->timeout_retry_ms) return true;
    bool x_lost = s->game.current_turn == CELL_X;
    int loser = x_lost ? s->player_x_idx : s->player_o_idx;
    int winner = x_lost ? s->player_o_idx : s->player_x_idx;
    s->timeout_retry_ms = now + 500;
    game_manager_conclude(srv, s->game.game_id, "WIN", "TIMEOUT", winner, loser, false);
    return true;
}

/* poll() phải thức dậy kể cả khi cả hai người chơi đều không gửi dữ liệu. */
int clock_poll_timeout(server_t *srv, int max_wait) {
    int64_t now = server_current_time_ms();
    for (int i = 0; i < CARO_MAX_GAMES && max_wait > 0; i++) {
        game_slot_t *s = &srv->games[i];
        if (!ticking(s)) continue;
        int64_t delay = s->timeout_retry_ms > now ? s->timeout_retry_ms - now : remaining(s, now);
        if (delay < max_wait) max_wait = delay <= 0 ? 0 : (int)delay;
    }
    return max_wait;
}

/* Kiểm tra hạn của mọi ván sau khi poll thức dậy. */
void clock_check_all(server_t *srv) {
    int64_t now = server_current_time_ms();
    for (int i = 0; i < CARO_MAX_GAMES; i++)
        clock_expired(srv, &srv->games[i], now);
}
