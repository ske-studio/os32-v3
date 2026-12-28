# hal-emu を HAL v2 の装置にする — 設計

> 状態: **実装済み (2026-12-28)** — 出所: ユーザー決定 U170 (「つなぐ先はHALなので」「シンプルに実装してください」)。起草 Opus → レビュー Opus・sol → 採否 Opus → PM が確定 (U86)。
> 今のドライバの説明は [hal_emu](../../design/drivers/video/pc98/hal_emu.md)、記録の意味は [GFX3D_RECORDS](GFX3D_RECORDS.md)、HAL の口は [HAL_V2_DESIGN](HAL_V2_DESIGN.md)。

装置の正典は NP21/W (ai-debug フォーク) の ba53bdb の `docs/06-hal-emu.md`・`07-hal-emu-video.md`・`08-hal-emu-scene2.md` と `src/win9x/halemu/abi.h`。以下「装置」はこの版。番号・構造体は `abi.h` と同じ値を `hal_emu.h` に自分で書く。

## 1. 形

- 起動時に連続の主記憶を 1 つ取り、装置の VRAM として HAL v2 に渡す。HAL の中核・共通ライブラリ・GeForce・Rage 128 は変えない。
- 画面は 640×400〜1920×1200 の 21 の大きさ × INDEX8・RGB565・XRGB8888。既定は今と同じ 640×480・INDEX8。
- 3D は装置の `HE_SCENE2`、MPEG は `HE_MPEG_BLOCK` へ訳す。前の `HE_SCENE` は使わない。
- カーネルに常駐する。像は約 10 KB 増え (圧縮後は約 7 KB)、起動 FD の空きは 2HD で約 7 KB 減った (2026-12-28)。PowerMac の増分は 0。予約は最大 64 MiB。
- 後の [HAL_EMU_OFFLOAD_DESIGN](HAL_EMU_OFFLOAD_DESIGN.md) で入れた物: 映像の変換と拡大 (拡張 7)、256 色への変換、復号 (拡張 10)、カーソルと重ね合わせ、頂点の面。
- 入れない物: `HE_BATCH`、`HE_DEFER_COLOR`・`HE_CONTINUE_COLOR`、`HE_DIRTY`、`HE_MARK`、霧・texture 2 枚・FLAT・プログラム。

ファイルは `sys/platform/pc98/video/` の 5 本: 今の `hal_emu.c`・`hal_emu.h`、新しい `hal_emu_v2.c` (hook・モード・2D・束の振り分け)・`hal_emu_3d.c`・`hal_emu_mpeg.c`。

## 2. VRAM

- `hal_emu_boot_reserve` の CLIENT・DISPLAY の後で、`min(64 MiB, RAM の 1/4)` を 1 回だけ取る (`pgalloc_alloc_n_owner`、`LEDGER_OWNER_KERNEL`、`LEDGER_TOP_DOWN`、頁に切り捨て)。面の台帳の記録は作らない。
- 取れなければ CLIENT・DISPLAY も返し、`display` を 0 にして 0 を返す。`auto` は次の装置へ進む。第 2 の構成は作らない。
- 末尾の 64 KiB は作業域 (`HE_SCENE2` の列とガンマの表など、命令ごとの使い捨て)。`heap_range` は base = 0、bytes = 確保 − 64 KiB、phys = 塊の先頭。
- 番地は `he_surf_pa(s)` の 1 か所: 面が VRAM なら `vram + gpu_off`、ほかは `V2P(kva)`。`kva` の有無で VRAM を見分けない。`sys_pfn` は使わない (v1 の別名には無い)。
- **再起動の hook**: 予約が成功した時に `sys_register_reboot` で 1 回登録し、装置のポートへ 0 を 1 回 OUT する。OS32 の再起動では装置が初期化されず、前の絵と深度の番号が残るため。手本は GeForce の部品の登録。起動時には出さない。
- 検出の CAPS は 1・2・4・64・256・512・0x800・0x1000・0x2000 の全部を 1 回見る。

## 3. 画面モードと hook

`gfx_selector.c` の hal_emu の行: `.fixed_scan` と `.native_hw` を消し、`.scan_pool = GFX2_POOL_VRAM` を足す。v1 の表に `.v2 = &hal_emu_v2` と 63 個の `modes[]` (`hw_mode` 1〜63、21 の大きさ × 3 つの色数)。INDEX8 の 800×600 の pitch は 832。

既定のモードのままでは走査の面の番号が無く、flip は使われずに写しと present になる。GeForce の行と同じで、直さない。

`front` は番地・幅・高さ・pitch・形式を値で持つ。**変えるのは 3 か所だけ**: `mode_set` の成功、`flip` の成功、v1 の `enter` (DISPLAY、640×480・INDEX8 に戻す)。`bind_screen` では変えない。

