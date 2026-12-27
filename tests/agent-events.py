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
        api.oh_agents_sources.argtypes = [c.c_void_p]
        api.oh_agents_sources.restype = c.c_int
        api.oh_agents_gravity_sources.argtypes = [c.c_void_p]
        api.oh_agents_gravity_sources.restype = c.c_int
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

    poll.sources = lambda: api.oh_agents_sources(handle)
    poll.clients = lambda: api.oh_agents_gravity_sources(handle)
    try:
        yield poll
    finally:
        api.oh_agents_close(handle)


@contextmanager
def locked(path):
    # Use a separate process: Python and the app can link different sqlite
    # builds, and POSIX record locks otherwise belong to the same process.
    # Close the fixture writer before handing the file to this process.
    # With Apple's system Python, leaving that extra handle in the reader
    # process can produce SQLITE_IOERR_LOCK (EBADF) even after unlock.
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
                assert poll() == 0 and poll.sources() == 1  # silent initial snapshot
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
                meta.close()
                with locked(state):
                    assert poll() == -1
                assert poll() == ("codex", "complete", "更新", "retry")
                assert poll() == 0
    before = (turns.read_bytes(), state.read_bytes())
    with watch(api, home) as poll:
        assert poll() == poll() == 0  # re-enabling does not replay history
    assert before == (turns.read_bytes(), state.read_bytes())


def test_codex_followups(api, home):
    # A desktop chat can have terminal root turns but no threads row at
    # all. Do not confuse that case with an archived, child or unknown turn.
    base = home / ".codex"
    base.mkdir(parents=True)
    state = base / "state_5.sqlite"
    with watch(api, home) as poll, closing(sqlite3.connect(
            base / "thread_history_1.sqlite", isolation_level=None)) as db, closing(
            sqlite3.connect(state, isolation_level=None)) as meta:
        db.execute("""CREATE TABLE thread_turns(thread_id,turn_id,status,
            completed_at INTEGER,final_agent_item_id,root_turn_id,rollout_end_ordinal)""")
        meta.execute("CREATE TABLE threads(id PRIMARY KEY,archived,source,title)")
        meta.execute("CREATE TABLE thread_spawn_edges(child_thread_id PRIMARY KEY)")
        assert poll() == 0 and poll.sources() == 1

        def write(thread, turn, root=None, status="completed", final="out", end=3):
            db.execute("INSERT INTO thread_turns VALUES(?,?,?,?,?,?,?)",
                       (thread, turn, status, int(time.time()), final, turn if root is None else root, end))

        meta.executemany("INSERT INTO threads VALUES(?,?,?,?)", [
            ("a", 0, "desktop", "PRIVATE"), ("archived", 1, "desktop", "PRIVATE"),
            ("sub", 0, "subagent", "PRIVATE"), ("known-child", 0, "desktop", "PRIVATE")])
        meta.execute("INSERT INTO thread_spawn_edges VALUES('spawned')")
        meta.execute("INSERT INTO thread_spawn_edges VALUES('known-child')")
        write("known-child", "spawn-edge")
        write("a", "first")
        assert poll() == ("codex", "complete", "", "first")
        for i in range(3):
            write("a", f"follow-{i}", status="inProgress", final=None, end=None)
        db.executemany("INSERT INTO thread_turns VALUES ('a',?,'inProgress',NULL,NULL,NULL,NULL)",
                       [(f"other-{i}",) for i in range(300)])
        assert poll() == 0
        for i in range(3):
            key = f"follow-{i}"
            db.execute("""UPDATE thread_turns SET status='completed',completed_at=?,
                final_agent_item_id='out',rollout_end_ordinal=3 WHERE turn_id=?""",
                       (int(time.time()), key))
            assert poll() == ("codex", "complete", "", key)
            assert poll() == 0

        # A separate chat can finish first while the top-level agent is
        # running. Explicit /root metadata does not indicate a subagent.
        meta.execute("ALTER TABLE threads ADD COLUMN agent_path")
        for key, path, source in [("main", "/root", "desktop"),
                                  ("side", "", "desktop"),
                                  ("worker", "/root/worker", "desktop"),
                                  ("subroot", "/root", "subagent"),
                                  ("spawnroot", "/root", "desktop")]:
            meta.execute("INSERT INTO threads VALUES(?,0,?,'PRIVATE',?)", (key, source, path))
        meta.execute("INSERT INTO thread_spawn_edges VALUES('spawnroot')")
        write("main", "main-turn", status="inProgress", final=None, end=None)
        for key in ("worker", "subroot", "spawnroot"):
            write(key, key)
        write("main", "worker-turn", root="main-turn")
        write("side", "side-turn")
        assert poll() == ("codex", "complete", "", "side-turn")
        assert poll() == 0
        db.execute("""UPDATE thread_turns SET status='completed', completed_at=?,
            final_agent_item_id='out' WHERE turn_id='main-turn'""", (int(time.time()),))
        assert poll() == ("codex", "complete", "", "main-turn")
        assert poll() == 0

        write("missing", "r1")
        write("missing", "r2")
        write("archived", "bad1")
        write("spawned", "bad2")
        write("missing", "bad3", root="different")
        write("sub", "bad4")
        write("unknown", "bad5", root="")
        write("missing", "bad6", final=None, end=None)
        write("a", "ended-only", final=None)
        assert poll() == 0  # Give name metadata a chance to arrive.
        time.sleep(3.05)
        meta.close()
        with locked(state):
            assert poll() == -1 and poll.sources() == 0
        expected = {"r1", "r2", "ended-only"}
        for titles in [True, False, True]:
            item = poll(titles)
            assert item[:3] == ("codex", "complete", "")
            expected.remove(item[3])
        assert not expected and poll() == 0 and poll.sources() == 1
        with closing(sqlite3.connect(state, isolation_level=None)) as writer:
            writer.execute("INSERT INTO threads VALUES('missing',0,'desktop','PRIVATE',NULL)")
        assert poll() == 0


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
            assert poll.sources() == 2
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
            # A split write may briefly omit the step. Retain the observed
            # long-running task, and never re-announce a settled one.
            gravity(db, "long", 5, RUNNING, age=3600)
            assert poll() == 0
            gravity(db, "long", None, age=3600)
            gravity(db, "r", None)
            assert poll() == 0
            gravity(db, "long", 5, age=3600)
            gravity(db, "r", 3)
            assert poll() == ("antigravity", "complete", "测试对话", "long:5")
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
            db.close()
            with locked(base / "conversation_summaries.db"):
                assert poll() == -1
            assert poll() == ("antigravity", "complete", "测试对话", "r:6")
            assert poll() == 0


