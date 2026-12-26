# sys/kern/module/kdebug_imports.def — 設計
> 状態: **現行 (2026-10-31)** — 出所: SLIM_KERNEL_DESIGN・SLIM_KERNEL_IMPORTS・HWDEV_CORE_API (D1 で移した)
ソース: `sys/kern/module/kdebug_imports.def`

- 正典は `sys/kern/module/kdebug_imports.def`。生成JSONは編集しない（`tools/gen_kdebug_imports.py`）。

- FUNCは公開関数をカーネルで実行。元TUの私的関数やインライン化された公開関数の本体をkdebugへコピーしない。
- GETTER/SETTERは値、PTRは番地。データの記号欄は元symbol、名前欄は生成する呼出し名。
- 生成SETTER/GETTER/PTRは既存公開データの接続であり、新しい状態操作API「3口」とは別勘定（容量には算入）。

私有 import は S7 で時計の旧試験用 4 枠、path の写し 2 枠、pcm_open の 1 枠を除き、
0〜328 に詰めた。番号は .def に従い、kernel と kdebug を対で再生成・再ビルドする。
公開 KAPI の版と並びは変えない。pcm_open の実体は音の診断と試験が使う。

con_sink の push 群・stat・read・owner_exit (256〜262) と drop_count SETTER (292) は
retained。enable/disable は実 TVRAM/cursor の描画試験が使う。
9 (resume mark) と80 (launch) の自己試験は状態を変更せず0を返す。
34 (DB)・60 (IRQ reset)・169/170 (IRQ quiet) はホスト試験が使うため実処理を保持する。

| 記号 | 種類 | 呼出し名 |
|---|---|---|
| `appslot_cur` | FUNC | `appslot_cur` |
| `appslot_gfx_owner` | FUNC | `appslot_gfx_owner` |
| `con_sink_reader_get` | FUNC | `con_sink_reader_get` |
| `kbd_inject` | FUNC | `kbd_inject` |
| `kbd_inject_pending` | FUNC | `kbd_inject_pending` |
| `kbd_inject_take` | FUNC | `kbd_inject_take` |
| `kbd_inject_peek` | FUNC | `kbd_inject_peek` |
| `kbd_inject_discard` | FUNC | `kbd_inject_discard` |
| `kdi_selftest_inj_push` | FUNC | `kdi_selftest_inj_push` |
| `kbd_inject_drop_count` | GETTER | `kdi_get_kbd_inject_drop_count` |
| `kbd_inject_drop_count` | SETTER | `kdi_set_kbd_inject_drop_count` |

| 記号 | 種類 | 呼出し名 |
|---|---|---|
| `paging_kernel_pd_phys` | FUNC | `paging_kernel_pd_phys` |
| `paging_current_cr3` | FUNC | `paging_current_cr3` |
| `ledger_owner_new` | FUNC | `ledger_owner_new` |
| `ledger_owner_retire` | FUNC | `ledger_owner_retire` |
| `pgalloc_alloc_phys` | FUNC | `pgalloc_alloc_phys` |
| `pgalloc_free_n_owner` | FUNC | `pgalloc_free_n_owner` |
| `ledger_surface_create` | FUNC | `ledger_surface_create` |
| `ledger_surface_release` | FUNC | `ledger_surface_release` |
| `paging_addrspace_create_lease` | FUNC | `paging_addrspace_create_lease` |
| `paging_addrspace_destroy` | FUNC | `paging_addrspace_destroy` |
| `lease_acquire` | FUNC | `lease_acquire` |
| `lease_check` | FUNC | `lease_check` |
| `lease_release` | FUNC | `lease_release` |
| `lease_revoke_all` | FUNC | `lease_revoke_all` |
| `paging_as_audit` | FUNC | `paging_as_audit` |
| `paging_lease_pte` | FUNC | `paging_lease_pte` |
| `paging_load_cr3` | FUNC | `paging_load_cr3` |
| `shlib_read_page` | FUNC | `shlib_read_page` |
| `kdi_selftest_lease_result` | FUNC | `kdi_selftest_lease_result` |
| `ledger_surfaces` | PTR | `kdi_ptr_ledger_surfaces` |

| 記号 | 種類 | 呼出し名 |
|---|---|---|
| `kdi_selftest_exec_view` | FUNC | `kdi_selftest_exec_view` |
| `paging_pte_flags` | FUNC | `paging_pte_flags` |
| `vfs_cwd_user` | FUNC | `vfs_cwd_user` |
| `vfs_cwd` | FUNC | `vfs_cwd` |
| `vfs_devname_user` | FUNC | `vfs_devname_user` |
| `vfs_devname` | FUNC | `vfs_devname` |
| `kstrcmp` | FUNC | `kstrcmp` |
| `path_get_drive` | FUNC | `path_get_drive` |
| `path_get_cwd` | FUNC | `path_get_cwd` |
| `ring3_wm_enter` | FUNC | `ring3_wm_enter` |
| `ring3_wm_leave` | FUNC | `ring3_wm_leave` |
| `ring3_in_syscall` | GETTER | `kdi_get_ring3_in_syscall` |
| `ring3_in_syscall` | SETTER | `kdi_set_ring3_in_syscall` |

| 記号 | 種類 | 呼出し名 |
|---|---|---|
| `kapi_reserved_nosys` | FUNC | `kapi_reserved_nosys` |
| `kmemset` | FUNC | `kmemset` |
| `os32x_layout_check` | FUNC | `os32x_layout_check` |
| `ring3_ls_start` | PTR | `kdi_ptr_ring3_ls_start` |
| `ring3_ls_end` | PTR | `kdi_ptr_ring3_ls_end` |
| `__kernel_resident_end` | PTR | `kdi_ptr___kernel_resident_end` |

## 11. M3c の旧 import 保持と像の境界

| kdebug slot | symbol | 扱い |
|---:|---|---|
| 251 | pci_cfg_read32 | retained |
| 252 | pci_cfg_read16 | retained |
| 253 | pci_cfg_write32 | retained |
| 254 | pci_cfg_write16 | retained |
| 297 | gf_production_selected | retained (P4、HWDEV の診断入口だけが呼ぶ) |

GF だけが使っていた上の口は .def の retained で保持する。
