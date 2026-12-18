"""Tests for the bug-note helper (bugwatch.py). Run: py -3.12 -m pytest Scripts/bugwatch -q"""
import json, os, re, sys, time
from pathlib import Path
import pytest
sys.path.insert(0, str(Path(__file__).parent))
import bugwatch as B


def report(d: Path, name: str, note=None, age=0.0, status=None):
    j = {"image": name + ".png", "center_element": {"id": "7.L1.drywall.0001"}}
    if note is not None: j["note"] = note
    p = d / (name + ".json"); p.write_text(json.dumps(j), encoding="utf-8"); (d / (name + ".png")).write_bytes(b"png")
    t = time.time() - 1000 + age; os.utime(p, (t, t))
    if status: B.write_status(p, status, "x")
    return p


def test_pending_skips_no_note_and_done(tmp_path):
    report(tmp_path, "shot_a")                          # no note: an old-style shot
    report(tmp_path, "shot_b", note="")                 # empty note
    report(tmp_path, "shot_c", note="fix", status="fixed")
    good = report(tmp_path, "shot_d", note="wall is blue")
    assert B.pending(tmp_path) == [good]


def test_pending_oldest_first(tmp_path):
    new = report(tmp_path, "shot_new", note="a", age=50)
    old = report(tmp_path, "shot_old", note="b", age=10)
    assert B.pending(tmp_path) == [old, new]


def test_status_files_are_not_reports(tmp_path):
    p = report(tmp_path, "shot_a", note="n")
    B.write_status(p, "fixed", "")
    assert B.pending(tmp_path) == []


def test_unfinished_notes_are_picked_up_again(tmp_path):
    # the helper window was closed partway through a round
    a = report(tmp_path, "shot_a", note="a", status="waiting"); b = report(tmp_path, "shot_b", note="b", age=5, status="working")
    report(tmp_path, "shot_c", note="c", status="needs_you")
    assert B.pending(tmp_path) == [a, b]


@pytest.mark.parametrize("state", ["waiting", "working", "fixed", "fixed_restart", "needs_you"])
def test_write_then_read_status(tmp_path, state):
    p = report(tmp_path, "shot_a", note="n")
    B.write_status(p, state, "did a thing")
    s = B.read_status(p)
    assert s["state"] == state and s["summary"] == "did a thing"
    assert re.fullmatch(r"\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d", s["updated"])
    assert (tmp_path / "shot_a.status.json").exists()


def test_bad_state_refused(tmp_path):
    p = report(tmp_path, "shot_a", note="n")
    with pytest.raises(ValueError): B.write_status(p, "done", "")


def test_parse_answer_ok():
    assert B.parse_answer("worked on it\nSTATUS: fixed_restart | Moved the sconce 2in") == ("fixed_restart", "Moved the sconce 2in")
    assert B.parse_answer("STATUS: fixed | ok\n\n") == ("fixed", "ok")


def test_parse_answer_garbage():
    st, summ = B.parse_answer("I could not do it")
    assert st == "needs_you" and summ.startswith("Claude gave no status:") and "I could not do it" in summ
    assert B.parse_answer("STATUS: done | x")[0] == "needs_you"


def test_note_with_quotes_round_trips(tmp_path):
    note = 'He said "fix"\n é'
    p = report(tmp_path, "shot_a", note=note)
    assert B.note_of(p) == note
    assert note in B.prompt_for(p)


def test_prompt_names_files(tmp_path):
    p = report(tmp_path, "shot_a", note="the outlet is floating")
    t = B.prompt_for(p)
    for s in ("shot_a.json", "shot_a.png", "the outlet is floating", "git commit", "git push", "package.bat", "STATUS:"):
        assert s in t


# ---- Task 2: running Claude Code, the log, the lock

