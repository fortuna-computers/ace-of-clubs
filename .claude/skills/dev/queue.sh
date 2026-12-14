#!/usr/bin/env bash
# Unattended DEVELOP queue: runs each item in its own interactive Claude session
# (fresh context per item), skips items that need a question answered, and waits
# out the usage limit. Run it inside tmux; each session gets its own tmux window:
#
#   tmux new -s queue .claude/skills/dev/queue.sh
#
# The items come from .claude/NEXT.txt (gitignored), one per line, blank lines ignored. The
# driver takes the first line, and when the item ends (done, skipped or failed) deletes that line
# and reads the file again, so the list can be edited and reordered while the queue runs.
# A line that starts with a task number (or a "+" group) may carry a note after it, e.g.
# "9.11 keep the old API too": the session gets it as Andre's instruction for that item.
# Options: --model <name> overrides the model of every item. Without it, each item runs on the
# model recommended for it in TASKS.md's Model column (item_model below).
# How to use it: .claude/UNATTENDED_QUEUE.md.
# Items use /dev's syntax (no shell quoting). The report is .claude/QUEUE_REPORT.md,
# the driver's log .claude/queue-logs/driver.log. Each session has Remote Control on, named
# "queue <n>: <item>", so it shows in the Claude app.
#
# Sessions are interactive (Remote Control needs that; `claude -p` ignores it), so they
# never exit on their own. The driver ends an item when:
#   - the Stop hook fired (end of turn) and the report gained an entry, or the transcript
#     then stayed idle for IDLE_DONE seconds: done;
#   - the transcript's last entry is an API error, idle for ERROR_SETTLE seconds: a usage
#     limit (sleep until the reset, then resume) or another error (retry);
#   - the window closed by itself: an error (retry);
#   - MAX_ITEM_SECONDS passed: failed.
set -u
cd "$(git rev-parse --show-toplevel)" || exit 1

# Startup errors: started as `tmux new -s queue ...`, the window would close before the message
# could be read, so wait for Enter there.
die() {
    echo "queue.sh: $*" >&2
    [ -n "${TMUX:-}" ] && read -rp "Press Enter to close. "
    exit 1
}

