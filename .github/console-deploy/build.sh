#!/usr/bin/env bash
# Console だけを、配信用の置き場（console-deploy ブランチの作業ツリー）に写す。
#
#   bash .github/console-deploy/build.sh <Console のフォルダ> <置き場>
#
# 置き場の中身は、.git を残して全部消してから写し直す（Console 側で消したファイルも消える）。
# 写さないもの: CHECKLIST.md（開発用のメモ。本番でも配信していない）。
# 足すもの: .github/console-deploy/htaccess を .htaccess として置く（.git と .md を見せない）。
# GitHub Actions（.github/workflows/console-deploy.yml）と、手元での確認の両方から使う。
set -euo pipefail

src=${1:?Console のフォルダを指定}
out=${2:?置き場を指定}
here=$(cd "$(dirname "$0")" && pwd)

test -f "$src/index.html" || { echo "not a console folder: $src" >&2; exit 1; }
mkdir -p "$out"

find "$out" -mindepth 1 -maxdepth 1 ! -name .git -exec rm -rf {} +
cp -R "$src"/. "$out"/
rm -f "$out/CHECKLIST.md"
cp "$here/htaccess" "$out/.htaccess"

echo "copied $(find "$out" -type f ! -path '*/.git*' | wc -l) files to $out"
