# TASK_PPC_REALHW — PowerMac G4 QuickSilver の実機で OS32 を起動し、QEMU の到達点を受け入れる

> 上位: [TASK_PPC_SEP](TASK_PPC_SEP.md)

> CD-R 1 枚と HDD 導入の日の手順: [G4_PROCEDURE](G4_PROCEDURE.md)
> Rage 128 のドライバを初めて動かす日の手順: [G4_RAGE128_PROCEDURE](G4_RAGE128_PROCEDURE.md)

> 状態: **受入完了 (2026-11-13)** — 11-17 に今の main の link の像で確かめ、RSH は通ったが /host で止まった (§2 の 2026-11-17、原因の最有力は 7450 Quicksilver の NAP)。 以下はこれまでの状態: 実機で受入。G4 PowerMac3,5 (OF 4.2.1f2) で TFTP 起動 → 切り離し → LAN → S-B・S-C・S-D と内蔵 USB のキーボード → sh まで到達 (§2)。残りは持越し台帳 PPC-BOOT-RH・PPC-MMU-RH の絞った分と RH4 のカード。今の作りは [platform/powermac](../../design/platform/powermac/README.md)。

## 0. ユーザー決定 (2026-11-13)
- 次の段は「G4 実機の受入」(USB の段 1 の後の選択)。
- 起動は LAN の TFTP (OF の `boot enet:...`)。観測は右のモニターをノートのカメラで。
- G4 はノートと同じスイッチにつなぐ。TFTP とホストの道具 (AF_PACKET) はノート (PM 決定)。
- ノートの BOOTP/DHCP は G4 の MAC だけに答える形なら可。OF の NVRAM (setenv) は要る時に戻し方と一緒に先に聞く ([D2])。
- 2026-11-14 (PM の推奨を承認):
  - G4 は既定でネットワーク起動にする。次の G4 実機の確認の日に、NVRAM の `boot-device` を `enet:...` に、`auto-boot?` を true にする。前の値は `printenv` で控え、戻すのは `setenv` か `set-defaults`。同じ日に、起動先を並べたとき OF が次の起動先へ進むかを 1 回試す。
  - 更新の失敗への備えはノートの側で行う。新しい版は「試し」として渡し、link の接続が確立したら「確かな版」に上げる。確立しないまま次の起動要求が来たら、ノートは確かな版かリカバリー用の像を渡す。NVRAM は最初の 1 回の設定のあと触らない。
  - 段 RF の着手は、PLN1 から link への移行 (TASK_LAN_OPERATOR) の後。カーネルから NVRAM の起動先を書き換える案は、RF で足りなかったときに改めて相談する。
- 2026-11-20 (ユーザーの知らせ): G4 に 6.4 GB の ATA の HDD をつないだ。実機投入の段階 (ATA の装置を HAL の口で作った後の実機の受入) で使う。つないだ系統 (KeyLargo の Ultra ATA/66 か EIDE か)・device 0/1・型番・中身 (空か既存の区画か) は未確認 — 初めて使う日に OF の `dev /` の木と `probe-all` の結果、またはノートのカメラで確かめて、この行に書き足す。書き込む試験は中身を確かめてから ([D2] — 消してよいかを先に聞く)。資料は [ata](../../ppc/ata.md)。

## 1. 段
| 段 | 中身 | 状態 |
|---|---|---|
| RA | 実機向けの道具: ELF の配布の検査 (PT_LOAD の終端 < load-base 等) と実機の試験の道具 (AF_PACKET) | main 0008c265 |
| RB | RH1: FB の上の帯 (0xFE200000) に段の印、切り離しの後の観測路、kernel_boot の FB・clock の別名 | main 0008c265 |
| RC | RH2: UniNorth の GMAC の clock gate の接続 (実機と QEMU の判定)、実機の PHY (ID の採取と profile) | main 0008c265 |
| RH0〜RH3 | 実機の準備 (ユーザーの物理操作・ノート) → 初回起動 → LAN → S-B・S-C・S-D | 実機で通過 (11-13、§2)。実機の直しは main 0008c265・6dd4c02f |
| RH4 | uPD720101 のカードで USB | 内蔵 USB のキーボード → sh は実機で通過 (§2)。カードは未 |
| RN | NVRAM を既定のネットワーク起動にする (ユーザーの物理操作、§0 の 11-14) | 済 (11-14、§2 の 11-14)。起動先を並べて次へ進むかは未確認 |
| RF | ノートで確かな版・試しの版を切り替える (link の接続の確立で昇格、ないときは確かな版かリカバリー用の像) | 未着手 (link の移行の後) |

### 7400・7410 の対応

状態 (2026-11-29): 段 A〜D の実装者検証の証跡は `~/os32-tmp/run/ppc-7400-d/`。7400・7410 の実機確認は未実施。実装の判断と受入条件は [7400・7410 の確定設計](../../decisions/ppc/PPC_7400_DESIGN.md) を参照。

