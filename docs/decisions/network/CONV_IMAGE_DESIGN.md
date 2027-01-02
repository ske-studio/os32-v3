# CONV_IMAGE_DESIGN — os32.conv.image の画像変換と保存

> 状態: **現行 (2026-12-24)** — 実装済み (59f73b7a5・3ab70fe67)。基点 1a950e2。conv-image2 の確定設計と採否、PM 決定を反映。段の状態は票 TASK_NET_HOSTSVC が持つ。

## 1. 1 巡目の範囲

PC-98 と PowerMac で同じ 2 手を使う。ホストの画像を `imgconv <元> <保存先>` で静止画に変換して保存し、既存の `osriview <保存先>` で表示する。
元はホストの `--file-root` 配下の `/file/<相対パス>` または `http://`・`https://` の URL。縦長の画素は補正しない。PC-98 標準は 16 色をそのまま使い、PowerMac は現在の色表の最近傍に写す。

## 2. ゲストの契約

`userland/cmds/imgconv.c` の `main` と `save_image` が 200 の最初の塊で保存先を作成または切り詰め、短い書き込みなら残りを続けて書く。終了時に開いたファイルを閉じる。途中切れは削除せず、表示時に読み手が長さを検査する。

| 結果 | 出力 | 終了 |
|---|---|---|
| 成功 | `imgconv: saved <file> (<n> bytes)` | 0 |
| 403・404 | `imgconv: source not found` | 1 |
| 422 | `imgconv: not an image` | 1 |
| その他の非 200 | `imgconv: host error <status>` | 1 |
| ELINK・ENODEV・ETIMEOUT | `imgconv: host link down`・`imgconv: no host link (no NIC)`・`imgconv: host timeout` | 2 |
| その他の負値 | `imgconv: host error` | 2 |
| 引数の数・行長超過 | `usage: imgconv src file`・`imgconv: source too long` | 3 |
| sink の作成・書き込み失敗 | `imgconv: cannot create <file>`・`imgconv: write error` | 4 |

`userland/lib/host/libos32host.h` に宣言し、GUI が使う既存オブジェクトの大きさを変えないよう `userland/lib/host/host_conv.c` に分ける。

```c
int os32_host_conv_image(const char *spec, const char *src,
                         host_sink_fn sink, void *ud, u32 *nbytes, u32 *svc_status);
```

spec は `osri`。要求は下の 1 行で本文なし。元は空白を含む行の残り全部。1,400 B を超えると HOST_EINVAL。

```text
os32.conv.image CONVERT osri <元>
```

`userland/lib/host/host_call.c` の `host_exchange` に全体期限 30 秒で渡す。200 の本文だけを sink へ流し、成功時だけ nbytes を設定して 0 を返す。非 200 は svc_status に記録し HOST_ESERVICE。負値の変換と出力引数の更新順は `userland/lib/host/libos32host.c` の `service_error` と `stream_request` に合わせる。sink の中断は HOST_EABORT。

PC-98 は libos32host.a をリンクし NORMAL の /bin に置く。起動 FD の MINIMAL には加えない。PowerMac は PPC_CLIENT_OBJ をリンクして root に置く。

## 3. ホストの契約

`tools/host_services.py` の登録で os32.time の次に `os32.conv.image 1 13 builtin` を LIST に載せる。
`tools/host_agent.py` の `_serve` から `_service_conv_image` に渡す。形式違いは 400。ファイル解決は `_service_get_file` と共通で、範囲外・未設定は 403、見つからない場合や URL の非 200 は 404。オフラインの URL は子を起こす前に 502。子は標準出力に status と改行、続いて本文を返す。異常と期限 25 秒は既存の `_finish_get` と tick に従い 502・503。画像として開けなければ 422。

