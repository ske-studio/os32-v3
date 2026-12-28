# sys/kapi/kapi_sys.c — 設計
> 状態: **現行 (2026-10-31)** — 出所: DEP_DIR_A_DESIGN・DEP_DIR_D2_DESIGN・VER_INFO_DESIGN (D1 で移した)
ソース: `sys/kapi/kapi_sys.c`、`sys/kapi/kapi_sysinfo.c`

- kapi_sys.cのユーザー範囲検査→local snap→一度コピーとidx変換を維持。pci_getの40Bも固定。列挙/config/bind状態はPCI driver、BAR/台帳はD3 pci_resourcesのまま。

- `kapi_serial_diag`のNULL判定と0戻りを保ち `port_diag_get(&out->oe,...)` に変更。SerialDiagの並び・出力検査は既存どおり。

- `kapi_mem_stat` は割込禁止前に `platform_mem_stat` で PC-98 のスタック・監査値と低位地図の旗を設定する。アプリ照会では旗を置き換える。両機種とも割込禁止中に自己試験と kdebug の値を読む。

- ビルド日時は共通 TU の `sys/kapi/kapi_sysinfo.c` の `__DATE__` / `__TIME__` を使う。

NULL／不一致は OS32_ERR_INVAL、書込みなし。成功 0、全体ゼロ初期化、NUL 終端。
- 既存生成ラッパの out 検査に従うだけで新しい権限モデルは導入しない。別サイズの将来 ABI は別エントリにする。

- `sys_get_build_info` と ver は `kapi_sys_build_time_copy` で日時を取得する。日時取得時の診断出力はない。

- kapi_sys_ver_info の配置と処理順:

```c
/* sys/kapi/kapi_sys.c; size/null check precedes this fragment */
VerSnapshot s;
ver_collect(&s);              /* does not collect Build */
kapi_sys_build_time_copy(s.build, sizeof(s.build));
ver_format(&s, (OS32_VerInfo *)out);
return 0;
```
