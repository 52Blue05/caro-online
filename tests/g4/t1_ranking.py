import time
from g4.support import TestCaseResult


def case_t1_f3_01(suite):
    res = TestCaseResult("T1-F3-01", "1", "Leaderboard reflects single match win (+3 vs 0)")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t1f301", 2)
        a, b = clients
        suite.play_quick_win(a, b)
        db_rows = suite.db.get_leaderboard_all()
        ok, meta, rows, raw = a.get_leaderboard(limit=len(db_rows) + 10, offset=0)
        by_name = {r["username"]: r for r in rows}
        ra, rb = by_name.get(a.username), by_name.get(b.username)
        wire_tuples = [(r["username"], r["points"], r["wins"], r["draws"], r["losses"]) for r in rows]
        if (
            ok and meta["total"] == len(db_rows) and wire_tuples == db_rows
            and ra and rb and ra["rank"] < rb["rank"]
            and (ra["points"], ra["wins"], ra["draws"], ra["losses"]) == (3, 1, 0, 0)
            and (rb["points"], rb["wins"], rb["draws"], rb["losses"]) == (0, 0, 0, 1)
        ):
            res.passed = True
            res.details = f"Leaderboard matches SQLite ({len(db_rows)} rows), {a.username} rank {ra['rank']} < {b.username} rank {rb['rank']}"
        else:
            res.details = f"ok={ok}, meta={meta}, ra={ra}, rb={rb}, raw={raw}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t1_f3_02(suite):
    res = TestCaseResult("T1-F3-02", "1", "Leaderboard reflects draw (+1/+1) & cumulative stats across matches")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t1f302", 3)
        a, b, c = clients
        # A wins vs B -> A(3,1,0,0), B(0,0,0,1)
        suite.play_quick_win(a, b)
        # A draws B -> A(4,1,1,0), B(1,0,1,1)
        gid2, pX, pO = suite.start_match(a, b)
        pX.offer_draw(gid2)
        pO.wait_for_msg("OFFER_DRAW", ref_id=gid2, timeout=3.0)
        pO.respond_draw(gid2, accept=True)
        pX.wait_for_game_over(gid2, timeout=4.0)
        pO.wait_for_game_over(gid2, timeout=4.0)
        # C wins vs B -> C(3,1,0,0), B(1,0,1,2)
        suite.play_quick_win(c, b)

        db_rows = suite.db.get_leaderboard_all()
        ok, meta, rows, raw = a.get_leaderboard(limit=len(db_rows) + 10, offset=0)
        by_name = {r["username"]: r for r in rows}
        ra, rc, rb = by_name.get(a.username), by_name.get(c.username), by_name.get(b.username)
        wire_tuples = [(r["username"], r["points"], r["wins"], r["draws"], r["losses"]) for r in rows]
        if (
            ok and wire_tuples == db_rows and ra and rc and rb
            and (ra["points"], ra["wins"], ra["draws"], ra["losses"]) == (4, 1, 1, 0)
            and (rc["points"], rc["wins"], rc["draws"], rc["losses"]) == (3, 1, 0, 0)
            and (rb["points"], rb["wins"], rb["draws"], rb["losses"]) == (1, 0, 1, 2)
            and ra["rank"] < rc["rank"] < rb["rank"]
        ):
            res.passed = True
            res.details = "Cumulative stats A(4,1,1,0) < C(3,1,0,0) < B(1,0,1,2) verified on wire & SQLite"
        else:
            res.details = f"ok={ok}, ra={ra}, rc={rc}, rb={rb}, raw={raw}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t1_f3_03(suite):
    res = TestCaseResult("T1-F3-03", "1", "Tie-break rule 1: equal points, higher wins ranks higher")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t1f303", 3)
        # Name w1 alphabetically AFTER d3 so only wins tie-break puts w1 ahead!
        # Wait: create specific usernames to enforce alphabetical disadvantage on w1
        for cl in clients:
            cl.close()
        clients = []
        w1 = suite.make_client("W1")
        d3 = suite.make_client("D3")
        sp = suite.make_client("SP")
        clients = [w1, d3, sp]
        for cl, uname in ((w1, "t1f303_z_w1"), (d3, "t1f303_a_d3"), (sp, "t1f303_m_sp")):
            assert cl.register(uname, "Pass123!")[0]
            assert cl.login(uname, "Pass123!")[0]
        # W1 gets 1 win (3 pts, 1W) vs SP
        suite.play_quick_win(w1, sp)
        # D3 gets 3 draws (3 pts, 0W, 3D) vs SP
        for _ in range(3):
            gid, pX, pO = suite.start_match(d3, sp)
            pX.offer_draw(gid)
            pO.wait_for_msg("OFFER_DRAW", ref_id=gid, timeout=3.0)
            pO.respond_draw(gid, accept=True)
            pX.wait_for_game_over(gid, timeout=4.0)
            pO.wait_for_game_over(gid, timeout=4.0)

        db_rows = suite.db.get_leaderboard_all()
        ok, _, rows, raw = w1.get_leaderboard(limit=len(db_rows) + 10, offset=0)
        by_name = {r["username"]: r for r in rows}
        rw, rd = by_name.get(w1.username), by_name.get(d3.username)
        if ok and rw and rd and rw["points"] == 3 and rd["points"] == 3 and rw["wins"] == 1 and rd["wins"] == 0 and rw["rank"] < rd["rank"]:
            res.passed = True
            res.details = f"{w1.username} (3pts,1W,rank={rw['rank']}) beat {d3.username} (3pts,0W,3D,rank={rd['rank']})"
        else:
            res.details = f"ok={ok}, rw={rw}, rd={rd}, raw={raw}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t1_f3_04(suite):
    res = TestCaseResult("T1-F3-04", "1", "Tie-break rule 2: equal points and wins, username ASC")
    t0 = time.time()
    clients = []
    try:
        a = suite.make_client("Alpha")
        z = suite.make_client("Zulu")
        sp = suite.make_client("Spar")
        clients = [a, z, sp]
        for cl, uname in ((a, "t1f304_alpha_tb"), (z, "t1f304_zulu_tb"), (sp, "t1f304_spar")):
            assert cl.register(uname, "Pass123!")[0]
            assert cl.login(uname, "Pass123!")[0]
        suite.play_quick_win(a, sp)
        suite.play_quick_win(z, sp)
        db_rows = suite.db.get_leaderboard_all()
        ok, _, rows, raw = a.get_leaderboard(limit=len(db_rows) + 10, offset=0)
        by_name = {r["username"]: r for r in rows}
        ra, rz = by_name.get(a.username), by_name.get(z.username)
        if ok and ra and rz and ra["points"] == rz["points"] == 3 and ra["wins"] == rz["wins"] == 1 and ra["rank"] < rz["rank"]:
            res.passed = True
            res.details = f"{a.username} (rank={ra['rank']}) < {z.username} (rank={rz['rank']}) via username ASC"
        else:
            res.details = f"ok={ok}, ra={ra}, rz={rz}, raw={raw}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)


