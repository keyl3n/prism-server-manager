#!/usr/bin/env bash
# Prints the release notes of a version: its section of CHANGELOG.md, or if there is none,
# the commits since the previous release. Followed by a list of the downloads.
#   scripts/release-notes.sh VERSION [TAG]
set -euo pipefail

version="${1#v}"
tag="${2:-$1}"
cd "$(dirname "$0")/.."

# the "## 1.2.3" (or "## [1.2.3] - date") section, up to the next "## " heading
notes="$(awk -v v="$version" '
    /^## / {
        if (found) exit
        h = $2
        gsub(/[][]/, "", h)
        sub(/^v/, "", h)
        if (h == v) { found = 1; next }
    }
    found { print }
' CHANGELOG.md 2>/dev/null | sed -e '/./,$!d' | sed -e ':a' -e '/^\n*$/{$d;N;ba' -e '}')"

if [ -z "$notes" ]; then
    previous="$(git describe --tags --abbrev=0 --match '[0-9]*.[0-9]*.[0-9]*' --match 'v[0-9]*.[0-9]*.[0-9]*' "$tag^" 2>/dev/null || true)"
    range="${previous:+$previous..}$tag"
    notes="### Changes"$'\n\n'"$(git log --no-merges --pretty='- %s' "$range")"
fi

cat <<EOF
$notes

### Downloads

**Windows (x64)**

- \`PrismServerManager-Windows-x64-Setup-$version.exe\`: installer
- \`PrismServerManager-Windows-x64-$version.zip\`: the program, keeps its data in \`%APPDATA%\\PrismServerManager\`
- \`PrismServerManager-Windows-x64-Portable-$version.zip\`: portable, keeps its data next to the program

**Linux (x86_64)**

- \`PrismServerManager-Linux-x86_64-$version.AppImage\`: make it executable and run it, keeps its data in \`~/.local/share/PrismServerManager\`
- \`PrismServerManager-Linux-x86_64-Portable-$version.tar.gz\`: portable, keeps its data next to the program

**macOS (Intel and Apple Silicon, macOS 12 or newer)**

- \`PrismServerManager-macOS-$version.dmg\`: disk image, drag the app to Applications
- \`PrismServerManager-macOS-$version.zip\`: the app in a zip

The builds aren't code signed. Windows SmartScreen may warn when starting them. On macOS, open the app the first time with right-click → Open, or run \`xattr -cr "/Applications/Prism Server Manager.app"\`.
EOF
