"""Exercise the native desktop event reader against synthetic SQLite metadata only."""
import ctypes as c
from contextlib import closing, contextmanager
from pathlib import Path
import shutil
import sqlite3
import subprocess
import sys
import tempfile
import time


SOURCE = Path(__file__).resolve().parents[1] / "shared" / "agent_events.cpp"
RUNNING = "CASCADE_RUN_STATUS_RUNNING"
IDLE = "CASCADE_RUN_STATUS_IDLE"


@contextmanager
def native(folder):
    if sys.platform == "win32":
        compiler, flags, file = "g++", ["-shared", "-static"], "events.dll"
    elif sys.platform == "darwin":
        compiler, flags, file = "clang++", ["-dynamiclib", "-lsqlite3"], "events.dylib"
    else:
        compiler, flags, file = "g++", ["-shared", "-fPIC", "-lsqlite3"], "events.so"
    binary = folder / file
    subprocess.run([compiler, "-std=c++17", "-O2", str(SOURCE), *flags, "-o", str(binary)],
                   cwd=folder, check=True)
    api = c.CDLL(str(binary))
    try:
        api.oh_agents_open.argtypes = [c.c_char_p]
        api.oh_agents_open.restype = c.c_void_p
        api.oh_agents_close.argtypes = [c.c_void_p]
        api.oh_agents_close.restype = None
        api.oh_agents_poll.argtypes = [c.c_void_p, c.c_int] + [c.POINTER(c.c_char)] * 4
        api.oh_agents_poll.restype = c.c_int
        yield api
    finally:
        if sys.platform == "win32":
            # Release the image before TemporaryDirectory removes the DLL.
            import _ctypes
            _ctypes.FreeLibrary(api._handle)


@contextmanager
def watch(api, home):
    handle = api.oh_agents_open(str(home).encode("utf-8"))
    assert handle

    def poll(titles=True):
        buffers = [c.create_string_buffer(b"?" * n + b"!") for n in (32, 32, 512, 160)]
        result = api.oh_agents_poll(handle, int(titles), *buffers)
        assert result in (-1, 0, 1)
        assert all(b"\0" in b.raw[:-2] and b.raw[-2:] == b"!\0" for b in buffers)
        if result != 1:
            assert all(b.value == b"" for b in buffers)
            return result
        return tuple(b.value.decode("utf-8") for b in buffers)

    try:
        yield poll
    finally:
        api.oh_agents_close(handle)


