#!/usr/bin/env python3
"""Read-only, approximate Mac voice-source diagnostics. Python 3 stdlib only.

Default: check known files and schema, never task rows. --recent N adds SQL
counts for the last N minutes. No arbitrary paths, dumps, prompts, conversation
names, IDs, log messages or individual timestamps are returned. SQLite may
compare IDs internally for equality/joins, but only counts leave the query.
Never create, lock, checkpoint or repair a source database or its sidecars.
"""
import sqlite3
import stat
import sys
import time
from contextlib import closing
from pathlib import Path


SOURCES = (
    ("Codex 回合", ".codex/thread_history_1.sqlite", "thread_turns"),
    ("Codex 线程", ".codex/state_5.sqlite", "threads"),
    ("Antigravity App", ".gemini/antigravity/conversation_summaries.db", "conversation_summaries"),
    ("Antigravity IDE", ".gemini/antigravity-ide/conversation_summaries.db", "conversation_summaries"),
    ("Antigravity CLI", ".gemini/antigravity-cli/conversation_summaries.db", "conversation_summaries"),
)
REQUIRED = {
    "thread_turns": {"thread_id", "turn_id", "status", "completed_at", "final_agent_item_id"},
    "threads": {"id", "archived", "source"},
    "conversation_summaries": {"conversation_id", "status", "not_fully_idle", "killed", "last_modified_time"},
}
USAGE = "python3 -B tools/mac-agent-check.py [--recent N]  N 取 1 至 15 分钟"


def snapshot(path):
    # immutable avoids writes to -shm/-wal, which mode=ro alone cannot guarantee.
    return path.as_uri() + "?mode=ro&immutable=1"


def connection(path):
    db = sqlite3.connect(snapshot(path), uri=True, timeout=0.15)
    try:
        db.execute("PRAGMA query_only=ON")
        db.execute("PRAGMA trusted_schema=OFF")
        db.execute("PRAGMA temp_store=MEMORY")
        # Bound full scans and joins on busy or unusually large databases.
        deadline = time.monotonic() + 1.0
        budget = iter(range(3000))
        db.set_progress_handler(lambda: time.monotonic() > deadline or next(budget, None) is None, 1000)
        return db
    except sqlite3.Error:
        db.close()
        raise


def columns(db, table):
    # Fixed tables only. Reject views and virtual tables before introspection.
    if not db.execute("SELECT 1 FROM sqlite_master WHERE type='table' AND name=? "
                      "AND upper(sql) LIKE 'CREATE TABLE %'", (table,)).fetchone():
        return set()
    return {row[0] for row in db.execute("SELECT name FROM pragma_table_info(?)", (table,))}


def read_error(error, fallback):
    # Older SQLite builds can reject JSON expression indexes when the schema
    # is untrusted. Never print the raw error, which may include private names.
    if isinstance(error, sqlite3.DatabaseError) and "unsafe use of json_extract()" in str(error).lower():
        return "当前 Python 的 SQLite 安全检查拒绝了 JSON 表达式，可尝试 /usr/bin/python3 -B tools/mac-agent-check.py"
    return fallback


