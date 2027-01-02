---
name: os32-realhw-update
description: 実機 PC-9821Ra266 の OS32 を、HDD 起動のまま新しい版 (カーネル・部品・ユーザーランド) に更新する。ノート (Ubuntu、Remote Control のセッション) に手順を頼み、LAN 版 SerialFS の hsync で boot → 再起動 → 全体 → 再起動の順に入れて ver で確かめる。「実機更新して」「実機に入れて」の依頼で使う。FD 起動・HDD の作り直し・NP21/W への配備は扱わない。像を替えない確かめだけは os32-realhw-check。
---

# os32-realhw-update — 実機 Ra266 を HDD 起動のまま更新する

PM は実機に直接つながっていない。実機のシリアル (/dev/ttyUSB0) と LAN はノート側にある。
ノートのセッション名は変わるので (2026-11-03 は「実機ノート」)、毎回 `ListAgents` で Remote Control の行を探して
`SendMessage` で頼む (返事は来ないことがある。結果はノートの証拠の所在を報告させて読む)。
**一覧に別の機械のセッションが 1 つも出ないときは、このセッション自身が Remote Control につながっていない** — ユーザーに `/remote-control` を頼む (2026-11-03、3 回探して見つからなかった)。
**PM が ssh でノートに入り、配備・再起動・シリアルの台本を直接流さない** (2026-10-30 にこれをして、ノートに依頼の記録が残らず、CI の成果物でない手元ビルドを入れた — ユーザー指摘)。ssh・scp で PM がしてよいのは **git を通せない物を置くこと**だけ (DECISIONS U83: 試験を飛ばして手元ビルドの成果物を入れるとき、scp で ~/os32-ci/os32-local-<SHA> に送る。展開・sha256 の照合・ファイルの有無・git の版はノートに頼んで返させる)。**証拠 (写真・ログ) の取得は含めない** — ノートに中身を報告させ、その報告を信じて判定する (DECISIONS U76、ユーザー 2026-12-18「報告させて。信用してください。」)。**置いた後の処理** (host_agent_service の起動・hsync・再起動・シリアルの試験) は依頼文に書いてノートに頼む (ユーザー指示 2026-10-30)。

## 0. 前提の確かめ (頼む前に PM が行う)

HDD 起動の更新は hsync で既存ファイルを同期する。起動 HDD を初期化する `format` は更新手順に含めない。

1. **承認**: 実機での情報収集とカーネル更新は**許可済み** (ユーザー 2026-10-21)。条件は、同じ成果物で NP21/W を起動し
   **シリアル (rshell) で ver が返ること** — それでカーネルの正常動作は OK とみなす。画面はカメラで PM が判定してよい (§2、RA266 §3-1)。
   **ユーザーが実機の前にいる時は、NP21/W の確認と受入 (ACCEPTED) を待たず、CI が通った版を入れてよい** (U165)。main に入れる条件は変えない。
   **ユーザーが求めたリモートの更新では、起動しなくなる恐れ・HDD のデータが消える恐れを理由に止まらない、聞き直さない** (U159、2026-12-27)。残る条件は、機械を物理的に壊す恐れのある操作をしない事だけ。
   物理操作 (電源・FD・ケーブル)・音の確認・求められていない HDD の作り直しはユーザーに残す。
