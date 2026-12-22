# tools/host_services.py — サービスの名前と一覧 (LIST)、os32. の予約

> 状態: **現行 (2026-11-18)** — 出所: NET_HOSTSVC_DESIGN・TASK_NET_HOSTSVC (要約して移した)
ソース: `tools/host_services.py` (`Registry`)・`tools/host_agent.py` (`_serve`)・`sys/include/remote_control.h`・SDK は `userland/lib/host/host_call.c`

## 要求の行と名前

- 要求の行は `<service> <verb> [args]`。名前は小文字の英数字と点。
- **`os32.` で始まる名前だけが OS 標準 (ske-studio が定めた) の予約。** 他の名前は自由で、作者の接頭辞は強制しない。拒否の仕組みは作らない: プラグインが `os32.` を名乗っても警告 1 行、同じ名前の重複は後勝ちで警告し、LIST は有効な 1 件を返す。
- `os32.clip`・`os32.print` は旧い `CLIP`・`PRINT` に、`os32.http GET <url>` は旧い `GET <url>` に、`os32.time GET` は旧い `TIME` に読み替える (`host_agent.py` の `_serve`)。旧い行 (`GET`・`TIME`・`CLIP`・`PRINT`) もそのまま受ける。時刻の本文は `YYYY-MM-DD HH:MM:SS` の 19 バイト。カーネルの定期合わせは旧い `TIME` の行を使う。
- `os32.midi` は agent の MIDI 所有と期限を照合して応答する。
- `os32.conv.image` は agent が画像変換の子を起動する。
- それ以外の点を含む名前と `LIST` は `Registry.dispatch` へ: 未知の名前は 404、処理を持たない名前は 501。

## LIST

```text
generation <u32>
<name> <version> <id:u16> <origin:builtin|plugin|sfs|stub>
...
```

- 本文は UTF-8 の行の列。番号はホストの世代の中で登録順に 1 から割り当てる。上限は `REMOTE_SVC_REGISTRY_MAX` (65531)、65532〜65534 は操作口の予約番号 (`REMOTE_SVC_*`)、65535 は「全部」。番号の固定表を持たない。
- SDK は世代ごとに LIST を cache し、`STALE` か新しい ALIVE の世代で捨てて引き直す ([userland/lib/host/host_call](../userland/lib/host/host_call.md))。
- origin は提供元の分類で、名前の接頭辞から推定しない。

## 今の一覧

| origin | 名前 | 中身 |
|---|---|---|
| builtin | `os32.alive`・`os32.clip`・`os32.print`・`os32.http`・`os32.midi`・`os32.time`・`os32.conv.image` | ALIVE の知らせ・クリップボード・印刷・HTTP 取得・MIDI・時刻取得・画像変換 (`docs/design/tools/host_agent.md`) |
| sfs | `os32.file`・`os32.iso9660` | `host_agent.py` のファイルと仮想 CD。掲載は接続の成功を保証しない。要求の本体は VFS/SFS の経路で、サービス名への呼出しは 501。SFS CALL と生の SFS は別の入口を使う |
| stub | `os32.udf`・`os32.mail`・`os32.feed`・`os32.chat` | 名前だけの予約。ホストは 501 |

- 予約だけで一覧に載せない名前: `os32.deploy` (開発の運用、提供した機能だけ後で載せる)。
- 今後の予定は `os32.audio` → `os32.screen` (未設計)。
- 作らない名前: `os32.conv.text`・`os32.ime`・`os32.build`・`os32.exec`・`os32.ai`。

## 画像変換

LIST の登録は `os32.conv.image 1 13 builtin`。要求は `os32.conv.image CONVERT osri <元>` または `os32.conv.image CONVERT idx8 <幅> <高さ> <色数> <元>` の 1 行で本文なし。元は行末まで (空白可) の `/file/<相対パス>` または HTTP(S) URL。

osri の 200 の本文は OSRI v2 そのもの。ヘッダ 64 B (CRC32 付き)、RGB444 の 16 色 32 B、4 面 128,000 B、イベントなしの計 128,096 B。640×400 に収まるまで縦横比を保って縮小し、中央に置く。拡大・画素の縦横比補正・EXIF 回転はしない。透明部と余白は黒。検査 `host_conv_image` は独立した復号器で長さ・CRC と色票の各画素を確かめる。

idx8 の幅・高さは十進 1〜2048、色数は 16 または 256。画面に合わせて同じ規則で縮小し、200 の本文は番号順の RGB 各 1 B × 色数、続いて上から幅 × 高さ B の画素番号。ヘッダと行末の詰め物は無い。16 色では RGB444 を各成分 8 bit に展開して番号 1〜6 と 8〜15 を使い、256 色では RGB888 で 16〜255 を使う。予約番号は画素に使わず、受け手はその色を変更しない。

形式違いは 400、ルート未指定・範囲外は 403、ファイルが開けない場合と HTTP の最終応答が 200 以外の場合は 404、画像として読めない場合は 422。いずれも本文なし。オフラインの URL は 502。子の異常と期限は GET と同じ。

## 確かめ

- `test_hostsvc_services.py (旧版 0a23c60eb444)` (番号の割り当て・後勝ち・警告・sfs の静的な行・stub の 501・作らない名前が無い)・`test_hostsvc_sdk.py` (SDK の名前の解決と引き直し)。

## MIDI 所有・期限

PC-98 の公開 API と試験条件は [Host MIDI の同期 API](../userland/lib/snd/midi.md) に記す。

`os32.midi` 版1 は LIST に常設する。設定の midi は真偽値、既定 false。
[通信仕様と受入条件](../../decisions/sound/MIDI_HOST_DESIGN.md) §3〜6、§8 に従う。
PROBE は準備済みで正窓かつ直近の ALIVE 確認から10秒未満なら rid を4バイト LE で返す。
200 送出から本文配送完了までに失効すれば切断し、未送出と配送後の再提示では503にする。
OPEN はセッション、epoch、rid、token、音源世代を一組だけ保持する。
SEND は全体を検証し、成功時だけ running status を更新する。RESET と CLOSE は
全16チャンネルの CC123、121、120 と reset を確認する。回収後の所有依存の成功は
再提示時に410へ変え、再実行しない。
監視側も ALIVE の確認時刻から10秒で回収を開始する。固着時は11秒以内に
agent 群と音源群を回収する。通常の断では2秒以内に消音または回収する。
