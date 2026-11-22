#!/usr/bin/env bash
# Prints the release notes of a version: its section of CHANGELOG.md, a collapsible list of the commits
# since the previous release, and a list of the downloads.
#   scripts/release-notes.sh VERSION [TAG]
# The commit authors' GitHub names are looked up with the gh CLI (needs GH_TOKEN in GitHub Actions);
# without it, the names from git are used.
set -euo pipefail

version="${1#v}"
tag="${2:-$1}"
cd "$(dirname "$0")/.."

repo="${GITHUB_REPOSITORY:-$(git remote get-url origin | sed -E 's#(\.git)?/*$##; s#^.*github\.com[:/]##')}"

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

# The previous release: the closest earlier tag that is on GitHub. (Local clones also have the tags of
# Prism Launcher, which this repository doesn't publish.)
release_tags="$(git ls-remote --tags origin 2>/dev/null | sed -n 's|.*refs/tags/\([^^]*\)$|\1|p' || true)"
match_args=()
for t in $release_tags; do
    case "$t" in
        [0-9]*.[0-9]*.[0-9]* | v[0-9]*.[0-9]*.[0-9]*) match_args+=(--match "$t") ;;
    esac
done
if [ ${#match_args[@]} -eq 0 ]; then
    match_args=(--match '[0-9]*.[0-9]*.[0-9]*' --match 'v[0-9]*.[0-9]*.[0-9]*')
fi
previous="$(git describe --tags --abbrev=0 "${match_args[@]}" "$tag^" 2>/dev/null || true)"

# "- subject ([`abc1234`](link)) by @login", oldest first, like GitHub's generated release notes
changes=""
if [ -n "$previous" ]; then
    declare -A logins=()
    if command -v gh >/dev/null 2>&1; then
        while read -r sha login; do
            [ -n "$login" ] && logins["$sha"]="$login"
        done < <(gh api --paginate "repos/$repo/compare/$previous...$tag?per_page=100" \
            --jq '.commits[] | "\(.sha) \(.author.login // "")"' 2>/dev/null || true)
    fi
    while IFS=$'\t' read -r sha short author subject; do
        if [ -n "${logins[$sha]:-}" ]; then
            by="@${logins[$sha]}"
        else
            by="$author"
        fi
        changes+="- $subject ([\`$short\`](https://github.com/$repo/commit/$sha)) by $by"$'\n'
    done < <(git log --reverse --no-merges --abbrev=7 --pretty=$'%H\t%h\t%an\t%s' "$previous..$tag")
fi

if [ -n "$notes" ]; then
    printf '%s\n\n' "$notes"
fi

if [ -n "$changes" ]; then
    count="$(printf '%s' "$changes" | grep -c '^- ')"
    # open when there is no changelog section to show instead
    open=""
    [ -z "$notes" ] && open=" open"
    cat <<EOF
<details$open>
<summary><strong>Changes</strong> ($count commits)</summary>

$changes
**Full changelog:** [\`$previous...$tag\`](https://github.com/$repo/compare/$previous...$tag)

</details>

EOF
fi

cat <<EOF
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