def inspect(home, source, now):
    label, relative, table = source
    path = home
    try:
        for component in relative.split("/"):
            path = path / component
            info = path.lstat()
            if stat.S_ISLNK(info.st_mode):
                return label + " · 链接，已跳过", None
        if not stat.S_ISREG(info.st_mode):
            return label + " · 非普通文件，已跳过", None
    except FileNotFoundError:
        return label + " · 未找到", None
    except OSError:
        return label + " · 无法访问", None
    try:
        changed = info.st_mtime
        warning = ""
        try:
            wal = path.with_name(path.name + "-wal").lstat()
            if stat.S_ISREG(wal.st_mode) and wal.st_size:
                warning = " · 存在 WAL，快照可能滞后"
                changed = max(changed, wal.st_mtime)
        except FileNotFoundError:
            pass
        age = now - changed
        freshness = ("时间偏前" if age < -5 else "5 分钟内更新" if age <= 300 else
                     "1 小时内更新" if age <= 3600 else "超过 1 小时未更新")
        prefix = label + " · " + freshness + warning + " · "
        with closing(connection(path)) as db:
            fields = columns(db, table)
            if not REQUIRED[table].issubset(fields):
                return prefix + "缺少必要表或列", None
            if table == "thread_turns":
                # Compile the rowid ordering used by the app without reading any rows.
                db.execute("SELECT 1 FROM thread_turns ORDER BY rowid LIMIT 0")
            if table == "threads":
                fields.discard("@edges")
                if "child_thread_id" in columns(db, "thread_spawn_edges"):
                    fields.add("@edges")
            if table == "conversation_summaries":
                if not {"parent_conversation_id", "nesting_depth"} & fields:
                    return prefix + "缺少主任务判定字段", None
                if not {"last_user_input_step_index", "last_user_input_time"} & fields:
                    return prefix + "缺少输入轮次字段", None
        return prefix + "结构兼容", (path, fields)
    except (OSError, ValueError, sqlite3.Error) as error:
        return label + " · " + read_error(error, "快照不可读或格式不兼容"), None


def counts(db, query, metrics, params):
    aggregate = ", ".join("count(CASE WHEN " + condition + " THEN 1 END)"
                          for _, condition in metrics)
    values = db.execute(query.format(metrics=aggregate), params).fetchone()
    return " · ".join(label + " " + str(value) for (label, _), value in zip(metrics, values))


def epoch_seconds(expression):
    # Mirror the native reader for numeric text and second/ms/us/ns timestamps.
    stamp = f"cast({expression} AS INTEGER)"
    return f"""CASE
        WHEN {stamp}>100000000000000000 THEN {stamp}/1000000000
        WHEN {stamp}>100000000000000 THEN {stamp}/1000000
        WHEN {stamp}>100000000000 THEN {stamp}/1000
        ELSE {stamp} END"""


def codex(db, fields, state, params):
    # Match the source reader's time units. Count recent starts separately
    # when a client has not provided a completion timestamp yet.
    root = "coalesce(h.root_turn_id,'')" if "root_turn_id" in fields else "''"
    ended = "h.rollout_end_ordinal IS NOT NULL" if "rollout_end_ordinal" in fields else "0"
    start = "h.started_at" if "started_at" in fields else "NULL"
    when = epoch_seconds(f"coalesce(h.completed_at,{start})")
    metrics = [
        ("完成", "h.status='completed' AND h.completed_at IS NOT NULL"),
        ("失败", "h.status='failed' AND h.completed_at IS NOT NULL"),
        ("完成但无最终标记", "h.status='completed' AND h.final_agent_item_id IS NULL AND NOT (" + ended + ")"),
    ]
    if "started_at" in fields:
        metrics.append(("近期开始未写结束时间", "h.completed_at IS NULL"))
    if "root_turn_id" in fields:
        metrics.append(("根回合不同", root + " NOT IN ('',h.turn_id)"))
    join = ""
    if state:
        path, meta = state
        db.execute("ATTACH DATABASE ? AS meta", (snapshot(path),))
        join = " LEFT JOIN meta.threads t ON t.id=h.thread_id"
        metrics.extend([
            ("缺线程索引", "t.id IS NULL"),
            ("无索引且无法确认根", "t.id IS NULL AND (" + root + "='' OR " + root + "<>h.turn_id)"),
            ("归档", "t.archived<>0"),
            ("来源为子任务", "t.source LIKE '%subagent%'"),
        ])
        if "agent_path" in meta:
            metrics.extend([
                ("显式根路径", "t.agent_path='/root'"),
                ("其他非空代理路径", "coalesce(t.agent_path,'') NOT IN ('','/root')"),
            ])
        if "@edges" in meta:
            metrics.append(("有父线程", "EXISTS (SELECT 1 FROM meta.thread_spawn_edges e "
                                       "WHERE e.child_thread_id=h.thread_id)"))
    query = ("SELECT {metrics} FROM thread_turns h" + join + " WHERE " + when + " BETWEEN ? AND ?")
    result = counts(db, query, metrics, params)
    return result if state else result + " · 线程关联不可用"