def test_antigravity_sources(api, home):
    # Summary stores for App, standalone IDE, and CLI/ACP can coexist.
    # Only metadata is modeled. Deliberately omit title and nesting_depth
    # in the CLI schema to check fallback to parent_conversation_id.
    def connect(folder, extra):
        root = home / ".gemini" / folder
        root.mkdir(parents=True)
        db = sqlite3.connect(root / "conversation_summaries.db", isolation_level=None)
        db.execute("""CREATE TABLE conversation_summaries(conversation_id PRIMARY KEY,
            status, not_fully_idle, killed, last_modified_time, last_user_input_time,
            parent_conversation_id""" + extra + ")")
        return db

    with watch(api, home) as poll, closing(connect("antigravity-ide",
            ", last_user_input_step_index, title")) as ide:
        now = int(time.time())

        def write(thread, step, status=IDLE, modified=None, entered=None, parent="", db=ide):
            db.execute("INSERT OR REPLACE INTO conversation_summaries VALUES(?,?,0,0,?,?,?,?,?)",
                       (thread, status, now if modified is None else modified,
                        now if entered is None else entered, parent, step, "IDE"))

        write("previous", 1)
        write("long", 5, RUNNING, now-3600, now-3600)
        assert poll() == 0
        assert poll.clients() == 2
        now = int(time.time())
        write("first", 0, modified=now * 1000)
        write("child", 0, parent="first")
        write("imported", 2, entered=now-3600)
        assert poll() == ("antigravity", "complete", "IDE", "first:0")
        assert poll() == 0
        for scale in (10**6, 10**9):
            stamp = now * scale
            write("high-res", scale, modified=stamp, entered=stamp)
            assert poll() == ("antigravity", "complete", "IDE", f"high-res:{scale}")
            assert poll() == 0
        write("delayed", None)
        assert poll() == ("antigravity", "complete", "IDE", f"delayed:t{now*1000}")
        write("delayed", 0)
        assert poll() == 0
        write("long", 5, "CASCADE_RUN_STATUS_PENDING", now-3600, now-3600)
        assert poll() == 0
        write("long", 5, IDLE, now-3600, now-3600)
        assert poll() == ("antigravity", "complete", "IDE", "long:5")
        assert poll() == 0
        write("previous", 2, modified=now-300)
        assert poll() == 0 and poll() == 0
        write("previous", 2)
        assert poll() == ("antigravity", "complete", "IDE", "previous:2")
        write("previous", 2, RUNNING, entered=now*1000+125)
        assert poll() == 0
        write("previous", 2, entered=now*1000+125)
        assert poll() == ("antigravity", "complete", "IDE", f"previous:2@{now*1000+125}")
        assert poll() == 0
        # A timestamp alone on a settled idle step can precede a new run.
        write("previous", 2, entered=now*1000+875)
        assert poll() == 0
        write("previous", 3, RUNNING, entered=now*1000+875)
        assert poll() == 0
        write("previous", 3, entered=now*1000+875)
        assert poll() == ("antigravity", "complete", "IDE", "previous:3")
        assert poll() == 0
        with closing(connect("antigravity", ", last_user_input_step_index, title")) as app:
            write("late-history", 1, db=app)
            assert poll() == 0
            assert poll.clients() == 3
            # The same summary can be mirrored in more than one data root.
            now = int(time.time())
            write("shared", 3, db=ide)
            write("shared", 3, db=app)
            assert poll() == ("antigravity", "complete", "IDE", "shared:3")
            assert poll() == 0
            write("from-ide", 1, db=ide)
            app.close()
            with locked(home / ".gemini/antigravity/conversation_summaries.db"):
                assert poll(False) == ("antigravity", "complete", "", "from-ide:1")
                assert poll.clients() == 2
                assert poll() == 0
        with closing(connect("antigravity-cli", "")) as cli:
            assert poll() == 0
            assert poll.clients() == 7
            # The CLI starts after an IPC/locking test and has its own
            # baseline. Never timestamp a new CLI task before that baseline.
            now = int(time.time())
            cli.execute("INSERT INTO conversation_summaries VALUES('old-cli',?,0,0,?,?,'')",
                        (IDLE, now, now-3600))
            assert poll() == 0
            write("ide-first", 3)
            assert poll() == ("antigravity", "complete", "IDE", "ide-first:3")
            cli.execute("INSERT INTO conversation_summaries VALUES('ide-first',?,0,0,?,?,'')",
                        (IDLE, now, now))
            assert poll() == 0
            write("ide-first", 4)
            assert poll() == ("antigravity", "complete", "IDE", "ide-first:4")
            cli.execute("INSERT INTO conversation_summaries VALUES('cli-first',?,0,0,?,?,'')",
                        (IDLE, now, now))
            assert poll() == ("antigravity", "complete", "", f"cli-first:t{now*1000}")
            write("cli-first", 0)
            assert poll() == 0
            # A time-only event may be mirrored into BOTH indexed stores.
            # Both copies of the same step must remain silent.
            with closing(sqlite3.connect(home / ".gemini/antigravity/conversation_summaries.db",
                                        isolation_level=None)) as mirror:
                write("cli-first", 0, db=mirror)
                assert poll() == 0
            write("cli-first", 1)
            assert poll() == ("antigravity", "complete", "IDE", "cli-first:1")
            cli.execute("""INSERT INTO conversation_summaries VALUES(
                'via-cli',?,0,0,datetime('now'),strftime('%Y-%m-%d %H:%M:%S','now')||'.456123+00:00','')""", (IDLE,))
            item = poll()
            assert item[:3] == ("antigravity", "complete", "") and item[3].startswith("via-cli:t")
            assert poll() == 0
        assert not (home / ".gemini/antigravity-backup").exists()