FAKE = '''import sys, time
mode = sys.argv[1]; prompt = sys.stdin.read()
if mode == "fixed": print("looked at it\\nSTATUS: fixed | ok")
elif mode == "sleep": time.sleep(5)
elif mode == "order": print("STATUS: fixed | " + [l for l in prompt.splitlines() if l.startswith("His note:")][0])
'''


def fake(tmp_path, mode):
    f = tmp_path / "fake_claude.py"; f.write_text(FAKE)
    return [sys.executable, str(f), mode]


def test_run_one_fixed(tmp_path):
    p = report(tmp_path, "shot_a", note="the wall is purple")
    assert B.run_one(p, fake(tmp_path, "fixed"), tmp_path) == ("fixed", "ok")
    assert B.read_status(p)["state"] == "fixed"
    log = (tmp_path / "FIX_LOG.md").read_text(encoding="utf-8")
    assert "shot_a" in log and "the wall is purple" in log and "ok" in log


def test_missing_claude_marks_needs_you(tmp_path):
    p = report(tmp_path, "shot_a", note="n")
    st, summ = B.run_one(p, ["no-such-claude-xyz"], tmp_path)
    assert st == "needs_you" and "not found" in summ


def test_timeout_marks_needs_you(tmp_path):
    p = report(tmp_path, "shot_a", note="n")
    st, summ = B.run_one(p, fake(tmp_path, "sleep"), tmp_path, timeout_s=1)
    assert st == "needs_you" and "longer" in summ


def test_watch_once_processes_in_order(tmp_path):
    report(tmp_path, "shot_new", note="second", age=50)
    report(tmp_path, "shot_old", note="first", age=10)
    B.watch(tmp_path, fake(tmp_path, "order"), tmp_path, once=True)
    log = (tmp_path / "FIX_LOG.md").read_text(encoding="utf-8")
    assert log.index("shot_old") < log.index("shot_new")
    assert B.pending(tmp_path) == [] and not (tmp_path / ".bugwatch.lock").exists()


def test_second_watcher_exits(tmp_path):
    p = report(tmp_path, "shot_a", note="n")
    (tmp_path / ".bugwatch.lock").write_text(str(os.getppid()))       # a live process holds it
    B.watch(tmp_path, fake(tmp_path, "fixed"), tmp_path, once=True)
    assert B.read_status(p) is None


# ---- usage limit: notes wait and are tried again, instead of all turning "needs you"

LIMIT = '''import sys; sys.stdin.read(); print("You've hit your weekly limit · resets 8am (America/Chicago)"); sys.exit(1)'''


def test_limit_keeps_note_waiting(tmp_path):
    f = tmp_path / "limit.py"; f.write_text(LIMIT, encoding="utf-8")
    p = report(tmp_path, "shot_a", note="n")
    st, summ = B.run_one(p, [sys.executable, str(f)], tmp_path)
    assert st == "waiting" and "limit" in summ and "8am" in summ
    assert B.read_status(p)["retry"] is True
    assert B.pending(tmp_path) == [p]                  # tried again later
    assert "FIX_LOG" not in [x.name for x in tmp_path.iterdir()] or "limit" not in (tmp_path / "FIX_LOG.md").read_text(encoding="utf-8")


def test_watch_stops_the_round_at_the_limit(tmp_path):
    f = tmp_path / "limit.py"; f.write_text(LIMIT, encoding="utf-8")
    a = report(tmp_path, "shot_a", note="a", age=10); b = report(tmp_path, "shot_b", note="b", age=20)
    B.watch(tmp_path, [sys.executable, str(f)], tmp_path, once=True)
    assert B.read_status(a)["state"] == "waiting" and B.read_status(b)["state"] == "waiting"
    assert B.read_status(b).get("retry") is True       # b was not spent on a second failed try


def test_limit_answer_after_work_is_not_retried():
    assert B.is_limit("You've hit your weekly limit · resets 8am")
    assert B.is_limit("Claude AI usage limit reached|1734567890")
    assert not B.is_limit("I fixed it.\nSTATUS: fixed | ok")