def case_t1_f3_05(suite):
    res = TestCaseResult("T1-F3-05", "1", "Leaderboard pagination (limit=2, offset=0 then offset=2)")
    t0 = time.time()
    clients = []
    try:
        clients = suite.reg_and_login("t1f305", 5)
        db_rows = suite.db.get_leaderboard_all()
        ok1, m1, r1, raw1 = clients[0].get_leaderboard(limit=2, offset=0)
        ok2, m2, r2, raw2 = clients[0].get_leaderboard(limit=2, offset=2)
        t1_tuples = [(r["username"], r["points"], r["wins"], r["draws"], r["losses"]) for r in r1]
        t2_tuples = [(r["username"], r["points"], r["wins"], r["draws"], r["losses"]) for r in r2]
        if (
            ok1 and ok2 and m1["total"] == m2["total"] == len(db_rows) and len(db_rows) >= 5
            and [r["rank"] for r in r1] == [1, 2]
            and [r["rank"] for r in r2] == [3, 4]
            and t1_tuples == db_rows[0:2]
            and t2_tuples == db_rows[2:4]
        ):
            res.passed = True
            res.details = f"Page 1 (ranks 1,2) & Page 2 (ranks 3,4) match SQLite total={m1['total']}"
        else:
            res.details = f"m1={m1}, r1={r1}, m2={m2}, r2={r2}, raw1={raw1}, raw2={raw2}"
    except Exception as e:
        res.details = f"Exception: {e}"
    finally:
        for cl in clients:
            cl.close()
    suite.record(res, t0)
