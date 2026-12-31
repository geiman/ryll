#!/usr/bin/env bash
# wave2-mechanical.sh — pre-push audit, scriptable parts of wave 2.
#
# Reports findings as plain text, and never fails because of one. Read the
# output and decide what to fix, then spawn the judgment agents.
#
# Usage: tools/audit/wave2-mechanical.sh
#
# AUDIT_RANGE says which commits to audit: PUSH-AUDIT.md describes it.
#
# Exit status: 0 if everything was reported, and otherwise
#   5  could not cd to the repository root
#   6  the audit range is bad, could not be read, or holds no commits, or
#      the script was given an argument

set -u

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
cd "$REPO_ROOT" || exit 5

bold() { printf '\033[1m%s\033[0m\n' "$*"; }

# A failed read leaves nothing to search, which reads as "(none)".
unreadable() {
    echo "FAIL: could not read the audited range" >&2
    exit 6
}

# added_lines -- the lines a unified diff on stdin adds, each with its '+'.
# Taken from inside the hunks, because by its text alone '+++ b/x' can be
# either a file header or an added line that begins with '++'.
added_lines() {
    awk '/^diff / { hunk = 0 } /^@@/ { hunk = 1 } hunk && /^\+/'
}

# show_capped CAP CONTENT -- print the first CAP lines of CONTENT under a line
# with the true total, so that a reader can tell a list that was cut.
show_capped() {
    local cap="$1" content="$2" total
    if [[ -z "$content" ]]; then
        echo "(none)"
        return
    fi
    total=$(wc -l <<< "$content")
    if ((total > cap)); then
        echo "showing first $cap of $total:"
    else
        echo "$total hit(s):"
    fi
    head -n "$cap" <<< "$content"
}

if (($#)); then
    echo "FAIL: wave2-mechanical.sh takes no arguments; set AUDIT_RANGE to name the commits" >&2
    exit 6
fi

# shellcheck source=tools/audit/audit-range.sh
. "$SCRIPT_DIR/audit-range.sh"
audit_range_resolve || exit 6
# Every section below is about the range, and "(none)" would claim that
# something had been examined.
if ((${#AUDIT_RANGE_MEMBERS[@]} == 0)); then
    audit_range_summary
    echo "FAIL: no commits were audited" >&2
    exit 6
fi

WORK="$(mktemp -d)" || unreadable
trap 'rm -rf "$WORK"' EXIT

RS_DIFF=$(audit_range_diff -- '*.rs') || unreadable
RS_ADDED=$(added_lines <<< "$RS_DIFF")

bold "=== wave 2a: TODO / FIXME / HACK in changed files ==="
# Through a file, because mapfile hides a failed reader.
audit_range_files ':!docs/plans' > "$WORK/list" || unreadable
mapfile -d '' -t FILES < "$WORK/list"
HITS=''
for file in "${FILES[@]}"; do
    # Piped, and not held in a variable, which would drop the NULs that tell
    # grep a file is binary.
    found=$(audit_range_show "$file" \
        | grep -InH --label="$file" -E '\b(TODO|FIXME|HACK|XXX)\b'
        exit "${PIPESTATUS[0]}") || unreadable
    HITS+="${found:+$found$'\n'}"
done
if [[ -n "$HITS" ]]; then
    printf '%s' "$HITS"
else
    echo "(none)"
fi
echo

bold "=== wave 2a: new #[allow(dead_code)] in changed files ==="
DEAD_CODE=$(grep -E 'allow\(dead_code\)' <<< "$RS_ADDED")
show_capped 20 "$DEAD_CODE"
if [[ -n "$DEAD_CODE" ]]; then
    echo "(consider whether the dead code can be deleted instead)"
fi
echo

bold "=== wave 2b: new test count in changed files ==="
echo "new #[test] functions: $(grep -cE '^\+\s*#\[test\]' <<< "$RS_ADDED")"
# Deleted files count, which audit_range_files leaves out.
RS_NAMES=$(audit_range_diff --name-only -- '*.rs') || unreadable
echo "rust files changed: $(LC_ALL=C sort -u <<< "$RS_NAMES" | grep -c .)"
echo

bold "=== wave 2c: doc files touched in changed set ==="
NAMES=$(audit_range_diff --name-only) || unreadable
DOCS=$(LC_ALL=C sort -u <<< "$NAMES" \
    | grep -E '^(README\.md|ARCHITECTURE\.md|AGENTS\.md|STYLEGUIDE\.md|docs/)')
if [[ -n "$DOCS" ]]; then
    echo "$DOCS"
else
    echo "WARNING: no documentation files touched.  Did the changes merit doc updates?"
fi
echo

bold "=== wave 2d: security smoke ==="
echo "new unsafe{} blocks in changed files:"
show_capped 10 "$(grep -E '\bunsafe\b' <<< "$RS_ADDED")"
echo

echo "new .unwrap() / .expect() in changed code:"
PANICKY=$(grep -E '\.(unwrap|expect)\s*\(' <<< "$RS_ADDED")
show_capped 20 "$PANICKY"
if [[ -n "$PANICKY" ]]; then
    echo "(review each: are they panic-safe given the inputs?)"
fi
echo

bold "=== wave 2 mechanical complete ==="
audit_range_summary || exit 6
echo
echo "now spawn agents for the judgment-needing parts:"
echo "  2a-judgment: code quality / missed abstractions"
echo "  2c-judgment: doc accuracy vs code intent"
echo "  2d-judgment: security review (input validation, TLS, concurrency)"
exit 0