def test_partial_summary(api, home):
    base = home / ".gemini" / "antigravity"
    base.mkdir(parents=True)
    with watch(api, home) as poll, closing(sqlite3.connect(
            base / "conversation_summaries.db", isolation_level=None)) as db:
        db.execute("""CREATE TABLE conversation_summaries(conversation_id PRIMARY KEY,
            status,not_fully_idle,killed,last_modified_time,last_user_input_time,
            last_user_input_step_index,nesting_depth)""")
        now = int(time.time())

        def write(key, step, stamp, status=IDLE, age=0, killed=0):
            db.execute("INSERT OR REPLACE INTO conversation_summaries VALUES(?,?,0,?,?,?,?,0)",
                       (key, status, killed, now-age, stamp, step))

        write("gone", 1, now-600, RUNNING, 600)
        write("index", 1, None, RUNNING, 600)
        write("time", None, now-600, RUNNING, 600)
        write("blank", 0, None)
        write("cancel", 0, None, killed=1)
        write("late", 0, None)
        write("rapid", 1, now)
        assert poll() == 0
        new = int(time.time())
        db.execute("DELETE FROM conversation_summaries WHERE conversation_id='gone'")
        write("blank", 0, new, RUNNING)
        write("late", 0, new)  # idle timestamp backfill alone is not a run
        write("cancel", 0, new, RUNNING)
        write("rapid", None, now, RUNNING)
        write("invalid", -1, None, RUNNING)
        assert poll() == 0
        write("gone", 1, now-600, age=600)
        write("index", None, now-600, age=600)
        write("time", 1, None, age=600)
        write("blank", 0, new)
        write("cancel", 0, new)
        write("rapid", 2, now)
        write("invalid", -1, None)
        expected = {"gone:1", f"blank:0@{new*1000}", "rapid:2"}
        for _ in range(3):
            expected.remove(poll(False)[3])
        assert not expected and poll() == 0
        write("index", 1, now-600, age=600)
        write("time", 1, now-600, age=600)
        assert {poll()[3], poll()[3]} == {"index:1", "time:1"}
        assert poll() == 0


