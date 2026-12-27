# ext2 formatter の媒体解決

ユーザーの問い (原文):「なぜformatコマンドを通らない？UX/UIが統一されないと」。選択肢「断って理由を出す / シェルからも format できる / 両機種とも HD はインストーラー」から「**シェルからも format できる**」を選んだ。

## 1. 媒体の選択

`ext2_fmt.c` の `format_medium` は登録された LOOP、USB の順に `claims` を調べる。未登録や不正な USB 番号を HDD に渡さない。残りは HD の提供者を使う。未登録・不在は I/O エラー。loop と USB は mount 数、HD は `vfs_part_busy` で対象範囲の重なりを調べ、使用中なら `device busy (-17)` として断る。

## 2. 二つの入口

- `ext2_format` は `find_part` で区画を探す。要求長を区画長と 16,384 グループの上限に収める。番号付き HDD は区画全長を使う。USB は整形中の装置を保持し、書込み後に flush する。媒体の失効は STALE を返す。
- `ext2_format_at` は表を読まず開始と長さを受ける。USB は INVAL。HDD は物理 unit を指定し、開始 18 以上、長さ非ゼロ、盤内かつ ATA で全域を指せることを確認する。上限超過は断る。[整形の詳細](../../design/fs/ext2/ext2_fmt.md) を参照。

## 3. HDD の解決

両機種の hdN は物理ディスク。`platform_part_resolve` は PC-98 の区画表または PowerMac の APM を読み、開始と長さを返す。番号付きは指定項目を使う。PowerMac の番号なし mount は最初の Apple_UNIX_SVR2 を使い、番号なし format はさらに #2 が Apple_HFS で最初の Apple_UNIX_SVR2 が #3 であることを求める。区画の重複や盤外へのはみ出しは拒否する。

### 4. §8 シェル受入と境界

`ext2_format_shell` は使い捨て HDD で format、mount、ファイルの書込み・再 mount、使用中の拒否を確かめる。loop は losetup、format lo0、mount、読書き、解除までを通す。
`ext2_medium_select_host` は提供者の選択と境界、`ppc_ata_guest` は明示範囲の整形と再 mount を確認する。
