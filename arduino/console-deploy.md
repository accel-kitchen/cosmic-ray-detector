# Console の配信（git pull で更新する）

対象: `https://accel-kitchen.com/app/cosmicray-monitor/`（Apache、SSH ポート 3465）。
目的: Web Console（`arduino/v2/console/`）だけを、サーバーで `git pull` するだけで更新できるようにする。

## しくみ

```
master に push（arduino/v2/console/ が変わったとき）
  └─ GitHub Actions「console-deploy」（.github/workflows/console-deploy.yml）
       └─ console-deploy ブランチに 1 コミット積む（根 = Console の中身。force push しない）
            └─ サーバー: cd <配信フォルダ> && git pull --ff-only
```

- `console-deploy` ブランチに入るのは `arduino/v2/console/` の中身だけ（`index.html`、`assets/`、`firmware/` の書き込み用バイナリなど）。CAD・KiCad・ファームのソースは入らない。
- 入れないもの: `CHECKLIST.md`（開発用のメモ。今の本番でも 404）。
- 足すもの: `.htaccess`（元は `.github/console-deploy/htaccess`）。`.git` と `.md` を 404 にする。
- 中身は `.github/console-deploy/build.sh` が作る。手元で同じものを作るには:
  `bash .github/console-deploy/build.sh arduino/v2/console <空のフォルダ>`
- **配信されるのは、master にコミットして push したものだけ**。手元の作業ツリーの変更は載らない。

## 0. 先にすること（手元）

1. Console の変更をコミットして master を push する。手で本番に写した変更がコミットされていないと、
   git 運用へ切り替えたときに本番が古い版に戻る。（2026-12-19 に、そのとき本番にあった版を c18a273 でコミットして push 済み。）
2. GitHub の Actions タブで「console-deploy」が成功し、`console-deploy` ブランチができていることを確かめる。
   （仕組みのファイルを push すると、その push で 1 回動く。Actions タブの Run workflow でも動かせる。）

## 1. 初回（サーバー）

以下、`<ユーザー>` は SSH のユーザー名。

```bash
ssh -p 3465 <ユーザー>@accel-kitchen.com
```

### 1-1. 配信フォルダの場所を確かめる

```bash
sudo apachectl -S 2>/dev/null | head -20
grep -rnE "DocumentRoot|Alias|cosmicray-monitor" /etc/apache2/sites-enabled/
```

`/app/cosmicray-monitor/` に当たる実際のフォルダを決めて、変数に入れる（下は例。違えば直す）。

```bash
DIR=/var/www/html/app/cosmicray-monitor          # 配信フォルダ（確かめた値に直す）
GITDIR=$HOME/git/cosmicray-monitor.git           # git の管理情報。ドキュメントルートの外に置く
ls -la "$DIR"                                    # 持ち主と、手で置いたファイル（.htaccess など）を見る
grep -n AllowOverride /etc/apache2/apache2.conf /etc/apache2/sites-enabled/*   # .htaccess が効くか
```

`AllowOverride` の読み方（`$DIR` に当たる `<Directory>` のもの）:

| 値 | `.htaccess` | すること |
|---|---|---|
| `None` | 無視される | そのままでよい（守りは `--separate-git-dir` だけになる。1-4 で `.git` を確かめる） |
| `All`、または `FileInfo` を含む | 効く | そのままでよい |
| それ以外（`AuthConfig` だけ など） | **500 エラーで全ページが開かなくなる** | 1-3 の前に `rm ~/cosmicray-monitor.new/.htaccess`（以後の pull で戻るので、Apache 側に `RedirectMatch` を書く方へ切り替える） |

**持ち主をそろえる**: `$DIR` と `$GITDIR` は、同じ 1 人のユーザーが書き込めて、そのユーザーで `git` を実行する。
`$DIR` の持ち主が SSH のユーザーなら上の例のまま。`www-data` など別のユーザーなら、
`$GITDIR` もそのユーザーが書ける場所（ドキュメントルートの外）にして、以降の `git` と `mv` を `sudo -u <持ち主>` で実行する。
持ち主の違うユーザーで pull すると、git が「dubious ownership」で止まるか、ファイルの持ち主が変わる。

### 1-2. ホームに clone して、今の中身と比べる

```bash
mkdir -p "$(dirname "$GITDIR")"
git clone --branch console-deploy --single-branch \
  --separate-git-dir="$GITDIR" \
  https://github.com/accel-kitchen/cosmic-ray-detector.git ~/cosmicray-monitor.new

diff -rq --strip-trailing-cr "$DIR" ~/cosmicray-monitor.new -x .git
```

