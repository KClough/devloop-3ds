#!/usr/bin/env bash
# Prints the tag to release this commit as, or nothing when there is nothing to release. Writes the notes to $1.
# A pushed v* tag is released as it is. A push to main gets the last version plus one: v0.1.0, v0.1.1, ...
set -euo pipefail
notes=$1
shipped=(source examples devloop.py devloop_return.h devloop_watchdog.h Makefile)
versions() { git tag -l | grep -E '^v[0-9]+\.[0-9]+\.[0-9]+$' | sort -V || true; }

if [[ $GITHUB_REF == refs/tags/* ]]; then
    tag=${GITHUB_REF#refs/tags/}
    last=$(git describe --tags --abbrev=0 --match 'v*' 'HEAD^' 2>/dev/null || true)
else
    if [[ $(git rev-parse HEAD) != $(git rev-parse origin/main) ]]; then
        echo "main has moved on: the newer push makes the release" >&2; exit
    fi
    last=$(versions | tail -n 1)
    if [[ -z $last ]]; then echo "no version yet: push the first tag by hand" >&2; exit; fi
    if git diff --quiet "$last" HEAD -- "${shipped[@]}"; then
        echo "no released file has changed since $last" >&2; exit
    fi
    tag=${last%.*}.$((${last##*.} + 1))
fi
{
    cat RELEASE.md
    if [[ -n $last ]]; then printf '\nChanges since %s:\n\n' "$last"; git log --no-merges --format='- %s' "$last..HEAD"; fi
} > "$notes"
echo "$tag"
