# CD のイメージのマウントと CD の音楽の再生 — 確定設計

> 状態: **現行 (2026-12-31)** — 段の状態は票 TASK_CD_IMAGE が持つ
> 出所: 起草 Fable、レビュー Opus と sol、採否と r2 の確かめ Opus (U86)。ユーザーの決定は U199、既製品の探し方は U198。

- 対象の形式と対象外は §2。境目 (甲) = 解釈はユーザーランドのライブラリ、カーネルは対応表を受ける口 1 つと生の像の見分けだけ。大きさと行数は全部見積もり (測っていない)。

> 2026-12-31 (U202): 命令 `cdplay` は、再生を `mplay` に移し、残り (一覧・書き出し・losetup の下請け) を `cdimg` に改名した。本文はその名前に直してある。

## 1 実物の確認 (「新設」と書いていない物は実在)
| 物 | 場所 | 使い方 |
|---|---|---|
| `detect_format`・`loop_dev_attach_fd`・`loop_dev_attach`・`loop_dev_detach`・`loop_dev_read_lba` | sys/dev/block/loop_dev.c | §3。知らない拡張子は -2 のまま。V86 の FLAT の断り (sys/platform/pc98/legacy/v86_bios.c) に CD を足す |
| `LoopSlot` の `track_offset[164]` (656 B) | loop_dev.c | 対応表 (164 B) と無名の union にする (D88・NFD と CD は同時に使わない) |
| `raw_blk_read`、`loop_seek`、`vfs_read_fd`、`memmove` | loop_dev_block_io.inc、loop_dev.c、sys/fs/vfs.h、sys/kern/kstring.h | `cd_blk_read` の手本と道具 (`kmemmove` は無い) |
| ISO が読む記述子は 16 番だけ | sys/fs/isofs/iso9660_media.c。区画 2048 なら比 1 (iso9660.c)、窓は 16 区画 (iso9660.h) | **ISO の側は触らない** |
| KAPI `loop_attach` ほか | sdk/kapi.json、版 130 (os32_kapi_shared.h の `KAPI_VERSION`)、末尾は `loop_attach_cd` (§3)。無効の像の組は sdk/gen_kapi.py | ABI の世代は 12 |
| `cmd_losetup`、`try_exec` | userland/shell/cmd_mnt.c、sh_exec.inc (今は static) | §4 |
| 声と流れの口 | sdk/include/os32/sndl.h。声は番地を持つだけ (mix.c)、16 ビットは機種によらず下位が先 (mix.c)。44.1 kHz・16 ビット・ステレオは 3 装置とも受ける (awacs_hw.c、cs4231/pcm_hw.c、pcm86_hw.c) | sndl は変えない |
| 流れの条件 | sys/hal/sound/snd2_caps.c: 周期は 2 のべき、先行 < 4096/周期。積める量は (先行+1)×周期 = 最大 4096 フレーム (約 93 ms) | `sndl_open(&fmt, 512, lead)`。先行は 44.1 kHz で 7、22.05 kHz で 3 (mplay.c の `out_open`) |
| `unicode_to_jis(u32 cp)` | sdk/kapi.json → sys/kern/console/unicode_file.c (メモリの上の二分探索、JIS を返す) | Shift_JIS の記述を UTF-8 に直す表 |
| コマンドとライブラリの置き方 | build/apps.mk、build/libs.mk、build/app.conf、userland/deploy.yaml。リンクは `--gc-sections` (build/config.mk、build/ppc-user.mk)。PowerMac も loop あり (sys/conf/images/powermac.mk) | cdimg.c を置けば両機種に組まれる |

## 1b データの流れ (U194)
| 通す所 | 1 回の量 | 設計の単位と回数 | 並びと境界 |
|---|---|---|---|
| ISO → `cd_blk_read` (新設) | 16 区画か n 区画 | 2048×count を 1 呼び出し。間隔 2048 は読み 1 回。2352 は 32 区画 = 27+4+1、16 区画 = 14+1+1 で 3 回 | 使う 2048 B の先頭から受け手へ直に読み、前へ詰める。読みは要求した最後の 2048 B で終わる。行をまたぐ読みは行ごと |
| 再生: 像 → 置き場 → 声 | **13 区画 = 30,576 B** | read() 1 回と `sndl_voice_submit` 1 回 (写さない)。約 0.17 秒に 1 回 | 64 KB にしない理由: 読みは同期で、その間 `sndl_pump` が呼べない。積める量は約 93 ms なので、1 回の読みをそれより十分短くする (63.5 KB は USB 1.1 で約 73 ms の見積もり、未計測)。1 枚は続いた範囲だけで、曲・範囲・ファイルの終わりで短く切る |
| FLAC | 入力は 32 KB の窓 (同じ理由)、出力は 13 区画 (7,644 フレーム) | read() 1 回 = 32 KB、`onRead` は窓から写す。復号は 1 回で 13 区画ぶん頼む | ビット単位の復号は dr_flac の中 (形式がビット列)。バイト順の入れ替え (MOTOROLA、PowerMac での FLAC) は置き場 1 枚を関数 1 回で (32 ビットずつ) |
| 記述ファイル | 全体 (文字の記述は 64 KB まで、超えたら「開けない」) | read() 1 回 | 解析は置き場の上 |
| `cdimg -x` | 32 区画 | `cd_read_data` 1 回 → fwrite 1 回 | — |