| hook | する事 |
|---|---|
| caps | `gfx2_caps_from_v1` の後に: `max_w`・`max_h` 4096、`max_pitch` 16384、`pitch_align` 64、`vram_bytes`・`vram_cpu_bytes` = heap の大きさ、`fmt_scanout` = 上の 3 形式、`fmt_surface` = `layout` が受ける形式、`flip_vblank` 1、`gart_bytes` 0、`caps2d_hw` = FILL・COPY・HOSTDATA・READBACK、3D の値 (§5)。adapter の引き方は Rage 128 と同じ |
| check / emit | `ex->ext` が無ければ §4、束 (43) なら §5・§6、ほかは NOSYS。check は形式・旗・pool・大きさだけで答える (問い合わせでは番地の無い面・NULL の cpu が来る)。番地と座標は emit で出す |
| heap_range | §2 |
| alloc | 深度の面なら 1〜32 を順に `HE_DEPTH_CREATE` し、OK の番号を面の priv に控える。全部だめなら NOSPC。ほかは 0 |
| release | 深度の面なら `HE_DEPTH_FREE`。結果を見ずにいつも 0 |
| kva | VRAM の番地。深度の面は NOSYS |
| layout | 線形、段の pitch は 64 に切り上げ、2D・標本 1・tiling 0。texture は RGB565・ARGB1555・ARGB4444・XRGB8888・ARGB8888・L8 だけ。**深度は flags 0 (RAW にしない)**、bytes 4096・段 0 の off 0・pitch は普通の式・`slice_bytes` 4096・1 段・Z16 と Z24S8 だけ。CUBE・VOLUME・圧縮・浮動小数は NOSYS |
| gart_bind / gart_unbind / kick / edid | 共通の補助 |
| readback | 行ごとに `kmemcpy` |
| fence_emit / fence_state | 番号を控えて 0 / done = 控えた番号、fail = 0。done が 0 のままの共通の補助は使えない |
| fence_wait / stop | 0 |
| enum_head / enum_conn / enum_mode | 共通の補助に `&gfx_backend_hal_emu` を渡す。`enum_head` の後に `max_w`・`max_h` を 1920×1200 に直す |
| mode_set | VRAM の面か、SYSMEM なら渡された面の `kva`・`pitch` で `HE_MODE`。成功の後に `front` を変える。面が NULL なら NOSYS。パレットは装置に残るので送り直さない |
| flip | 大きさ・形式・pitch が `front` と違えば INVAL。`HE_FLIP`、flags は `GFX2_FLIP_VBLANK` の時だけ 1 |
| flip_done | 0 を返し、`HE_PENDING` の bit 0 が 0 なら `*retired = 1` |
| vblank_wait | `HE_VBLANK` が `after` と違うまで、`min(期限, 50 ms)` 待つ。`seen` を返し、切れたら TIMEOUT。Rage 128 と同じ約束 |
| palette | 今の `load_palette` |
| gamma | 表を作業域へ 1536 byte 写して `HE_GAMMA` |
| cursor_image / move / show | 共通の補助 (NOSYS、共通の合成が描く) |
| dpms | `HE_DPMS` |

**native_ops**: `native_mode`・`check_native`・`run_native` は残す (無いと登録が INVAL)。後の 2 つは「非対応」の短い実装。
- `bind_screen`: `out->backing` が有ればそれ、無ければモードの pitch × 高さを `gfx2_sysmem_alloc`。ctx は「使う面 + 自前の面」。`native_release` は自前の分だけ返す (Rage 128 の描画面と同じ形)。
- `present` は使う面から `front` へ `HE_COPY`、`front_row` は `front` へ書く。どちらも `front` の pitch と画素の byte 数を使う。

**命令を出す関数**: 今の `submit` を `he_send` として公開する。補うのは magic だけにし、`fmt` は呼び手が書く (今の呼び手には INDEX8 を書き足す)。

専用の終了処理は無い。深度は普通の release で返り、待ちの flip は `HE_MODE` が消す。

## 4. 2D

条件から外れたら NOSYS を返し、共通の処理が受ける。装置に切り抜きが無いので、`ex->clip` で切った矩形を渡す。

| 命令 | 受ける条件 | する事 |
|---|---|---|
| FILL | 形式 1〜4、パターン無し、planemask が全部 | `HE_FILL`。rop が F0 でなければ `HE_ROP` (P = fg) |
| COPY | 同じ形式 (1〜4)、旗は CLIP と SRCKEY (`skey.v == skey.x`) だけ、パターン無し、planemask が全部、`(rop >> 4) == (rop & 15)`、同じ面なら同じ pitch | `HE_COPY`。鍵は `HE_KEY`、rop が CC でなければ `HE_ROP` |
| HOSTDATA | 旗は CLIP だけ、planemask が全部。cpu が NULL でも受ける | 行ごとに `kmemcpy`。`cpu_pitch` と切り抜きの差で始点を出す |
| READBACK | 形式 1〜4 | 行ごとに `kmemcpy` |

