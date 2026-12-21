#!/bin/bash
# 发布与验收共用清单和验证规则。只有显式发布才写入 GitHub。
set -euo pipefail
case "$RCODE_CHANNEL" in
    dev) stem=rcode-dev; feed=dev; tag=dev-v$VERSION; key=RCODE_DEV_VERIFY_KEY; opts=(--prerelease --latest=false) ;;
    release) stem=rcode; feed=stable; tag=v$VERSION; key=RCODE_STABLE_VERIFY_KEY; opts=(--latest) ;;
    *) exit 2 ;;
esac
case "$MODE:$RCODE_CHANNEL" in verify:dev|dev:dev|release:release) ;; *) exit 2 ;; esac
if [[ "$GITHUB_REPOSITORY" != rayelzz/RCode || "$GITHUB_REF" != refs/heads/main ]]; then exit 2; fi
resolved=$(python3 tools/desktop-version.py --version "$VERSION" --from-feed "feed/$feed.json")
test "$resolved" = "$VERSION"
public=$(awk -v key="$key" '$2 == key {gsub(/"/,"",$3); print $3}' src/core/update/source.h)
test -n "$public"
manifest="$feed.json"
minisign -Vq -P "$public" -m "feed/$manifest"
base="$stem-$VERSION"
assets=("$base-macos-arm64.dmg" "$base-macos-arm64.zip" "$base-windows-x64-setup.exe" "$base-windows-x64.zip" "$base-linux-x64.tar.gz" "$base-linux-arm64.tar.gz")
for item in "${assets[@]}"; do
    if [[ ! -f "dist/$item" || ! -s "dist/$item" || -L "dist/$item" ]]; then echo "缺包或文件异常 $item" >&2; exit 1; fi
done
python3 tools/update-manifest.py --version "$VERSION" --channel "$RCODE_CHANNEL" --dist dist
umask 077
priv=$(mktemp)
trap 'rm -f "$priv"' EXIT
printf '%s\n' "$UPDATE_MINISIGN_KEY" > "$priv"
unset UPDATE_MINISIGN_KEY
minisign -S -s "$priv" -m "dist/$manifest" -t "RCode $tag"
rm -f "$priv"
minisign -Vq -P "$public" -m "dist/$manifest"
assets+=("$manifest" "$manifest.minisig")
(cd dist && sha256sum "${assets[@]}" > SHA256SUMS && sha256sum -c SHA256SUMS)
if [[ "$MODE" == verify ]]; then
    echo '已完成多平台校验和签名演练，未发布。'
    exit 0
fi
[[ "$GITHUB_SHA" == "$(gh api "repos/$GITHUB_REPOSITORY/commits/main" --jq .sha)" ]] || { echo '主分支已变化，请重新执行发布。'; exit 1; }
assets+=(SHA256SUMS)
paths=()
for item in "${assets[@]}"; do paths+=("dist/$item"); done
if ! gh release view "$tag" >/dev/null 2>&1; then
    notes=(--generate-notes)
    if [[ -f "changelog/$VERSION.zh.md" && -f "changelog/$VERSION.en.md" ]]; then
        { cat "changelog/$VERSION.zh.md"; printf '\n'; cat "changelog/$VERSION.en.md"; } > dist/notes.md
        notes=(--notes-file dist/notes.md)
    fi
    gh release create "$tag" --target "$GITHUB_SHA" --title "RCode $tag" "${notes[@]}" "${opts[@]}" "${paths[@]}"
fi
# 已发布但未成功写入清单时，可以重试。绝不覆盖已发布的同名文件。
test "$(gh api "repos/$GITHUB_REPOSITORY/commits/$tag" --jq .sha)" = "$GITHUB_SHA"
gh release view "$tag" --json isDraft,isPrerelease | jq -e --arg channel "$RCODE_CHANNEL" \
    '(.isDraft == false) and (.isPrerelease == ($channel == "dev"))'
mkdir -p downloaded
gh release download "$tag" --dir downloaded
for item in "${assets[@]}"; do cmp -- "dist/$item" "downloaded/$item"; done
cp "dist/$manifest" "dist/$manifest.minisig" feed/
git -C feed add -- "$manifest" "$manifest.minisig"
git -C feed -c user.name='github-actions[bot]' -c user.email='41898282+github-actions[bot]@users.noreply.github.com' \
    commit -m "ci(update): 发布 $tag 多平台更新清单" -m "- 验证各平台发布文件并同步清单与签名"
git -C feed push origin HEAD:updates
