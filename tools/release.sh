#!/usr/bin/env bash
# Prepares a release of Pad2Link (see docs/RELEASE.md):
#
#   tools/release.sh X.Y.Z
#
# Checks that the branch is main, that nothing but CHANGELOG.md is left to commit, that
# CHANGELOG.md has a "## X.Y.Z" section and that X.Y.Z is newer than the current version. Then
# writes X.Y.Z into CMakeLists.txt, vcpkg.json and the daemon's comment, commits
# "build: version X.Y.Z" with CHANGELOG.md, and tags vX.Y.Z (both signed when git signs commits).
# Nothing leaves the PC: push with
#
#   git push origin main vX.Y.Z
#
# and GitHub builds the installer and prepares the draft release (.github/workflows/release.yml).
set -euo pipefail

VERSION="${1:-}"
if [[ ! "$VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
    echo "usage: tools/release.sh X.Y.Z" >&2
    exit 2
fi
cd "$(dirname "${BASH_SOURCE[0]}")/.."

fail() {
    echo "release: $*" >&2
    exit 1
}

[[ "$(git rev-parse --abbrev-ref HEAD)" == "main" ]] || fail "not on main"
if [[ -n "$(git status --porcelain --untracked-files=no -- . ':!CHANGELOG.md')" ]]; then
    fail "uncommitted changes besides CHANGELOG.md"
fi
git rev-parse -q --verify "refs/tags/v$VERSION" >/dev/null && fail "tag v$VERSION already exists"

CURRENT="$(sed -nE 's/^    VERSION ([0-9]+\.[0-9]+\.[0-9]+)$/\1/p' CMakeLists.txt | head -n 1)"
[[ -n "$CURRENT" ]] || fail "no VERSION found in CMakeLists.txt"
if [[ "$VERSION" == "$CURRENT" || "$(printf '%s\n%s\n' "$CURRENT" "$VERSION" | sort -V | tail -n 1)" != "$VERSION" ]]; then
    fail "$VERSION is not newer than $CURRENT"
fi
grep -qE "^## ${VERSION//./\\.}( |$)" CHANGELOG.md || fail "CHANGELOG.md has no '## $VERSION' section: write the notes first"

sed -i -E "s/^    VERSION [0-9]+\.[0-9]+\.[0-9]+$/    VERSION $VERSION/" CMakeLists.txt
sed -i -E "s/\"version-semver\": \"[0-9]+\.[0-9]+\.[0-9]+\"/\"version-semver\": \"$VERSION\"/" vcpkg.json
sed -i -E "s|^// \"Pad2Link [0-9]+\.[0-9]+\.[0-9]+\"|// \"Pad2Link $VERSION\"|" apps/daemon/main.cpp

git add CMakeLists.txt vcpkg.json apps/daemon/main.cpp CHANGELOG.md
git commit -q -m "build: version $VERSION"
if [[ "$(git config --get commit.gpgsign || true)" == "true" ]]; then
    git tag -s "v$VERSION" -m "Pad2Link $VERSION"
else
    git tag -a "v$VERSION" -m "Pad2Link $VERSION"
fi

echo "Version $VERSION committed and tagged (was $CURRENT):"
git log --oneline -1
echo
echo "Next: git push origin main v$VERSION"
echo "GitHub then builds Pad2Link-$VERSION-setup.exe and prepares the draft release to publish."
