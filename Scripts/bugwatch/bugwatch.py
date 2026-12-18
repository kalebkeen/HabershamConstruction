"""Bug notes that Claude fixes while you play.

In the simulator, Shift+I saves a bug shot (shot_<stamp>.png and .json in bug_reports) and asks for a note.
This helper watches that folder. For each new shot with a note it starts Claude Code on this PC, in the
project folder, with the note and the shot, one at a time, oldest first. It writes what is happening next to
the shot (shot_<stamp>.status.json), which the simulator shows in its corner list, and keeps a running log
in bug_reports/FIX_LOG.md.

Start it with Scripts/bugwatch.bat (or: py -3.12 bugwatch.py <bug_reports folder>). Close its window to stop.
Claude Code must be installed and signed in on this PC; the account it is signed in with does the work.
Design: docs/superpowers/specs/2026-12-17-bug-notes-design.md
"""
import json, os, re, shutil, sys, time, subprocess
from datetime import datetime
from pathlib import Path

STATES = ("waiting", "working", "fixed", "fixed_restart", "needs_you")
TIMEOUT_S = 30 * 60
LIMIT_WAIT_S = 15 * 60      # after Claude's usage limit, try again this often
LIMIT = re.compile(r"hit your (\w+ )?limit|usage limit reached|limit reached\|", re.I)

CLAUDE = ["claude", "-p", "--output-format", "text", "--permission-mode", "acceptEdits",
          "--allowedTools", "Read,Edit,Write,Glob,Grep,Bash(py:*),Bash(python:*),Bash(blender:*),Bash(git status:*),Bash(git diff:*)",
          "--disallowedTools", "Bash(git commit:*),Bash(git push:*),Bash(*package.bat*)"]

PROMPT = """You are fixing a problem Kaleb flagged in the Habersham Phase 2 4D simulator while he was playing.

His note: {note}

The bug shot: {png} (the red cross marks what he means) and {json} (where the camera was, the date, and the
elements under the cross: "center_element" and "near_center"). Both are in {folder}.

Do this:
1. Read the .json and look at the .png.
2. Find the cause in this project (JobData, Pipeline, Models_v2, Source) and fix it here. Read HANDOFF.md and
   OPEN_ITEMS.md first for how the data is built.
3. Rerun whatever pipeline step makes the data or models you changed. Do not build the C++ and do not package.
4. Never run git commit or git push, never run Scripts/package.bat, and never change files outside this project folder.
5. If you are unsure what he means, or the fix is large, stop and explain instead of guessing.
6. If a step needs a command you are not allowed to run, say which command in your answer and use needs_you.

End your answer with exactly one line:
STATUS: <fixed|fixed_restart|needs_you> | <one sentence for Kaleb>
Use fixed_restart when you changed C++ (it shows after a rebuild), and needs_you when you did not fix it."""


def _status_path(json_path: Path) -> Path:
    return json_path.with_name(json_path.stem + ".status.json")


def note_of(json_path: Path) -> str:
    try:
        return str(json.loads(Path(json_path).read_text(encoding="utf-8")).get("note") or "")
    except (OSError, ValueError):
        return ""


def pending(folder: Path) -> list:
    """Shots with a note that Claude has not finished (no status, waiting, or left working), oldest first."""
    out = []
    for p in Path(folder).glob("shot_*.json"):
        if p.name.endswith(".status.json"): continue
        if _status_path(p).exists() and (read_status(p) or {}).get("state", "waiting") not in ("waiting", "working"): continue
        if note_of(p).strip(): out.append(p)
    return sorted(out, key=lambda p: (p.stat().st_mtime, p.name))


def write_status(json_path: Path, state: str, summary: str, **extra) -> None:
    if state not in STATES: raise ValueError(f"unknown state {state!r}")
    s = {"state": state, "summary": summary, "updated": datetime.now().strftime("%Y-%m-%dT%H:%M:%S"), **extra}
    tmp = _status_path(Path(json_path)).with_suffix(".tmp")
    tmp.write_text(json.dumps(s, ensure_ascii=False), encoding="utf-8")
    os.replace(tmp, _status_path(Path(json_path)))      # the simulator never reads half a file


