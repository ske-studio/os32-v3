# drivers/sound/fm/README — 設計
> 状態: **現行 (2026-10-31)** — 出所: DEP_DIR_D1_DESIGN (D1 で移した)
ソース: `drivers/sound/fm/README`

### fm_module

| ファイル | 登録 |
|---|---|
| `sys/dev/sound/fm/fm_module.c` | `fm_module_load()` の先頭で `tick_register(PC98_TICK_SND, snd_tick)`。失敗なら既存の負値経路で load を中止 |

- tick_register が失敗したときの load の戻り値は各部品の既存の初期化失敗の値 (FM/PCM/LAN の MODULE_INIT_FAILED 相当、今の load の失敗の経路と同じ)。

- [fm](fm.md)

### PC-98 の仮想 OPNA

MUCOM は FM 装置を列挙し、仮想 OPNA のレジスタに書き込んで `snd2_chip_run` で時計を進める。合成と PCM の提出は `sys/dev/sound/soft_opna/` が担当する。正常終了では 256 フレームの最終バッファの未使用部分をゼロで埋め、未提出の部分を送り切る。PowerMac の配布物には MUCOM のコンパイラを収録する。
