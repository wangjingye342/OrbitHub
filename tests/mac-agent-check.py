"""Offline checks for the Mac voice diagnostic. Never open the actual home."""
from contextlib import closing, redirect_stdout
from io import StringIO
from pathlib import Path
import runpy
import sqlite3
import tempfile
import time
from unittest.mock import patch

TOOL = Path(__file__).resolve().parents[1] / "tools" / "mac-agent-check.py"
CHECK = runpy.run_path(str(TOOL))
SECRET = "SYNTHETIC_PRIVATE"
NOW = int(time.time())


def invoke(home, *args, code=0):
    output = StringIO()
    connect = sqlite3.connect
    violations = []

    def audit(action, table, field, _database, _trigger):
        if action == sqlite3.SQLITE_READ and table in {
                "thread_turns", "threads", "thread_spawn_edges", "conversation_summaries"}:
            if field in {"title", "name", "prompt", "answer", "conversation_id"} or (
                    not args and field not in {"", "ROWID"}):
                violations.append("unexpected data lookup")
                return sqlite3.SQLITE_DENY
        return sqlite3.SQLITE_OK

    def open_checked(filename, **kwargs):
        assert kwargs["uri"] and filename.startswith(home.as_uri() + "/")
        assert filename.endswith("?mode=ro&immutable=1")
        db = connect(filename, **kwargs)
        db.set_authorizer(audit)
        return db

    with patch.object(Path, "home", return_value=home), patch.object(
            sqlite3, "connect", open_checked), redirect_stdout(output):
        assert CHECK["main"](list(args)) == code
    assert not violations
    result = output.getvalue()
    for hidden in (SECRET, str(home), str(NOW), ".sqlite", ".gemini", ".codex"):
        assert hidden not in result
    return result


def fixture(root, index):
    path = root / CHECK["SOURCES"][index][1]
    path.parent.mkdir(parents=True, exist_ok=True)
    return path


def snapshot(root):
    return {p: (p.stat().st_mtime_ns, p.read_bytes()) for p in root.rglob("*")
            if p.is_file() and not p.is_symlink()}


def test_sources(home):
    assert invoke(home).count("未找到") == 5 and not list(home.iterdir())
    for args in (("--recent", "0"), ("--recent", "16"), ("--recent", SECRET), ("--path", SECRET)):
        invoke(home, *args, code=2)
    history, state, app, ide, cli = (fixture(home, i) for i in range(5))
    with closing(sqlite3.connect(history, isolation_level=None)) as db:
        db.execute("""CREATE TABLE thread_turns(thread_id,turn_id,status,completed_at,
                   final_agent_item_id,root_turn_id,rollout_end_ordinal,started_at,prompt,answer)""")
        for n in range(7):
            tid = SECRET + str(n)
            db.execute("INSERT INTO thread_turns VALUES(?,?,?,?,?,?,?,?,?,?)", (
                tid, tid, "inProgress" if n == 5 else "completed",
                None if n == 5 else NOW-3600 if n == 6 else NOW*1000,
                None if n == 4 else SECRET, None if n == 4 else SECRET if n == 2 else tid,
                None, NOW, SECRET, SECRET))
    with closing(sqlite3.connect(state, isolation_level=None)) as db:
        db.execute("""CREATE TABLE threads(id PRIMARY KEY,source,archived,agent_path,name,title)""")
        db.execute("CREATE TABLE thread_spawn_edges(child_thread_id PRIMARY KEY)")
        for n, path in enumerate(("/root", "", "/root/worker", "")):
            db.execute("INSERT INTO threads VALUES(?,?,?,?,?,?)", (
                SECRET + str(n), "subagent" if n == 2 else "desktop", int(n == 3), path, SECRET, SECRET))
        db.execute("INSERT INTO thread_spawn_edges VALUES(?)", (SECRET + "2",))

    with closing(sqlite3.connect(app, isolation_level=None)) as db:
        db.execute("""CREATE TABLE conversation_summaries(conversation_id,status,
                   not_fully_idle,killed,last_modified_time,last_user_input_step_index,
                   parent_conversation_id,title)""")
        for i, stamp in enumerate((NOW, NOW*1000, NOW*10**6, NOW*10**9, NOW-3600)):
            db.execute("INSERT INTO conversation_summaries VALUES(?,?,?,?,?,?,?,?)", (
                SECRET, "CASCADE_RUN_STATUS_IDLE", int(i == 1), 0, stamp,
                None if i == 3 else 0, SECRET if i == 2 else "", SECRET))
    with closing(sqlite3.connect(ide, isolation_level=None)) as db:
        db.execute("""CREATE TABLE conversation_summaries(conversation_id,status,
                   not_fully_idle,killed,last_modified_time,last_user_input_time,nesting_depth)""")
        db.execute("""INSERT INTO conversation_summaries
                   VALUES(?, 'CASCADE_RUN_STATUS_RUNNING',0,0,datetime('now'),?,0)""", (SECRET, NOW))
    with closing(sqlite3.connect(cli, isolation_level=None)) as db:
        db.execute("CREATE TABLE conversation_summaries(conversation_id,title)")

    before = snapshot(home)
    default = invoke(home)
    assert default.count("结构兼容") == 4 and "缺少必要表或列" in default
    assert "未查询任务" in default and "显式根路径" not in default
    result = invoke(home, "--recent", "5")
    for value in ("完成 5", "根回合不同 1", "显式根路径 1", "有父线程 1", "归档 1",
                  "来源为子任务 1", "完成但无最终标记 1", "近期开始未写结束时间 1",
                  "无索引且无法确认根 1", "Antigravity App · 主会话 3 · 子会话 1",
                  "主会话完全空闲 2", "主会话无轮次信息 1", "Antigravity IDE · 主会话 1"):
        assert value in result, value
    assert snapshot(home) == before

    # An unusable state database must not suppress other clients or expose errors.
    state.write_bytes(SECRET.encode() * 100)
    result = invoke(home, "--recent", "1")
    assert "快照不可读" in result and "线程关联不可用" in result and "主会话 3" in result
    cli.unlink()
    with closing(sqlite3.connect(cli)) as db:
        db.execute("CREATE VIEW conversation_summaries AS SELECT 'SYNTHETIC_PRIVATE' AS title")
    assert "缺少必要表或列" in invoke(home, "--recent", "5")
    cli.unlink()
    try:
        cli.symlink_to(app)
    except OSError:
        pass  # Some Windows accounts cannot create symlinks.
    else:
        assert "链接，已跳过" in invoke(home)


