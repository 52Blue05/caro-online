/* Các giao diện chỉ hiển thị giờ, kết quả ván do server quyết định. */
#include "client_internal.h"
#include <time.h>

/* Lấy mốc thời gian đơn điệu của máy khách theo mili giây. */
static int64_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* Làm tròn lên và không hiển thị thời gian âm. */
static int seconds_left(uint32_t bank, int64_t elapsed) {
    return elapsed >= bank ? 0 : (int)((bank - elapsed + 999) / 1000);
}

/* Cập nhật số giây hiển thị từ mốc CLOCK gần nhất. */
bool client_clock_tick(client_clock_t *c) {
    if (!c->active) return false;
    int64_t elapsed = now_ms() - c->synced_ms;
    int x = seconds_left(c->x_ms, c->active == 'X' ? elapsed : 0);
    int o = seconds_left(c->o_ms, c->active == 'O' ? elapsed : 0);
    if (x == c->x_seconds && o == c->o_seconds) return false;
    c->x_seconds = x;
    c->o_seconds = o;
    return true;
}

/* Thay mốc cũ bằng quỹ giờ server gửi sau mỗi lần đổi trạng thái. */
void client_clock_sync(client_clock_t *c, const protocol_msg_t *msg) {
    c->x_ms = msg->data.clock.x_ms;
    c->o_ms = msg->data.clock.o_ms;
    c->active = msg->data.clock.active;
    c->synced_ms = now_ms();
    client_clock_tick(c);
}