| 段 | 作業 | 状態 |
|---|---|---|
| A | 7450・7455 の起動・命令列・常駐量の基準、750 の OF 到達と dssall の確認 | 採取済（独立像は mmu_start のコンパイル時に PowerMac ヘッダを優先） |
| B | CPU 分類と製品・独立像の分岐、ホスト試験と変異の結線 | 実装済 |
| C | 起動 20 組、ホスト試験・変異、旧経路の差分と常駐量の実測 | 確認済（kdebug 有無とも常駐 PT_LOAD の増分 0 B） |
| D | 所有・ビルド・層境界・共通コードのコンパイルと影響する登録検査 | レビュー修正を反映。検査別の結果は同証跡の `final-checks.txt` |

## 2. 実機の結果 (2026-11-13)
PowerPC に固有の注意事項 (起動の行・BOOTP/BSDP・画面・メモリ・LAN・QEMU) のまとめは [PPC_NOTES](../../decisions/ppc/PPC_NOTES.md)。
証拠はノートの `~/os32-tmp/evidence/2026-11-13/ppc-rh/` (rh2・rh3・rh4)。起動は `boot enet:192.168.2.12,os32-sh.elf,192.168.2.201,192.168.2.12` (この OF は `;` も区切りに数え、4 つ目がゲートウェイ、5 つ目が bootp-retries)。OF は引数付きでも BOOTP/BSDP を先に出すので、ノートに G4 の MAC だけに答える返事役を置いた。

| 段 | 結果 |
|---|---|
| RH1 | OF の段の印 0・1・2 → TAKEOVER → FB の帯に段 1。OF の画面は 8bpp・640x480・linebytes 768 |
| RH2 | PHY port 0 addr 0 ID 0x0020/0x6071 (BCM5411)、PLN1 の beacon・log・5 診断が往復。RAM 1.5GiB、TB 33.29MHz、MPIC 64 本 |
| RH3 | S-C は sc7 で check_shell を無改変で通過 (log seq 0 から連続、drop 0)。S-D は sd1 で書き込み・64KiB 複写・追記・短縮・ls (応答が無い時の 5 秒の打ち切りは未確認) |
| RH4 | 内蔵 USB (00:18.0・00:19.0) の Apple キーボード 05ac:0206 で `echo kbd-ok` が sh に届いた (rh4/kbd1)。かな・IME は未 |

実機で見つけて直したもの: OF の画面 8bpp、/memory reg の空の DIMM (size 0)、像の直後に OF が持つ 32KiB の隙間 (64KiB まで許す)、切り離し前の停止の理由 (FAIL:KB:*)、リンク確立の直後のフレームの欠落 (RUNNING の後 2 秒送らない)。

### 2026-11-14: 今の版 (PLN1、link への移行の前) の受入
像は main 06223da7 の SH 像 (FB 文字端末・KCG1 の LZ4 入り、SHA-256 7014246a…)。証拠はノートの `~/os32-tmp/evidence/2026-11-14/ppc-rh/` (diag3・term1・host1・fb1・fb2)。