MODEL_OVERRIDE=
if [ "${1:-}" = "--model" ]; then MODEL_OVERRIDE=$2; shift 2; fi
[ $# -eq 0 ] || die "usage: $0 [--model M]  (items come from .claude/NEXT.txt)"
[ -n "${TMUX:-}" ] || die "run it inside tmux (see .claude/UNATTENDED_QUEUE.md)"

LOCK=.claude/DEV.lock
NEXT=.claude/NEXT.txt
REPORT=.claude/QUEUE_REPORT.md
LOGS=.claude/queue-logs
TRANSCRIPTS="$HOME/.claude/projects/$(pwd | tr '/' '-')"
LIMIT_FALLBACK_WAIT=1200   # seconds, when the reset time can't be parsed
MAX_ERROR_RETRIES=3        # non-limit errors (network, overload, crash) per item
MAX_ITEM_SECONDS=14400     # 4 hours of wall time per item, limit waits excluded
IDLE_DONE=600              # Stop fired but no report entry: done after this much idle time
ERROR_SETTLE=60            # an API error must stay the last transcript entry this long
POLL=15

log() { echo "[$(date '+%F %T')] $*" | tee -a "$LOGS/driver.log"; }

# Prints the model for an item: the recommended one from TASKS.md's Model column ("a2: Opus"
# picks part a2; a "+" group or a number without a part takes the strongest model listed).
# Instructions (no task number) and tasks without a recommendation get Sonnet, with a warning.
item_model() {
    python3 - "$1" <<'PYITEM'
import re, sys
RANK = {"haiku": 1, "sonnet": 2, "opus": 3}
DEFAULT = "sonnet"
models = []
rows = {}
for line in open("TASKS.md", encoding="utf-8"):
    if not line.startswith("|") or line.startswith("| Task"):
        continue
    first = line.split("|")[1].replace("&nbsp;", "").replace("*", "").split()
    if first:
        rows.setdefault(first[0], line.rstrip()[:-1].rsplit("|", 1)[1].strip())
for part in sys.argv[1].split("+"):
    m = re.fullmatch(r"(\d+(?:\.\d+)*)([a-z]*)(\d*)", part.strip())
    if not m:
        print("item_model: no task number in '" + part + "'; using " + DEFAULT, file=sys.stderr)
        models.append(DEFAULT); continue
    number, letters, digits = m.groups()
    cell = rows.get(number + letters, rows.get(number))
    if cell is None:
        print("item_model: no row for '" + part + "' in TASKS.md; using " + DEFAULT, file=sys.stderr)
        models.append(DEFAULT); continue
    named = dict(p.split(": ", 1) for p in cell.split(", ") if ": " in p)
    if letters + digits in named:
        models.append(named[letters + digits].lower())
    elif named:
        models.append(max((v.lower() for v in named.values()), key=RANK.get))
    elif cell.lower() in RANK:
        models.append(cell.lower())
    else:
        print("item_model: no recommended model for '" + part + "' (Model is '" + cell + "'); using " + DEFAULT, file=sys.stderr)
        models.append(DEFAULT)
print(max(models, key=RANK.get))
PYITEM
}

# Prints the first item of NEXT.txt (first non-blank line, trimmed); nothing when it is empty.
next_item() {
    [ -e "$NEXT" ] && awk 'NF { sub(/^[ \t]+/, ""); sub(/[ \t\r]+$/, ""); print; exit }' "$NEXT"
}

# Deletes the first line of NEXT.txt equal to $1 (trimmed). It matches by text, not position,
# because the list may have been reordered while the item ran; a line already gone is fine.
remove_item() {
    python3 - "$NEXT" "$1" <<'PYREMOVE'
import os, sys
path, item = sys.argv[1], sys.argv[2]
try:
    lines = open(path, encoding="utf-8").read().splitlines(keepends=True)
except FileNotFoundError:
    sys.exit()
for i, line in enumerate(lines):
    if line.strip() == item:
        del lines[i]
        open(path + ".tmp", "w", encoding="utf-8").writelines(lines)
        os.replace(path + ".tmp", path)
        break
PYREMOVE
}

if [ -z "$(next_item)" ]; then
    die "$NEXT is missing or empty: write the items there, one per line"
fi
if [ -e "$LOCK" ]; then
    die "$LOCK exists; resolve it first: $(cat "$LOCK")"
fi
if [ -n "$(git status --porcelain)" ]; then
    die "the working tree is dirty; commit or stash it first:
$(git status --short)"
fi

mkdir -p "$LOGS"
echo "Unattended queue (driver), items from $NEXT. Started $(date -Iseconds)" > "$LOCK"
printf '# Queue report %s\n\nItems at start (from %s): %s\n\n' "$(date '+%F %T')" "$NEXT" \
    "$(awk 'NF' "$NEXT" | paste -sd ' ')" > "$REPORT"

# The Stop hook copies its input to $QUEUE_MARKER; only queue sessions set that variable.
HOOK_CMD='[ -n "$QUEUE_MARKER" ] && cat > "$QUEUE_MARKER.tmp" && mv "$QUEUE_MARKER.tmp" "$QUEUE_MARKER"; exit 0'
SETTINGS=$(python3 -c 'import json,sys; print(json.dumps({"hooks": {"Stop": [{"hooks": [{"type": "command", "command": sys.argv[1]}]}]}}))' "$HOOK_CMD")

# Reads a transcript's tail; prints "limit <wait_seconds>", "error 0" or "none 0".
# An API error counts only while it is the last entry and the file has been idle ERROR_SETTLE seconds.
api_error() {
    python3 - "$1" "$LIMIT_FALLBACK_WAIT" "$ERROR_SETTLE" <<'EOF'
import json, os, re, subprocess, sys, time
path, fallback, settle = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
try:
    if time.time() - os.path.getmtime(path) < settle: raise OSError
    lines = open(path).read().splitlines()[-30:]
except OSError:
    print("none 0"); sys.exit()
last = None
for line in lines:
    try: d = json.loads(line)
    except ValueError: continue
    if d.get("type") in ("user", "assistant"): last = d
if not last or not last.get("isApiErrorMessage"):
    print("none 0"); sys.exit()
text = " ".join(c.get("text", "") for c in last.get("message", {}).get("content", []) if isinstance(c, dict))
if last.get("error") != "rate_limit" and "limit" not in text.lower():
    print("error 0"); sys.exit()
wait = fallback
m = re.search(r"resets\s+(?:at\s+)?([^(·]+?)\s*(?:\(|·|$)", text)   # "resets 6:20pm (...)", "resets Dec 11, 6am (...)"
if m:
    out = subprocess.run(["date", "-d", m.group(1).replace(",", ""), "+%s"], capture_output=True, text=True)
    if out.returncode == 0:
        wait = int(out.stdout) - int(time.time())
        if wait < 0: wait += 86400
print("limit", max(wait, 0) + 120)                                 # 2-minute margin
EOF
}

window_alive() { tmux list-windows -a -F '#{window_id}' 2>/dev/null | grep -qx "$1"; }

# Runs one session (new, or resumed when $2 is "resume") in its own tmux window and waits
# for it to end. Sets OUTCOME (done | limit | error | timeout) and WAIT.
run_session() {
    local n=$1 mode=$2 item=$3 sid=$4 note=$5 marker="$LOGS/$n.stop"
    local transcript="$TRANSCRIPTS/$sid.jsonl" reports_before args wid
    reports_before=$(grep -c '^## ' "$REPORT")
    rm -f "$marker"
    args=(--remote-control "queue $n: $item" --permission-mode auto --settings "$SETTINGS" "${MODEL_ARGS[@]}")
    if [ "$mode" = resume ]; then
        args+=(--resume "$sid" "The session was interrupted (usage limit or error). Continue the item where you stopped.")
    else
        local prompt="/dev --unattended $(printf '%q' "$item")"
        [ -n "$note" ] && prompt+=" note: $note"
        args+=(--session-id "$sid" "$prompt")
    fi
    wid=$(tmux new-window -P -F '#{window_id}' -n "q$n" -c "$PWD" -e "QUEUE_MARKER=$PWD/$marker" \
        bash -c 'claude "$@" 2>>"$0"' "$PWD/$LOGS/driver.log" "${args[@]}")
    local start=$SECONDS stop_seen=0 kind
    OUTCOME=error WAIT=0
    while :; do
        sleep "$POLL"
        read -r kind WAIT < <(api_error "$transcript")
        if [ "$kind" = limit ]; then OUTCOME=limit; break; fi
        if [ "$kind" = error ]; then OUTCOME=error; break; fi
        if [ -e "$marker" ]; then
            stop_seen=1
            if [ "$(grep -c '^## ' "$REPORT")" -gt "$reports_before" ]; then OUTCOME=done; break; fi
        fi
        if [ "$stop_seen" = 1 ] && [ -e "$transcript" ] &&
           [ $(( $(date +%s) - $(stat -c %Y "$transcript") )) -ge "$IDLE_DONE" ]; then
            log "item $n: ended without a report entry"; OUTCOME=done; break
        fi
        if ! window_alive "$wid"; then log "item $n: the session's window closed by itself"; OUTCOME=error; break; fi
        if [ $(( SECONDS - start )) -ge "$MAX_ITEM_SECONDS" ]; then OUTCOME=timeout; break; fi
    done
    window_alive "$wid" && tmux kill-window -t "$wid"
}

n=0
TASK_RE='^[0-9]+(\.[0-9]+)*[a-z]*[0-9]*(\+[0-9]+(\.[0-9]+)*[a-z]*[0-9]*)*'
while line=$(next_item) && [ -n "$line" ]; do
    n=$((n + 1))
    # "<task> <note>": split off the note; any other line is the item as a whole.
    item=$line note=
    if [[ $line =~ ($TASK_RE)[[:space:]]+(.*)$ ]]; then
        item=${BASH_REMATCH[1]} note=${line#"$item"} note=${note#"${note%%[![:space:]]*}"}
    fi
    sid=$(python3 -c 'import uuid; print(uuid.uuid4())')
    if [ -n "$MODEL_OVERRIDE" ]; then model=$MODEL_OVERRIDE
    elif ! model=$(item_model "$item"); then log "item $n: no model; skipped"; remove_item "$line"; continue
    fi
    MODEL_ARGS=(--model "$model")
    log "item $n: $item${note:+ (note: $note)} (model $model, session $sid)"
    head_before=$(git rev-parse HEAD)
    mode=new errors=0
    while :; do
        run_session "$n" "$mode" "$item" "$sid" "$note"
        case "$OUTCOME" in
        done) break ;;
        timeout)
            log "item $n: no end after ${MAX_ITEM_SECONDS}s; giving up"
            printf '## %s\n\nFAILED: still running after %s s; see the transcript of session %s.\n\n' \
                "$item" "$MAX_ITEM_SECONDS" "$sid" >> "$REPORT"
            break ;;
        limit)
            log "usage limit; sleeping ${WAIT}s (until $(date -d "+${WAIT} sec" '+%H:%M'))"
            sleep "$WAIT" ;;
        error)
            errors=$((errors + 1))
            if [ "$errors" -gt "$MAX_ERROR_RETRIES" ]; then
                log "item $n: giving up after $MAX_ERROR_RETRIES errors"
                printf '## %s\n\nFAILED: the session kept erroring; see the transcript of session %s and driver.log.\n\n' \
                    "$item" "$sid" >> "$REPORT"
                break
            fi
            log "session error ($errors/$MAX_ERROR_RETRIES); retrying in 5 min"
            sleep 300 ;;
        esac
        # Resume when the session got far enough to save a transcript; else start over.
        if [ -e "$TRANSCRIPTS/$sid.jsonl" ]; then mode=resume; else mode=new; fi
    done
    # A session that died mid-work may leave changes behind: park them so the next item starts clean.
    if [ -n "$(git status --porcelain)" ]; then
        git stash push -u -m "queue: leftover of $item" >/dev/null
        log "item $n: stashed leftover changes"
        printf 'Leftover changes of %s stashed as "queue: leftover of %s".\n\n' "$item" "$item" >> "$REPORT"
    fi
    [ "$(git rev-parse HEAD)" != "$head_before" ] && log "item $n: committed $(git log --oneline "$head_before"..HEAD | tr '\n' ' ')"
    remove_item "$line"
done

rm -f "$LOCK"
log "queue finished"
summary=$(grep -cE '^(DONE)' "$REPORT"; true)
claude -p --model haiku --permission-mode auto \
    "Call the PushNotification tool (load it with ToolSearch select:PushNotification) with this message, then stop: 'Dev queue finished ($n items, $summary done). Report: .claude/QUEUE_REPORT.md'" \
    >/dev/null 2>&1 || log "push notification failed"
