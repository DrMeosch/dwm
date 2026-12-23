#!/bin/sh
# Regression check for .github/scripts/extract-changelog.sh and post-changelog.sh
# (the "Changelog feed" workflow), using a stub gh that records its calls.
set -eu

root=$1
scripts="$root/.github/scripts"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM

fail() { echo "changelog feed: $1" >&2; exit 1; }

extract() {
	printf '%b' "$1" | sh "$scripts/extract-changelog.sh"
}

[ "$(extract '## Changelog\nFixed: a bug\n')" = 'Fixed: a bug' ] || fail 'entry not extracted'
[ "$(extract '## Changelog\r\n- Added: x\r\n- Fixed: y\r\n## Notes\nz')" = "$(printf -- '- Added: x\n- Fixed: y')" ] || fail 'multi-line section'
[ -z "$(extract '## Changelog\nnone\n')" ] || fail 'none must be skipped'
[ -z "$(extract '## Changelog\r\n- None.\r\n')" ] || fail 'None. must be skipped'
[ -z "$(extract '## Changelog\n<!-- c -->\n- Added:\n')" ] || fail 'comment and bare prefix must be skipped'
[ -z "$(extract '## Summary\nx\n')" ] || fail 'missing section must be skipped'
[ "$(extract '## Changelog\nFixed: a bug\n\n<!-- no-mistakes-pr-appendix:v1 sha256=0 -->\nRisk: low\n')" = 'Fixed: a bug' ] || fail 'tool appendix must not be extracted'

mkdir "$tmp/bin"
# Stateful stub: STUB_ISSUE is the number of an existing bot-authored issue (or empty);
# issue list only returns it for --author 'github-actions[bot]'.
cat >"$tmp/bin/gh" <<'STUB'
#!/bin/sh
echo "$*" >>"$STUB_LOG"
case "$1 $2" in
"api repos/o/r/pulls?"*) cat "$STUB_PRS" ;;
"api --paginate")
	[ -s "$STUB_COMMENTS" ] || exit 0
	while [ $# -gt 0 ] && [ "$1" != --jq ]; do shift; done
	jq -s '[.[] | {user: {login: .user}, body: .body}]' "$STUB_COMMENTS" | jq -r "$2" ;;
"issue list")
	[ -z "$STUB_LIST_FAILS" ] || exit 1
	case "$*" in
	*"--author github-actions[bot]"*)
		if [ -f "$STUB_CREATED" ]; then echo 9; else printf '%s\n' $STUB_ISSUE; fi ;;
	esac ;;
"issue create") : >"$STUB_CREATED"; echo https://github.com/o/r/issues/9 ;;
"issue comment") jq -nc --arg b "$7" '{user: "github-actions[bot]", body: $b}' >>"$STUB_COMMENTS" ;;
esac
STUB
chmod +x "$tmp/bin/gh"

# pr NUMBER BODY [MERGED_AT [BASE [HEAD]]]: one entry of the closed PR list; "" as MERGED_AT is unmerged.
pr() {
	jq -nc --argjson n "$1" --arg b "$2" --arg m "${3-2026-12-02T03:04:05Z}" --arg base "${4:-develop}" --arg head "${5:-topic}" \
		'{number: $n, body: $b, html_url: "https://github.com/o/r/pull/\($n)", merge_commit_sha: "abcdef0123456789",
		  merged_at: (if $m == "" then null else $m end), base: {ref: $base}, head: {ref: $head, repo: {full_name: "o/r"}}}'
}
# run ISSUE PR...
run() {
	issue=$1; shift
	: >"$tmp/log"; rm -f "$tmp/created"
	printf '%s\n' "$@" | jq -s . >"$tmp/prs"
	PATH="$tmp/bin:$PATH" STUB_LOG="$tmp/log" STUB_PRS="$tmp/prs" STUB_COMMENTS="$tmp/comments" STUB_ISSUE=$issue STUB_CREATED="$tmp/created" STUB_LIST_FAILS="${STUB_LIST_FAILS-}" \
		GH_TOKEN=x REPO=o/r sh "$scripts/post-changelog.sh" >/dev/null 2>&1
}
posted() { jq -r '.body | split("\n")[0] | capture("pr=(?<n>[0-9]+)").n' "$tmp/comments" | tr '\n' ' '; }

fix='## Changelog
Fixed: a bug for @someone'

rm -f "$tmp/comments"
run 5 "$(pr 7 "$fix")"
grep -q '^issue comment 5 ' "$tmp/log" || fail 'comment not posted to existing issue'
grep -q 'issue create' "$tmp/log" && fail 'existing issue must not be recreated'
grep -q 'abcdef0' "$tmp/comments" && grep -q '2026-12-02' "$tmp/comments" && grep -q 'pull/7' "$tmp/comments" \
	&& grep -q 'commit/abcdef0123456789' "$tmp/comments" && grep -q 'Fixed: a bug' "$tmp/comments" \
	&& grep -qF '<!-- changelog-feed pr=7 -->' "$tmp/comments" || fail 'comment lacks marker, date, PR link, commit link or lines'
grep -q '@someone' "$tmp/comments" && fail '@mention must be defused'

# The next run posts what is missing, oldest merge first, and nothing twice.
run 5 "$(pr 12 "$fix" 2026-12-09T00:00:00Z master)" "$(pr 7 "$fix")" "$(pr 11 "$fix" 2026-12-08T00:00:00Z)"
[ "$(posted)" = '7 11 12 ' ] || fail "missed PRs not caught up in merge order: $(posted)"

# A stranger's comment, and a marker that is not on the bot comment's first line, must not suppress the PR.
jq -nc '{user: "stranger", body: "<!-- changelog-feed pr=7 -->"}' >"$tmp/comments"
jq -nc '{user: "github-actions[bot]", body: "x\n<!-- changelog-feed pr=7 -->"}' >>"$tmp/comments"
run 5 "$(pr 7 "$fix")"
[ "$(grep -c '^{"user":"github-actions' "$tmp/comments")" = 2 ] || fail 'forged markers must not suppress the PR'

rm -f "$tmp/comments"
run '' "$(pr 7 "$fix")" "$(pr 8 "$fix" 2026-12-08T00:00:00Z)"
grep -q '^issue lock' "$tmp/log" && fail 'a locked issue would reject the bot comments'
[ "$(grep -c '^issue create' "$tmp/log")" = 1 ] || fail 'missing issue must be created once'
grep -q 'pinIssue' "$tmp/log" || fail 'created issue must be pinned'
[ "$(grep -c '^issue comment 9 ' "$tmp/log")" = 2 ] || fail 'comments not posted to the new issue'

rm -f "$tmp/comments"
for none in none '- None.' 'None'; do
	run 5 "$(pr 7 "## Changelog
$none")"
	grep -q 'issue comment' "$tmp/log" && fail "'$none' must not be posted"
done
run '' "$(pr 1 "$fix" '')" "$(pr 2 "$fix" 2026-11-30T23:59:59Z)" "$(pr 3 "$fix" 2026-12-02T00:00:00Z feature)" \
	"$(pr 4 "$fix" 2026-12-02T00:00:00Z develop master)"
grep -qE '^issue (create|comment)' "$tmp/log" && fail 'unmerged, old, side-branch and master-sync PRs must not be posted'

rm -f "$tmp/comments"
STUB_LIST_FAILS=1
run 5 "$(pr 7 "$fix")" && fail 'a failed issue lookup must fail the run'
grep -qE '^issue (create|comment)' "$tmp/log" && fail 'a failed issue lookup must not create or post'

echo 'changelog feed: ok'
