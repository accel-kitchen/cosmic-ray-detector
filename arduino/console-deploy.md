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
| サーバーだけに置いてあるもの | `~/app/cosmicray-monitor/v1/` | 統合前の古い V1 モニター（`/app/cosmicray-monitor/v1/` で開ける）。`~/.cosmicray-monitor.git/info/exclude` で git の管理外にしてあり、pull しても消えない |
| 切り替え前の中身 | `~/backups/cosmicray-monitor-20261219/` | `~/backups` は 700 なので Web から見えない。Nano 33 BLE 用の古い `firmware/*n33*`、`CHECKLIST.md` もここにだけ残っている |

サイトのリポジトリが Console のフォルダを拾わないよう、`~/.git/info/exclude` に
`/app/cosmicray-monitor/` と `/.cosmicray-monitor.git/` を足してある（サーバーの中だけの設定。サイトのリポジトリにはコミットしていない）。

切り替えたとき、本番の 54 ファイルが console-deploy（695b2e2）と完全に一致することを確かめた。
それまでの本番は Windows の作業ツリーから手で写したもので、9 ファイルが CRLF だった（今は git と同じ LF）。

## 2. 以後の更新

master に Console の変更を push し、Actions の「console-deploy」が終わったら（PowerShell からそのまま実行できる）:

```powershell
ssh -p 3465 accel-kitchen@accel-kitchen.com "cd ~/app/cosmicray-monitor && git pull --ff-only"
```

- Action の結果は GitHub の Actions タブか、`gh run list --repo accel-kitchen/cosmic-ray-detector --workflow console-deploy.yml` で見る。
- `--ff-only` なので、サーバー上でファイルを手で書き換えていると止まる（上書きはしない）。
  `git status` で見て、要る変更ならリポジトリに入れ、要らなければ `git checkout -- .` で戻してから pull する。
- 自動にしたいときは cron に入れる（例: 10 分ごと。まだ入れていない）。
  `*/10 * * * * cd ~/app/cosmicray-monitor && git pull --ff-only -q`

### いまの本番の状態（2026-12-22 夜。次の全体更新が済んだら、この節は消す）

本番は `b7a285c`（master の 5e6f3d7）のまま、**4ch の画面の 7 ファイルだけ** `aefed67`（master の 796c0f7）のものにしてある。
V2 の顔表示（3587ba1 の FW 22c、c497ea0 の FW 22d）は、まだ公開していない。サーバーで `git checkout aefed67 -- <7 ファイル>` とした。

- サーバーの `git status` には、この 7 ファイル（`fourch.html`、`fourch-quality.html`、`assets/css/fourch.css`、`assets/js/fourch*.js`）が変更ありと出る。異常ではない。
- 次の全体更新は、いつもの `git pull --ff-only` でよい（aefed67 に対して早送りできることは、反映のときに空実行で確かめた）。
- 先に master の 4ch のファイルがさらに変わると pull が止まる。そのときは `git reset --hard HEAD` で 7 ファイルを戻してから pull する。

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
cp -a ~/app/cosmicray-monitor/v1 ~/backups/cosmicray-monitor.new/v1
printf '/v1/\n' >> ~/.cosmicray-monitor.git.new/info/exclude
diff -rq ~/app/cosmicray-monitor ~/backups/cosmicray-monitor.new -x .git     # 違いを見てから
```

- clone 先と管理情報は、必ず Web から見えない場所に置く（`~/backups/` の下、または `.` で始まる名前）。
  ホームの直下に普通の名前で置くと、そのまま公開される（2026-12-19 に `~/git/` に置いて、管理情報が一時 200 で見えた。中身は公開リポジトリの Console の履歴だけだった）。
- 入れ替えたら、`.git` ファイルの中身（`gitdir: ...`）と管理情報のフォルダ名が合っているか確かめる。
  管理情報のフォルダは移動してよいが、そのときは `.git` ファイルを書き直す（`core.worktree` は使っていない）。
- 確かめること: `$U/` と `$U/firmware/manifest-v2.json` が 200、`$U/.git/HEAD`、`$U/.git/config` が 404、
  `https://accel-kitchen.com/.cosmicray-monitor.git/HEAD` が 404（`U=https://accel-kitchen.com/app/cosmicray-monitor`）。
