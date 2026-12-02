# kernel/v86/ — 設計
> 状態: **現行 (2026-10-31)** — 出所: DEP_DIR_C_DESIGN・DEP_DIR_D1_DESIGN・DEP_DIR_D_DESIGN・MEMMAP_V3 (D1 で移した)
ソース: `platform/pc98/legacy/`（V86 のモニタと、機種の BIOS・PIC・KBD・I/O。旧 `kernel/v86/` は転送ヘッダのみ）

### v86_bios

|状態・値|所有者|文脈|
|---|---|---|
|BDAの保存領域|既存v86側|platformはv86_bios_real_lowmemを呼ぶだけ|

- 起動 FD は kernel の fdc_init→媒体設定→mount を維持。V86 FD は INT 1Bh→loop→VFS を維持し、背後のファイルが物理 FD 上ならこの FDC 経路で読む。V86 中の IRQ11 でもホスト通知だけ行う。

### v86_mem

V86失敗はline→残列空白の順で同口を使う。

低位 640KB は V86 用などに解放してよい

**V86 セッション中だけ** `v86_mem.c` の既存機構どおり master の低位 (ページ 0 は実物、アリーナ 0x1000〜0x9FFFF、VRAM 0xA0000〜0xBFFFF、ROM) に USER を立て、**終了時に supervisor へ復元する** (`v86_mem.c`、`v86.c:93`)。

| 何 | なぜ連続 | 対処 |
|---|---|---|
| V86 のゲスト空間 | 実アドレス | 低位の固定アリーナ 0x1000〜0x9FFFF (D13、T7a) |

## 索引

- [sys/platform/pc98/legacy/v86.c](v86.md)

### バスマウスのポートと部品 ABI

TSS の I/O 許可表で 7FD9h・7FDBh・7FDDh・7FDFh・BFDBh の各バイトを開く。ゲストの IN/OUT は実装置へ届き、8255 のラッチ・ボタン・周期は装置が扱う。この範囲へのワード以上の IN/OUT はトラップし、下位バイトだけ実ポートに通す。IN の上位は FFh、OUT の上位は書かない (fable の調査 2026-12-02: ワード OUT によるラッチ・クリア)。V86 部品は版 4。initialize が返す 23 口を核が検証する。

ワード・DWORD の文字列命令 INS/OUTS は未対応で、ゲストは UNKNOWN_OP で終了する。既存の文字列転送は FM のバイト専用で、ゲームで確認したラッチ操作は通常の OUT である。

### バスマウスの所有と IRQ13

初回実行からセッション回収まで、協調切替中もゲストが装置を所有する。OS32 はシームレス採取を休み、実 IRQ13 の入口で仮想 PIC に IRQ13 を要求する。ゲストが書いた 8255 と周期設定はスライスをまたいで保持する。

正常終了・CTRL+STOP・時間切れ・fault は v86_session_end で装置を返す。バス起動ではモード 93h、周期 00h、装置・PIC の IRQ13 許可に戻す。シームレス起動では同じモード・周期で装置の IRQ を禁止し、PIC をマスクする。次の前景採取で絶対座標の基準を取り直す。

NP2 の文字列コマンドは応答の受信まで IF を閉じる。ver/cpu は 63 バイト、clock/check_hostdrv は 31 バイトを最大の文字数とする。正のバッファ長では終端分を残し、打ち切り時も NUL を置いて格納した文字数を返す。
