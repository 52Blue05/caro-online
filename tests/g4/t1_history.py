import time
from g4.support import TestCaseResult


def case_t1_f4_01(suite):
    res = TestCaseResult("T1-F4-01", "1", "Both connected players receive full end-of-game log push (req_id=0)")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t1f401", 2)
        gid = suite.play_quick_win(clients[0], clients[1])
        ok_x, sx, mx, rx = clients[0].collect_game_log(0, gid, timeout=5.0)
        ok_o, so, mo, ro = clients[1].collect_game_log(0, gid, timeout=5.0)
        if (
            ok_x and ok_o and sx and so
            and sx["total_moves"] == 9 and so["total_moves"] == 9
            and [m["seq"] for m in mx] == list(range(1, 10))
            and [m["seq"] for m in mo] == list(range(1, 10))
            and mx == mo
        ):
            res.passed = True
            res.details = f"Both players received pushed req_id=0 GAME_LOG_* (9 moves, seq 1..9) for gid={gid}"
        else:
            res.details = f"ok_x={ok_x} rx={rx} sx={sx}; ok_o={ok_o} ro={ro} so={so}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t1_f4_02(suite):
    res = TestCaseResult("T1-F4-02", "1", "GET_GAME_LOG query by participant after match")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t1f402", 2)
        gid = suite.play_quick_win(clients[0], clients[1])
        clients[0].collect_game_log(0, gid, timeout=3.0)
        ok, summary, moves, raw = clients[0].get_game_log(gid, timeout=5.0)
        if (
            ok and summary
            and summary["game_id"] == gid
            and summary["player_x"] == clients[0].username
            and summary["player_o"] == clients[1].username
            and summary["status"] == "FINISHED"
            and summary["outcome"] == "WIN"
            and summary["winner"] == clients[0].username
            and summary["reason"] == "FIVE_IN_A_ROW"
            and summary["total_moves"] == 9
            and [m["seq"] for m in moves] == list(range(1, 10))
        ):
            res.passed = True
            res.details = f"GET_GAME_LOG returned complete FINISHED/WIN summary and 9 ordered moves for gid={gid}"
        else:
            res.details = f"ok={ok}, summary={summary}, raw={raw}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t1_f4_03(suite):
    res = TestCaseResult("T1-F4-03", "1", "GET_GAME_LOG query by third-party spectator/account")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t1f403", 3)
        gid = suite.play_quick_win(clients[0], clients[1])
        ok, summary, moves, raw = clients[2].get_game_log(gid, timeout=5.0)
        db_moves = suite.db.get_moves(gid)
        wire_tuples = [(m["seq"], m["stone"], m["username"], m["row"], m["col"]) for m in moves]
        db_tuples = [(m[0], m[2], m[5], m[3], m[4]) for m in db_moves]
        if ok and summary and summary["total_moves"] == 9 and wire_tuples == db_tuples:
            res.passed = True
            res.details = f"Non-participant {clients[2].username} queried gid={gid} matching DB 100%"
        else:
            res.details = f"ok={ok}, summary={summary}, raw={raw}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t1_f4_04(suite):
    res = TestCaseResult("T1-F4-04", "1", "GAME_LOG_MOVE fields match DB moves and logs/game_<gid>.log")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t1f404", 2)
        gid = suite.play_quick_win(clients[0], clients[1])
        ok, _, moves, raw = clients[0].get_game_log(gid, timeout=5.0)
        db_moves = suite.db.get_moves(gid)
        _, disk_moves = suite.parse_disk_game_log(gid)
        wire_tuples = [(m["seq"], m["stone"], m["username"], m["row"], m["col"]) for m in moves]
        db_tuples = [(m[0], m[2], m[5], m[3], m[4]) for m in db_moves]
        if ok and len(wire_tuples) == 9 and wire_tuples == db_tuples == disk_moves:
            res.passed = True
            res.details = f"100% 3-way equality across wire GAME_LOG_MOVE, SQLite moves, and logs/game_{gid}.log"
        else:
            res.details = f"ok={ok}, wire={wire_tuples}, db={db_tuples}, disk={disk_moves}, raw={raw}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t1_f4_05(suite):
    res = TestCaseResult("T1-F4-05", "1", "STATS_UPDATE pushed to both connected players + stats consistency")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t1f405", 2)
        gid = suite.play_quick_win(clients[0], clients[1])
        su_x = clients[0].wait_for_stats_update(timeout=1.5)
        su_o = clients[1].wait_for_stats_update(timeout=1.5)
        ux = suite.db.get_user(clients[0].username)
        uo = suite.db.get_user(clients[1].username)
        # Always verify updated stats via GET_LEADERBOARD and re-LOGIN (and validate STATS_UPDATE strictly if pushed)
        ok_lb, _, rows, _ = clients[0].get_leaderboard(limit=500, offset=0)
        by_name = {r["username"]: r for r in rows}
        clients[0].close()
        c_relogin = suite.make_client("T1F405_re")
        ok_re, re_resp = c_relogin.login(clients[0].username, "Pass123!")
        c_relogin.close()

        su_ok = True
        if su_x is not None and ux:
            su_ok = su_ok and (su_x == (ux[0], ux[4], ux[5], ux[6], ux[7]))
        if su_o is not None and uo:
            su_ok = su_ok and (su_o == (uo[0], uo[4], uo[5], uo[6], uo[7]))
        rx_lb = by_name.get(clients[0].username)
        ro_lb = by_name.get(clients[1].username)
        if (
            su_ok and ok_lb and ok_re and len(re_resp) >= 7
            and re_resp[3:7] == ["3", "1", "0", "0"]
            and rx_lb and (rx_lb["points"], rx_lb["wins"], rx_lb["draws"], rx_lb["losses"]) == (3, 1, 0, 0)
            and ro_lb and (ro_lb["points"], ro_lb["wins"], ro_lb["draws"], ro_lb["losses"]) == (0, 0, 0, 1)
        ):
            res.passed = True
            res.details = f"Stats verified (STATS_UPDATE X={su_x}, O={su_o}; re-LOGIN & leaderboard match SQLite)"
        else:
            res.details = f"su_x={su_x}, su_o={su_o}, ok_lb={ok_lb}, re_resp={re_resp}, rx_lb={rx_lb}, ro_lb={ro_lb}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)