def gravity(db, fields, params):
    root = []
    if "parent_conversation_id" in fields:
        root.append("coalesce(parent_conversation_id,'')=''")
    if "nesting_depth" in fields:
        root.append("coalesce(nesting_depth,0)=0")
    step = "last_user_input_step_index" if "last_user_input_step_index" in fields else "NULL"
    entered = "last_user_input_time" if "last_user_input_time" in fields else "NULL"
    root_test = " AND ".join(root)
    query = f"""
        WITH rows AS (
          SELECT coalesce(strftime('%s',last_modified_time),last_modified_time) AS stamp,
                 status, coalesce(killed,0) AS stopped, coalesce(not_fully_idle,0) AS busy,
                 ({root_test}) AS main,
                 ((nullif({step},'') IS NULL OR cast({step} AS INTEGER)<0)
                    AND coalesce(cast({entered} AS INTEGER),0)<=0) AS no_step
          FROM conversation_summaries
        )
        SELECT {{metrics}} FROM rows WHERE {epoch_seconds("stamp")} BETWEEN ? AND ?
    """
    metrics = [
        ("主会话", "main"),
        ("子会话", "NOT main"),
        ("主会话完全空闲", "main AND status='CASCADE_RUN_STATUS_IDLE' AND busy=0 AND stopped=0"),
        ("主会话仍忙", "main AND (busy<>0 OR status='CASCADE_RUN_STATUS_RUNNING') AND stopped=0"),
        ("主会话已取消或失败", "main AND (stopped<>0 OR status IN ('CASCADE_RUN_STATUS_CANCELLED',"
                      "'CASCADE_RUN_STATUS_CANCELED','CASCADE_RUN_STATUS_FAILED'))"),
        ("主会话其他状态", "main AND stopped=0 AND coalesce(status,'') NOT IN ("
                    "'CASCADE_RUN_STATUS_RUNNING','CASCADE_RUN_STATUS_IDLE','CASCADE_RUN_STATUS_CANCELLED',"
                    "'CASCADE_RUN_STATUS_CANCELED','CASCADE_RUN_STATUS_FAILED')"),
        ("主会话无轮次信息", "main AND no_step"),
    ]
    return counts(db, query, metrics, params)


def report(home, minutes=None):
    now = int(time.time())
    print("本机只读快照。文件更新时间不代表任务完成时间，结果仅供排查。")
    found = []
    for source in SOURCES:
        line, data = inspect(home, source, now)
        found.append(data)
        print(line)
    if minutes is None:
        print("未查询任务。显式传入 --recent 5 可查看最近 5 分钟的匿名计数。")
        return
    print("近 %d 分钟的匿名计数。项目可能重叠，不能据此确认已播报。" % minutes)
    for i in (0, 2, 3, 4):
        if not found[i]:
            continue
        path, fields = found[i]
        try:
            with closing(connection(path)) as db:
                params = (now - minutes * 60, now + 5)
                result = codex(db, fields, found[1], params) if not i else gravity(db, fields, params)
            print(SOURCES[i][0] + " · " + result)
        except (OSError, ValueError, sqlite3.Error) as error:
            print(SOURCES[i][0] + " · " + read_error(error, "汇总不可用或超出扫描预算"))


def main(args):
    if args in (["-h"], ["--help"]):
        print(USAGE)
        return 0
    if args and not (len(args) == 2 and args[0] == "--recent" and
                     args[1] in {str(i) for i in range(1, 16)}):
        print(USAGE)
        return 2
    try:
        report(Path.home(), int(args[1]) if args else None)
    except (OSError, ValueError, RuntimeError, sqlite3.Error):
        print("无法完成本机检查。")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
