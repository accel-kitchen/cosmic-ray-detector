# Console の配信（git pull で更新する）

対象: `https://accel-kitchen.com/app/cosmicray-monitor/`（Apache、SSH ポート 3465、ユーザー `accel-kitchen`）。
目的: Web Console（`arduino/v2/console/`）だけを、サーバーで `git pull` するだけで更新できるようにする。
状態: **2026-12-19 に切り替え済み**（下の「1. サーバーの構成」）。以後の更新は「2」だけでよい。

## しくみ

```
master に push（arduino/v2/console/ が変わったとき）
  └─ GitHub Actions「console-deploy」（.github/workflows/console-deploy.yml）
       └─ console-deploy ブランチに 1 コミット積む（根 = Console の中身。force push しない）
            └─ サーバー: cd ~/app/cosmicray-monitor && git pull --ff-only
```

- `console-deploy` ブランチに入るのは `arduino/v2/console/` の中身だけ（`index.html`、`assets/`、`firmware/` の書き込み用バイナリなど）。CAD・KiCad・ファームのソースは入らない。
- 入れないもの: `CHECKLIST.md`（開発用のメモ）。
- 足すもの: `.htaccess`（元は `.github/console-deploy/htaccess`）。`.git` と `.md` を 404 にする。
- 中身は `.github/console-deploy/build.sh` が作る。手元で同じものを作るには:
  `bash .github/console-deploy/build.sh arduino/v2/console <空のフォルダ>`
- **配信されるのは、master にコミットして push したものだけ**。手元の作業ツリーの変更は載らない。
  本番に手でファイルを写さない（次の pull が止まるか、写した変更が消える）。

## 1. サーバーの構成（2026-12-19 時点）

- Apache の DocumentRoot は **`/home/accel-kitchen`（ホームそのもの）**。ホームはサイトのリポジトリ
  （accel-kitchen-website、main）のチェックアウトで、サイト全体も `git pull` で更新している。
  ホームの下に置いたものは、基本的にすべて Web から見える。
- ルートの `~/.htaccess`（サイトのリポジトリのもの）が、`.` で始まるパス、`.md` `.txt` `.sh` などを 404 にしている。
  Console の `.htaccess` は二重目の守り（`AllowOverride All` なので効く）。

| もの | 場所 | 備考 |
|---|---|---|
| 配信フォルダ（console-deploy のチェックアウト） | `~/app/cosmicray-monitor/` | `.git` は管理情報の場所を 1 行書いたファイル |
| git の管理情報 | `~/.cosmicray-monitor.git/` | `.` 始まりなので Web からは 404 |
| 切り替え前の中身 | `~/backups/cosmicray-monitor-20261219/` | `~/backups` は 700 なので Web から見えない。Nano 33 BLE 用の古い `firmware/*n33*`、`CHECKLIST.md` もここにだけ残っている |
| 統合前の古い V1 モニター | `~/backups/cosmicray-monitor-v1-20261222/` | 2026-12-22 に止めた。`/app/cosmicray-monitor/v1/` は今は git の `v1/`（転送ページ。機種を V1 にして index.html へ、`v1/plotter.html` は plotter.html へ） |

サーバーだけに置いてあるものは、もう無い（配信フォルダの中身はすべて console-deploy のもの）。

サイトのリポジトリが Console のフォルダを拾わないよう、`~/.git/info/exclude` に
`/app/cosmicray-monitor/` と `/.cosmicray-monitor.git/` を足してある（サーバーの中だけの設定。サイトのリポジトリにはコミットしていない）。

切り替えたとき、本番の 54 ファイルが console-deploy（695b2e2）と完全に一致することを確かめた。
それまでの本番は Windows の作業ツリーから手で写したもので、9 ファイルが CRLF だった（今は git と同じ LF）。

## 2. 以後の更新

master に Console の変更を push し、Actions の「console-deploy」が終わったら（PowerShell からそのまま実行できる）:

```powershell
ssh kaduo@sakura "sudo -n site-deploy accel-kitchen app/cosmicray-monitor"
```

> **2026-12-26：サーバーを ConoHa から さくらVPS へ移しました。** 更新は上の1行（パスワード不要）。`accel-kitchen@` での SSH はもう使えません。
> さくらの置き場所は `/var/www/accel-kitchen/app/cosmicray-monitor`、git の本体は `/var/lib/site-repos/cosmicray-monitor.git`。下の「ホーム＝公開フォルダ」などの説明は ConoHa のときのものです。

- Action の結果は GitHub の Actions タブか、`gh run list --repo accel-kitchen/cosmic-ray-detector --workflow console-deploy.yml` で見る。
- `--ff-only` なので、サーバー上でファイルを手で書き換えていると止まる（上書きはしない）。
  `git status` で見て、要る変更ならリポジトリに入れ、要らなければ `git checkout -- .` で戻してから pull する。
- 自動にしたいときは cron に入れる（例: 10 分ごと。まだ入れていない）。
  `*/10 * * * * cd ~/app/cosmicray-monitor && git pull --ff-only -q`

## 3. 戻す

```bash
cd ~/app/cosmicray-monitor
git log --oneline | head                # 戻したい版を選ぶ
git reset --hard <コミット>
```

次の `git pull --ff-only` で最新に戻る。ずっと戻しておきたいなら、master 側で直して push する。
console-deploy ブランチ自体を書き換える（force push する）と、サーバーの pull が止まるので、しない。

切り替え前の状態にまるごと戻すとき:
`mv ~/app/cosmicray-monitor ~/backups/cosmicray-monitor-failed && mv ~/backups/cosmicray-monitor-20261219 ~/app/cosmicray-monitor`

## 4. 作り直すとき（チェックアウトが壊れたときなど）

```bash
cd ~
git clone --branch console-deploy --single-branch \
  --separate-git-dir="$HOME/.cosmicray-monitor.git.new" \
  https://github.com/accel-kitchen/cosmic-ray-detector.git ~/backups/cosmicray-monitor.new
diff -rq ~/app/cosmicray-monitor ~/backups/cosmicray-monitor.new -x .git     # 違いを見てから
```

- clone 先と管理情報は、必ず Web から見えない場所に置く（`~/backups/` の下、または `.` で始まる名前）。
  ホームの直下に普通の名前で置くと、そのまま公開される（2026-12-19 に `~/git/` に置いて、管理情報が一時 200 で見えた。中身は公開リポジトリの Console の履歴だけだった）。
- 入れ替えたら、`.git` ファイルの中身（`gitdir: ...`）と管理情報のフォルダ名が合っているか確かめる。
  管理情報のフォルダは移動してよいが、そのときは `.git` ファイルを書き直す（`core.worktree` は使っていない）。
- 確かめること: `$U/` と `$U/firmware/manifest-v2.json` が 200、`$U/.git/HEAD`、`$U/.git/config` が 404、
  `https://accel-kitchen.com/.cosmicray-monitor.git/HEAD` が 404（`U=https://accel-kitchen.com/app/cosmicray-monitor`）。