FILL・HOSTDATA・READBACK がそろわないと、中核は裏の面を作らない。ほかの命令は全部 NOSYS。

## 5. 3D

check と emit は同じ `walk` を通る (Rage 128 の 3D と同じ形)。emit は記録を作業域の列に書きため、`HE_SCENE2` で送る。

- **送る所**: TARGET の変更、COPY の前、束の終わり、列の空きが足りない時。DRAW の前には 280 byte (STATE 84 + TEXTURE 48 + 8 × 13 + DRAW 44)、CLEAR の前には 40 byte の空きを見る。DRAW も CLEAR も無ければ送らない。
- いつも `HE_KEEP_COLOR` で始め、毎回主記憶へ書き戻す。後の lock と 2D がそのまま読める。
- 装置は送るたびに状態を初めに戻す。送った後の最初の DRAW の前に STATE と TEXTURE を出し直す。
- **`HE_SCENE2` の結果は、OK 以外も捨てて 0 を返す**。ホストの画面のロックや解像度の変更で Direct3D が一時的に使えない間に起きる。IO を返すと装置ごと失われた扱いになり、画面が戻らない。次のこまで描き直る。ほかの命令は今の扱いのまま。
- 装置は壊れた記録を黙って飛ばして OK を返す。だから check で全部断る。

装置へ出す記録は DRAW 32・STATE 33・TEXTURE 35・CLEAR 39 の 4 つ。下の表の番号は OS32 の側。33・40・41 は控えて、DRAW の前に STATE 1 つにまとめる。

| 記録 | 訳 | NOSYS |
|---|---|---|
| 38 TARGET | 色の `dst`・`dp`・`w`・`h`・`fmt`、`arg` = 深度の番号 | 色 2 枚以上、深度だけ、色が RGB565・XRGB8888・ARGB8888 以外、色と深度の大きさ違い、色か深度の level ≠ 0 |
| 38 COPY | `HE_COPY`。番地 = 面 + 段の off + y × pitch + x × 画素の byte 数 | 拡大縮小、深度、違う形式、形式 1〜4 以外 |
| 39 CLEAR | `he_clear`。矩形は `gfx2_3d_rect`、空なら出さない。mask の番号は同じ。α の無い形式で RGB 全色を消す時 (`(mask & 0x70) == 0x70`) だけ 0x80 を足す | — |
| 32 DRAW | `he_draw2`。頂点は束の中の番地を `V2P`、`first` × 32 を足す。線は 2、三角形は 3 の倍数へ切り捨て、0 個なら省く。矩形は `gfx2_3d_rect`、空なら省く | prim 3・8〜10、index、restart、頂点の面 |
| 34 VERTEX | 4 属性・32 byte の並びだけ | 40 byte、ほかの並び |
| 33 RASTER | 下の表 | cull 3、FLAT、霧、模様、ずらし、滑らかな線、裏の色、深度の clamp、多標本、点の塗り、太さ、sprite、切り落とし |
| 35 TEXTURE | `he_texture` と段ごとの番地・pitch。wrap 0〜2・min・mag・mip は同じ番号、`generation` 0 (毎回送る。CPU の書き替えがドライバに伝わらないため)。sid 0 は levels 0 | unit 1 以上、wrap 3〜7、異方性、鍵、sRGB、比較、texel 座標、env 1〜4、`lod_*` が 0 以外 |
| 40 DEPTH_STENCIL | `HE_ZTEST`・`HE_ZWRITE`・`HE_STENCIL`、7 つの欄は同じ番号 | 裏の組、深度の範囲、Z16 での stencil |
| 41 BLEND | 欄をそのまま。`mask_off` は下位 4 bit | logic op、dither、一定の色と一定の α の混在 |
| 36 PROGRAM | lang 0 だけ (送る物は無い) | lang 1 |
| 37・42 | — | 全部 |

