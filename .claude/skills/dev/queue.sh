#!/usr/bin/env bash
# Unattended DEVELOP queue: runs each item in its own headless Claude session
# (fresh context per item), skips items that need a question answered, and waits
# out the 5-hour usage limit. Run it inside tmux so it survives the terminal:
#
#   tmux new -s queue '.claude/skills/dev/queue.sh 9.11 9.12a+9.12b "fix the ping timeout"'
#
# Options: --model <name> (default: the CLI's default model).
# How to use it: .claude/UNATTENDED_QUEUE.md.
# Items use /dev's syntax, one shell argument each. The report is .claude/QUEUE_REPORT.md,
# the raw session output .claude/queue-logs/. Each session has Remote Control on, named
# "queue <n>: <item>", so it shows in the Claude app.
set -u
cd "$(git rev-parse --show-toplevel)" || exit 1

MODEL_ARGS=()
if [ "${1:-}" = "--model" ]; then MODEL_ARGS=(--model "$2"); shift 2; fi
[ $# -gt 0 ] || { echo "usage: $0 [--model M] ITEM..." >&2; exit 2; }

LOCK=.claude/DEV.lock
REPORT=.claude/QUEUE_REPORT.md
LOGS=.claude/queue-logs
LIMIT_FALLBACK_WAIT=1200   # seconds, when the reset time can't be parsed
MAX_ERROR_RETRIES=3        # non-limit errors (network, overload) per item

log() { echo "[$(date '+%F %T')] $*" | tee -a "$LOGS/driver.log"; }

if [ -e "$LOCK" ]; then
    echo "$LOCK exists; resolve it first:" >&2; cat "$LOCK" >&2; exit 1
fi
if [ -n "$(git status --porcelain)" ]; then
    echo "Working tree is dirty; commit or stash it first." >&2; git status --short >&2; exit 1
fi

mkdir -p "$LOGS"
echo "Unattended queue (driver): $* Started $(date -Iseconds)" > "$LOCK"
printf '# Queue report %s\n\nItems: %s\n\n' "$(date '+%F %T')" "$*" > "$REPORT"

# Reads a session's JSON result; prints: <kind> <session_id> <wait_seconds>
# kind is ok | limit | error.
classify() {
    python3 - "$1" "$LIMIT_FALLBACK_WAIT" <<'EOF'
import json, re, subprocess, sys, time
path, fallback = sys.argv[1], int(sys.argv[2])
try:
    raw = open(path).read()
    data = json.loads(raw.strip().splitlines()[-1])
except Exception:
    data, raw = {}, open(path).read() if path else ""
text = str(data.get("result", "")) + " " + raw[-2000:]
sid = data.get("session_id", "-") or "-"
if data and not data.get("is_error") and data.get("subtype") == "success":
    print("ok", sid, 0); sys.exit()
if not re.search(r"limit", text, re.I):
    print("error", sid, 0); sys.exit()
wait = fallback
m = re.search(r"\|(\d{10})\b", text)                      # "...limit reached|<epoch>"
if m:
    wait = int(m.group(1)) - int(time.time())
else:
    m = re.search(r"resets?\s+(?:at\s+)?([0-9: ]+\s*[ap]m)", text, re.I)
    if m:
        out = subprocess.run(["date", "-d", m.group(1), "+%s"], capture_output=True, text=True)
        if out.returncode == 0:
            wait = int(out.stdout) - int(time.time())
            if wait < 0: wait += 86400
print("limit", sid, max(wait, 0) + 120)                    # 2-minute margin
EOF
}

n=0
for item in "$@"; do
    n=$((n + 1))
    out="$LOGS/$n.json"
    rc=(--remote-control "queue $n: $item")   # follow it from the phone (claude.ai/code)
    log "item $n: $item"
    head_before=$(git rev-parse HEAD)
    claude -p "/dev --unattended $(printf '%q' "$item")" "${MODEL_ARGS[@]}" \
        "${rc[@]}" --permission-mode auto --output-format json > "$out" 2>>"$LOGS/driver.log"
    errors=0
    while :; do
        read -r kind sid wait < <(classify "$out")
        case "$kind" in
        ok) break ;;
        limit)
            log "usage limit; sleeping ${wait}s (until $(date -d "+${wait} sec" '+%H:%M'))"
            sleep "$wait" ;;
        error)
            errors=$((errors + 1))
            if [ "$errors" -gt "$MAX_ERROR_RETRIES" ]; then
                log "item $n: giving up after $MAX_ERROR_RETRIES errors (see $out)"
                printf '## %s\n\nFAILED: the session kept erroring; see %s.\n\n' "$item" "$out" >> "$REPORT"
                break
            fi
            log "session error ($errors/$MAX_ERROR_RETRIES); retrying in 5 min"
            sleep 300 ;;
        esac
        if [ "$sid" = "-" ]; then          # nothing to resume: start the item over
            claude -p "/dev --unattended $(printf '%q' "$item")" "${MODEL_ARGS[@]}" \
                "${rc[@]}" --permission-mode auto --output-format json > "$out" 2>>"$LOGS/driver.log"
        else
            claude -p --resume "$sid" "${MODEL_ARGS[@]}" "${rc[@]}" --permission-mode auto --output-format json \
                "The session was interrupted (usage limit or error). Continue the item where you stopped." \
                > "$out" 2>>"$LOGS/driver.log"
        fi
    done
    # A session that died mid-work may leave changes behind: park them so the next item starts clean.
    if [ -n "$(git status --porcelain)" ]; then
        git stash push -u -m "queue: leftover of $item" >/dev/null
        log "item $n: stashed leftover changes"
        printf 'Leftover changes of %s stashed as "queue: leftover of %s".\n\n' "$item" "$item" >> "$REPORT"
    fi
    [ "$(git rev-parse HEAD)" != "$head_before" ] && log "item $n: committed $(git log --oneline "$head_before"..HEAD | tr '\n' ' ')"
done

rm -f "$LOCK"
log "queue finished"
summary=$(grep -cE '^(DONE)' "$REPORT"; true)
claude -p --model haiku --permission-mode auto \
    "Call the PushNotification tool (load it with ToolSearch select:PushNotification) with this message, then stop: 'Dev queue finished ($# items, $summary done). Report: .claude/QUEUE_REPORT.md'" \
    >/dev/null 2>&1 || log "push notification failed"
