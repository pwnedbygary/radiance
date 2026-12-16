#!/bin/sh
# upstream-sync.sh -- fetch Codeberg's main and merge it into the current branch without
# rewriting this fork's commits.
#
#   scripts/upstream-sync.sh           fetch upstream/main and merge it into the current branch
#   scripts/upstream-sync.sh --check   only report how many upstream commits are waiting
#
# The upstream remote is created or updated to $RADIANCE_UPSTREAM (default Codeberg). A clean
# merge keeps our commits in place and produces a merge commit; a conflicting merge stops with
# the conflicts in the working tree for you to resolve (nothing is aborted or force-pushed).
set -eu

UPSTREAM_URL=${RADIANCE_UPSTREAM:-https://codeberg.org/StillDeadcode/radiance.git}
MODE=${1:-merge}

cd "$(git rev-parse --show-toplevel)"

if git remote get-url upstream >/dev/null 2>&1; then
    git remote set-url upstream "$UPSTREAM_URL"
else
    git remote add upstream "$UPSTREAM_URL"
fi

git fetch --no-tags upstream main

if git merge-base --is-ancestor upstream/main HEAD; then
    echo "Already up to date with upstream/main."
    exit 0
fi

count=$(git rev-list --count HEAD..upstream/main)

if [ "$MODE" = "--check" ] || [ "$MODE" = "check" ]; then
    echo "$count new upstream commit(s) available:"
    git log --oneline HEAD..upstream/main | head -20
    exit 0
fi

if [ -n "$(git status --porcelain)" ]; then
    echo "Working tree has uncommitted changes; commit or stash them first." >&2
    exit 1
fi

branch=$(git branch --show-current)
echo "Merging $count upstream commit(s) into $branch..."
if git merge --no-edit upstream/main; then
    echo "Merged cleanly. Review and test, then push with: git push origin $branch"
else
    echo "Merge conflicts need manual resolution; none of our commits were clobbered." >&2
    echo "Resolve the conflicts, then: git add <files> && git commit && git push origin $branch" >&2
    exit 1
fi