@contextmanager
def locked(path):
    # Use a separate process: Python and the app can link different sqlite
    # builds, and POSIX record locks otherwise belong to the same process.
    script = """
import sqlite3, sys
db = sqlite3.connect(sys.argv[1])
db.execute('BEGIN EXCLUSIVE')
print('ready', flush=True)
sys.stdin.read()
db.close()
"""
    with subprocess.Popen([sys.executable, "-I", "-B", "-c", script, str(path)],
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as child:
        try:
            assert child.stdout.readline().strip() == b"ready"
            yield
        finally:
            child.stdin.close()
            child.wait(timeout=15)


def codex(db, thread, turn, status="completed", final="output-id", when=None):
    db.execute("INSERT INTO thread_turns VALUES (?,?,?,?,?)",
               (thread, turn, status, when if when is not None else int(time.time()), final))


def gravity(db, thread, step, status=IDLE, *, pending=0, killed=0, parent="", depth=0,
            age=0, title="测试对话"):
    db.execute("""INSERT OR REPLACE INTO conversation_summaries
        VALUES (?, ?, ?, ?, ?, datetime('now', ?), ?, ?, ?)""",
               (thread, status, pending, killed, step, f"-{age} seconds", title, parent, depth))


def test_codex(api, home):
    base = home / ".codex"
    base.mkdir(parents=True)
    state = base / "state_5.sqlite"
    turns = base / "thread_history_1.sqlite"
    with watch(api, home) as poll:
        assert poll() == -1 and not list(base.iterdir())
        with closing(sqlite3.connect(turns, isolation_level=None)) as db:
            db.execute("""CREATE TABLE thread_turns(thread_id, turn_id, status,
                        completed_at INTEGER, final_agent_item_id)""")
            codex(db, "a", "history")
            assert poll() == -1 and not state.exists()
            with closing(sqlite3.connect(state, isolation_level=None)) as meta:
                meta.execute("""CREATE TABLE threads(id PRIMARY KEY, archived, agent_path,
                              source, name, title DEFAULT 'PRIVATE FIRST MESSAGE')""")
                meta.executemany("INSERT INTO threads(id, archived, agent_path, source, name) VALUES(?,?,?,?,?)", [
                    ("a", 0, None, "desktop", "设计复查"), ("b", 0, "", "desktop", None),
                    ("child", 0, "worker", "desktop", "child"), ("nested", 0, "", "subagent", "nested"),
                    ("hidden", 1, "", "desktop", "archived")])
                assert poll() == 0  # silent initial snapshot
                for key in ("hidden", "child", "nested"):
                    codex(db, key, key)
                codex(db, "a", "cancel", "cancelled")
                codex(db, "a", "stale", when=int(time.time()) - 180)
                codex(db, "a", "skew", when=int(time.time()) + 180)
                codex(db, "a", "partial", final=None)
                assert poll() == 0
                db.execute("UPDATE thread_turns SET final_agent_item_id='out' WHERE turn_id='partial'")
                assert poll() == ("codex", "complete", "设计复查", "partial")
                assert poll() == 0
                codex(db, "a", "ok", when=int(time.time() * 1000))
                codex(db, "a", "failed", "failed", None)
                codex(db, "b", "unnamed")
                assert poll() == ("codex", "complete", "设计复查", "ok")
                assert poll(False) == ("codex", "failed", "", "failed")  # queued before opt-out
                assert poll() == ("codex", "complete", "", "unnamed")  # never read the first prompt
                codex(db, "a", "ok")
                assert poll() == 0
                codex(db, "a", "private")
                assert poll(False) == ("codex", "complete", "", "private")
                assert poll() == 0
                # One blocked poll and delayed metadata must not consume a completed turn.
                codex(db, "late", "retry")
                assert poll() == 0
                meta.execute("INSERT INTO threads VALUES('late',0,'','desktop','更新',NULL)")
                with locked(state):
                    assert poll() == -1
                assert poll() == ("codex", "complete", "更新", "retry")
                assert poll() == 0
    before = (turns.read_bytes(), state.read_bytes())
    with watch(api, home) as poll:
        assert poll() == poll() == 0  # re-enabling does not replay history
    assert before == (turns.read_bytes(), state.read_bytes())


def test_antigravity(api, home):
    base = home / ".gemini" / "antigravity"
    base.mkdir(parents=True)
    with closing(sqlite3.connect(base / "conversation_summaries.db", isolation_level=None)) as db:
        with watch(api, home) as poll:
            db.execute("CREATE TABLE unrelated(id)")
            assert poll() == -1
            db.execute("""CREATE TABLE conversation_summaries(conversation_id PRIMARY KEY, status,
                not_fully_idle, killed, last_user_input_step_index, last_modified_time, title,
                parent_conversation_id, nesting_depth)""")
            gravity(db, "r", 3, RUNNING)
            gravity(db, "old", 8)
            assert poll() == 0
            gravity(db, "r", 3, pending=1)
            assert poll() == 0
            gravity(db, "r", 3)
            assert poll() == ("antigravity", "complete", "测试对话", "r:3")
            assert poll() == 0
            # Background work can toggle running again for a completed step.
            for thread, step in (("r", 3), ("old", 8)):
                gravity(db, thread, step, RUNNING)
                assert poll() == 0
                gravity(db, thread, step)
                assert poll() == 0
            gravity(db, "r", 4)  # a complete turn between polls
            assert poll(False) == ("antigravity", "complete", "", "r:4")
            assert poll() == 0
            gravity(db, "r", 5, RUNNING)
            gravity(db, "child", 1, RUNNING, parent="r")
            gravity(db, "nested", 1, RUNNING, depth=1)
            assert poll() == 0
            gravity(db, "r", 5, killed=1)
            gravity(db, "child", 1, parent="r")
            gravity(db, "nested", 1, depth=1)
            gravity(db, "old", 9, age=180)
            assert poll() == 0
            gravity(db, "r", 5, RUNNING)
            assert poll() == 0
            gravity(db, "r", 5)
            assert poll() == 0  # cancelled step stays silent
            gravity(db, "r", 6, RUNNING)
            assert poll() == 0
            gravity(db, "r", 6)
            with locked(base / "conversation_summaries.db"):
                assert poll() == -1
            assert poll() == ("antigravity", "complete", "测试对话", "r:6")
            assert poll() == 0


def test_batch(api, home):
    # Both sources finish in the same interval. The reader must not mark
    # pending events as delivered until they have actually been queued.
    with watch(api, home) as poll:
        assert poll() == 0
        with closing(sqlite3.connect(home / ".codex/thread_history_1.sqlite", isolation_level=None)) as db:
            for i in range(15):
                codex(db, "a", f"burst-{i}")
        with closing(sqlite3.connect(home / ".gemini/antigravity/conversation_summaries.db",
                                     isolation_level=None)) as db:
            gravity(db, "r", 7)
        expected = [("codex", "complete", "设计复查", f"burst-{i}") for i in range(15)]
        expected.append(("antigravity", "complete", "测试对话", "r:7"))
        actual = [poll() for _ in expected]
        assert actual == expected, actual
        assert poll() == 0


def test_rollover(api, home):
    # Two polls can observe distinct turns with the same second timestamp,
    # including immediately after the reader has evicted older IDs.
    with watch(api, home) as poll:
        assert poll() == 0
        stamp = int(time.time())
        with closing(sqlite3.connect(home / ".codex/thread_history_1.sqlite")) as db:
            for batch in range(3):
                keys = [f"roll-{batch}-{i}" for i in range(200)]
                with db:
                    for key in keys:
                        codex(db, "a", key, when=stamp)
                for key in keys:
                    assert poll(False) == ("codex", "complete", "", key)
                assert poll() == 0
            with db:
                codex(db, "a", "roll-2-199", when=stamp)
                codex(db, "a", "roll-next", when=stamp)
            assert poll(False) == ("codex", "complete", "", "roll-next")
            assert poll() == 0


with tempfile.TemporaryDirectory(prefix="OrbitHub event tests ") as tmp:
    root = Path(tmp)
    with native(root) as api:
        assert not api.oh_agents_open(None) and not api.oh_agents_open(b"")
        test_codex(api, root / "用户 甲")
        test_antigravity(api, root / "用户 乙")
        shutil.copytree(root / "用户 乙/.gemini", root / "用户 甲/.gemini")
        test_batch(api, root / "用户 甲")
        test_rollover(api, root / "用户 甲")
print("Synthetic Codex and Antigravity event checks passed.")
