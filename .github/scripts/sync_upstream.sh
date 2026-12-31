#!/usr/bin/env bash
# Merges upstream into SYNC_BRANCH and opens (or updates) a PR. Run by
# .github/workflows/sync-upstream.yml from a full clone; see docs/upstream_sync.md.
#
# Commit messages, file names and URLs from upstream are untrusted text: they are only ever
# written to files and shown inside code blocks, never evaluated.
set -euo pipefail

: "${UPSTREAM_REPO:?}" "${UPSTREAM_BRANCH:?}" "${BASE_BRANCH:?}" "${SYNC_BRANCH:?}" "${GITHUB_REPOSITORY:?}"
UPSTREAM_URL="${UPSTREAM_URL:-https://github.com/$UPSTREAM_REPO.git}"
SERVER="${GITHUB_SERVER_URL:-https://github.com}"
SUMMARY="${GITHUB_STEP_SUMMARY:-/dev/null}"
ISSUE_TITLE="Upstream sync needs a hand"
MAX_LINES=100
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

# Prints a file as a code block, cut to MAX_LINES. Backticks are replaced so the text cannot
# close the block (inside one, @names and links do nothing).
code_block() {
	local total
	total=$(wc -l < "$1")
	echo '```text'
	head -n "$MAX_LINES" "$1" | tr '`' "'" | cut -c1-200
	if [ "$total" -gt "$MAX_LINES" ]; then echo "... and $((total - MAX_LINES)) more"; fi
	echo '```'
}

issues_enabled() { [ "$(gh api "repos/$GITHUB_REPOSITORY" --jq .has_issues)" = "true" ]; }

open_issue() {
	gh issue list -R "$GITHUB_REPOSITORY" --state open --limit 100 --json number,title \
		--jq "[.[] | select(.title == \"$ISSUE_TITLE\")][0].number // empty"
}

# Fails the run (GitHub emails about failed scheduled runs) with the reason in its summary, and
# keeps one issue up to date when the repository has Issues turned on.
needs_a_hand() {
	cat "$1" >> "$SUMMARY"
	if issues_enabled; then
		local number
		number=$(open_issue)
		if [ -n "$number" ]; then
			gh issue edit "$number" -R "$GITHUB_REPOSITORY" --body-file "$1" > /dev/null
		else
			gh issue create -R "$GITHUB_REPOSITORY" --title "$ISSUE_TITLE" --body-file "$1" > /dev/null
		fi
	fi
	echo "::error title=$ISSUE_TITLE::$2 See the run summary."
	exit 1
}

close_issue() {
	issues_enabled || return 0
	local number
	number=$(open_issue)
	if [ -n "$number" ]; then
		gh issue close "$number" -R "$GITHUB_REPOSITORY" --comment "The latest upstream sync went through." > /dev/null
	fi
}

git config user.name "github-actions[bot]"
git config user.email "41898282+github-actions[bot]@users.noreply.github.com"
git fetch -q --no-tags "$UPSTREAM_URL" "+refs/heads/$UPSTREAM_BRANCH:refs/remotes/upstream/$UPSTREAM_BRANCH"
base="origin/$BASE_BRANCH"
upstream="upstream/$UPSTREAM_BRANCH"

count=$(git rev-list --count "$base..$upstream")
if [ "$count" -eq 0 ]; then
	echo "Up to date with $UPSTREAM_REPO." | tee -a "$SUMMARY"
	close_issue
	exit 0
fi
commits="$count new commits"
if [ "$count" -eq 1 ]; then commits="1 new commit"; fi
fork_point=$(git merge-base "$base" "$upstream")

git log --no-merges --date=short --format='%h %ad %s' "$base..$upstream" > "$work/commits"
git diff --name-only --no-renames "$fork_point" "$upstream" | sort > "$work/theirs"
git diff --name-only --no-renames "$fork_point" "$base" | sort > "$work/ours"
comm -12 "$work/ours" "$work/theirs" > "$work/both"
# Files that decide what a build runs, as opposed to what it compiles.
grep -iE '\.(sln|vcxproj|props|targets|ps1|psm1|bat|cmd|exe|dll|lib)$|^\.github/' "$work/theirs" > "$work/build_files" || true

# The sync branch may hold conflict fixes made by hand, with or without an open PR, so it is
# only ever added to. Once everything in it has reached the base branch it starts again from
# there, which is still a plain push: this script never forces one.
pr=$(gh pr list -R "$GITHUB_REPOSITORY" --head "$SYNC_BRANCH" --base "$BASE_BRANCH" --state open --json number --jq '.[0].number // empty')
if git rev-parse -q --verify "origin/$SYNC_BRANCH" > /dev/null && ! git merge-base --is-ancestor "origin/$SYNC_BRANCH" "$base"; then
	git checkout -q -B "$SYNC_BRANCH" "origin/$SYNC_BRANCH"
	sources=("$base" "$upstream")
else
	git checkout -q -B "$SYNC_BRANCH" "$base"
	sources=("$upstream")
fi
before=$(git rev-parse HEAD)