| OS32 の状態 | 装置の旗 |
|---|---|
| cull 0 / 2 (裏を捨てる) / 1 (表を捨てる) | なし / 表が反時計回り (FRONT_CCW) なら `HE_CULL_CW`、時計回りなら `HE_CULL_CCW` / その逆 |
| SPECULAR (0x10) | `HE_SPECULAR` (2048)。旗を直に写さない (0x10 は装置の CULL_CW) |
| SCISSOR | 旗でなく DRAW・CLEAR の矩形へ |
| 塗り 1 (線) | `HE_WIRE`。表と裏で違えば cull で残る側を見る。cull 0 で違えば NOSYS |
| 深度の TEST・WRITE | `HE_ZTEST`・`HE_ZWRITE`。深度の無い TARGET では立てない |
| BLEND / ALPHA_TEST | `HE_BLEND` (4) / `HE_ALPHA_TEST` (512) |

**caps**: `tier3d_hw`・`tier3d_now` 1、`max_tex_w`・`max_tex_h` 4096、`max_tex_stages`・`max_rt`・`max_streams`・`max_samples` 1、`max_prim`・`max_index` 65535、`max_inline_words` 16000、`y_bias_256` 0、プログラムの版 0。**`tier3d_now` を立てるのは S4b**。先に立てると g3ddemo が描けない装置を選ぶ。

**画素の中心**: OS32 は +0.5、Direct3D 9 は整数。装置の側で SCENE2 の頂点の x・y から 0.5 を引くように頼んだ (2026-12-28)。入るまで絵は右下へ 0.5 画素ずれる。OS32 では補正しない。

## 6. MPEG

- 束の全部の記録が 6 の時だけこの道。6 とほかの混在は NOSYS。束の全部を check で確かめ、emit はマクロブロック 1 つに `HE_MPEG_BLOCK` を 1 回 (1 束は最大 192 回)。
- 束は中核が写した連続の頁なので、その中で組み替える。180 byte の `he_mpeg_block` の頭を**手元で作り切ってから**、記録の +160 へ写す (`tap` の後半と `matrix` を覆う)。係数 (+340〜) は動かさない。次の記録へは元の `bytes` で進む。頭の `bytes` = 180 + 係数。
- 面は `gfx2_ext_surf` で引く (sid は束の中の番号に替わっている)。使う面だけ番地・pitch・`bytes` = (行数 − 1) × pitch + 幅 を埋め、使わない参照は 0。UV の行数は Y の半分。
- 逆量子化はライブラリが済ませている。SimpleMPEG のソースは変えない。残る CPU の仕事は、可変長符号・逆量子化・256 色への変換。

| 欄 | 受ける値 (1 つでも外れたら束ごと NOSYS) |
|---|---|
| 面 | NV12、幅・高さ ≤ 2032、参照は dst と別の面 |
| picture / dct | 0 / 0・1 |
| pred | 0・1・2・4 |
| stage | 1・2。ZERO と `cbp` 0 が一致、INTRA は `cbp` 63 |
| tap.ref | 1・2。0 は 2 本目かつ DUAL 以外の時だけ |
| tap.parity | field の数より小さい。DUAL は `k ^ i` と一致 |
| 動きの先 | Y が面の内 (装置の `mpeg.cpp` の範囲の式と同じ。UV はちょうど半分なので見ない) |

## 7. 段

| 段 | 中身 | 出来た時に見える事 |
|---|---|---|
| S1a | 最初に 3 本のファイルの関数を全部 `STUB(<段>)` で置いてリンクまで通す。予約、再起動の hook、登録、heap・layout・fence、モード | `gfxmodes` に 9 個並ぶ |
| S1b | 裏の面、2D の 4 つ、present、flip、v1 への復帰。像と起動 FD の増分を測る | 32 bit 色と 1024×768 が使える。`gfxdiag mode`・`surface`・`display`、GUI、終了の後の文字の画面 |
| S4a | TARGET・深度・CLEAR・COPY | (S4b と一緒に見る) |
| S4b | 状態・texture・DRAW、`tier3d_now`。増分を測る | `g3ddemo -t` の経路が fixed。窓と全画面、256 色と 32 bit、終了の後の画面 |
| S2 | MPEG | `gfxdiag mpeg` は NV12 の項目が HW・ほかは SW で合格、SimpleMPEG が速くなる |

つなぐ前の値 (2026-12-28、手元の NP21/W、約 245 MHz、CPU の道): `g3ddemo -t` 100 枚 171.3 秒、SimpleMPEG 60 枚 約 45 秒。

受入で 64 MB の機械の GUI + 子アプリ・全画面・復帰を見る (予約 16 MiB の後の余り)。

**検査**: 新しい物は足さない。`gfx_provider_boundary` と `gfx2_pc98_bind` が `gfx_selector.c` を組む。新しいソースの分だけ `src_owner`・`build_sources`。新しいファイルは `sys/conf/features/pc98-devices.mk` に足す。

**未確認**: 実行時の動きの全部。特に、Direct3D が使えなくなった後に絵が戻るか、64 MB での余り、像の増分、800×600 と 1024×768 の比率。