def read_status(json_path: Path):
    try:
        return json.loads(_status_path(Path(json_path)).read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None


def prompt_for(json_path: Path) -> str:
    p = Path(json_path)
    return PROMPT.format(note=note_of(p), png=p.stem + ".png", json=p.name, folder=str(p.parent))


def parse_answer(text: str) -> tuple:
    lines = [l.strip() for l in (text or "").strip().splitlines() if l.strip()]
    last = lines[-1] if lines else ""
    if last.startswith("STATUS:") and "|" in last:
        state, summary = last[len("STATUS:"):].split("|", 1)
        state = state.strip()
        if state in ("fixed", "fixed_restart", "needs_you"): return state, summary.strip()
    return "needs_you", "Claude gave no status: " + (text or "").strip()[-200:]


def is_limit(text: str) -> bool:
    """Claude Code's answer when the account's usage limit is reached (no work was done)."""
    return bool(LIMIT.search(text or "")) and "STATUS:" not in (text or "")


def limit_summary(text: str) -> str:
    line = next((l.strip() for l in (text or "").splitlines() if LIMIT.search(l)), "usage limit reached")
    return f"Claude's usage limit is reached ({line}). It tries again every {LIMIT_WAIT_S // 60} min."


def log(folder: Path, json_path: Path, state: str, summary: str, answer: str) -> None:
    f = Path(folder) / "FIX_LOG.md"
    new = not f.exists()
    with open(f, "a", encoding="utf-8") as o:
        if new: o.write("# Bug notes and what Claude did\n")
        o.write(f"\n## {json_path.stem}  ({datetime.now():%Y-%m-%d %H:%M})\n\n")
        o.write(f"Note: {note_of(json_path)}\n\nResult: **{state}**: {summary}\n")
        if answer.strip(): o.write("\n<details><summary>Claude's answer</summary>\n\n" + answer.strip() + "\n\n</details>\n")


def run_one(json_path: Path, claude: list, project: Path, timeout_s: int = TIMEOUT_S) -> tuple:
    """Hands one shot to Claude Code; writes its status and the log. Returns (state, summary)."""
    json_path = Path(json_path)
    write_status(json_path, "working", "Claude is on it")
    answer = ""
    exe = shutil.which(claude[0])
    try:
        if exe is None: raise FileNotFoundError(claude[0])
        # npm installs claude.cmd on Windows, which only runs through the shell.
        r = subprocess.run([exe] + list(claude[1:]), input=prompt_for(json_path), capture_output=True, text=True,
                           encoding="utf-8", errors="replace", cwd=str(project), timeout=timeout_s,
                           shell=exe.lower().endswith((".cmd", ".bat")))
        answer = (r.stdout or "") + (("\n" + r.stderr) if r.returncode and r.stderr else "")
        if is_limit(answer):      # nothing was done: the note waits for the limit to reset
            summary = limit_summary(answer)
            write_status(json_path, "waiting", summary, retry=True)
            return "waiting", summary
        state, summary = parse_answer(r.stdout)
        if r.returncode and state != "needs_you": state, summary = "needs_you", f"Claude Code stopped with code {r.returncode}"
    except FileNotFoundError:
        state, summary = "needs_you", "Claude Code was not found: install it on this PC and sign in"
    except subprocess.TimeoutExpired:
        state, summary = "needs_you", f"Claude took longer than {timeout_s // 60 or 1} min and was stopped"
    write_status(json_path, state, summary)
    log(json_path.parent, json_path, state, summary, answer)
    return state, summary


def _alive(pid: int) -> bool:
    if pid <= 0: return False
    if os.name == "nt":
        out = subprocess.run(["tasklist", "/FI", f"PID eq {pid}", "/NH"], capture_output=True, text=True).stdout
        return str(pid) in out
    try:
        os.kill(pid, 0); return True
    except OSError:
        return False


def watch(folder: Path, claude: list, project: Path, poll_s: float = 3.0, once: bool = False) -> None:
    folder = Path(folder); folder.mkdir(parents=True, exist_ok=True)
    lock = folder / ".bugwatch.lock"
    try:
        other = int(lock.read_text().strip() or 0)
    except (OSError, ValueError):
        other = 0
    if other and other != os.getpid() and _alive(other):
        print(f"Another bug-note helper is already running (process {other}). Close it first."); return
    lock.write_text(str(os.getpid()))
    try:
        print(f"Watching {folder} for bug notes. Close this window to stop.")
        while True:
            todo = pending(folder)
            for p in todo:
                if (read_status(p) or {}).get("retry") is not True: write_status(p, "waiting", "Waiting for Claude")
            wait = poll_s
            for k, p in enumerate(todo):
                print(f"{datetime.now():%H:%M}  {p.stem}: {note_of(p)[:70]}")
                state, summary = run_one(p, claude, project)
                print(f"        {state}: {summary}")
                if state == "waiting":      # usage limit: the rest wait too, and the round starts again later
                    for q in todo[k + 1:]: write_status(q, "waiting", summary, retry=True)
                    wait = LIMIT_WAIT_S
                    break
            if once: return
            time.sleep(wait)
    finally:
        try:
            if lock.read_text().strip() == str(os.getpid()): lock.unlink()
        except OSError:
            pass


if __name__ == "__main__":
    here = Path(__file__).resolve().parent
    folder = Path(sys.argv[1]) if len(sys.argv) > 1 else here.parent.parent / "bug_reports"
    watch(folder.resolve(), CLAUDE, here.parent.parent)
