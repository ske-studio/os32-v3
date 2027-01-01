# drivers/ata/README — 設計
> 状態: **現行 (2026-10-31)** — 出所: MEMMAP_V3 (D1 で移した)
ソース: `sys/dev/ata/`

### atapi_module

ISO9660 は常駐で、CD ドライブだけが部品。常駐側は `sys/dev/ata/atapi_module.c` の `atapi_module_load`、部品側は `sys/dev/ata/atapi_body.c` の `atapi_module_init`。`atapi.mod` は FD/HDD の root の後 (POST_ROOT) に読み、cdinst・USER_READY より前に `cd0` を登録する。ドライブが無ければ部品のページを返す。MINIMALでもCD読取を残す。登録後に `/cd0` 自動mountとloop/hd上ISOのiso9660試行も実行する。

- [ide.md](ide.md)
- [ide_pio.md](ide_pio.md)
- [ide_mode](ide_mode.md)
- [ide_dma](ide_dma.md)
- [ide_request.md](ide_request.md)
- [atapi](atapi.md)
- [atapi_pio](atapi_pio.md)
- [ide_addr](ide_addr.md)
