#!/usr/bin/env bash
#
# Runs the clang static analyzer over the daemon, payload and loader units.
#
# The scripting-addition payload and loader run inside or next to Dock.app and
# must stay free of warnings. The daemon's units are compared with a baseline,
# empty with Apple clang: a new warning or an increased count fails the run.
#
# usage: tools/analyze.sh [--update-baseline]

set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
baseline="$root/tools/analyzer-baseline.txt"
clang=${CLANG:-/usr/bin/clang}
flags=(--analyze -std=c11 -fno-objc-arc -F/System/Library/PrivateFrameworks -o /dev/null)

cd "$root"

status=0
for arch in arm64 x86_64; do
	for source in src/osax/payload.m src/osax/loader.m; do
		if ! "$clang" "${flags[@]}" -arch "$arch" -Xanalyzer -analyzer-werror "$source"; then
			echo "error: $source ($arch) has analyzer warnings" >&2
			status=1
		fi
	done
done

# Line numbers shift with every edit, so findings are keyed by normalized
# source path, message and checker, then counted per key.
daemon_sources=(src/yabai_main.m src/misc/misc.m src/navigation/navigation_effects.m
    src/sa/sa_unity.m src/displays/displays.m src/applications/applications.m
    src/spaces/spaces.m src/windows/windows.m src/events/events.m src/events/handlers.m src/ipc/ipc.m)
collect_warnings() {
    for source in "$@"; do
        "$clang" "${flags[@]}" -arch arm64 -Xanalyzer -analyzer-opt-analyze-headers "$source" 2>&1
    done | python3 tools/analyzer_warnings.py | sort | uniq -c | sed -E 's/^ +//'
}

findings=$(collect_warnings "${daemon_sources[@]}")
print_findings() { [[ -z $findings ]] || printf '%s\n' "$findings"; }

if [[ ${1:-} == --update-baseline ]]; then
	print_findings >"$baseline"
	echo "updated $baseline"
	exit $status
fi

# Each line is "<count> <file>: <message> [<checker>]".
regressions=$(print_findings | awk '
    FILENAME != "-" { count = $1; sub(/^[0-9]+ /, ""); allowed[$0] = count; next }
    { count = $1; sub(/^[0-9]+ /, ""); if (count > allowed[$0] + 0) print count " (baseline " allowed[$0] + 0 ") " $0 }
' "$baseline" -)
if [[ -n $regressions ]]; then
	echo "error: new analyzer warnings in the daemon units:" >&2
	printf '%s\n' "$regressions" >&2
	status=1
fi

exit $status
