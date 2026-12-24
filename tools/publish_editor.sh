#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 TankRig contributors
# Publish tools/editor/index.html on GitHub Pages: the branch gh-pages holds that page alone, as index.html.
#   tools/publish_editor.sh [REMOTE]      REMOTE defaults to origin; the page as committed in HEAD
# Once, on GitHub: Settings, Pages, "Deploy from a branch", gh-pages, / (root).
set -e
cd "$(dirname "$0")/.."
REMOTE="${1:-origin}"
page="$(git rev-parse HEAD:tools/editor/index.html)"
empty="$(git hash-object -w --stdin </dev/null)"          # (.nojekyll: served as it is)
tree="$(printf '100644 blob %s\t.nojekyll\n100644 blob %s\tindex.html\n' "$empty" "$page" | git mktree)"
parent="$(git ls-remote "$REMOTE" refs/heads/gh-pages | cut -f1)"
if [ -n "$parent" ]; then
    git fetch -q "$REMOTE" gh-pages
    [ "$(git rev-parse "$parent^{tree}")" != "$tree" ] || { echo "the published page is already this one"; exit 0; }
fi
commit="$(git commit-tree "$tree" ${parent:+-p "$parent"} -m "Editor of $(git log -1 --format=%h -- tools/editor/index.html)")"
git push "$REMOTE" "$commit:refs/heads/gh-pages"