## 2 形式の表、既製品を先に探した結果 (U198)
| 形式 | マウント | 再生 | 手本 |
|---|---|---|---|
| .iso / .cdr・.toast (2048 の並び) | .iso はカーネルだけ (今のまま)。.cdr・.toast はカーネルが拡張子を知らないので cdimg 経由 | データ 1 曲 | — |
| 単独の .bin・.img・.iso・.mdf (生 2352・2448) | .bin・.img・.iso は、最初と次の同期が 2352 か 2448 B の間隔で並ぶ物をカーネルが見分ける。ほかは cdimg 経由 | データ 1 曲 (名指しした物だけを開く) | ECMA-130 |
| .cue (BINARY・MOTOROLA・WAVE・FLAC、1 本・曲ごと、MODE1/2048・MODE1/2352・MODE2/2336・MODE2/2352・CDI/2352・AUDIO・CDG、PREGAP・INDEX 00、REM SESSION) | ○ | ○ | MAME |
| .toc + .bin (cdrdao)、.gdi (LBA 45000 から第 2 セッション。マウントは最後のデータのセッションの記述子を見せる) | ○ | ○ | MAME |
| .ccd + .img、.mds + .mdf、.nrg、.cdi (複数セッションを含む) | ○ | ○ | NP2kai、BizHawk、新しい .nrg は MAME |
| cue の AIFF / MP3・Ogg Vorbis・APE | — | どれも対応していない (AIFF は PM 決定、PC で WAVE に変換) (`cd_open` が OS32_ERR_NOSYS)。MP3 は後で別に設計し、cd_flac.c と同じ形で横に足す | — |
| .chd、.ecm、.mdx・.b5t・.pdi・.isz ほか | 対象外 (ユーザー決定) | 対象外 | .chd は PC の chdman で .cue + .bin に戻す |

| 部品 (許諾) | 扱い | 理由・使う所 |
|---|---|---|
| dr_flac.h (PD か MIT-0、mackron/dr_libs 113db5ac) | **入れる** (lib/dr_flac/、無改変) | cue の FLAC の復号。s16 の口だけ使う |
| dr_wav.h (同) | 使わない | 要るのは頭の約 70 行分。s16 の口が浮動小数点の変換を必ず引く |
| clowncd (0BSD)、allkern/cue (MIT) | 使わない | 読みが 1 標本・1 区画ごと。曲の一覧・ディスク全体の LBA・セッションが無く、区間の表を出す直しで中身がほぼ書き換わる |
| MAME cdrom.cpp (BSD-3、9ae08f81) | 資料だけ (第 1 の手本) | cue・toc・gdi・新しい nrg・WAVE。バイト順の向きと .nrg の位置の作り方は写さない。短い関数を写したら LICENSES/ に表示 |
| NP2kai diskimage/cd (リポジトリは MIT、253ef651)、BizHawk DiscFormats (MIT) | 資料だけ | ccd・mds・nrg・cdi。**欄の位置と値だけ読み、構造体・注釈・コードは写さない。GPL のリンク先は開かない** |
| CHDStudio (GPL-3 と MIT の表示が食い違う)、libmirage・libcdio (GPL)、libcue (許諾未確認) | 開かない | [L1][HW3] |
- 公式の資料は ECMA-130 (同期 12 B とモードのバイト)。CDRWIN の説明書の付録 (cue) は開けなかったので MAME で代える。各段の始めに、資料の版・ファイルの表示・使う欄を記録する。資料に無い欄は推測で埋めず、その像は「開けない」。

