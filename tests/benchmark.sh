#!/bin/sh
# Pass a git ref to run identical workloads against that version and the working tree.
set -eu
cd "$(dirname "$0")/.."
case "${HB416_CPU_MASK:-}" in
    "") pin= ;;
    *[!a-fA-F0-9]*) echo "Invalid hex CPU mask" >&2; exit 1 ;;
    *) pin="taskset $HB416_CPU_MASK" ;;
esac
tmp=$(mktemp -d)
remote=$(adb shell 'mktemp -d /data/local/tmp/hb416-bench.XXXXXX')
trap 'rm -rf "$tmp"; adb shell "rm -f $remote/config $remote/bench; rmdir $remote"' EXIT
{
    echo '1 1 home recent prev next 1 1 1 v2'
    awk -F '|' '{print $1 "=" $3}' ui/options.txt
    echo com.carriez.flutter_hbb
} >"$tmp/config"
adb push "$tmp/config" "$remote/" >/dev/null
benchmark() {
    echo "$1 (ns/op)    native focus   pointer   pinch"
    (cd "$2" && python3 ui/catalog.py)
    zig cc -D_GNU_SOURCE -target aarch64-linux-musl -static -O2 -UNDEBUG -I"$2" tests/bench.c -o "$tmp/bench" -lm
    adb push "$tmp/bench" "$remote/" >/dev/null
    adb shell "cd $remote && chmod 755 bench && $pin ./bench config" >"$tmp/times" 2>&1 || { cat "$tmp/times" >&2; exit 1; }
    python3 -c 'import statistics as s,sys; rows=[list(map(float,l.split())) for l in sys.stdin]; assert len(rows)==7; print("median", *(s.median(c) for c in zip(*rows)))' <"$tmp/times"
}
if [ -n "${1:-}" ]; then
    mkdir "$tmp/base"
    git archive "$1" | tar -x -C "$tmp/base"
    benchmark "$1" "$tmp/base"
fi
benchmark worktree "$PWD"