def test_gravity_backfill(api, home):
    base = home / ".gemini" / "antigravity"
    base.mkdir(parents=True)
    with watch(api, home) as poll, closing(sqlite3.connect(
            base / "conversation_summaries.db", isolation_level=None)) as db:
        db.execute("""CREATE TABLE conversation_summaries(conversation_id PRIMARY KEY,
            status,not_fully_idle,killed,last_modified_time,last_user_input_time,
            last_user_input_step_index,nesting_depth)""")
        now = int(time.time())

        def write(key, step, stamp, status=IDLE, age=0, killed=0):
            db.execute("INSERT OR REPLACE INTO conversation_summaries VALUES(?,?,0,?,?,?,?,0)",
                       (key, status, killed, now-age, stamp, step))

        for key in ("done", "cancel", "reused", "active"):
            write(key, 1, now-300)
        assert poll() == 0
        # Some clients write the step before updating its user-input timestamp.
        write("done", 2, now-300)
        write("cancel", 2, now-300, killed=1)
        write("reused", 1, now, RUNNING)
        write("active", 2, now-300, RUNNING, age=300)
        assert poll()[3] == "done:2" and poll() == 0
        write("done", 2, now)
        write("cancel", 2, now)
        write("reused", 1, now)
        # A live observation survives the timestamp correction even if
        # last_modified_time is not refreshed on completion.
        write("active", 2, now, age=300)
        assert {poll()[3], poll()[3]} == {"active:2", f"reused:1@{now*1000}"}
        assert poll() == 0 and poll() == 0
        # An extra indexed turn within the same second is still distinct.
        write("done", 3, now)
        assert poll()[3] == "done:3" and poll() == 0
        write("done", 3, now*1000+55)
        assert poll() == 0 and poll() == 0
        # A real run that reuses an index may follow immediately.
        write("done", 3, now*1000+75, RUNNING)
        assert poll() == 0
        write("done", 3, now*1000+75)
        assert poll()[3] == f"done:3@{now*1000+75}" and poll() == 0