| 項目 | 結果 |
|---|---|
| RN | NVRAM の `boot-device` を `enet:192.168.2.12,os32-sh.elf,192.168.2.201,192.168.2.12`、`auto-boot?` を true (ユーザーが設定)。電源だけで TFTP 起動した。固定名の像を更新・保管する手順は [PPC_NOTES §2](../../decisions/ppc/PPC_NOTES.md#2-g4-実機-powermac35of-421f2) |
| FB 文字端末 (PPC-FB-RH) | 待機の案内 → sh、白黒 (fg=255 bg=0)、段の印の帯、日本語 (東雲 16)、長い出力のスクロールと最下行、BS、clear (帯は残る) を確認。USB のキーボードの入力もユーザーが確認 |
| LAN | beacon・5 診断 (status・clock・memory・read-diag・peek) が往復、LAN 端末の sh (echo・ls・日本語)、`/host` の読み・書き・追記 |

見つけたもの (未修正):
- FB の画面で、入力の行の写しから日本語が欠ける (`sh> echo 日本語の表示` が `sh> echo` と出る。結果の行と LAN 端末は正しい)。
- ノートの `ppc_lan_host.py` を途中から付けたときの 1 回目は「waiting for beacon」のまま要求を出せず、`--boot-id` を渡すと通った。原因は未調査。

### 2026-11-17: link の像 (main 5e197b8d) の実機確認、途中で止めた
- 起動: NVRAM の os32-sh.elf を、電源だけで TFTP 起動した (BSDP の返事役 bootp_g4.py が要る。PPC_NOTES §2)。FB の文字端末、PHY、LAN state=5、link の HELLO まで進んだ。
- RSH: `echo x > /tmp/t`・`cat /tmp/t`・`cat /tmp/none` は正しく返った (state=done、drop=0)。
- /host: `cat /host/f` で、ゲストが止まった。
  - ゲストは SFS CALL の REQUEST を送った後、WDATA を送らず、以後 link の電文を 1 本も出さなかった。
  - ホストは 1.0s の期限で 503 を返した。画面は `> cat /host/f` のまま。
  - QEMU では通る。
- 原因の最有力: 7450 の NAP で CPU が固まる。
  - NetBSD は、7450 だけ NAP を立てない (sys/arch/powerpc/oea/cpu_subr.c:691-695 の「XXX my quicksilver hangs if nap is enabled」)。
  - GEM は poll だけなので、NAP から起こせるのは DEC だけ。ホストに再送も来なかった。
  - 受信の直後 5ms は休まないので、短い RSH は NAP に入る前に終わっていた。
- 見分けの像: HID0 の NAP だけを外した像 (sha256 4c0f7ef4、commit なし) を、ノートの /srv/tftp/os32-sh.elf に置いてある。
  - main の像は os32-sh.link-5e197b8d.elf で残している。
  - 次に電源を入れて /host が通れば、原因で確定する。
- 直しの方向: 機種の設定ファイル (ユーザー指示「機種の固有の設定はコンフィグファイルで」) で NAP を切り替える。それまでの暫定は 7450 で NAP を立てない。設定の扱いは [MACHCFG_DESIGN](../../decisions/settings/MACHCFG_DESIGN.md)。
- LOG の受入 (seq 0 から) は、agent を起動の後に付けたので未確認。次は agent と採取を起動の前に立てる。

### 2026-11-18: 見分けの像 4c0f7ef4 (NAP だけ外した) の実機確認
- 起動: 18:52:43 に TFTP で os32-sh.elf (4c0f7ef4) を読み、5 秒後に link の HELLO。LOG は seq 0〜4 を欠けなく受信 (KBOOT READY → FB → USB → LAN STATE 5 → LINK HEAP → USB DEV 05ac:0206)。実機ノートの G4 用の host_agent と bootp は 11-18 から常駐のサービス (os32-g4-agent・os32-g4-bootp)。
- 固まりは無くなった: `echo x`、`ls /host`、11-17 に止まった `cat /host/f` を 5 回 (0.5〜0.6 秒)、180 秒放置の後の `cat /host/f` が全部通過。応答が止まる類の停止は 0 回。**MACHCFG P-R4 の 1 手目 (7450 で NAP=0) で、固まる問題には足りた**。2 手目 (DPM・POW も外す) には進まない。
- 新しく見えた不具合: `/host` の 64 KiB の読み書きが、ほぼ交互に途中で失敗する (持越し台帳 PPC-G4-SFS-FLAP)。`/tmp` には何もマウントされていない (PPC-G4-TMP、その後 ramfs を置く段が入り 2026-12-23 に閉鎖)。証拠は実機ノートの ~/os32-tmp/evidence/2026-11-18/ppc-rh/ (host1〜host3、frames_w1w3.txt)。
- PowerPC には platform_reset が無く、`reboot` は何もしない (KAPI の sys_reboot が提供者無し)。再起動の段を設計中。

### 2026-11-18: LAN からの再起動 (PowerMac の platform_reset) と /host の調べ
- 今の作りは [platform/powermac の「再起動と時計」](../../design/platform/powermac/README.md#再起動と時計)。
- G4 QuickSilver は VIA-PMU (起動の LOG「VIA kind=pmu pa=80016000 va=fe3c4000 rc=ok compatible=pmu」)。
- LAN の RSH で `reboot` → 約 23 秒で TFTP の RRQ → 5 秒後に HELLO → cui → `echo x`、を 2 回 (21:37〜21:38)。ホスト側の operator の退避 (resume の一般化) で、再起動の後に pending は残らなかった。以後、G4 の像の差し替えは LAN からの reboot で行い、電源の入れ直しは要らない。
- /host の交互の失敗 (PPC-G4-SFS-FLAP) の調べ: PHY と MAC は 100 Mb/s 全二重で合っている (G4 PHY の行)、RX FIFO は 10 KiB。GEM の受信の落ちは全部「長さが 14〜1514 の範囲の外」(G4 G の len) で、cp をしていない間も約 1 秒に 1 本。失敗の回は host の RESPONSE が G4 で受からない (no_response)。落ちた電文の正体を調べの像 4 (G4 H、生の descriptor と先頭 32 バイト) で調べている。

### 2026-11-18: /host の交互の失敗の原因と直し (PPC-G4-SFS-FLAP を閉じた)
- 原因: GEM の受信で、G4 の GMAC が RX の descriptor を書き終える前に OS32 がそれを読み、OWN=0・長さ 0 (上位にハッシュだけ) の値で「長さが範囲の外」として捨てていた。捨てた中に link の RESPONSE が入ると、G4 は応答なしで約 1 秒後に打ち切る。調べの像 3・4 の LOG (G4 G・G4 H) で、落ちが全部この形と分かった。PHY と MAC は 100 Mb/s 全二重で合っていた。
- 直し: sys/dev/net/gem/gem_rx.c で poll の初めに GEM_RX_COMPLETION を読み、その境界の手前までしか処理しない (FreeBSD sys/dev/gem/if_gem.c の gem_rint と同じ)。QEMU の sungem は descriptor を 1 回で書くので再現しない — host の試験 lan_p19 に実機の descriptor の値を与えて確かめる。
- 実機の結果 (22:17〜22:20): `cp /host/big` を 10 回、全部成功・中身一致、受信の落ち 0 (直す前は 10 回中 4〜5 回失敗)。