`tools/host_conv_image.py` の `convert_osri` は `tools/img2osri.py` の `resize_image`・`rgb444`・`quantized_colors`・`expand` を共用する。EXIF の向きは見ず、黒に合成し、縦横比を保って縮小だけ行い、640×400 の中央に置く。余白は黒。MEDIANCUT で 16 色を選んで RGB444 に丸め、Floyd–Steinberg で割り当てる。Pillow と numpy はホストでのみ import し、libimagequant は使わない。

200 の本文は OSRI v2 の 128,096 B そのもの。ヘッダ 64 B (event 0、CRC 付き)、色表 32 B、4 面 128,000 B の順。ゲストは保存時に変換せず、表示時に `sys/kern/gfx/osri/gfx_osri.c` の `osri_load_checked` で検証する。

## 4. 確かめ方

- `host_conv_image` は LIST、status、オフライン、長さ、復号と CRC、16 色の縦縞、100×50 の等倍と 1280×400 の縮小・余白を検査する。既存の GET・時刻・MIDI は `host_agent_midi` で確認する。
- `imgconv_result` は空白を含む要求行、分割した本文のバイト一致、404・422・HOSTDOWN・作成失敗で保存先が無いこと、書き込み失敗、文言と終了コードを検査する。CONVERT の欠落、非 200 の保存、422 の文言違いを変異で検出する。

両機種ともリンクを有効にし、ホストに `--file-root` を指定する。両機種とも HDD から起動して確かめる。CD 起動の PowerMac は `/tmp` が ramfs (1 ファイル 32 KiB、`sys/fs/ramfs/ramfs.h` の RAMFS_FILE_MAX) で 128,096 B を置けず、`imgconv: write error` (終了値 4) で断る。pc98emu と PowerMac の QEMU、続いて Ra266 と PowerMac 実機で確認する。

1. `imgconv /file/bars.png /tmp/b.osri` が `imgconv: saved /tmp/b.osri (128096 bytes)`。縦縞は 640×400、`lib/gfx2_pixel.h` の `gfx2_px_default_color` の 0〜15 を使う。
2. `osriview /tmp/b.osri` で 16 本の順と色を確認する。PowerMac は順と区別を確認する。Esc で `osriview: cancelled` の後に次のコマンドが打てる。
3. `imgconv /file/pc98splash.png /tmp/p.osri` (素材はリポジトリの `assets/pc98splash.png` を file-root に写す。bars.png と note.txt は受入の時に作って置く) → `osriview /tmp/p.osri` で画面を記録する。写真の色の良し悪しは問わない。
4. `imgconv /file/none.png /tmp/x.osri` が source not found、`imgconv /file/note.txt /tmp/x.osri` が not an image。どちらも新規ファイルが無い。
5. pc98emu で到達可能な画像 URL を元に `/tmp/u.osri` へ保存し、200 の経路を確認する。

## 5. 全画面表示

2 巡目の段 3 で描画ライブラリに `gfx2_draw_screen_info(GX *g, int *w, int *h, unsigned long *colors)` を追加する。画面を借りた場合も所有者の描画面の幅・高さとセッションの色数を返す。寿命の条件は `gfx2_draw_screen` と同じ。出力先はすべて必須。

Full の `imgview <元>` (`apps/imgview/imgview.c`) は両機種で現在の画面を開き、[画像変換](../../design/tools/host_services.md#画像変換) の idx8 を要求する。色表が揃ったら借りた番号だけを書き、1 行ずつ転送し、16 行ごとと末尾で表示する。転送を含む要求の期限は 30 秒。表示後に Esc で画面を閉じて `imgview: cancelled` (0)。引数違いは `usage: imgview src` (3)、画面の取得・描画の失敗は `imgview: display error` (1)。通信と変換の失敗は imgconv と同じ文言と終了値で、先頭は imgview に変わる。

Full を導入した PC-98 標準・PEGC と PowerMac で `imgview /file/pc98splash.png` の構図と Esc 後のシェル復帰を確認する。PowerMac の of_fb は DAC が登録された場合に実パレットを更新し、未登録なら既存の色への最近傍を使う。
