#!/usr/bin/env bash
# Uploads files to the board's httpd (task 8.6b3).
#
#   ace-upload.sh FILE... DEST
#
# DEST is a board folder ending in "/" (the files keep their names) or, with one
# FILE, a file path; it starts with "/". Environment: ACE_HOST (required, the
# board's address), ACE_PORT (80), ACE_PASSWORD (else asked once).
# Exit status: 0 all uploaded, 1 an upload failed, 2 a usage error.
set -u

usage() {
    echo "usage: ace-upload.sh FILE... DEST (DEST: /folder/ or, for one FILE, /path)" >&2
    exit 2
}

# Percent-encodes a path byte by byte; '/' and unreserved characters are kept.
encode() {
    local LC_ALL=C s=$1 out= c i
    for ((i = 0; i < ${#s}; i++)); do
        c=${s:i:1}
        case $c in
            [A-Za-z0-9._~/-]) out+=$c ;;
            *) printf -v c '%%%02X' "'$c"; out+=$c ;;
        esac
    done
    printf '%s' "$out"
}

[ $# -ge 2 ] || usage
dest=${!#}
files=("${@:1:$#-1}")
case $dest in /*) ;; *) echo "ace-upload.sh: DEST must start with /: $dest" >&2; exit 2 ;; esac
if [ ${#files[@]} -gt 1 ] && [ "${dest%/}" = "$dest" ]; then
    echo "ace-upload.sh: with several files, DEST must be a folder ending in /: $dest" >&2
    exit 2
fi
for f in "${files[@]}"; do
    [ -f "$f" ] || { echo "ace-upload.sh: not a file: $f" >&2; exit 2; }
done
[ -n "${ACE_HOST:-}" ] || { echo "ace-upload.sh: set ACE_HOST to the board's address" >&2; exit 2; }
port=${ACE_PORT:-80}
if [ -z "${ACE_PASSWORD+set}" ]; then
    read -rsp "Password for $ACE_HOST: " ACE_PASSWORD
    echo >&2
fi
# curl's config syntax: a quoted value with \ and " escaped.
pw=${ACE_PASSWORD//\\/\\\\}
pw=${pw//\"/\\\"}

for f in "${files[@]}"; do
    target=$dest
    [ "${dest%/}" = "$dest" ] || target=$dest$(basename -- "$f")
    url="http://$ACE_HOST:$port$(encode "$target")"
    # The password goes in a config on stdin, never on the command line (ps shows that).
    if ! printf 'user = ":%s"\n' "$pw" | curl -K - -fsS -o /dev/null --upload-file "$f" "$url"; then
        echo "ace-upload.sh: $f: upload failed" >&2
        exit 1
    fi
    echo "$f -> $target"
done