## 3 境目 (甲) と口
(乙) = カーネルが解釈する形は採らない (カーネルに記述の読み手 約 13 KB と、再生のための KAPI がもう 1 つ要る)。カーネルネイティブ (数 KiB 未満、POLICY_DEV §1)。
```c
/* sdk/include/os32/os32_kapi_shared.h に足す (C89。OS32_Off64 は )。宣言だけのヘッダは struct OS32_LoopCdMap; の前方宣言 */
typedef struct { u32 lba, count; OS32_Off64 off; u32 stride; } OS32_LoopCdExtent;  /* off = 最初の区画の使う 2048 B の先頭 */
typedef struct OS32_LoopCdMap { u32 n; OS32_LoopCdExtent e[8]; } OS32_LoopCdMap;   /* 行は LBA の昇順、重ならない */
/* sdk/kapi.json の末尾 (v130)。gen_kapi.py の組にも名前を足す。戻り値は loop_attach と同じ (0・-1・-2・-3・-4) */
{"name": "loop_attach_cd", "target": "platform_loop_dev_attach_cd", "ret": "int", "args": ["const char *path", "int slot", "const OS32_LoopCdMap *map"], "in": [{"arg": "map", "size": "sizeof(OS32_LoopCdMap)"}]}
/* sys/dev/block/loop_dev_cd.inc (新設) */
static int cd_sniff(int fd, u64 fsize, OS32_LoopCdMap *m);  /* 0 = 生の CD。先頭 16 B の同期と、次の同期が 2352 か 2448 にある事で決める。1 行 {0, fsize/stride, off, stride}。off はモードのバイト (15 番目) が 2 なら 24、ほかは 16 */
static int attach_cd(LoopSlot *s, u64 fsize, const OS32_LoopCdMap *m);
/*  確かめ: n が 1〜8、count≠0、stride≥2048、昇順で重ならない、各行の off + (count-1)*stride + 2048 <= fsize (u64)。だめなら -2。
 *  埋める欄: 表、writable=0、fmt=LOOP_FMT_CD (=8)、lba_sect_size=2048、total_lba=最後の行の終わり、data_offset=cyls=heads=spt=0、dev.blk_read=cd_blk_read、dev.capacity_unverified=1 (loop_dev_detach で 0 に戻す) */
static int cd_blk_read(Device *self, int lba, int count, void *buf);  /* 入口の確かめは raw_blk_read と同じ。lba<0・count<=0 は -1 */
/*  x = lba; left = count; dst = buf;  while (left) {
 *      r = (x - r->lba < r->count) の行 (u32 の差)。無ければ return -1;           // 音・穴
 *      n = min(r->count - (x - r->lba), left);  k = (n - 1) * 2048 / r->stride + 1; // 間隔 2048 なら k = n、n = 1 なら k = 1
 *      loop_seek(r->off + (u64)(x - r->lba) * r->stride); vfs_read_fd で (k - 1) * r->stride + 2048 B を dst へ 1 回;
 *      if (r->stride != 2048) for (i = 1; i < k; i++) memmove(dst + i * 2048, dst + i * r->stride, 2048);
 *      dst += k * 2048; x += k; left -= k; }                                                              */
/* loop_dev.c: 今の 2 つを薄い包みにする。振り分け・開き方・保護の行は 1 か所のまま、文字も変えない */
static int attach_fd(int fd, int slot, int fmt, const OS32_LoopCdMap *map);    /* 今の loop_dev_attach_fd の中身。map があれば attach_cd。無くて fmt が RAW か FLAT なら、大きさの表より先に cd_sniff を試し、当たれば attach_cd */
static int attach_path(const char *path, int slot, const OS32_LoopCdMap *map); /* 今の loop_dev_attach の中身。map があれば fmt = CD、読み取りで開く */
int loop_dev_attach_cd(const char *vfs_path, int slot, const OS32_LoopCdMap *map);  /* 新設 (loop_contract.h)。map が NULL なら -1 */
```
- 1 行ずつ足す所: `loop_dev_read_lba` は CD なら `cd_blk_read` へ回す。v86_bios.c の断りに CD を足す。4 GiB 超の断り (loop_dev.c、今は FLAT と RAW だけ通す) にも CD を足す (DVD の大きさの .mdf)。音の曲と穴は表に入れない (読めない番号)。
| 場面 | 扱い |
|---|---|
| 複数セッション | 各データの曲をディスク全体の LBA で行にする。データのある最後のセッションの始まり S が 0 でなければ、16 番の 1 区画だけを S+16 の位置に替える (元の行は 0〜15 と 17〜 に割れる。元が音か穴なら 1 行足すだけ)。古いセッションのファイルも読める |
| データが 2 本以上のファイルに分かれる像、8 行を超える像 | 付けない。`cd_data_map` が OS32_ERR_NOSYS、losetup が断りを 1 行出す。`cdimg -x` で .iso にしてから付ける。一部だけ見せる事と自動の展開はしない |
| mode 2 | 生 2352 は 24 B 目から、2336 は 8 B 目から 2048 B を見せる。form 2 (2324 B) のファイルはマウントからは正しく読めない |
| PVD の大きさがセッションの中の相対値の像 | 今は入れない (実在が未確認)。台帳の行に含める (§11) |