def test_immutable(home):
    path = fixture(home, 0)
    with closing(sqlite3.connect(path, isolation_level=None)) as db:
        assert db.execute("PRAGMA journal_mode=WAL").fetchone()[0] == "wal"
        db.execute("CREATE TABLE thread_turns(thread_id,turn_id,status,completed_at,final_agent_item_id)")
        db.execute("PRAGMA wal_checkpoint(TRUNCATE)")
        db.execute("INSERT INTO thread_turns VALUES(?,?,'completed',?,?)", (SECRET, SECRET, NOW, SECRET))
        before = snapshot(home)
        assert "快照可能滞后" in invoke(home, "--recent", "5")
        assert snapshot(home) == before
    # Even a closed WAL-mode database must not acquire new -shm/-wal files.
    before = snapshot(home)
    assert "完成 1" in invoke(home, "--recent", "5")
    assert snapshot(home) == before


def test_turn_metadata(home):
    with closing(sqlite3.connect(fixture(home, 0), isolation_level=None)) as db:
        db.execute("""CREATE TABLE thread_turns(thread_id,turn_id,status,completed_at,
                   final_agent_item_id,started_at)""")
        for factor in (1, 1000, 10**6, 10**9):
            for stamp in (NOW * factor, str(NOW * factor), str((NOW - 3600) * factor)):
                db.execute("INSERT INTO thread_turns VALUES(?,?,'completed',?,?,?)",
                           (SECRET, SECRET, stamp, SECRET, NOW))
        db.execute("INSERT INTO thread_turns VALUES(?,?,'inProgress',NULL,NULL,?)",
                   (SECRET, SECRET, str(NOW * 10**9)))
    with closing(sqlite3.connect(fixture(home, 2), isolation_level=None)) as db:
        db.execute("""CREATE TABLE conversation_summaries(conversation_id,status,not_fully_idle,
                   killed,last_modified_time,last_user_input_step_index,last_user_input_time,nesting_depth)""")
        for step, entered in ((-1, None), ("-2", None), (-1, 0), (-1, NOW), (0, None), (None, NOW)):
            db.execute("INSERT INTO conversation_summaries VALUES(?,'CASCADE_RUN_STATUS_IDLE',0,0,?,?,?,0)",
                       (SECRET, NOW, step, entered))
    result = invoke(home, "--recent", "5")
    assert "完成 8 ·" in result and "近期开始未写结束时间 1" in result
    assert "主会话 6 ·" in result and "主会话无轮次信息 3" in result


def test_untrusted_json_index(home):
    # Model a json_extract implementation without SQLITE_INNOCUOUS even
    # when the interpreter has a newer, compatible built-in implementation.
    connect = sqlite3.connect

    def legacy(*args, **kwargs):
        db = connect(*args, **kwargs)
        db.create_function("json_extract", 2, lambda *args: None, deterministic=True)
        return db

    with closing(legacy(fixture(home, 1))) as db:
        db.execute("CREATE TABLE threads(id,archived,source)")
        db.execute(f"CREATE INDEX {SECRET} ON threads(json_extract(source,'$.type'))")
    before = snapshot(home)
    with patch.object(sqlite3, "connect", legacy):
        result = invoke(home)
        assert "SQLite" in result and "/usr/bin/python3 -B tools/mac-agent-check.py" in result
        assert "结构兼容" not in result and "unsafe use" not in result
    assert snapshot(home) == before


with tempfile.TemporaryDirectory(prefix="OrbitHub agent check # ") as tmp:
    root = Path(tmp)
    test_sources(root)
    test_immutable(root / "WAL")
    test_turn_metadata(root / "units")
    test_untrusted_json_index(root / "legacy")

print("Synthetic Mac source diagnostics, anonymous counts and immutable snapshots passed.")
