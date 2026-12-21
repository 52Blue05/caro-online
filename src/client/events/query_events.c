/* Hiển thị bảng xếp hạng, lịch sử nước đi và thống kê người chơi. */
#include "client_internal.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

/* Nhận từng phần của bảng xếp hạng, lịch sử và cập nhật thành tích. */
void client_query_event(client_ctx_t *ctx, const protocol_msg_t *msg) {
    switch (msg->cmd) {
        case CMD_LEADERBOARD_HDR: {
            ctx->lb_active = true;
            ctx->lb_req_id = msg->request_id;
            ctx->lb_total = msg->data.leaderboard_hdr.total;
            ctx->lb_offset = msg->data.leaderboard_hdr.offset;
            ctx->lb_expected_count = msg->data.leaderboard_hdr.count;
            ctx->lb_received_rows = 0;

            printf("\n======================================================================\n");
            printf("  LEADERBOARD (Total: %u | Offset: %u | Showing: %u)\n",
                   (unsigned int)ctx->lb_total,
                   (unsigned int)ctx->lb_offset,
                   (unsigned int)ctx->lb_expected_count);
            printf("======================================================================\n");
            if (ctx->lb_expected_count == 0) {
                printf("  (No leaderboard entries in this range)\n");
            } else {
                printf("  %-6s | %-24s | %-6s | %-5s | %-5s | %-5s\n",
                       "Rank", "Username", "Points", "W", "D", "L");
                printf("----------------------------------------------------------------------\n");
            }
            fflush(stdout);
            break;
        }

        case CMD_LEADERBOARD_ROW: {
            if (ctx->lb_active && msg->request_id == ctx->lb_req_id) {
                ctx->lb_received_rows++;
            }
            printf("  #%-5u | %-24s | %-6u | %-5u | %-5u | %-5u\n",
                   (unsigned int)msg->data.leaderboard_row.rank,
                   msg->data.leaderboard_row.username,
                   (unsigned int)msg->data.leaderboard_row.points,
                   (unsigned int)msg->data.leaderboard_row.wins,
                   (unsigned int)msg->data.leaderboard_row.draws,
                   (unsigned int)msg->data.leaderboard_row.losses);
            fflush(stdout);
            break;
        }

        case CMD_LEADERBOARD_END: {
            uint32_t shown = msg->data.leaderboard_end.count;
            printf("----------------------------------------------------------------------\n");
            if (ctx->lb_active && msg->request_id == ctx->lb_req_id) {
                if (ctx->lb_total == 0) {
                    printf("  Leaderboard is empty (0 players).\n");
                } else if (shown == 0) {
                    printf("  Showing 0 of %u players (offset %u).\n",
                           (unsigned int)ctx->lb_total,
                           (unsigned int)ctx->lb_offset);
                } else {
                    uint32_t start_rank = ctx->lb_offset + 1;
                    uint32_t end_rank = ctx->lb_offset + shown;
                    printf("  Showing %u of %u players (ranks %u-%u).\n",
                           (unsigned int)shown,
                           (unsigned int)ctx->lb_total,
                           (unsigned int)start_rank,
                           (unsigned int)end_rank);
                }
                ctx->lb_active = false;
            } else {
                printf("  End of Leaderboard (%u entries).\n", (unsigned int)shown);
            }
            printf("======================================================================\n\n");
            fflush(stdout);
            break;
        }

        case CMD_GAME_LOG_HDR: {
            ctx->glog_active = true;
            ctx->glog_req_id = msg->request_id;
            ctx->glog_game_id = msg->game_id;
            ctx->glog_expected_moves = msg->data.game_log_hdr.total_moves;
            ctx->glog_received_moves = 0;

            const char *title = (msg->request_id == 0) ? "END-OF-GAME LOG" : "GAME LOG";
            const char *outcome = msg->data.game_log_hdr.outcome[0] ? msg->data.game_log_hdr.outcome : "NONE";
            const char *winner = msg->data.game_log_hdr.winner[0] ? msg->data.game_log_hdr.winner : "NONE";
            const char *reason = msg->data.game_log_hdr.reason[0] ? msg->data.game_log_hdr.reason : "NONE";

            printf("\n======================================================================\n");
            printf("  %s | Match #%u\n", title, (unsigned int)msg->game_id);
            printf("======================================================================\n");
            printf("  Players     : %s [X]  vs  %s [O]\n",
                   msg->data.game_log_hdr.player_x,
                   msg->data.game_log_hdr.player_o);
            printf("  Status      : %s | Outcome: %s\n",
                   msg->data.game_log_hdr.status,
                   outcome);
            printf("  Winner      : %s | Reason: %s\n",
                   winner,
                   reason);
            printf("  Total Moves : %u\n",
                   (unsigned int)msg->data.game_log_hdr.total_moves);
            printf("----------------------------------------------------------------------\n");
            if (msg->data.game_log_hdr.total_moves == 0) {
                printf("  (No moves recorded in this match)\n");
            } else {
                printf("  %-4s | %-5s | %-20s | %-10s | %s\n",
                       "Seq", "Stone", "Player", "Coord", "Timestamp");
                printf("----------------------------------------------------------------------\n");
            }
            fflush(stdout);
            break;
        }

        case CMD_GAME_LOG_MOVE: {
            if (ctx->glog_active &&
                msg->request_id == ctx->glog_req_id &&
                msg->game_id == ctx->glog_game_id) {
                ctx->glog_received_moves++;
            }
            char coord_buf[32];
            snprintf(coord_buf, sizeof(coord_buf), "(%d, %d)", msg->move_row, msg->move_col);
            printf("  #%-3u | %-5s | %-20s | %-10s | %s\n",
                   (unsigned int)msg->seq,
                   msg->data.game_log_move.stone,
                   msg->data.game_log_move.username,
                   coord_buf,
                   msg->data.game_log_move.created_at);
            fflush(stdout);
            break;
        }

        case CMD_GAME_LOG_END: {
            printf("----------------------------------------------------------------------\n");
            printf("  End of Game Log (Match #%u, %u moves)\n",
                   (unsigned int)msg->game_id,
                   (unsigned int)msg->data.game_log_end.total_moves);
            printf("======================================================================\n\n");
            if (ctx->glog_active &&
                msg->request_id == ctx->glog_req_id &&
                msg->game_id == ctx->glog_game_id) {
                ctx->glog_active = false;
            }
            fflush(stdout);
            break;
        }

        case CMD_STATS_UPDATE: {
            if (ctx->logged_in && msg->data.stats_update.user_id == ctx->user_id) {
                ctx->points = (int)msg->data.stats_update.points;
                ctx->wins   = (int)msg->data.stats_update.wins;
                ctx->draws  = (int)msg->data.stats_update.draws;
                ctx->losses = (int)msg->data.stats_update.losses;
                if (ctx->ui) break;
                printf("\n[STATS UPDATED] %s (UID: %u) -> Points: %u | Wins: %u | Draws: %u | Losses: %u\n",
                       ctx->username[0] ? ctx->username : "Player",
                       (unsigned int)msg->data.stats_update.user_id,
                       (unsigned int)msg->data.stats_update.points,
                       (unsigned int)msg->data.stats_update.wins,
                       (unsigned int)msg->data.stats_update.draws,
                       (unsigned int)msg->data.stats_update.losses);
            } else if (!ctx->ui) {
                printf("\n[STATS UPDATE] UID: %u -> Points: %u | Wins: %u | Draws: %u | Losses: %u\n",
                       (unsigned int)msg->data.stats_update.user_id,
                       (unsigned int)msg->data.stats_update.points,
                       (unsigned int)msg->data.stats_update.wins,
                       (unsigned int)msg->data.stats_update.draws,
                       (unsigned int)msg->data.stats_update.losses);
            }
            fflush(stdout);
            break;
        }

        default: break;
    }
}