def test_closed_wal(api, home):
    # macOS system SQLite may fail the first schema query if the last
    # writer closed a WAL database and removed both sidecars.
    cod = home / ".codex"
    app = home / ".gemini" / "antigravity"
    for folder in (cod, app):
        folder.mkdir(parents=True)
    history, state = cod / "thread_history_1.sqlite", cod / "state_5.sqlite"
    summaries = app / "conversation_summaries.db"

    @contextmanager
    def writer(path):
        with closing(sqlite3.connect(path, isolation_level=None)) as db:
            yield db
            assert db.execute("PRAGMA wal_checkpoint(TRUNCATE)").fetchone() == (0, 0, 0)
        # Apple SQLite may retain an empty WAL and SHM on close. Build
        # the sidecar-free fixture only in this synthetic test directory.
        wal = Path(str(path) + "-wal")
        assert not wal.exists() or wal.stat().st_size == 0
        for suffix in ("-wal", "-shm"):
            sidecar = Path(str(path) + suffix)
            if sidecar.exists():
                sidecar.unlink()

    for path, schema in [
        (history, "thread_turns(thread_id,turn_id,status,completed_at,final_agent_item_id)"),
        (state, "threads(id PRIMARY KEY,archived,source,agent_path)"),
        (summaries, """conversation_summaries(conversation_id PRIMARY KEY,status,
                       not_fully_idle,killed,last_user_input_step_index,last_modified_time,
                       title,parent_conversation_id,nesting_depth)"""),
    ]:
        with writer(path) as db:
            assert db.execute("PRAGMA journal_mode=WAL").fetchone() == ("wal",)
            db.execute("CREATE TABLE " + schema)
            if path == state:
                db.execute("INSERT INTO threads VALUES('main',0,'desktop','/root')")
            elif path == history:
                codex(db, "main", "old")
            else:
                gravity(db, "r", 0)

    def files():
        return {p: (p.stat().st_mtime_ns, p.read_bytes()) for p in home.rglob("*") if p.is_file()}

    with watch(api, home) as poll:
        before = files()
        assert len(before) == 3 and poll() == 0 and poll.sources() == 3
        assert files() == before
        for i, scale in enumerate([1, 1000, 10**6, 10**9]):
            with writer(history) as db:
                stamp = int(time.time()) * scale
                codex(db, "main", f"turn-{i}", when=str(stamp) if i == 0 else stamp)
            before = files()
            assert poll(False) == ("codex", "complete", "", f"turn-{i}")
            assert poll() == 0 and files() == before
        with writer(summaries) as db:
            db.execute("PRAGMA wal_autocheckpoint=0")
            gravity(db, "r", 1, RUNNING)
            assert poll() == 0 and poll.clients() == 1
            gravity(db, "r", 1, pending=1)
            assert poll() == 0
            gravity(db, "r", 1)
            assert poll(False) == ("antigravity", "complete", "", "r:1")
            gravity(db, "r", 2)
        before = files()
        assert poll(False) == ("antigravity", "complete", "", "r:2")
        assert poll() == 0 and files() == before
        # Sidecars indicate a possible live writer. Never ignore them to
        # surface a stale completion from the main file.
        journal = Path(str(summaries) + "-journal")
        journal.write_bytes(b"")
        before = files()
        assert poll() == 0 and files() == before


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
        assert poll.sources() == 3
        assert actual == expected, actual
        assert poll() == 0


def test_rollover(api, home):
    # Two polls can observe distinct turns with the same second timestamp,
    # even in a burst that exceeds the old fixed 512-ID cache.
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
        test_codex_followups(api, root / "后续回合")
        test_codex(api, root / "用户 甲")
        test_antigravity(api, root / "用户 乙")
        test_antigravity_sources(api, root / "多来源")
        test_partial_summary(api, root / "分段摘要")
        test_gravity_backfill(api, root / "补写时间")
        if sys.platform == "darwin":
            test_closed_wal(api, root / "已关闭 # 100% ? 数据库")
        shutil.copytree(root / "用户 乙/.gemini", root / "用户 甲/.gemini")
        test_batch(api, root / "用户 甲")
        test_rollover(api, root / "用户 甲")
print("Synthetic Codex and Antigravity event checks passed.")