## 4 利用者の入口 (両機種で同じ。GUI の端末が losetup を断る件は範囲外で、受入は CUI)
| 打つ物 | 動き |
|---|---|
| `losetup <像> <スロット>` | 綴りも表示も今のまま。カーネルが -2 を返した時だけ、シェルが `cdimg -a` を起こす (下)。`mount`・`umount`・`losetup -d`・`-l` は変えない |
| `mplay [-r] [-n 曲[-曲]] <像>` | 再生。曲を省くと最初の音の曲から最後まで。データの曲は飛ばす。`-r` は範囲を繰り返す |
| `cdimg -l <像>` | 曲の一覧 (`Tr Ses 種類 開始 長さ LBA`、時刻は 分:秒:フレーム) |
| `cdimg -x <像> <出力.iso>` | 0 番から最後のデータの区画までを、`cd_read_data` で 32 区画ずつ書く。データが無ければ「データの曲がありません」で 1 |
```c
/* cmd_mnt.c の周り。try_exec (sh_exec.inc) は static を外して shell.h に宣言する。空白のあるパスは try_exec が囲む */
ret = g_api->loop_attach(argv[1], slot);
if (ret == -2) {                                         /* カーネルが知らない形式は cdimg に任せる */
    char *cd[] = {"cdimg", "-a", argv[1], argv[2]};  int kind, code;
    (void)try_exec("/bin/cdimg.bin", 4, cd, &kind, &code);  if (kind == EXEC_KIND_EXITED) ret = -code; }
switch (ret) { /* 今の行はそのまま */ case -5: sh_msg(ATTR_RED, M_LOOP_EXTRACT); return SH_STATUS_ERROR; }
```
- 書式の正しい `cdimg -a` は何も表示しない。スロットは 0〜3 の 1 桁で、書式の誤りは使い方を出して 2。終了値: 0 = 付いた、1〜4 = `loop_attach_cd` の -1〜-4 (開けない・壊れた・データの曲が無い像は 2)、5 = 直接はつなげない。cdimg が無い FD・MINIMAL では今の -2 の文言のまま。
- 新しい文言は 1 つ (ja・en): M_LOOP_EXTRACT `losetup: この像は 1 本のファイルとしてつなげません。cdimg -x で .iso にしてから付けてください`。
- 像の見分け (`cd_open`、losetup と cdimg で同じ): 拡張子 → 生の同期 → 2048 の並び。形式の印 (NRG・MDS など) は、その形式の読み手が自分で確かめ、違えば「開けない」。**同じ名前の記述ファイルは探さない** (`game.bin` は生の 1 曲)。記述ファイルから像を探す向き (.ccd → 同名の .img) は残す。カーネルは先頭の 2 つの同期だけを見る。`cd_open` は像の大きさが間隔の倍数かも確かめる。.img だけではセッションを区別できない。最後のデータのセッションを読むには .ccd を指す。
- 再生の表示・鍵・文言は [MEDIA_DESIGN](../sound/MEDIA_DESIGN.md) §8 (`mplay`)。
- mplay (CD の像) と cdimg の終了値: 0 = 最後まで・q・一覧と書き出しができた、1 = 開けない・対応していない・読めない・音の装置が無い・音の曲が無い (「音の曲がありません。.cue などの記述ファイルがあれば、そちらを指定してください」)、2 = 使い方。