for source in "${sources[@]}"; do
	if git merge --no-edit --no-ff -m "Merge $source into $SYNC_BRANCH" "$source" > "$work/merge" 2>&1; then
		continue
	fi
	git diff --name-only --diff-filter=U > "$work/conflicts"
	git merge --abort 2> /dev/null || true
	{
		echo "## Upstream sync stopped"
		echo
		if [ -s "$work/conflicts" ]; then
			echo "\`$UPSTREAM_REPO\` has $commits, but merging \`$source\` conflicts in:"
			echo
			code_block "$work/conflicts"
		else
			echo "Merging \`$source\` failed:"
			echo
			code_block "$work/merge"
		fi
		echo
		echo "Nothing was pushed. Merge it by hand on \`$SYNC_BRANCH\` (steps in \`docs/upstream_sync.md\`) and open a PR."
	} > "$work/report"
	needs_a_hand "$work/report" "Merging $source did not work."
done

# Web addresses in the lines upstream adds that this repository's code does not already hold.
urls='(https?|wss?|ftp)://[A-Za-z0-9._~:/?#@!$&()*+,;=%-]+'
paths=(':!docs' ':!depends' ':!*.md')
git diff "$fork_point" "$upstream" -- "${paths[@]}" | grep -a '^+' | grep -aoE "$urls" | sort -u > "$work/new_urls" || true
git grep -ahoE "$urls" "$base" -- "${paths[@]}" | sort -u > "$work/old_urls" || true
comm -23 "$work/new_urls" "$work/old_urls" > "$work/urls"

{
	echo "Brings in $commits from [\`$UPSTREAM_REPO\`]($SERVER/$UPSTREAM_REPO). Opened by the **Sync upstream** workflow."
	echo
	echo "**Merge with \"Create a merge commit\", not squash or rebase.** Those drop the link to upstream's history, so every later sync would bring the same commits and conflicts back."
	echo
	echo "**The build has not run.** It runs scripts from this code, so it waits for you:"
	echo
	echo "1. Look through the changes, starting with the build files and web addresses below."
	echo "2. If they look fine, open [**Build**]($SERVER/$GITHUB_REPOSITORY/actions/workflows/build.yml), press **Run workflow** and pick the \`$SYNC_BRANCH\` branch."
	echo "3. When it passes, try the build in-game, then merge. Merging also builds \`$BASE_BRANCH\`, so do not merge anything you would not build."
	echo
	echo "### Build files changed"
	echo
	if [ -s "$work/build_files" ]; then
		echo "Upstream changed these scripts, project files or binaries. They can run commands during a build, or end up in it as they are."
		echo
		code_block "$work/build_files"
	else
		echo "None."
	fi
	echo
	echo "### Changed on both sides"
	echo
	if [ -s "$work/both" ]; then
		echo "Files that this fork and upstream have both changed: the likeliest places for something to break."
		echo
		code_block "$work/both"
	else
		echo "None."
	fi
	echo
	echo "### New web addresses in the code"
	echo
	if [ -s "$work/urls" ]; then code_block "$work/urls"; else echo "None found."; fi
	echo
	echo "A simple text search: it does not see addresses built up in code or written without \`https://\`."
	echo
	echo "### New commits"
	echo
	code_block "$work/commits"
} > "$work/body"

if [ "$(git rev-parse HEAD)" != "$before" ]; then
	if ! git push origin "HEAD:refs/heads/$SYNC_BRANCH" 2> "$work/push"; then
		cat "$work/push" >&2
		{
			echo "## Upstream sync stopped"
			echo
			echo "The merge worked but the push was refused. The usual reason is that upstream changed files under \`.github/workflows\`, which this workflow is not allowed to push. Merge it by hand on \`$SYNC_BRANCH\` (steps in \`docs/upstream_sync.md\`)."
			echo
			code_block "$work/push"
		} > "$work/report"
		needs_a_hand "$work/report" "The push was refused."
	fi
	pushed=1
fi

if [ -n "$pr" ]; then
	if [ -z "${pushed:-}" ]; then
		echo "PR #$pr already has everything from upstream." | tee -a "$SUMMARY"
		close_issue
		exit 0
	fi
	# The PR's own description may have been edited by hand, so the news goes in a comment.
	gh pr comment "$pr" -R "$GITHUB_REPOSITORY" --body-file "$work/body" > /dev/null
	echo "Updated PR #$pr." | tee -a "$SUMMARY"
elif ! gh pr create -R "$GITHUB_REPOSITORY" --head "$SYNC_BRANCH" --base "$BASE_BRANCH" \
	--title "Sync with upstream ($commits)" --body-file "$work/body" 2> "$work/pr" | tee -a "$SUMMARY"; then
	cat "$work/pr" >&2
	{
		echo "## Upstream sync: branch pushed, PR not opened"
		echo
		echo "Turn on **Settings > Actions > General > Allow GitHub Actions to create and approve pull requests** and run this again, or [open the PR yourself]($SERVER/$GITHUB_REPOSITORY/compare/$BASE_BRANCH...$SYNC_BRANCH?expand=1)."
		echo
		code_block "$work/pr"
	} > "$work/report"
	needs_a_hand "$work/report" "The PR could not be opened."
fi

# The build is left for a person to start: it runs scripts from the code it builds.
close_issue
