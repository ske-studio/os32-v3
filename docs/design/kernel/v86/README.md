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

### 仮想バスマウスのポートと部品 ABI

セッション開始時は移動量・保持値・ボタン・周期指定が 0、ポート C が 10h。
移動を受けるたび、X と Y を独立に −128〜127 で飽和させる。C の D7 (HC)
が立ち上がると両軸を保持し、積算を 0 から続ける。HC が立つ間は保持値を、
下がると積算値を読む。読み出しで値は消えない。

| BYTE ポート | 読み出し | 書き込み |
|---|---|---|
| 7FD9h | D7/D6/D5 は左/中/右の押下で 0、D4 は 1、下位は選択ニブル | 無視 |
| 7FDBh | FFh | 無視 |
| 7FDDh | C 上位と下位 Fh | 上位を更新。D6 は Y、D5 は上位ニブル、D4 は割込み禁止 |
| 7FDFh | FFh | 93h は C をクリア。BSR は C 上位の指定ビットだけ更新。他は無視 |
| BFDBh | FFh | 0〜3 は順に 120/60/30/15 Hz を指定。他は無視 |

WORD は従来の I/O 経路を通す。部品の外側は版 3、initialize の 1 口。
initialize が返す表は従来の 23 口に move、buttons、tick の順で追加し、
核が 26 口すべての部品 text 範囲を確認してから公開する。