## 5 SDK の口と再生
```c
/* sdk/include/os32/os32_cd.h (新設、C89)。libos32cd.a と libdrflac.a と libos32sndl.a と UTF-8 の関数をリンクする (アプリは sdk/README.md の CD の節のとおり libos32gfx2.a を加える)。戻り値は 0 か OS32_ERR_* */
enum { CD_AUDIO, CD_MODE1, CD_MODE2 };
typedef struct { unsigned char number, session, kind, rsv; unsigned long start, length, pregap; } CD_Track;  /* start = INDEX 01 の LBA */
typedef struct { unsigned long data_end, tracks, sessions, leadout; CD_Track t[99]; } CD_Toc;  /* data_end = 最後のデータの区画の次 */
typedef struct CD CD;  int cd_open(const char *path, CD **cd);       /* 壊れた像は OS32_ERR_IO、対応していない音は OS32_ERR_NOSYS */
void cd_close(CD *cd);  int cd_toc(CD *cd, CD_Toc *toc);
int  cd_read_raw(CD *cd, unsigned long lba, unsigned long count, void *buf);  /* count*2352 B。音の曲と、像が生 2352 で持つデータの曲だけ (2048・2336 で入ったデータは OS32_ERR_NOSYS)。音は下位バイトが先。表に無い音の LBA (像に無い PREGAP) は 0 */
int  cd_read_data(CD *cd, unsigned long lba, unsigned long count, void *buf); /* count*2048 B。LBA は装置と同じ番号、16 番の差し替えも同じ。音と穴は 0 (直に付けた loop は、対応表に無い区画の読みを断る)。複数のファイルも読める */
int  cd_data_map(CD *cd, char *path, unsigned long cap, struct OS32_LoopCdMap *map);  /* ①データの曲を LBA 順に並べ、ファイルの上でも続き間隔が同じ隣どうしは 1 行にする ②16 番の差し替え (§3) ③またがる・8 行を超えるなら OS32_ERR_NOSYS。データが無ければ OS32_ERR_IO */
int  cdp_start(CD *cd, unsigned first, unsigned last, unsigned long flags);   /* flags は 0 か CDP_REPEAT (`#define CDP_REPEAT 1` をこのヘッダに置く) */
int  cdp_pump(void);        /* 毎周期、sndl_pump の前に。0 = 再生中、1 = 終わった、負 = 誤り */
int  cdp_pause(int on);  int cdp_seek(unsigned track);  int cdp_pos(unsigned *track, unsigned long *lba);
int  cdp_seek_to(unsigned long lba);
int  cdp_volume(long vol_cb);  int cdp_stop(void);       /* 音量は sndl_voice_set と同じ単位 */
/* userland/lib/cd/cd_int.h (新設、中だけ)。形式の読み手が作るのはこの表だけ (i) */
enum { CD_S_AUDIO, CD_S_RAW, CD_S_2048, CD_S_2336, CD_S_FLAC };   /* 入っている形。WAVE は頭を読んで AUDIO にする。2448・CDG は stride 2448 */
typedef struct { u32 lba, count, stride; u64 off; u16 file; u8 form, mode, swap, track; } CdSpan;  /* off は FLAC ならフレームの番号 */
typedef struct { char *name; u64 size; } CdFile;  /* cd_name_add が大きさも埋める。最後の曲の長さに使う */
struct CD { CD_Toc toc; CdSpan *span; u32 nspan; CdFile *file; u32 nfile; int fd, cur; void *flac; };  /* 開いておくのは今読んでいる 1 本 */
int   cd_name_add(CD *cd, const char *desc_path, const char *name); /* 名前の最後の部分だけを記述ファイルの親につなぐ。番号を返す */
int   cd_span_add(CD *cd, const CdSpan *s);      int cd_track_add(CD *cd, const CD_Track *t);  /* LBA の昇順。LBA はディスク全体の番号で、像に無い PREGAP の分はずらすだけ。2352 で割り切れない WAVE・FLAC の終わりは 1 区画に切り上げ、足りない分は 0 */
char *cd_text_load(const char *path, u32 *len);  /* 1 回で読む。UTF-8 でなければ Shift_JIS とみなし UTF-8 に直す。free は呼び手 */
int   cd_wave_open(const char *path, u64 *off, u32 *bytes);   /* 44.1 kHz・16 ビット・ステレオの PCM だけ。ほかは OS32_ERR_NOSYS */
int   cd_flac_open(CD *cd, unsigned file, u32 *frames);  int cd_flac_read(CD *cd, u32 frame, u32 frames, void *pcm);  void cd_flac_close(CD *cd);
int   cd_open_bare(CD *, const char *);          /* 同じ形で cue・toc・ccd・mds・nrg・cdi・gdi。cd_open の表から呼ぶ */
```
- **読み** (cd_core.c の関数 1 つ): 区間の中で続く区画を read() 1 回で読む。区画ごとに呼ぶ口は作らない。取り出しは §3 と同じ式で、式の 2048 を取り出す長さ (データは 2048、音と生は 2352) に替える。間隔 2448 の音 (CDG、副チャネル付き) も置き場を越えない。
- **Shift_JIS** (`cd_text_load`): `unicode_to_jis` を U+0080〜U+FFFF に 1 回ずつ呼んで (U+3400〜4DFF と U+A000〜FEFF は飛ばす) JIS → Unicode の表 (約 18 KB、malloc) を作り、記述全体を直してから解析する。呼び出しは約 3.5 万回 (時間は未計測。S2 の報告に書く)。表の 0x2141 は U+FF5E、0x215D は U+FF0D で上書きする (Windows で付けた名前の「～」「－」)。半角カナの A1〜DF は U+FF61 + (b − A1)。UTF-8 かどうかは lib/utf8.c の `utf8_decode` で見る。先頭の BOM (EF BB BF) は飛ばす。表は直し終えたら返す。
- **FLAC** (cd_flac.c、包みだけ): `dr_flac_os32.h` に `DR_FLAC_NO_STDIO`・`DR_FLAC_NO_OGG`・`DR_FLAC_NO_SIMD`、`DRFLAC_ASSERT(x)` は空。`drflac_open` に 32 KB の窓の `onRead`・`onSeek`・`onTell` (窓の論理位置を返す) を渡し、44.1 kHz・16 ビット・2 ch を確かめる。位置決めは dr_flac に任せる。CRC を有効にし、SEEKTABLE が無い時も浮動小数点を使う二分探索で送れるようにする。出力は機種の並びなので、PowerMac では入れ替えの関数を 1 回通す (`__BYTE_ORDER__` の 1 か所)。メモリが取れなければ「開けない」。
- **再生** (cd_play.c。同時に 1 件。`sndl_init`・`sndl_open`・`sndl_pump`・`sndl_close` は呼び手の仕事で、`cdp_*` は自分の声だけを触る):
```
cdp_start: 置き場 4 枚 (各 30,576 B) を malloc → 声を作る (44.1 kHz・16 ビット・ステレオ) → 1 枚を読んで submit → sndl_voice_play (残りは cdp_pump が 1 周に 1 枚)。失敗したら取った分を返す
cdp_pump:  sndl_voice_done で返った枚を空きにする; 空きがあり範囲が残れば 1 枚だけ読んで submit; 範囲が尽き、全部返ったら 1。繰り返しなら次の読みを範囲の始まりにする (間は空かない)。同じセッションの隣の曲へは、曲の間 (INDEX 00〜01) も続けて鳴らす
cdp_seek_to(unsigned long lba): 範囲内の音の曲にある LBA へ cdp_seek と同じ手順で移る。範囲外や音の曲以外は INVAL。
cdp_seek:  sndl_voice_reset → sndl_voice_done を空になるまで回収 → 位置を変える → 1 枚入れる → 一時停止中でなければ sndl_voice_play
cdp_stop:  sndl_voice_reset → done を全部回収 → sndl_voice_delete → 置き場を free (回収しないと mix.c の枠が残る)
cdp_pos:   まだ返っていない一番古い枚の始まり (枚ごとに曲と LBA を持つ)。刻みは約 0.17 秒
mplay:     sndl_init → src_cd_open (cd_open → out_open(44100) → cdp_start) → play の輪 { cdp_pump → sndl_pump → 鍵 → 表示 → sys_yield → sys_halt } → cdp_stop → cd_close → sndl_close。out_open は 44.1 kHz・先行 7、次に 22.05 kHz・3 で開く。最後まで = DRAIN、q・ESC = ABORT。装置が開けなければ「音の装置がありません」で 1
```
- 止めた後も、混ぜ終わった分 (最大約 93 ms) は鳴る。ほかの音と混ぜるアプリは、自分の流れの上で `cdp_pump` → `sndl_pump` の順に呼ぶ。混合は整数だけで行う。
- 本物の CD は後で、`cd_open` が装置の名前を見て別の読みに回す (公開の口は変えない)。今はそのための欄を足さない。

## 6 大きさの見積もり、7 ビルド
| 所 | 両機種 | 注 |
|---|---|---|
| カーネル、shell.bin (FD・MINIMAL) | 約 +1 KB (bss は増えない)、約 +0.3 KB | FD と常駐の増減を両機種で S1 の報告に書く (今の FD の残りは未確認) |
| cdimg.bin (NORMAL、`tags: [programs]`) | 約 45 KB (記述の読み手 14、dr_flac 15〜25、ほか) | S3 で測る |
| cdimg のヒープ | FLAC (窓 32 KB + 本体 約 37 KB) + 記述 64 KB + 表 18 KB。`-x` は 64 KB | build/app.conf `userland/cmds/cdimg 130 524288` |
- build/libs.mk: `$(eval $(call DEFINE_LIB,libos32cd,userland/lib/cd,-ffunction-sections,))`、`INC_libos32cd = -Ilib/dr_flac -Ilib`。build/apps.mk: `APP_GRP_cdimg = $(LIBDIR)/libos32cd.a $(UTF8_OBJ) $(LIBDIR)/libdrflac.a`、`APP_MSG_NAMES` に cdimg。PowerMac は同じ mk を共有する。userland/deploy.yaml: `/bin/cdimg.bin` を「一般プログラム → /bin/」の並び (`tags: [programs]`) に置く。出力の置き場は今のコマンドと同じ。
- lib/dr_flac/dr_flac.h と README.OS32 (コミットとマクロ)。build/sources/ownership.mk に「第三者の物」、LICENSES/ に表示。警告で落ちる時は cd_flac.o の規則だけ警告を外し、dr_flac.h は直さない。64 ビットの補助関数がリンクで足りない時は lib/divdi3.c と同じ置き方で足す。

## 8 ファイルごとの変更と新しい関数
| ファイル | 変更 | 行 |
|---|---|---|
| sys/dev/block/loop_dev_cd.inc (新設) | `cd_sniff`・`attach_cd`・`cd_blk_read` | 90 |
| sys/dev/block/loop_dev.c・loop_dev.h、sys/include/loop_contract.h・platform_device.h、sys/dev/loop/device_loop.c、v86_bios.c | union、包み直し、`loop_dev_attach_cd`、`LOOP_FMT_CD`、宣言と包み、断り | +45 |
| sdk/kapi.json、os32_kapi_shared.h、sdk/gen_kapi.py / userland/shell/cmd_mnt.c・sh_exec.inc・shell.h、assets/i18n/ja.po・en.po | 口・型・版 130・組の名前 / §4 | +12 / +16 |
| tests/support/fixtures/loop_mount/mount.c・shell.c | 2 場面、`try_exec` の代役 | +70 |
| sdk/include/os32/os32_cd.h、userland/lib/cd/cd_int.h (新設) | §5 | 45・30 |
| userland/lib/cd/cd_core.c (新設) | `cd_open` と振り分け、単独、表の 3 関数、読み、`cd_read_raw`・`cd_read_data`・`cd_data_map`・`cd_toc`・`cd_close` | 400 |
| userland/lib/cd/cd_text.c・cd_wave.c・cd_flac.c・cd_play.c (新設) | §5 | 70・70・90・220 |
| userland/lib/cd/cd_cue.c・cd_toc.c・cd_ccd.c・cd_mds.c・cd_nrg.c・cd_cdi.c・cd_gdi.c (新設) | 記述 → 区間の表 | 260・160・130・150・180・170・70 |
| userland/cmds/cdimg.c (新設) | 引数、`-l`・`-a`・`-x` (再生の表示と鍵は userland/cmds/mplay/) | 180 |
| build/libs.mk・apps.mk・app.conf・sources/ownership.mk、userland/deploy.yaml、LICENSES/、lib/dr_flac/ (無改変 13,096 行) | §7 | +15 |
| tools/cdimg/mkcdtest.py (新設、登録しない) | 受入の像を作る台本 | 250 |
| docs/06_filesystem.md §6-6、docs/manpages/losetup.1・cdimg.1 (新設)、sdk/README.md、docs/KAPI_SPEC.md §3-2、持越し台帳 | 文書 | — |

| 関数 | 置く段 | 書く段 | 呼び手 |
|---|---|---|---|
| `cd_sniff`・`attach_cd`・`cd_blk_read`・`loop_dev_attach_cd`・`platform_loop_dev_attach_cd` | S0 | S1 | attach_fd / attach_fd / Device と `loop_dev_read_lba` / 包み / KAPI |
| `cd_open`・`cd_close`・`cd_toc`・`cd_read_raw`・`cd_read_data`・`cd_data_map`、`cd_name_add`・`cd_span_add`・`cd_track_add`、`cd_open_bare`・`cd_open_cue`、`cd_text_load`・`cd_wave_open` | S0 | S2 | cdimg・cd_play.c・アプリ / 形式の読み手 / `cd_open` / 文字の形式の読み手と `cd_open_cue` |
| `cdp_start`・`cdp_pump`・`cdp_pause`・`cdp_seek`・`cdp_pos`・`cdp_volume`・`cdp_stop`、`cd_flac_open`・`cd_flac_read`・`cd_flac_close` | S0 | S3 | mplay・アプリ / cd_core.c |
| `cd_open_toc`・`cd_open_ccd`・`cd_open_mds`・`cd_open_nrg`・`cd_open_cdi`・`cd_open_gdi` | S0 | S4 | `cd_open` |
| cdimg.c と mplay/src_cd.c: `main` / `do_list`・`do_attach`・`do_extract` / `src_cd_open` | S0 | S0 / S2 / S3 | — / main / main |

## 9 段の表
| 段 | 中身 | 読む節 | 回す検査・完了条件 | 並列 |
|---|---|---|---|---|
| S0 スタブ | §8 の新しいファイルと関数を全部 NOSYS で置く (`STUB(Sn)`)。`cd_sniff` のスタブは「CD でない」を返し、今の動きを変えない。§10 の sources 4 本に `loop_dev_cd.inc` を足す。KAPI v130 (生成は KAPI_SPEC §3-1)、lib/dr_flac、ビルドの規則 | 3・5・7・8 | 両機種で `make clean` が終わってから `make all`。kapi_sync・kapi_abi・build_sources・package_machines・c_dialect・pc98_loop_mount | 先頭 |
| S1 カーネルとシェル | loop の 3 関数と包み直し、V86、`try_exec`、losetup、台の 2 場面 | 1・1b・3・4・11 | pc98_loop_mount・pc98_loop_mount_regress・ext2_bigfile・usbstor_blk_host・nfd_bios_read・ext2_medium_select_host・input_shell_policy・input_exec_command。FD と常駐の増減を報告 | S2 と並列可 |
| S2 ライブラリの核 | cd_core・cd_text・cd_cue・cd_wave、`cdimg -l`・`-a`・`-x`、台本 (cue の分) | 1b・2・4・5 | 両機種の `make all`。ゲストの受入 (S1 の取り込みの後) は §11 の 1〜3 を cue と単独で。手順 2 はデータが 2 本のファイルの .cue で行う | S1 と並列可 |
| S3 再生と FLAC | cd_play・cd_flac、`src_cd_open` | 1b・4・5・6 | 両機種の `make all`。cdimg と mplay は libdrflac.a を共有し、どちらも浮動小数点を使える。ゲストで §11 の 4 | S2 の後。S4 と並列可 |
| S4 記述の形式 | toc・ccd・mds・nrg・cdi・gdi、台本の残り | 2・3 の場面の表・5 の cd_int.h | 両機種の `make all`。ゲストで §11 の 1〜3 を各形式 | S2 の後。形式ごとに並列可 |
| S5 文書 | §8 の文書 | 4・5 | os32-land-docs の形 | 最後 |

## 10 触る既存の検査と固定
- sources に `sys/dev/block/loop_dev_cd.inc` を足す検査 (`loop_dev_block_io.inc` を持つ物): pc98_loop_mount・pc98_loop_mount_regress・ext2_bigfile・usbstor_blk_host。ほかは os32-touched-checks で引く (sh_exec.inc → input_shell_policy・input_exec_command、shell.h → 12 本、kapi.json → 13 本、assets/i18n → 27 本)。
- 変異の old (文字を変えない・同じ行を 2 つ作らない) は、S1 の依頼に写す。
- 版の固定: kapi.json の `"version"` と `KAPI_VERSION` (kapi_sync)。sys/dev/hwdev/generated/ の 2 つは作り直す。触らない: sys/fs/isofs、userland/lib/snd、sdk/sndl。

## 11 試験と受入
- **登録検査もホストの検査も足さない** (U156)。新しい KAPI の 1 項目は、今ある FLAT_PROBE (tests/support/fixtures/loop_mount/mount.c) の `FAIL("loop ISO")` の後に 2 場面を足して満たす。変異は足さない。CD の像は `image[]` を使い回さず別の配列に作る (先頭の同期が後の場面に残るため)。像は `disc[]` の各区画を「同期 12 B・時刻 3 B・モード 1・2048 B・尾 288 B」にして `/hd0/img0.img` に書く。shell.c は `cmd_losetup` を呼ぶので `try_exec` の代役を 1 つ置く (呼ばれたら失敗)。storage_shell.c はリンクで要る時だけ。
  1. `FAIL("loop CD raw")`: `loop_dev_attach` → fmt が CD・`loop_dev_is_writable` が 0 → iso9660 でマウント → NOTE.TXT が `loop disc` → umount・detach。
  2. `FAIL("loop CD map")`: 3 行 `{0,16,区画 0}`・`{16,1,区画 20}`・`{17,15,区画 17}` を `loop_dev_attach_cd` に渡し、`loop_dev_read_lba(0, 10, 20, …)` を 1 回。10〜15・17〜29 は `disc[]` の同じ番号、16 は 20 番と一致。
- **受入の像は自作だけ** (tools/cdimg/mkcdtest.py): 数ファイルの小さい ISO (データ 1 曲) と矩形波 2 曲 (5 秒、440 Hz と 880 Hz) の 3 曲。cue (2352・2048・曲ごと・MOTOROLA・WAVE・FLAC・Shift_JIS の名前)、toc、ccd、mds、nrg、cdi、gdi (データが 2 本のファイル)、複数セッション。FLAC は host の `flac` で作る (無ければ失敗)。市販の CD のデータは使わない。
- **エミュレータの受入の結果** (2026-12-31、像は tools/cdimg/mkcdtest.py が作る物): PC-98 (NP21/W) と PowerMac の QEMU の両方で、手順 1〜3 の像 17 本のマウント、複数セッション 5 本、一覧と書き出しが合格。手順 4 は、PC-98 は再生が合格 (音の高さは未確認)。PowerMac (mac99) は PCM の出力が無く「音の装置がありません」の表示まで合格。週次の 4 本 (pc98_loop_mount_regress、c_dialect の link-sh、kapi_sync の 2 本) も合格。以後の実機の結果は持越し台帳に書く。
- **弱い所**: ccd・mds・nrg・cdi は読み手と同じ資料から作るので、資料の読み違いは見つからない。「ユーザーの手元の像で試した結果を待つ」行を持越し台帳に 1 行置く (PVD が相対値の像もここに含める)。実機 (Ra266、PowerMac) の音も台帳に 1 行ずつ。
- **pc98emu での手順** (CUI。像は /host。PowerMac の QEMU でも同じ。ただし mac99 には PCM の出力が無いので、手順 4 は「音の装置がありません」と終了値 1 を見て、音は G4 の実機で確かめる):
  1. `losetup /host/t.cue 0` → `losetup: lo0 に接続しました: /host/t.cue` → `mount /loop lo0 iso9660` → `cat /loop/HELLO.TXT` が元と同じ → `umount /loop` → `losetup -d 0`。t.bin と各形式でも同じ。複数セッションの像では、古いセッションのファイルも読む。
  2. `losetup /host/t.gdi 0` → M_LOOP_EXTRACT の 1 行、`echo $?` が 1 → `cdimg -x /host/t.gdi /tmp/t.iso` → 1 と同じ。
  3. `cdimg -l /host/t.cue` の行が、作った時の曲の表と同じ。
  4. `mplay -n 2-3 /host/t.cue` → 音が出て時刻が進む。空白で止まり、もう一度で進む。`n` で曲が 3 になり音が高くなる。最後まで待つと終わり、`echo $?` が 0。`-r` では 3 の後に 2 へ戻る。`q` で終わる。WAVE・FLAC・MOTOROLA の像でも同じ。

## 12 確定 (2026-12-31、Opus の採否と r2 の確かめ、PM が反映)
未決なし。r2 の確かめ (Opus) の A1〜A10 を反映した: onTell、S0 の sources とスタブの戻り値、Shift_JIS の 2 字と半角カナ・BOM、間隔 2448 の音、utf8 のビルドの行、台の像の配列、4 GiB 超、ファイルの大きさと端数、S2 の受入の時期。AIFF は「対応していない」。
