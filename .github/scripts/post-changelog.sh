#!/bin/sh
# Appends one comment with the Changelog lines of each merged PR that is not yet on
# the running "Changelog" issue, creating and pinning the issue when it is missing.
# A run catches up on whatever an earlier run missed. Needs GH_TOKEN and REPO in the
# environment. PR bodies are read through the API and never executed.
set -eu

title=Changelog
here=$(dirname "$0")
# PRs merged before this date are either on the issue already or have nothing to list.
since=2026-12-01

# Open bot-authored "Changelog" issues, oldest first.
list_issues() {
	gh issue list --repo "$REPO" --state open --author 'github-actions[bot]' --limit 100 \
		--json number,title,author \
		--jq "map(select(.title == \"$title\" and .author.login == \"app/github-actions\")) | sort_by(.number) | .[].number"
}

number=$(list_issues | head -n 1)
posted=
if [ -n "$number" ]; then
	# Only the bot's own comments count, and only their first line, so nobody can forge a marker.
	posted=$(gh api --paginate "repos/$REPO/issues/$number/comments" \
		--jq '.[] | select(.user.login == "github-actions[bot]") | .body | split("\n")[0]')
fi

# Of the 100 most recently updated closed PRs, the merged ones, oldest merge first.
# The repository's own master is skipped: its changes were listed by the PRs that brought them.
prs=$(gh api "repos/$REPO/pulls?state=closed&sort=updated&direction=desc&per_page=100")
prs=$(printf '%s' "$prs" | jq -c --arg repo "$REPO" --arg since "$since" '
	map(select(.merged_at != null and .merged_at >= $since
		and (.base.ref == "develop" or .base.ref == "master")
		and (.head.ref != "master" or .head.repo.full_name != $repo)))
	| sort_by(.merged_at) | .[]')

printf '%s\n' "$prs" | while IFS= read -r pr; do
	[ -n "$pr" ] || continue
	pr_number=$(printf '%s' "$pr" | jq -r .number)
	marker="<!-- changelog-feed pr=$pr_number -->"
	if printf '%s\n' "$posted" | grep -qxF -- "$marker"; then continue; fi

	lines=$(printf '%s' "$pr" | jq -r '.body // ""' | sh "$here/extract-changelog.sh")
	[ -n "$lines" ] || continue

	if [ -z "$number" ]; then
		gh issue create --repo "$REPO" --title "$title" \
			--body 'Running list of the Changelog lines of merged pull requests, one comment per PR.' >/dev/null
		number=$(list_issues | head -n 1)
		id=$(gh api "repos/$REPO/issues/$number" --jq .node_id)
		gh api graphql -f query='mutation($id: ID!) { pinIssue(input: {issueId: $id}) { issue { number } } }' \
			-f id="$id" >/dev/null || echo "Could not pin issue $number, pin it manually." >&2
	fi

	url=$(printf '%s' "$pr" | jq -r .html_url)
	sha=$(printf '%s' "$pr" | jq -r .merge_commit_sha)
	date=$(printf '%s' "$pr" | jq -r '.merged_at[:10]')
	commit="https://github.com/$REPO/commit/$sha"

	# Defuse @mentions so the feed never pings anyone.
	lines=$(printf '%s\n' "$lines" | sed 's/@/@\xe2\x80\x8b/g')
	gh issue comment "$number" --repo "$REPO" --body "$(printf '%s\n**%s** - %s - [`%.7s`](%s)\n\n%s\n' "$marker" "$date" "$url" "$sha" "$commit" "$lines")"
	echo "PR $pr_number added to issue $number."
done