2. **入れる版**: push 済みで **VERIFIED 以上の SHA** を選ぶ (`ci_fetch.sh --sha <SHA> --dry-run`)。
   文書だけで媒体の無い main は、履歴のある作業木で `--media-ancestor` を足し、表示された媒体の SHA を更新版に使う。
   取得条件・検査状態の表示は [08_build §8-6](../../../docs/08_build.md#8-6-github-actions-での本体ビルド) が正典。
   実機調査では `--allow-built` を指定して BUILT を取得できる。
   **実機の試験・調べの版** (作業木の診断ビルドなど) は push・CI を待たず、ビルドが通れば入れてよい (ユーザー決定 2026-10-28、
   [ROLES §0](../../../docs/tasks/agents/ROLES.md)「検査」の行: ビルド rc=0・直接の試験 `MUTATE=0` だけ。固まる危険は受け入れ、戻し方を依頼に書く)。
3. **世代の照合** (`sdk/include/os32/os32_generations.h` を今の実機の版と比べる):
   | 変わったもの | 扱い |
   |---|---|
   | `OS32_MEMORY_LAYOUT_GENERATION` | 配置の作り替え。この手順では入れない。ユーザーに手順を示して別に決める |
   | 世代・形式が同じで KAPI の版 (`KAPI_VERSION` / `OS32X_MIN_API`) が上がった (追記だけ) | 実機の旧い hsync は「配備物の版がカーネルより新しい」と全体同期を断る (`userland/system/hsync.c` の kapi_version 照合、`/boot` だけは通す)。**boot を先に入れて再起動**してから全体を入れる |
   | `kapi_abi`・`shlib_protocol`・`os32x_format` のいずれかが変わった (配置は同じ) | 古い hsync は boot の計画から断ることがある。§1 の更新手順を [REALHW_FORMAT_UPDATE](../../../docs/REALHW_FORMAT_UPDATE.md) §2 に差し替える。古い cp で /boot・/sys/shell.bin・libos32gui.shlib を写して再起動し、新しい hsync を /host から動かす |
   | 世代・形式・版が同じ | 普段の順でよい (boot → 再起動 → 全体) |
   互換の無い更新 (配置・ABI が変わる版) は、実機に入れる前に手順をユーザーに示す。
4. 普段の更新で **旧いユーザーランドが新しいカーネルで動くか**: boot の後の 1 回目の再起動から全体同期までは、
   新カーネル + 旧ユーザーランドで動く。アプリの要求する KAPI がカーネル以下なら受け付ける
   (`sys/kern/exec/os32x_hdr.c`)。shell の起動時の積み方や service 表を変えた版は、旧 crt0・旧 gshell が
   壊れないことを差分で確かめておく。

## 1. ノートへの依頼の形 (この順で書く)

> **実機の試験は新しく実装した分だけ** (ユーザー指示 2026-11-28「実機でのテスト内容を新規実装分のテストに絞ってください。エミュレータでは引き続きそのままで良いです」): 実機で確かめるのは、その版で新しく実装・変更した機能の項目だけ (例: 表示の段なら描画、音の段なら耳)。前からある機能の回帰の一巡 (入力の全項目・GUI の往復の繰り返しなど) は NP21/W の受入 (pc98emu) で行い、実機では繰り返さない。更新の確かめ (ver・SERVICES_READY・起動ログの部品の rc・mem) は毎回する。


```
OS32 実機 (Ra266) を os32-v3 main <SHA> に更新してください。ユーザー承認済み (<日付と言葉>)、PM セッションからの依頼です。
世代: <memory_layout と KAPI の新旧、boot を先にする理由>。新しく配られるもの: <あれば>。
手順 (シリアルで転送するときは `--fast 115200`、取りこぼしたら速度を下げる):
1. ノートで `tools/ci_fetch.sh --sha <SHA> --wait` (VERIFIED を待って取得)。ホストの道具はまだ替えず、設定 JSON の root だけを新しい成果物の hostdrv に替えて `sudo systemctl restart os32-host-agent@<instance>.service` (peer は今の値)。
   手動起動なら、手順 2 の reboot までは**旧い版の木の道具**で起こす。サービスを止めてから `sudo python3 tools/host_agent_service.py --config <設定> --root <成果物>/hostdrv` (起動中は NIC のロックで断られる)。祖先を使う場合は取得にも同じ要求 SHA と `--media-ancestor` を指定し、表示された媒体 SHA を起動後の Commit と照合する。
   通信の形が変わる版では、旧い像と新しい道具の組で /host の読み書きが通らない。道具は手順 2 の reboot の後に替える ([08_build](../../../docs/08_build.md#lan-配信の起動))。PC-98 では `sfs lan peer <相手のMAC>` と `sfs lan on` を設定する。次の起動から /host は常に見え、`ls /host` や `hsync -n boot` を直接使える。on 直後のシリアル経由の `sfs run` でも常駐を始める。`sfs lan off` でシリアルに戻すには再起動する。ネット CD 用 FD では netcd.cfg が優先される。
2. `sfs run hsync -n boot` (計画だけ確認) → `sfs run hsync boot` → reboot → ver で Commit <SHA>。ホストの道具を替えるのは、通信の形が変わる版だけ: `tools/systemd/update_host_agent.sh <instance> <commit>` (手動起動なら新しい木の道具で起こし直す)。
3. `sfs run hsync --fep-off` (全体、/sys は既定で外れる) → `sfs run hsync sys` (常駐 shell・共有ライブラリ・フォント) → もう一度 `sfs run hsync --fep-off` で copied=0 → reboot → ver (Commit・Image CRC・services の行が SERVICES_READY)、
   起動ログの部品の PAIR と rc、`mem` の leftover と監査結果 (KDEBUG=1 では audit_fail が 0、KDEBUG=0 では `unmeasured` で可)、`db_test`。
4. <画面不要の試験があれば、各コマンドと期待値>
5. 最後に CUI のまま `ver`。
止まる条件: 2 か 3 で shell まで来ない・シリアルが応答しない → それ以上触らずに状態を報告 (物理操作はユーザー)。
手順外の上書き・settings.db の削除・GUI に入って画面を要する操作はしない。
証拠は ~/os32-tmp/evidence/<日付>/<名札>/ (ノート側でよい、所在を報告に書く)、報告は短く (各段の rc、ver、試験の結果と値、写真の中身・時刻・フレーム名、異常)。
```

- **経路の優先度: LAN 版が先、シリアル版は LAN が使えないときだけ** (FD 起動でも LAN は使える。正典は [RA266](../../../docs/decisions/realhw/RA266.md) §0 の「転送の経路の優先度」)。依頼文にも「LAN で」と書き、シリアルで始めていたら CTRL+STOP で止めて LAN でやり直させる。
- LAN 版 SerialFS の使い方 (`sfs lan peer`・`sfs lan on`、ノートの `host_agent_service.py --config <設定> --root <成果物>/hostdrv`、
  `rshell_serial.py --sfs-lan … cmd "sfs run hsync boot"`) は
  [TASK_LAN_82557](../../../docs/tasks/realhw/TASK_LAN_82557.md) の状態行。LAN が使えないときは
  シリアル版 (`--serve-host <hostdrv>`) で同じ順 ([RA266](../../../docs/decisions/realhw/RA266.md) §0 の引用)。
- 初回はローダーを更新し、`hsync rescue` で救済を入れる。以後は更新後の動作を確かめてから救済を更新する。

## 2. 結果の受け取り (PM)

- 全部通ったら `tools/ci/tag_version.sh ra266 <日付><記号> <SHA> <説明のファイル>` でタグを付ける (U102)。戻す時の版は、最後の `ra266-` のタグ。

- ver の Commit と Image CRC が依頼した SHA の成果物と一致するか。services が SERVICES_READY か。
- 起動ログの部品の PAIR と rc。`mem` の leftover が 0、KDEBUG=1 では audit_fail が 0、KDEBUG=0 では `unmeasured` か。
- **画面はカメラで PM が見る** (ユーザー決定 2026-10-31、[RA266](../../../docs/decisions/realhw/RA266.md) §3-1): `curl http://hight-pc-vj24lfwz1srg:8080/api/frames` の末尾の名前で `/frames/<名前>` を取り、写った・崩れ・真っ黒を判定する。文字の照合はシリアル。
- 音・物理操作が要る項目は実施しないで、台帳 ([DEFERRED_TESTS](../../../docs/tasks/DEFERRED_TESTS.md)) の該当行に
  「立会い待ち」として残す。
- 票の状態行と証拠の所在を記録する。実機の基準構成が変わっていたら [RA266](../../../docs/decisions/realhw/RA266.md) §1-1 を先に照合。

## 3. 観測と受け渡しの道具 (2026-11-03 に確かめた形)

- **ssh / scp**: `ssh notebook` (`~/.ssh/config` の別名: tailscale の IP 100.76.241.127・ユーザー hight・鍵 `~/.ssh/id_notebook`、2026-11-07 に鍵の名前を brain_pwsh4 から変えた)。ホスト名 `hight-pc-vj24lfwz1srg` で入ると鍵が違い `Permission denied`。scp も同じ鍵と IP。してよいのは §冒頭のとおり git を通せない物を置くことだけ (U83、証拠の取得も含めない U76)。置いた物の sha256 はノートに照らして返させる。
- **カメラ** (画面): `curl -s http://hight-pc-vj24lfwz1srg:8080/api/frames` (JSON、約 5fps・直近約 300 秒分の名前の配列 `YYYYMMDD-HHMMSS-mmm.jpg`、末尾が最新) → `curl -s -o x.jpg http://hight-pc-vj24lfwz1srg:8080/frames/<名前>` を Read で見る。CUI の文字はおおむね読める — 写った・崩れ・真っ黒の判定だけ (正典 [RA266](../../../docs/decisions/realhw/RA266.md) §3-1)。**ノートに reboot の時刻 (秒まで) を先に返させ**、その時刻からの枚を見る。
- **起動の途中のシリアル** (起動ログ・診断の行): ノートが rshell で `reboot` を打ち、そのまま約 150 秒シリアルを記録して `<名札>/splr-boot.log` と `.raw`、各段の開始・終了・rc を `TIMES.txt` に残す (2026-11-02 の splash-diag-b9c239d4 の形)。依頼文に「前回と同じ採り方」でなく、この 1 行を書く。
- **Ra266 の tick-s1 診断像**: 対象 ref の restructure-build を `diag_tick_s1=true` で手動起動する。PM と pc98emu は run 番号、完全な SHA、attempt を共有し、各自が空のディレクトリで `gh run download "$run" -n "tick-s1-${sha}-a${attempt}"` → `sha256sum -c SHA256SUMS` → `tar -xzf tick-s1-hostdrv.tar.gz` → `(cd s1-hostdrv && sha256sum -c SHA256SUMS)` の順で照合する。pc98emu は展開した `s1-hostdrv` を HostDrv の根にして NP21/W で `hsync -n boot` → `hsync boot` → `emu_reset` → `ver` を確認する。PM はその同じ tar.gz をノートへ渡し、照合後に同じ根を使うよう依頼する。解析には成果物に同梱した `kernel.map` と `obj/sys/platform/pc98/tsc_clock.o` を使う。
- **tick-s1 の手元ビルドは CI が使えない時の予備**: 新しい作業木で restructure-build の tick-s1 ジョブと同じ make・梱包手順を実行し、できた一つの tar.gz を pc98emu と実機担当に渡す。照合と予行は上と同じ。
- **その他の診断の像 (別の BUILD_OUT、例 `make kernel-splash-diag` → `build/out/splash-diag/`) の渡し方**: `deploy.yaml` は `build/out` を前提にするので、次の手で HostDrv の根を作る。
  1. 診断の作業木で `make all` と診断の像を組む (重い仕事は同時 2 本まで — メモリ不足で止められた)。
  2. NP21/W の予行 (罠の 1 行目): `np21w_ctl.py stop` → 作業木で `nhd_deploy.py pull` → `make deploy-nhd` → `umount` → `start --wait-ready`。続けて `make deploy` (HostDrv `/mnt/c/os32`) の後、`build/out/splash-diag/{*.mod,vmkernel.lz4,kdebug.bin}` を `/mnt/c/os32/boot/` に上書きし、**目録 `/mnt/c/os32/.deploy/manifest.txt` の `boot/` の行を `tools/hostdrv_deploy.py` の `manifest_line()` で作り直す** (そのままだと hsync が `manifest_crc_mismatch` で 13 件とも断る)。ゲストで `hsync -n boot` → `hsync boot` → `emu_reset`。
  3. NP21/W の起動の途中のシリアルは `curl.exe -s http://127.0.0.1:8025/api/serial/read` (JSON の hex、読むと消える) を 2 秒ごとに約 90 秒集めて読む。最後に `ver` で Image CRC と `kdebug: on (pair …)`。
  4. 実機へは `/mnt/c/os32` を丸ごと tgz にして scp で `~/os32-ci/os32-local-<名札>/` に置き、ノートには root をそこの `os32` にして `sfs run hsync boot` と頼む。戻しの root (今の常用の成果物の場所) は、準備の問い合わせでノートに返させる。
  5. 終わったら NP21/W と `/mnt/c/os32` は `make deploy` (と必要なら `deploy-nhd`) で常用に戻す。

## 罠

- **CI の普段の配布物は、CI が通れば実機に入れてよい** (ユーザー)。**診断用など、CI が起動しない別の構成の像だけは、その像そのものを NP21/W で起動してから** (2026-11-01): 常用の像の受入だけ回して、診断用の像 (make kernel-splash-diag など別の BUILD_OUT の一式) を NP21/W で一度も起動せずに実機へ入れ、起動のスプラッシュで #PF (probe が写像の無い BIOS の領域を P2V_IO で読んだ) → HDD から起動できなくなり FD 起動が要った。別の構成の像は、検査の作業木で deploy-nhd して NP21/W で ver まで来るのを見てから送る。

- 文書だけの変更でも候補 SHA の媒体を取る。
- 世代・形式が同じで KAPI の版だけが上がる場合は、全体同期を先にすると旧 hsync が 1 件も書かずに断るため、必ず boot が先。
- **KAPI が上がる版の 1 回目の全体の hsync は、新しい hsync を /host から動かす**: `sfs run /host/sbin/hsync.bin [-n] [--fep-off]` (`sfs run hsync` はディスク上の旧い /sbin/hsync.bin を動かし、新しいオプションを知らない — 2026-11-05 の `--fep-off` で `unknown option`)。
- 全体の hsync は `--fep-off` を付け、使用中の `/db/kkc.dic` を閉じて `/db/kkc.con` と一緒に更新する。学習は `/etc/fep_user.db` に残る。旧版の `/db/fep_m.db` は更新後に消してよい。
- 全体の `hsync` は `/sys` を既定で外す (`userland/system/hsync.c`)。shell のコマンドや共有ライブラリを変えた版で `hsync sys` を抜かすと、新しいカーネルに古い shell のまま動く (2026-10-24、route-test の Usage が出ないことで気づいた)。
- シリアルで hsync するときは `rshell_serial.py --fast 115200 --serve-host …` を使う (ユーザー指示 2026-11-05、9600 の 1.2MB の boot に 20〜30 分かかった)。取りこぼし・化け・rc≠0 が出たら 57600 → 38400 → 9600 と下げ、通った速度を報告に書く。LAN が使えるなら LAN が先 (下の経路の優先度)。
- **部品の名前が変わった版へ更新した後は、`/boot` に古い部品 (lan.mod・cd.mod) が残る**。新しいカーネルは開かないので害は場所を取るだけ。旧版へ戻す時は部品も旧版一式から戻す ([NIC_MODULES_DESIGN](../../../docs/decisions/network/NIC_MODULES_DESIGN.md) §5)。cd.mod は atapi.mod に替わった ([USB_PARTS_DESIGN](../../../docs/decisions/usb/USB_PARTS_DESIGN.md) §7)。atapi.mod の版を入れた更新ではまだ消さず、その次の更新で `rm /boot/cd.mod` を 1 回。usb.mod は同じ名前のまま中身が替わるので消さない。
- ノートの作業木は進めなくてよい。文書は `git fetch` の後に `git show origin/main:<パス>` で読む。取得の道具 (`tools/ci_fetch.sh` など) が通らない時だけ、作業木が古くないかを疑う。

## PowerMac の HDD 更新

NORMAL または Full で入れた盤が対象。更新に HDD の作り直しは要らない。
ノートでは `systemctl --user` の `os32-g4-agent` が G4 に見せる (Ra266 用とは別の設定と口。配る木を替えるのは、この設定の root)。試験の素材は、全体の hsync が終わった後に /host へ置く (先に置くと実機の HDD に写る)。素材のファイルは 0644 にする (0640 だと I/O error)。

PowerMac の成果物 hostdrv-powermac.tar.gz を展開し、その木だけを LAN の /host に見せる
(CI が powermac を組んだ run にだけ在る。無い時は手元で
`make ARCH=ppc PLATFORM=powermac IMAGE=powermac all private-iso` →
`python3 -B tools/hostdrv_deploy.py sync --machine powermac`)。

順: `hsync -n boot` → `hsync boot` → `reboot` → `ver` → `hsync --fep-off` → `hsync sys` → もう一度 `hsync --fep-off` で copied=0 →
`reboot` →
`ver`・SERVICES_READY・`mem` を確認する。KAPI や ABI の世代が変わる版は §0 の表に従う。

- **起動**: 既定の起動先が HDD なので、再起動の後は何も打たない。手で起動する時は OF で
  `boot ultra1:2,\LOADER.ELF` (この G4 の HDD は OF では `ultra1`、OS32 では `hd1`)。
- **版の確かめ方**: `ver` の `Commit` が入れた版で、`Image CRC` に値と `HDD loader` が出る事。
  `Image CRC` が `none` なら、`/boot/vmkernel.elf` でなく起動域 (HFS) のカーネルで上がっている。入れ直した直後は `none` が正常。
- **止まる条件**: `hsync boot` が非 0 の時。再起動せず原因を取り除き、同じ木で打ち直す。
- **`HDD loader` をまだ見ていない盤**: 最初の `hsync boot` の前に、今と同じ組の vmkernel.elf を 1 本だけ /boot に置いて再起動し、
  `Image CRC` に値が出るかを見る。上がらない時は、網から起動してその 1 本を消せば戻る
  ([G4_PROCEDURE](../../../docs/tasks/ppc/G4_PROCEDURE.md) §1)。
  ローダの画面に `no whole-disk open, using HFS` が出る盤は、カーネルが起動域の物のままなので、`hsync boot` だけで再起動しない。
  起動域も同じビルドの物に替えてから再起動する。

**ローダーの更新**: ローダーは起動域にあり、`hsync` では替わらない。HDD から起動したまま
`install --stage2 hd1 write` で起動域だけを替える。先に `hsync boot` を済ませる。手順・途中で止まった時の
控えからの復元 (`restore`) は [PPC_HSYNC_DESIGN §4-5](../../../docs/decisions/ppc/PPC_HSYNC_DESIGN.md#4-5-ローダの入れ替えと復旧)。
**実機での起動域への書き込みは、1 回ごとにユーザーの個別承認を取る。**

HDD の入れ直しは、ext2 のカーネルを読めない旧いローダー (int-1228l より前) の盤と、復元でも戻らない時だけ。
消去の承認を得てから [G4_PROCEDURE](../../../docs/tasks/ppc/G4_PROCEDURE.md) §3 で行う。
