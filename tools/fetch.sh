#!/bin/bash
# Fetch one recipe's upstream source at its pinned commit into build/src/<recipe>.
# Resumes in place; never deletes.
cd "$(dirname "$0")/.." || exit 1
read -r p url sha _ <<<"$(grep "^$1 " ports.list)"
d=build/src/$p
[ -f "$d/.fetched" ] && exit 0
mkdir -p "$d"
export GIT_TERMINAL_PROMPT=0
# old submodule URLs use git://, which GitHub no longer serves
export GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0=url.https://github.com/.insteadOf GIT_CONFIG_VALUE_0=git://github.com/
{
  git -C "$d" init -q
  git -C "$d" config remote.origin.url "$url"
  git -C "$d" config remote.origin.fetch '+refs/heads/*:refs/remotes/origin/*'
  { git -C "$d" fetch -q --depth 1 origin "$sha" || git -C "$d" fetch -q origin; } \
    && git -C "$d" checkout -q "$sha" \
    && { git -C "$d" submodule -q sync --recursive; git -C "$d" submodule -q update --init --recursive --depth 1; }
} >"build/log/$p.fetch" 2>&1 \
  && touch "$d/.fetched" || echo "FETCH FAIL $p: $(tail -2 "build/log/$p.fetch" | tr '\n' ' ')"