`--strip-trailing-cr` は改行コードの違いを無視する。今の本番は Windows の作業ツリーから手で写したので、
`flash.html`、`plotter.html`、`review.html`、`assets/js/plotter.js` など 9 ファイルが CRLF、
git の版は LF になっている（2026-12-19 に確かめた。改行を除けば中身は同じ）。入れ替えると LF になるが、表示も動きも変わらない。

- リポジトリは公開なので、認証は要らない。`--single-branch` なので、取ってくるのは Console の履歴だけ。
- `--separate-git-dir` で、管理情報は `$GITDIR` に置かれる。配信フォルダに残るのは、
  場所を 1 行書いただけの `.git` ファイル（`gitdir: /home/...`）。これと `.htaccess` の 2 段で `.git` を守る。
- `diff` に「Only in $DIR: ...」と出たファイルは、サーバーにだけあるもの。要るものなら、
  サーバーで足すのではなく、リポジトリの `arduino/v2/console/` に入れてコミットする（git pull で消えないように）。
  `CHECKLIST.md` は出なくてよい。
- **「Files ... differ」が 1 つでも出たら、ここで止める。** 入れ替えると本番の中身が変わる（多くは古い版に戻る）。
  手順 0 のコミットと push が抜けていないか確かめ、リポジトリ側で直してから、`cd ~/cosmicray-monitor.new && git pull --ff-only` で取り直して比べ直す。
  （2026-12-19 に、console-deploy の最初の版 695b2e2 と本番の 54 ファイルを比べ、改行コードを除いてすべて同じだった。）

### 1-3. 入れ替える

```bash
mv "$DIR" ~/cosmicray-monitor.bak-$(date +%Y%m%d)    # 戻せるように、ドキュメントルートの外へ
mv ~/cosmicray-monitor.new "$DIR"
ls -la "$DIR"
```

`mv` した後も `git` はそのまま使える（`.git` ファイルが `$GITDIR` を絶対パスで指しているため。手元で確認済み）。

### 1-4. 外から確かめる（どの PC でも）

```bash
U=https://accel-kitchen.com/app/cosmicray-monitor
curl -sI $U/ | head -1                         # 200
curl -sI $U/firmware/manifest-v2.json | head -1 # 200
curl -sI $U/.git | head -1                     # 404 か 403（200 は不可）
curl -sI $U/.git/HEAD | head -1                # 404 か 403（200 は不可）
curl -sI $U/.git/config | head -1              # 404 か 403（200 は不可）
curl -sI $U/.htaccess | head -1                # 403 か 404
```

**`$U/` が 200 でなければ（500 など）、すぐ戻す**（サーバーで）:

```bash
mv "$DIR" ~/cosmicray-monitor.failed && mv ~/cosmicray-monitor.bak-* "$DIR"
```

多くは `.htaccess` が原因（1-1 の表）。`sudo tail /var/log/apache2/error.log` で理由を見てから、やり直す。

`.git` が 200 になったら、`.htaccess` が効いていない（AllowOverride None）。その場合は、Apache の設定に
`RedirectMatch 404 "/app/cosmicray-monitor/.*\.git"` を足すか、`.git` ファイルを消す
（消すと `git pull` に毎回 `--git-dir="$GITDIR" --work-tree="$DIR"` を付ける必要がある）。

ブラウザで Console を開き、機種を選べること、書き込みページ（`flash.html`）が開くことを見る。
問題がなければ、数日後にバックアップを消す: `rm -r ~/cosmicray-monitor.bak-*`

## 2. 以後の更新

master に Console の変更を push し、Actions の「console-deploy」が終わったら:

```bash
ssh -p 3465 <ユーザー>@accel-kitchen.com 'cd <配信フォルダ> && git pull --ff-only'
```

- `--ff-only` なので、サーバー上でファイルを手で書き換えていると止まる（上書きはしない）。
  `git status` で見て、要る変更ならリポジトリに入れ、要らなければ `git checkout -- .` で戻してから pull する。
- 自動にしたいときは cron に入れる（例: 10 分ごと）。
  `*/10 * * * * cd <配信フォルダ> && git pull --ff-only -q`

## 3. 戻す

```bash
cd <配信フォルダ>
git log --oneline | head                # 戻したい版を選ぶ
git reset --hard <コミット>
```

次の `git pull --ff-only` で最新に戻る。ずっと戻しておきたいなら、master 側で直して push する。
console-deploy ブランチ自体を書き換える（force push する）と、サーバーの pull が止まるので、しない。
