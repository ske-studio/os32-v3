# 期待の出所: docs/decisions/ppc/PPC_SHELL_ALIGN_X86_DESIGN.md「製品の収集計画」。
"""Exercise real runner, independent failures, and incomplete or invalid bundles."""
from contextlib import redirect_stdout
import io
import json
from pathlib import Path
import subprocess
import re
import sys
import tempfile
import threading
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from unittest.mock import patch

from tests.infra import ci
from tests.infra.ci import clear_selected_evidence, check_prerequisites, collect, job_errors, run_bundle, selection
from tests.support.media import Failure, main
from tests.support.registry import GENERATED, joined, validate


def check(value, why):
    if not value:
        raise Failure(why)


def verify_deleted_paths(rows):
    from tests.support.impact import comparison

    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)

        def git(*args):
            return subprocess.check_output(["git", *args], cwd=root, text=True).strip()

        def write(path, contents):
            target = root / path
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text(contents)

        def commit():
            git("add", "-A")
            git("-c", "user.name=Plan Test", "-c", "user.email=plan@example.invalid",
                "-c", "commit.gpgsign=false", "commit", "-qm", "fixture")
            return git("rev-parse", "HEAD")

        git("init", "-q")
        write("build/sources/ownership.mk",
              "OWN_DIRECTORY += docs|文書|-\nOWN_PLACEMENT += docs|文書\n"
              "OWN_DIRECTORY += .claude/skills|文書|-\nOWN_PLACEMENT += .claude/skills|文書\n")
        write("build/sdk.mk", "")
        for path in ("build/core.yaml", "userland/deploy.yaml"):
            write(path, "filesystem: {files: [{host: docs/product.md}]}\n")
        write("build/packages.yaml", "roots: {fdroot: {add: []}}")
        for path in ("docs/readme.md", "docs/product.md", "unknown/file",
                     ".claude/skills/guide.md", ".claude/skills/tool.py"):
            write(path, "initial\n")
        write(GENERATED, Path(GENERATED).read_text())
        write("tests/registry.toml", Path("tests/registry.toml").read_text())
        base = commit()
        docs_checks = [[row["id"], "local"] for row in rows if row["id"].startswith("docs_")]

        def plan():
            return comparison(root, rows, base, commit(), False)

        for rename in (False, True):
            git("checkout", "-q", "--detach", base)
            paths = {"docs/readme.md": "docs"}
            if rename:
                (root / "docs/readme.md").rename(root / "docs/renamed.md")
                paths["docs/renamed.md"] = "docs"
            else:
                (root / "docs/readme.md").unlink()
            result = plan()
            check(result["paths"] == paths and not result["full"]
                  and result["pc98"] == "none" and not result["powerpc"]
                  and result["entries"] == docs_checks, f"docs deletion or rename selected full: {rename}")

        git("checkout", "-q", "--detach", base)
        write(".claude/skills/guide.md", "edited guide")
        write(".claude/skills/tool.py", "edited script")
        result = plan()
        check(result["paths"][".claude/skills/tool.py"] == "full" and result["pc98"] == "distribution" and len(result["powerpc"]) == 6,
              "mixed Claude docs and script selected reduced plan")

        for path in (".claude/skills/tool.py", "unknown/file"):
            git("checkout", "-q", "--detach", base)
            (root / path).unlink()
            check(plan()["paths"][path] == "full", f"non-doc deletion selected reduced plan: {path}")

        git("checkout", "-q", "--detach", base)
        (root / "docs/product.md").unlink()
        for path in ("build/core.yaml", "userland/deploy.yaml"):
            write(path, "filesystem: {files: []}\n")
        result = plan()
        check(result["paths"]["docs/product.md"] == "product", "deleted media input lost its base manifest")


# Required REDs for the ordinary configurations in the fixed comparison cases.
FIXED_MUTATIONS = {
    ("sfs_lan_config", "local"): ["ignore_netcd", "ignore_unset"],
    ("kapi_range", "pc98"): (
        "dev_info_unbounded drop_stat64_path kapi_range_copy_tail kapi_range_skip_shared_tail "
        "kapi_range_ignore_rw kapi_range_foreign_payload kapi_range_table_payload"
    ).split(),
    ("fatx_host", "pc98"): ["fatx_hd_base", "fatx_bpb_fix", "fatx_write_protected", "fatx_media_gen"],
    ("usb_bulk_host", "pc98"): ["free_ext_buf", "keep_halt_toggle"],
    ("input_kbd_diag", "pc98"): (
        "native_stop_direct usb_stop_direct double_route_stop product_keyboard_ring "
        "kbd_log_before_delivery np2_nosys usb_nosys low_map_in_app"
    ).split(),
    ("usbstor_blk_host", "pc98"): (
        "dd_zero_sector sync_ignores_error swap_latches_stale early_unregister "
        "oversized_2048 cd_as_ud usb_cached_open oversized_read cached_stale"
    ).split(),
    ("usbstor_bbb_host", "pc98"): ["ignore_csw_tag", "skip_data_clear"],
    ("ppc_mcheck", "powermac"): ["wrong_vector", "include_end"],
    ("ppc_ram_sizes", "powermac"): ["wrong_low_map", "fixed_physical"],
    ("high_ram", "host"): ["omit_exclude", "omit_trim", "omit_hpt", "zero_probe"],
    ("hsync_boot", "pc98"): ["omit_machine_gate", "omit_boot_precheck"],
    ("ppc_sndl_product", "powermac"): (
        "hdd_cmd_missing snd_pkg_lib snd_pkg_diag snd_dep_lib snd_dep_diag"
    ).split(),
    ("ppc_install_media", "powermac"): (
        "missing_gui_library missing_sh_launcher normal_unsplit missing_sndl_test missing_gui_fonts product_format_manual_missing "
        "fd_hdprep_manual_missing environment_system_cfg physical_netcd product_install_kernel "
        "marker_install_alias foreign_install_product"
    ).split(),
    ("package_machines", "local"): ["wrong_cal_cpu", "wrong_gui_tag", "home_payload", "unmark_v86", "x86_user"],
    ("x86_media_build", "pc98"): (
        "changed_fmgen_notice x86_missing_iso"
    ).split(),
    ("build_identity", "pc98"): (
        ""
    ).split(),
    ("ring3_instructions", "pc98"): (
        "user_halt fault_extra_halt fault_moved_halt user_bswap"
    ).split(),
    ("src_owner", "local"): (
        "sqlite_module_owner_conflict owner_conflict misplaced_cpu_header"
    ).split(),
    ("build_sources", "pc98"): ["missing_ppc_diag"],
    ("include_layers", "pc98"): (
        "shell_device_header new_nasm_device_edge other_component_import_macro resident_import_macro"
    ).split(),
    ("link_layers", "pc98"): (
        "generated_input_cpu private_slot_extent private_stub_missing"
    ).split(),
    ("c_dialect", "pc98"): (
        "sqlite_language weaken_vla"
    ).split(),
    ("gfx2_wm_gx", "pc98"): (
        "silent_fullscreen wm_mouse_lost_release wm_se_off_open wm_se_off_stop "
        "wm_se_cui wm_se_fullscreen wm_screen_reenumerate wm_screen_timeout "
        "wm_skip_key wm_reread_key wm_hide_warning wm_old_dimensions "
        "modal_no_cancels editor_overwrite_no editor_cancel_quits editor_load_cap_short "
        "editor_failed_open_resets editor_saves_in_place editor_unbuffered_save editor_truncate_on_nospc "
        "editor_save_continues_after_error mouse_ok_loses_preedit boot_save_same wm_drop_pending "
        "wm_skip_empty_fill wm_clear_empty_early gshell_start_open gshell_start_close "
        "wm_px_cirrus wm_skip_bin wm_open_with_args wm_hide_plain_cursor "
        "wm_cursor_skip_free wm_run_full_box wm_move_recompose wm_move_frame_edges "
        "wm_move_ignore_copy"
    ).split(),
    ("gfx_provider_boundary", "pc98"): (
        "gfx2_probe_unready gfx_ver_premature_target gfx_ver_lost_saved_target gfx_pc98_direct_data gfx_repeat_enumeration "
        "gfx_start_during_prepare gfx_start_short_stride gfx_provider_poll_selected gfx_provider_skip_exit "
        "gfx_provider_single_display gfx_provider_total_plane gfx2_geforce_scan_pool gfx2_cirrus_scan_pool"
    ).split(),
    ("gfx_provider_boundary", "powermac"): (
        "gfx_of_direct_palette gfx_of_skip_register gfx2_of_scan_pool"
    ).split(),
    ("input_shell_policy", "pc98"): (
        "redirect_no_pop redirect_skip_probe drop_done_code yield_stale_tick sync_missing_mnt terminal_unset "
        "terminal_late stale_interrupt terminal_begin terminal_no_child terminal_sync "
        "bypass_builtin skip_end keep_outer_remote_generation"
    ).split(),
    ("input_shell_prompt", "pc98"): "path_partial terminal_force_action drop_queued_sub resident_yield_on_empty no_cancel immediate_sub".split(),
    ("input_exec_command", "pc98"): (
        "ex_ls_no_refresh glob_partial ex_drop_scan_probe ex_scan_next_block ex_scan_next_path ex_remove_existing ex_follow_dest "
        "ex_unlink_alias ex_serial_alias ex_fat_case ex_print_fat ex_print_iso ex_print_kind ex_print_size "
        "ex_open_leak ex_print_interrupted ex_unlink_link_name ex_keep_partial ex_copy_close "
        "ex_move_unlink ex_move_after_publish ex_move_bad_size ex_stop_eats_key ex_omit_output "
        "ex_omit_copy ex_omit_wait ex_skip_rescue ex_skip_stop_display ex_only_hw ex_only_normal "
        "ex_short_circuit ex_exit_shell ex_readonly_cleanup ex_large_limit ex_large_listing"
    ).split(),
    ("pc98_loop_mount", "pc98"): (
        "wrong_root_base wrong_root_drive "
        "keep_stale_loop discard_live_loop raw_cd_conversion pvd_raw_error fd_generation_role cd_cached_listing cd_window_probe "
        "missing_loop_name count_loop_as_hd allow_mounted_format allow_mounted_detach ignore_backing_pin "
        "block_forced_unmount allow_duplicate_path allow_duplicate_image loop_write_heap "
        "reserve_resident_bitmaps extra_hd_read reuse_loop_device loop_fd_reclaimed skip_iso flat_chs_size"
    ).split(),
    ("install_replace", "pc98"): (
        "cd_split_target flush_denied installer_repeat_commit_failure installer_ignore_partition view_offset_twice "
        "view_write_before_admission restore_public_write cd_skip_old_layout skip_replace_confirmation "
        "rewrite_kept_pt reject_duplicate_types powermac_root_cap"
    ).split(),
    ("docs_links", "local"): (
        "docs_links_invalid docs_links_arch_missing"
    ).split(),
    ("docs_navigation", "local"): (
        "docs_navigation_invalid"
    ).split(),
    ("docs_source_refs", "local"): (
        "docs_source_refs_invalid"
    ).split(),
    ("docs_status", "local"): (
        "unknown_status"
    ).split(),
    ("collection_contract", "local"): (
        "drop_class_fallback disable_kapi_append drop_kapi_fixture skip_kapi_prefix skip_kapi_shared skip_kapi_abi_x86 "
        "always_install never_install drop_cc_digest omit_r1_userland allow_linked_root ignore_local_selection drop_empty_bundle x86_pack_target light_first "
        "share_unmeasured repack_filtered allow_linked_row omit_evidence_upload build_docs_media "
        "ignore_deleted_ownership ignore_deleted_media_inputs omit_net_image forward_red "
        "first_missing_only drop_userland_check drop_declared_configs drop_spec_input drop_shared_program "
        "allow_reuse drop_direct_configuration restore_cpu_bundle full_public_contract "
        "overwrite_path_union drop_registry_diagnostics drop_deleted_registry_diagnostics "
        "restore_full_path ignore_forced_selection derive_media_from_rows drop_gdt_compile_input drop_nasm_link_input "
        "drop_descriptor_header skip_unwired_source drop_program_on_full_media hal_on_both_cpus "
        "assign_mixed_function use_candidate_for_deleted_source stop_on_old_declaration "
        "allow_bad_candidate_declaration drop_new_include_layer drop_new_include_dialect drop_generated_scope candidate_base_table "
        "mute_weight_over mute_bundle_budget unordered_outcomes share_mutation_tree ignore_parallel_mark truthy_parallel_mark sum_mutation_seconds"
    ).split(),
    ("landing_trial_workflow", "pc98"): (
        "skip_unified skip_iso_compare mask_iso_failure drop_ci_image"
    ).split(),
    ("landing_evidence", "local"): (
        "accept_failed_summary accept_built accept_stale_attempt accept_failed_selftest "
        "require_fd_selftest accept_fd_for_distribution ignore_fd_commit accept_empty_boots "
        "require_docs_boot accept_partial_boot skip_docs_media_fallback cross_non_docs_media "
        "docs_deleted_at_head cross_claude_script ignore_candidate_head ignore_current_base "
        "allow_missing_red call_base_verifier "
        "trial_paths trial_blob trial_mode trial_record trial_digest trial_log trial_ordinary trial_image trial_b_core trial_c_core trial_b_failure trial_plan trial_red"
    ).split(),
    ("registry_fields", "local"): (
        "extra_loop_code lint_stale_mutation lint_foreign_module allow_unsafe_config allow_oversized_weight lint_accepts_missing partial_config_sources "
        "logical_config_source "
        "parallel_without_name parallel_without_weekly parallel_without_environment parallel_on_cross extra_generated_id"
    ).split(),
    ("test_registration", "local"): (
        "unregistered_test registered_body_missing host_qemu_allowed registered_section_missing"
    ).split(),
    ("input_exec_boundary", "pc98"): (
        "ex_keep_begin ex_keep_end ex_keep_delivery ex_keep_exit ex_clear_display_at_end ex_lose_display "
        "ex_owner_only ex_stay_waiting ex_kill_in_wrap ex_skip_abort ex_lose_typeahead"
    ).split(),
    ("input_exec_boundary", "link-sh"): (
        "ppc_ignore_child"
    ).split(),
    ("utils", "pc98"): (
        "grep_drop_partial"
    ).split(),
    ("utils_external", "pc98"): (
        "gzip_instead_of_gunzip full_target_retried tar_ignore_list_error"
    ).split(),
    ("vfs_large_fd", "pc98"): ["redirect_no_ref", "redirect_no_restore", "redirect_forget", "open_unknown_mode", "late_size_guard"],
    ("vfs_large_fd", "powermac"): ["seek_low_word"],
    ("vfs_mount_route", "pc98"): (
        "route_slash_pc98 mount_hd00_prefix mount_duplicate mount_next_same_name usr_relative usr_retry"
    ).split(),
    ("vfs_mount_route", "powermac"): (
        "route_slash_powermac install_exact_root mount_grandchild usr_unmounted usr_fat"
    ).split(),
    ("fdisk_table_host", "powermac"): ["fdisk_drop_raw"],
    ("fdisk_table_host", "pc98"): ["fdisk_visible_end", "fdisk_hidden_gap", "fdisk_skip_mount", "fdisk_skip_yes"],
    ("exec_heap", "pc98"): ["heap_skip_threshold"],
    ("ext2_bigfile", "pc98"): ["super_block_one", "private_cache_stale", "bigfile_leak_root", "bigfile_keep_high"],
    ("ext2_commit", "pc98"): ["commit_stop_early"],
    ("part_name_host", "pc98"): ["part_drop_number", "part_allow_overlap"],
    ("fsck_ext2_host", "pc98"): ["fsck_ignore_acl", "fsck_ignored_unrepairable", "fsck_orphan_parent_links", "fsck_partial_propagate", "fsck_clear_neighbor", "fsck_clear_full", "fsck_group_table"],
    ("fsck_ext2_host", "powermac"): ["fsck_short_seek"],
    ("fsck_root_gate", "pc98"): ["fsck_request_left", "fsck_mounted_write"],
    ("fsck_root_gate", "powermac"): [],
    ("kapi_abi", "pc98"): ["changed_slot", "reserve_grows", "capacity_shrinks"],
    ("kapi_abi", "core"): [],
}


def verify_fixed_plans(rows, inventory):
    from copy import deepcopy
    from functools import lru_cache
    import yaml
    from tests.support.impact import PPC, impact, select_checks, weekly_configurations
    M = {("x86_media_build", "pc98")}
    check(ci.pc98_consumers(rows) == M, "unexpected PC-98 consumers")
    I = {("build_identity", "pc98")}
    L = {("include_layers", "pc98")}
    C = {("c_dialect", "pc98")}
    K = {("link_layers", "pc98")}
    B = {("build_sources", "pc98")}
    Q = {("ring3_instructions", "pc98")}
    retired = {("gfx2_r1_retired", "local")}
    licences = {("third_party_licenses", "local")}
    pcat = {("x86_pcat_common_compile", "pcat")}
    gui_client = {("gfx2_gui_client", cfg) for cfg in ("pc98", "powermac")} | {("ppc_gui_shlib_image", "powermac")}
    R = {("registry_fields", "local"), ("test_registration", "local")}
    G = R | {("collection_contract", "local"), ("landing_evidence", "local")}
    trial = {("landing_trial_workflow", "pc98")}
    D = {(name, "local") for name in ("docs_links", "docs_navigation", "docs_source_refs", "docs_status")}
    S = L | K | B | {("src_owner", "local")}
    gfx = {("gfx_provider_boundary", cfg) for cfg in ("pc98", "powermac")}
    session = {("gfx2_session_switch", "pc98"), ("gfx2_of_session", "powermac")}
    layer = {(name, cfg) for name in ("gfx2_layer_base", "gfx2_overlay", "gfx2_cursor_layer")
             for cfg in ("pc98", "powermac")}
    layer.add(("gfx2_layer_completion", "pc98"))
    video = {(name, cfg) for name in ("gfx2_video_alloc", "gfx2_video_caps")
             for cfg in ("pc98", "powermac")}
    video_sdk = {(name, cfg) for name in ("gfx2_video_sdk", "gfx2_sdk_golden")
                 for cfg in ("pc98", "powermac")}
    display = {("gfx2_of_session", "powermac"), ("gfx2_of_dac", "powermac"), ("gfx_provider_boundary", "powermac"),
               ("gfx2_reserved_3d", "powermac"), ("ppc_fb_band", "host")}
    packed = {("gfx2_packed_core", "pc98"), ("gfx2_draw_backing", "pc98"),
              ("gfx2_draw_backing", "powermac"), ("gfx2_transfer_edges", "pc98"),
              ("gfx2_transfer_edges", "powermac")}
    bind = {("gfx2_handoff_devices", "pc98"), ("pc98_legacy", "pc98"), ("gfx2_plan_actual", "pc98"), ("gfx2_pc98_bind", "pc98"), ("gfx2_pc98_pixels", "pc98"),
            ("gfx2_pc98_window", "pc98"), ("gfx2_pegc_draw", "pc98"), ("gfx2_cirrus_draw", "pc98"),
            ("ra266_bwce", "pc98"), ("gfx2_trident_draw", "pc98"), ("gfx2_trident_ge", "pc98"), ("gfx2_trident_layer", "pc98"), ("gfx2_gf_display", "pc98"), ("gfx2_gf_user_mode", "pc98"), ("gfx2_gf_route", "pc98")}
    H, P, T = "distribution", list(PPC), ["sh", "link-sh", "powermac"]
    all_keys = {(r["id"], cfg) for r in rows for configs in r["arch"].values() for cfg in configs}
    weekly = weekly_configurations(rows)
    install = {("ppc_hdd_install_7450", "powermac")}
    exhaustive = all_keys - weekly
    from tests.support.impact import comparison, direct_checks, read_inventory
    shared = ["sys/common.c", "tests/fixture.inc", "tests/support/media.py", "userland/gshell", "sys/edit.c"]
    sample = dict(subsystem="infra", arch={"host": ["local"]}, sources=shared, mutations=[])
    gui = {**sample, "id": "window", "class": "gui", "mutations": [dict(config="local", replace="sys/edit.c")]}
    core = {**sample, "id": "core", "class": "kernel"}
    tool = {**sample, "id": "tool", "class": "devtool"}
    for path, other, wanted in (
            ("userland/gshell/main.rs", core, {"core", "window"}),
            ("tests/fixture.inc", core, {"core", "window"}),
            ("tests/support/media.py", core, {"core"}),
            ("sys/edit.c", core, {"core", "window"}),
            ("sys/common.c", core, {"core"}),
            ("sys/common.c", dict(core, weekly_only=["local"]), {"core", "window"}),
            ("sys/common.c", tool, {"tool", "window"})):
        check(direct_checks([gui, other], path) == {(name, "local") for name in wanted},
              f"class fallback or input selection: {path} {other['id']}")

    structural = M | I | S | C | D | G

    def broad(path):
        return structural | (direct_checks(rows, path) - weekly)

    gdt = "sys/arch/x86/kernel/gdt.c"
    iso = "tools/ci/compare_install_iso.py"
    cases = [
        ("tests/system/sfs_lan_config.py", {("sfs_lan_config", "local")}, "none", [], False, False),
        ("tests/system/ppc_mcheck.py", {("ppc_mcheck", "powermac")}, "none", [], False, False),
        ("tests/system/ppc_ram_sizes.py", set(), "none", ["powermac"], False, False),
        ("tests/system/high_ram.py", {("high_ram", "host")}, "none", [], False, False),
        ("tests/system/hsync_boot.py", {("hsync_boot", "pc98")}, "none", [], False, False),
        ("tests/system/ppc_sndl_product.py", {("ppc_sndl_product", "powermac")}, "none", [], False, False),
        ("tests/tools/package_machines.py", {("package_machines", "local")}, "none", [], False, False),
        ("tests/infra/x86_media_build.py", M, H, [], False, False),
        ("tests/infra/ci.py docs/INDEX.md", structural | trial, H, ["core"], False, False),
        ("userland/rust/libos32gui/src/lib.rs", M | I | Q | gui_client, H, P, True, True),
        ("tests/infra/include_layers.py", L | K, "none", [], False, False),
        (gdt, M | I | L | C | K, H, [], False, False),
        ("sys/arch/x86/x86_desc.h", M | I | L | C, H, P, True, True),
        ("sys/arch/x86/kernel/unwired.c", M | I | B, H, P, True, True),
        ("sys/dev/net/ne2000/ne2000_io.asm", M | I | L | K, H, P, False, False),
        ("sys/platform/powermac/system.c", M | I, H, P, False, False),
        ("sys/platform/powermac/apm.c", M | I | install, H, P, False, False),
        ("sys/platform/powermac/display_provider.c", M | I | display, H, P, False, False),
        ("sys/hal/gfx/gfx_scroll.c", M | I | L | C | K | gfx | session | bind | packed | video | layer, H, P, False, False),
        ("userland/diag/x86/faulttest.c", {("diag_wait", "local")} | M | I | Q | C, H, [], True, False),
        ("lib/lz4.c", {("lz4_command", "local")} | M | I | Q | L | C | K, H, P, True, False),
        ("userland/shell/cmd_dir.c", M | I | Q | L | C | {("input_exec_command", "pc98")}, H, T, True, False),
        ("sys/include/ide_contract.h", {("fdisk_table_host", "powermac")} | M | I | Q | L | C | {(n, "pc98") for n in
         ("pc98_loop_mount", "input_exec_command", "install_replace", "stage2", "gfx2_layer_park",
          "fat_notdir", "fs_rename_replace", "ext2_big", "ext2_bigfile", "ext2_commit", "ext2_free_run", "part_name_host", "fdisk_table_host", "ext2_mount_features", "hwb_iotime")}, H, P, True, True),
        ("build/sources/ownership.mk", M | I | S, H, P, True, True),
        ("docs/manpages/ver.1", M | I, H, P, True, True),
        ("docs/manpages/format.1", install | M | I, H, P, True, True),
        ("docs/INDEX.md", D, "none", [], False, False),
        ("docs/design/tools/ci/ci_v2.md", D | {("test_registration", "local")}, "none", [], False, False),
        ("tools/ci/land_gate.py", G | trial, "none", [], False, False),
        (iso, set(), "none", [], False, False),
        (gdt + " " + iso, M | I | L | C | K, H, [], False, False),
        ("tools/ci/image/Dockerfile", G, H, P, True, True),
        ("docs/INDEX.md tools/ci/land_gate.py", D | G | trial, "fd", ["core"], False, False),
        ("tests/fs/vfs_large_fd.py", {("vfs_large_fd", c) for c in ("pc98", "powermac")}, "none", [], False, False),
        ("tests/fs/vfs_mount_route.py", {("vfs_mount_route", c) for c in ("pc98", "powermac")}, "none", [], False, False),
        ("tests/support/fixtures/ext2_free_run/part.c", {("part_name_host", "pc98")} | retired, H, P, True, True),
        ("tests/fs/fsck_ext2_host.py", {("fsck_ext2_host", c) for c in ("pc98", "powermac")}, "none", [], False, False),
        ("tests/fs/fdisk_table_host.py", {("fdisk_table_host", c) for c in ("pc98", "powermac")}, "none", [], False, False),
        ("tests/fs/fsck_root_gate.py", {("fsck_root_gate", c) for c in ("pc98", "powermac")}, "none", [], False, False),
        ("tests/input/input_exec_boundary.py", {("input_exec_boundary", c) for c in ("pc98", "link-sh")}, "none", [], False, False),
    ]
    for path in ("tests/registry.toml", GENERATED):
        cases.append((path, R, H, P, True, True))
    cases.append(("tests/registry.toml tests/support/product.py", broad("tests/support/product.py"), H, P, True, True))
    for path in ("sdk/kapi_rust_gen.py", "sdk/rust/os32api/src/kapi_generated.rs", "tools/gen_memmap.py",
                 "sdk/os32x_hdr.py", "sdk/include/os32/os32_kapi_generated.h", "unknown/path",
                 "tools/ci/image/key.sh", "tools/ci/image/registry.py", "tools/ci/image/inputs.txt"):
        cases.append((path, broad(path), H, P, True, True))
    image = structural | Q | install | retired | pcat | {("gfx_provider_boundary", "pc98"), ("package_machines", "local")}
    cases.append(("build/image.mk", image, H, P, True, True))
    cases.append(("tools/ppc/boot_media.py", install, H, P, True, True))
    unwired = "sys/arch/x86/kernel/unwired.c"
    cases.append((unwired + " build/sources/ownership.mk", M | I | S, H, P, True, True))
    from tools.ownership import git
    import tomllib

    check(Q <= direct_checks(rows, "userland/diag/x86/h3/fixture.inc"), "programs fixture input lost")

    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        git(root, "init", "-q")
        git(root, "config", "user.email", "plan@example.invalid")
        git(root, "config", "user.name", "Plan Test")

        def write(path, data):
            target = root / path
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text(data)

        def commit():
            git(root, "add", "-A")
            git(root, "-c", "commit.gpgsign=false", "commit", "-qm", "fixture")
            return git(root, "rev-parse", "HEAD").decode().strip()

        registry_path = "tests/registry.toml"
        registry_text = Path(registry_path).read_text()
        generated = Path(GENERATED).read_text()

        def merged(text):
            return validate(joined(text, (root / GENERATED).read_text()))

        header = "sys/arch/x86/gdt_input.h"
        gfx_path = "sys/hal/gfx/gfx_scroll.c"
        doc = "docs/manpages/ver.1"
        declaration = "userland/deploy.yaml"
        fixture_files = {p for paths, *_ in cases for p in paths.split() if p in inventory.paths}
        for table in ("OWN_FILE", "OWN_HEADER", "OWN_BUILD_ROLE", "OWN_CONTRACT"):
            fixture_files.update(inventory.tables[table])
        # The ownership validator needs indexed names. Only the manifests and
        # registration participate by content in these comparison fixtures.
        install_inputs = ("assets/ppc-fd-netcd.cfg", "tools/host_agent.py")
        fixture_files.update(install_inputs)
        for path in fixture_files:
            write(path, "")
        for path in (registry_path, GENERATED, "build/sources/ownership.mk", "build/sdk.mk", declaration,
                     "build/core.yaml", "build/packages.yaml"):
            write(path, Path(path).read_text())
        write(header, "/* unused */")
        base = commit()

        def reset(revision=base):
            git(root, "checkout", "-q", "--detach", revision)

        # ci_v2 §10: keep the acceptance rows independent of the selector.
        from tests.support.impact import candidate_direct, comparison_inputs

        spec = "sdk/kapi.json"
        shared = "sdk/include/os32/os32_kapi_shared.h"
        output = "sdk/include/os32/os32_kapi_slots.h"
        fixture = "tests/support/fixtures/ime_result/cli.c"
        original = dict(version=104, func_capacity=384, includes=["gui.h"], api=[dict(name="get_tick")])
        write(spec, json.dumps(original))
        write(shared, "#define KAPI_VERSION 104\n#define OS32_ERR_INVAL -1\n")
        generator = "sdk/kapi_abi_x86.py"
        ppc_generator = "sdk/kapi_target_ppc.py"
        sys_outputs = {"call": "sys/include/kapi_call_generated.h",
                       "table": "sys/kapi/kapi_generated.c",
                       "init": "sys/kern/exec/exec_kapi_init.inc"}
        # Give each generated file a distinct consumer even when real checks overlap.
        consumers = [dict(id=name, subsystem="infra", arch={"x86": ["pc98"]}, sources=[path], mutations=[], **{"class": "kernel"})
                     for name, path in dict(sys_outputs, sdk=shared, generator=generator).items()]
        for path in (generator, ppc_generator, *sys_outputs.values()):
            write(path, "old")
        write(output, "old")
        write(fixture, "old")
        previous = commit()
        verify = {("kapi_abi", "pc98"), ("kapi_abi", "core"), ("kapi_sync", "pc98"), ("kapi_sync", "link-sh")}
        other = direct_checks(rows, fixture)
        full = set().union(*(direct_checks(rows, path) for path in (spec, shared, output, fixture)))
        for case in ("append", "edit", "constant", "generator", "sys", "fsck"):
            reset(previous)
            api = [dict(name="get_tick"), dict(name="bootcfg_get"), dict(name="bootcfg_update")]
            if case == "edit":
                api[0]["ret"] = "int"
            write(spec, json.dumps(dict(original, version=105, includes=["sysconfig.h", "gui.h"], api=api)))
            error = -2 if case == "constant" else -1
            constants = f"#define OS32_ERR_INVAL {error}\n"
            if case == "fsck":
                constants += "#define OS32_EXT2_NOT_EXT2 (-1001)\n"
                write(ppc_generator, "new")
            write(shared, f"#define KAPI_VERSION 105 /* added */\n" + constants)
            if case == "generator":
                write(generator, "new")
            elif case == "sys":
                for path in sys_outputs.values():
                    write(path, "new")
            write(output, "new")
            write(fixture, "new")
            head = commit()
            changes, _, _ = comparison_inputs(root, previous, head)
            if case in ("generator", "sys"):
                actual = candidate_direct(consumers, root, previous, changes, head)
                if case == "generator":
                    check(actual == {("sdk", "pc98"), ("generator", "pc98")}, "KAPI fallback generator")
                else:
                    check(actual == verify | {("call", "pc98"), ("table", "pc98"), ("init", "pc98")},
                          "KAPI lost sys outputs")
                continue
            actual = candidate_direct(rows, root, previous, changes, head)
            if case == "append":
                check(other <= actual, "KAPI lost fixture")
                check(actual == verify | other, "KAPI append selection")
            elif case == "fsck":
                check(actual == full | direct_checks(rows, ppc_generator), "KAPI fsck selection")
            else:
                check(actual == full, f"KAPI fallback {case}")
        reset()

        # The same base registry and deployment manifests recur across plans.
        # Key by the complete input and give each comparison its own parsed data.
        parse_registry = lru_cache(maxsize=2)(tomllib.loads)
        parse_manifest = lru_cache(maxsize=4)(yaml.safe_load)

        def plan(previous, head, wanted, products, gate="main", force=False, candidate_rows=None):
            candidate_rows = rows if candidate_rows is None else candidate_rows
            out = root / ".git/fixture-plan"
            argv = ["ci", "plan", "--base", previous, "--gate", gate, "--output", str(out), "--mutate"]
            outputs = out / "outputs"
            argv.extend(["--github-output", str(outputs)])
            if force:
                argv.append("--full")
            with patch.object(tomllib, "loads", lambda text: deepcopy(parse_registry(text))), \
                    patch.object(yaml, "safe_load", lambda data: deepcopy(parse_manifest(data))), \
                    patch.object(ci, "ROOT", root), patch.object(ci, "load", return_value=candidate_rows), \
                    patch.object(sys, "argv", argv), patch.dict(ci.os.environ, GITHUB_EVENT_NAME="push"), \
                    redirect_stdout(io.StringIO()):
                check(ci.main() == 0, "candidate CLI plan failed")
            manifest = json.loads((out / "plan.json").read_text())
            check(manifest["identity"]["sha"] == head, "candidate CLI used the wrong HEAD")
            keys = {(e["id"], e["config"]) for e in manifest["entries"]}
            result = manifest["selection"]
            x86 = {e["bundle"] for e in manifest["entries"] if e["bundle"].startswith("x86-")}
            late = {e["bundle"] for e in manifest["entries"] if (e["id"], e["config"]) in M}
            check(not late or result["pc98"] == "distribution", "media without distribution")
            check(outputs.read_text().splitlines() == [
                "x86_early=" + json.dumps(sorted(x86 - late), separators=(",", ":")),
                "x86_late=" + json.dumps(sorted(late), separators=(",", ":"))], "wrong x86 split")
            check(len(keys) == len(manifest["entries"]), "duplicate planned configuration")
            # Every shipped source header is a licence input, whatever else it selects.
            licence = next((r["sources"] for r in candidate_rows if r["id"] == "third_party_licenses"), [])
            if any(path == source or path.startswith(source + "/")
                   for path, kind in result["paths"].items() if kind != "registry" for source in licence):
                wanted = wanted | {("third_party_licenses", "local")}
            check(keys == wanted, f"plan {result['paths']} {gate} rows: missing {wanted-keys}, extra {keys-wanted}")
            actual = (result["pc98"], result["powerpc"], result["userland"], result["sdk"])
            check(actual == products, f"plan {result['paths']} media {actual} != {products}")
            by_id = {r["id"]: r for r in candidate_rows}
            for entry in manifest["entries"]:
                key = entry["id"], entry["config"]
                row = by_id[key[0]]
                required = FIXED_MUTATIONS.get(key)
                if required is None or (gate == "weekly" and key not in weekly):
                    required = [m["id"] for m in row["mutations"] if m["config"] == key[1]]
                if ci.exemption(row, key[1], gate):
                    required = []
                check(sorted(entry["mutations"]) == sorted(required), f"{key}: plan mutation set")
            print(gate, result["paths"], sorted(keys), actual,
                  {e["id"] + "/" + e["config"]:e["mutations"] for e in manifest["entries"]})
            (out / "plan.json").unlink()
            outputs.unlink()
            out.rmdir()
            return result

        full_products = (H, P, True, True)
        with patch("tools.ownership_images.image_dependencies", return_value=inventory.declared_images):
            for path in install_inputs:
                reset()
                write(path, "changed")
                result = comparison(root, rows, base, commit(), False)
                check(install <= set(map(tuple, result["entries"])), f"main rows: 7450 input lost: {path}")
            for paths, expected, pc98, powerpc, userland, sdk in cases:
                reset()
                for path in paths.split():
                    (root / path).parent.mkdir(parents=True, exist_ok=True)
                    with (root / path).open("a") as stream:
                        stream.write("\n# fixture\n")
                head = commit()
                products = (pc98, powerpc, userland, sdk)
                if paths.startswith(("userland/", "sys/", "lib/", "tests/fs/", "build/sources/")):
                    expected = expected | retired
                if paths.startswith(("userland/", "sys/", "lib/", "build/sources/")) and not paths.startswith("sys/platform/powermac/"):
                    expected = expected | pcat
                result = plan(base, head, expected, products)
                plan(base, head, expected if structural <= expected else expected - I, products, "push")
                if paths == "sys/platform/powermac/display_provider.c":
                    with patch("tests.support.product.recipes", side_effect=AssertionError("unexpected recipes")), \
                         patch("tools.ownership_images.image_dependencies", side_effect=AssertionError("unexpected media graph")):
                        _, related = select_checks(rows, rows, {paths: "M"}, inventory, {}, result,
                                                   "main", media_paths=set())
                    check(related[paths] == display | retired | licences, "display functional check")
                if paths == gdt + " " + iso:
                    _, related = select_checks(rows, rows, {p: "M" for p in (gdt, iso)}, inventory, {},
                                               result, "main")
                    check(not related[iso] and related[gdt] == retired | pcat | licences, "unexpected functional check for ISO or GDT")
                if paths == gdt:
                    plan(head, head, exhaustive, full_products)
                    plan(base, head, exhaustive, full_products, force=True)
                    plan(base, head, all_keys, full_products, "weekly")
                if paths == "sys/platform/powermac/system.c":
                    selected = {c for n, c in result["entries"] if n == "hal_contracts"}
                    check(selected == {"sh", "link-sh", "powermac"}, "HAL input configurations")
            for manual, automatic in ((False, True), (True, False), (True, True)):
                reset()
                expected = set(R)
                if manual:
                    block = next(b for b in registry_text.split("[[check]]") if b.startswith('\nid = "docs_status"'))
                    write(registry_path, registry_text.replace(block, block.replace('expect = "', 'expect = "updated ')))
                    expected.add(("docs_status", "local"))
                if automatic:
                    write(GENERATED, generated.replace("[gfx_provider_boundary]\npc98 = [",
                                                       '[gfx_provider_boundary]\npc98 = [\n  "extra.h",'))
                    expected.update(("gfx_provider_boundary", cfg) for cfg in ("pc98", "powermac"))
                head = commit()
                candidate = merged((root / registry_path).read_text())
                for gate in ("main", "push"):
                    plan(base, head, expected - weekly, full_products, gate, candidate_rows=candidate)

            for path, target, expected, products in (
                    (doc, None, M | I, full_products), (doc, "docs/note.md", M | I | D, full_products),
                    ("docs/INDEX.md", None, D, ("none", [], False, False)),
                    ("docs/INDEX.md", "docs/note.md", D, ("none", [], False, False))):
                reset()
                if target:
                    (root / path).rename(root / target)
                else:
                    (root / path).unlink()
                head = commit()
                plan(base, head, expected, products)
                plan(base, head, expected - I, products, "push")

            reset()
            (root / gfx_path).unlink()
            blocks = re.split(r"(?m)^\[\[check\]\]$", registry_text)
            changed = []
            for block in blocks[1:]:
                row, = tomllib.loads("[[check]]" + block)["check"]
                if row["id"] in ("include_layers", "c_dialect", "link_layers", "gfx_provider_boundary",
                                 "gfx2_session_switch", "gfx2_handoff_devices", "gfx2_packed_core", "gfx2_draw_backing", "gfx2_transfer_edges", "gfx2_pc98_bind", "pc98_legacy",
                                 "gfx2_plan_actual", "gfx2_pc98_pixels", "gfx2_pc98_window", "gfx2_pegc_draw", "gfx2_cirrus_draw",
                                 "ra266_bwce", "gfx2_trident_draw", "gfx2_trident_ge", "gfx2_trident_layer", "gfx2_gf_display", "gfx2_gf_user_mode", "gfx2_gf_route", "gfx2_of_session", "gfx2_video_alloc",
                                 "gfx2_video_caps", "gfx2_video_sdk", "gfx2_sdk_golden", "gfx2_layer_base", "gfx2_overlay", "gfx2_cursor_layer", "gfx2_layer_completion"):
                    block = block.replace('  "' + gfx_path + '",\n', '')
                changed.append(block)
            new_text = "[[check]]".join([blocks[0], *changed])
            write(registry_path, new_text)
            write(GENERATED, generated.replace('  "' + gfx_path + '",\n', ''))
            head = commit()
            new_rows = merged(new_text)
            result = plan(base, head, M | I | B | R | L | C | K | retired | pcat | gfx | session | bind | packed | video | video_sdk | layer,
                          full_products, candidate_rows=new_rows)
            deleted, _ = select_checks(new_rows, rows, {gfx_path:"D"}, read_inventory(root, head),
                                       {gfx_path:read_inventory(root, base)}, result, "main", media_paths=set())
            check({tuple(k) for k in deleted["entries"]} - weekly == M | I | B | L | C | K | retired | pcat | licences | gfx | session | bind | packed | video | video_sdk | layer,
                  "old source registration lost")
            reset()
            renamed = "sys/arch/x86/kernel/renamed.c"
            (root / gdt).rename(root / renamed)
            head = commit()
            for p, status, owner in ((gdt, "D", read_inventory(root, base)), (renamed, "A", read_inventory(root, head))):
                result, _ = select_checks(rows, rows, {p:status}, owner, {}, dict(pc98=H), "main", media_paths=set())
                check(["build_sources", "pc98"] in result["entries"], "translation unit status")

            reset()
            write(gdt, '#include "../gdt_input.h"\n')
            updated = generated
            for name in ("c_dialect", "include_layers"):
                marker = f"[{name}]\npc98 = [\n"
                updated = updated.replace(marker, marker + f'  "{header}",\n', 1)
            write(GENERATED, updated)
            b = commit()
            new_rows = merged(registry_text)
            plan(base, b, M | I | L | C | K | R | retired | pcat, full_products, candidate_rows=new_rows)
            write(header, "/* now used */")
            plan(b, commit(), M | I | L | C | retired | pcat, full_products, candidate_rows=new_rows)

            # Registration edits apply to the candidate, independent of body additions/deletions.
            fixture_block = next(block for block in blocks if block.startswith('\nid = "docs_status"'))
            def registration(name):
                return "[[check]]" + fixture_block.replace("docs_status", name).replace("unknown_status", "bad_" + name)
            fixture = "tests/tools/fixture_check.py"
            reset()
            host_added = merged(registry_text + registration("fixture_check"))
            host_next = merged(registry_text + registration("fixture_next"))
            for old, new, added_keys in ((rows, host_added, {("fixture_check", "local")}),
                                         (host_added, rows, set()), (host_added, host_next, {("fixture_next", "local")})):
                result, _ = select_checks(new, old, {registry_path:"M"}, inventory, {}, dict(pc98=H),
                                          "main", media_paths=set())
                check({tuple(k) for k in result["entries"]} == R | added_keys, "registry-only changes")
            reset()
            write(registry_path, registry_text + registration("fixture_check"))
            write(fixture, "pass\n")
            added = commit()
            fixture_rows = merged((root / registry_path).read_text())
            plan(base, added, R | {("fixture_check", "local")}, full_products, candidate_rows=fixture_rows)
            write(registry_path, registry_text + registration("fixture_check").replace('level = "L0"', 'level = "L1"').replace('expect = "', 'expect = "updated '))
            updated = commit()
            updated_rows = merged((root / registry_path).read_text())
            plan(added, updated, R | {("fixture_check", "local")}, full_products, candidate_rows=updated_rows)
            (root / fixture).rename(root / "tests/tools/fixture_next.py")
            write(registry_path, registry_text + registration("fixture_next"))
            head = commit()
            renamed_rows = merged((root / registry_path).read_text())
            plan(updated, head, R | {("fixture_next", "local")}, full_products, candidate_rows=renamed_rows)
            (root / "tests/tools/fixture_next.py").unlink()
            write(registry_path, registry_text)
            plan(head, commit(), R, full_products)

            reset()
            weekly_row = next(r for r in rows if set(sum(r["arch"].values(), [])) == set(r.get("weekly_only", [])))
            new_text = "[[check]]".join(b.replace('expect = "', 'expect = "updated ', 1)
                       if b.startswith('\nid = "' + weekly_row["id"] + '"') else b for b in blocks)
            write(registry_path, new_text)
            result = plan(base, commit(), R, full_products, candidate_rows=merged(new_text))
            check({c for n, c in result["entries"] if n==weekly_row["id"]} == set(weekly_row["weekly_only"]),
                  "weekly registry update")

            # Compare the next isolated edits after removing the last include,
            # changing a generator input and moving the host probe to PowerMac.
            reset()
            last = "sys/arch/x86/last_reader.h"
            first = "tests/support/fixtures/old_generator.c"
            second = "tests/support/fixtures/new_generator.c"
            host = "tests/support/fixtures/host_probe.c"
            for path in (last, first, second, host):
                write(path, "/* fixture input */")
            write(gdt, '#include "../last_reader.h"\n')
            def host_registry(inputs):
                values = "\n".join(f"{cfg} = {json.dumps(paths)}" for cfg, paths in inputs.items())
                write(GENERATED, generated + "\n[fixture_route]\n" + values + "\n")
                return (registry_text + registration("fixture_route")
                        .replace('arch = { host = ["local"] }', 'arch = { x86 = ["pc98"], ppc = ["powermac"] }')
                        .replace('config = "local"', 'config = "pc98"')
                        + "\nconfig_sources = true\n")
            def probe_body(generator, host_config):
                return ("from pathlib import Path\nimport subprocess\n\n"
                        "def probe(config, output):\n"
                        f'    source = "{gdt}" if config == "pc98" else "sys/platform/powermac/probe.c"\n'
                        '    subprocess.run(["cc", "-I.", "-fsyntax-only", source], check=True)\n'
                        f'    if config == "pc98":\n        output.write_bytes(Path("{generator}").read_bytes())\n'
                        f'    if config == "{host_config}":\n        subprocess.run(["cc", "-fsyntax-only", "{host}"], check=True)\n')
            write("sys/platform/powermac/probe.c", f'#include "{last}"\n')
            write("tests/tools/fixture_route.py", probe_body(first, "pc98"))
            old_text = host_registry({"pc98": [gdt, last, first, host], "powermac": ["sys/platform/powermac/probe.c", last]})
            write(registry_path, old_text)
            previous = commit()
            write(gdt, "/* include removed */")
            write("tests/tools/fixture_route.py", probe_body(second, "powermac"))
            current_text = host_registry({"pc98": [gdt, second], "powermac": ["sys/platform/powermac/probe.c", last, host]})
            write(registry_path, current_text)
            b = commit()
            moved_rows = merged(current_text)
            reset(previous)
            (root / first).unlink()
            deleted = comparison(root, moved_rows, previous, commit(), False)
            check({c for n, c in deleted["entries"] if n == "fixture_route"} == {"pc98"},
                  "deleted route input")
            for path, cfgs in ((last, ["powermac"]), (first, []), (second, ["pc98"]), (host, ["powermac"])):
                reset(b)
                write(path, "/* next change */")
                head = commit()
                result = comparison(root, moved_rows, b, head, False)
                check({c for n, c in result["entries"] if n == "fixture_route"} == set(cfgs),
                      f"moved input: {path}")
                with patch("tests.support.product.recipes", side_effect=AssertionError("unexpected recipes")), \
                     patch("tools.ownership_images.image_dependencies", side_effect=AssertionError("unexpected media graph")):
                    direct = direct_checks(moved_rows, path)
                check({c for n, c in direct if n == "fixture_route"} == set(cfgs), f"static input: {path}")
                print("moved input", path, cfgs)

            reset()
            for invalid in (None, "["):
                reset()
                if invalid is None:
                    (root / GENERATED).unlink()
                else:
                    write(GENERATED, invalid)
                before = commit()
                write("docs/INDEX.md", "# changed\n")
                head = commit()
                for gate in ("main", "push"):
                    plan(before, head, exhaustive, (H, [], False, False), gate)
                plan(before, head, all_keys, full_products, "weekly")
                identity_row = next(r for r in rows if r["id"] == "build_identity")
                args = SimpleNamespace(output=root / ".git", bundle="fixture", gate="push", mutate=True, mutation=None)
                run_bundle(root, [(identity_row, "x86", "pc98")], args, {}, {})
                record, = json.loads((args.output / "bundle-fixture.json").read_text())["records"]
                check(record["status"] == "NOT_APPLICABLE" and not record["mutations"],
                      "push build_identity exemption")

            reset()
            (root / declaration).unlink()
            broken = commit()
            (root / doc).unlink()
            write(declaration, Path(declaration).read_text())
            try:
                plan(broken, commit(), exhaustive, full_products)
            except ValueError as exc:
                raise Failure(f"old declaration unexpectedly required: {exc}") from exc
            for invalid in (None, "filesystem: {files: {}}"):
                reset()
                (root / doc).unlink()
                if invalid is None:
                    (root / declaration).unlink()
                else:
                    write(declaration, invalid)
                try:
                    comparison(root, rows, base, commit(), False)
                except ValueError as exc:
                    check(declaration in str(exc), "missing candidate declaration path")
                    print("invalid candidate media", "missing" if invalid is None else "files type", exc)
                else:
                    raise Failure("accepted invalid candidate media declaration")
            reset()
            (root / registry_path).unlink()
            missing = commit()
            write(registry_path, registry_text)
            plan(missing, commit(), exhaustive, full_products)
            reset()
            write(registry_path, registry_text + '\nconfig_sources = { invalid = [] }\n')
            invalid = commit()
            write(registry_path, registry_text)
            plan(invalid, commit(), exhaustive, full_products)

    header_path = "sys/platform/powermac/install_apm.h"
    prior = next(r for r in rows if r["id"] == "ppc_hdd_install_7450")
    updated = dict(prior, sources=[s for s in prior["sources"] if s != header_path])
    for path, status in ((header_path, "D"), ("tests/registry.toml", "M"), ("userland/system/cdinst.c", "M")):
        result, _ = select_checks([updated], [prior], {path: status}, inventory, {}, dict(pc98=H), "main")
        check(set(map(tuple, result["entries"])) == install, f"7450 input lost: {path}")


def verify_candidate_registry():
    from tests.support.registry import load
    from tools.ownership import git

    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        git(root, "init", "-q")
        (root / "tests/tools").mkdir(parents=True)
        (root / "docs").mkdir()
        (root / "docs/spec.md").write_text("# Fixture\n")
        body = root / "tests/tools/example.py"
        body.write_text("pass\n")
        path = root / "tests/registry.toml"
        good = """[[check]]
id = "example"
class = "devtool"
subsystem = "tools"
level = "M"
sources = ["tests/tools/example.py"]
arch = {host=["local"]}
spec = {path="docs/spec.md", section="Fixture"}
environment = "python"
needs = []
gates = ["main"]
expect = "fixture"
limits = "fixture"
mutations = [{id="fixture_bad", config="local", when="after_build", remove="docs/spec.md", fail="fixture"}]
"""
        enabled = good + "config_sources = true\n"
        table = '[example]\nlocal = ["tests/tools/example.py"]\n'
        path.write_text(enabled)
        (root / GENERATED).write_text(table)
        git(root, "add", ".")
        check(len(load(root)) == 1, "valid candidate rejected")
        argv = ["ci", "plan", "--base", "HEAD", "--full"]
        for invalid, inputs in (
                ("[[check", ""), ("other = 1\n" + good, ""), (good + good, ""),
                (enabled, None), (enabled, ""), (enabled, table + "[extra]\n"),
                (enabled, "[example]\n"), (enabled, '[example]\nlocal = [".."]'),
                (good + 'config_sources = { local = [] }\n', table),
                (good.replace('id = "example"', 'id = "missing_body"'), "")):
            path.write_text(invalid)
            if inputs is None:
                (root / GENERATED).unlink()
            else:
                (root / GENERATED).write_text(inputs)
            with patch.object(ci, "ROOT", root), patch.object(sys, "argv", argv), \
                    patch.object(ci, "comparison", side_effect=AssertionError("unvalidated candidate")):
                try:
                    ci.main()
                except ValueError:
                    continue
                raise Failure("invalid candidate registration accepted")

def verify_selection():
    from tests.support.impact import impact, PPC
    from tools.ownership_images import image_dependencies
    from tools.ownership import Inventory
    root = Path.cwd()
    inventory = Inventory(root)
    rows = validate(joined((root / "tests/registry.toml").read_text(), (root / GENERATED).read_text()))

    legacy_bodies = (
        "infra/ppc_media_build.py",
        "infra/x86_media_build.py",
        "infra/ppc_common_compile.py",
        "infra/build_identity.py",
        "infra/registry_fields.py",
        "system/ppc_boot.py",
        "infra/landing_evidence.py",
        "infra/src_owner.py",
        "infra/build_sources.py",
        "infra/include_layers.py",
        "infra/link_layers.py",
        "infra/hal_contracts.py",
        "infra/test_registration.py",
        "tools/docs_links.py",
        "tools/docs_navigation.py",
        "tools/docs_source_refs.py",
        "tools/docs_status.py",
        "tools/kapi_abi.py",
        "tools/kapi_sync.py",
        "infra/c_dialect.py",
        "infra/p2v.py",
        "infra/ring3_instructions.py",
    )
    for body in legacy_bodies:
        check("OS32_VERIFY_OUT" not in (root / "tests" / body).read_text(), "legacy verify environment")
    registered = rows.copy()
    rows.append(dict(next(row for row in rows if row["id"] == "ppc_boot"),
                     id="net_fixture", environment="qemu-ppc-net", sources=[]))

    declared = image_dependencies(inventory, declared_only=True)
    inventory.declared_images = declared

    def plan(path):
        result = impact(rows, [path], inventory)
        return result, {tuple(entry) for entry in result["entries"]}

    result, entries = plan("userland/cmds/pc98/v86.c")
    check(result["pc98"] == "distribution" and result["powerpc"] == [] and result["userland"]
          and not result["sdk"], "userland products")
    expected = {(name, "pc98") for name in ("ring3_instructions", "c_dialect",
                                            "x86_media_build", "build_identity")}
    check(entries == expected | {("gfx2_r1_retired", "local"), ("x86_pcat_common_compile", "pcat"),
                                 ("third_party_licenses", "local"), ("irq12_delivery", "pc98"),
                                 ("v86_clock_guest", "pc98")}, "userland checks")
    result, entries = plan("userland/shell/cmd_dir.c")
    check(result["pc98"] == "distribution" and set(result["powerpc"]) == {"sh", "link-sh", "powermac"}
          and ("ppc_boot", "powermac") in entries and ("ppc_boot", "core") not in entries,
          "shared userland media")
    check({cfg for name, cfg in entries if name == "net_fixture"} == set(result["powerpc"]),
          "net fixture image selection")
    result, entries = plan("sys/kern/av_focus.c")
    check(result["pc98"] == "distribution" and result["powerpc"] == list(PPC)
          and not result["userland"] and not result["sdk"], "kernel products")
    check({("link_layers", "pc98"), ("kapi_abi", "core"), ("ppc_boot", "sh")} <= entries
          and ("ring3_instructions", "pc98") not in entries, "kernel checks")
    for path in ("lib/lz4.c", "lib/utf8.c"):
        result, entries = plan(path)
        check(not result["full"] and result["userland"] and result["powerpc"] == list(PPC)
              and {("ring3_instructions", "pc98"), ("c_dialect", "pc98"),
                   ("link_layers", "pc98")} <= entries, f"shared program inputs: {path}")
    result, entries = plan("sys/platform/powermac/apm.c")
    check(result["pc98"] == "distribution" and result["powerpc"] == list(PPC)
          and {("ppc_boot", "core"), ("ppc_install_media", "powermac"),
               ("x86_media_build", "pc98")} <= entries, "PowerPC distribution scope")
    result, entries = plan("sys/arch/x86/kernel/gdt.c")
    check(result["pc98"] == "distribution" and result["powerpc"] == []
          and ("include_layers", "pc98") in entries and ("ring3_instructions", "pc98") not in entries,
          "x86 scope")
    link = next(row for row in rows if row["id"] == "link_layers")
    both = set(link["arch"]["x86"] + link["arch"]["ppc"])

    def local(path, *options, selector=("--check", "link_layers")):
        # Exercise the CLI and collector. Gate exemptions avoid building either machine.
        registry = [dict(link, gates=[])]
        output = io.StringIO()
        with (tempfile.TemporaryDirectory() as tmp,
              patch.object(sys, "argv", ["ci", "run", *selector, "--output", tmp, *options]),
              patch.object(ci, "worktree_changes", return_value=[path]),
              patch.object(ci, "load", return_value=registry),
              patch.object(ci, "Inventory", return_value=inventory), patch.object(ci, "snapshot"),
              patch.object(ci.subprocess, "check_output", return_value="fixture 0"),
              patch.dict(ci.os.environ, {"OS32_CI_BASE": "", "GITHUB_EVENT_NAME": "push"}),
              redirect_stdout(output)):
            check(ci.main() == 0, f"local runner failed for {path}")
            summary = json.loads((Path(tmp) / "summary.json").read_text())
        return {row["config"] for row in summary["rows"]}, output.getvalue()

    x86 = "sys/arch/x86/kernel/gdt.c"
    configs, log = local(x86, "--mutate")
    check(configs == {"pc98"} and all(f"{cfg}: NOT_SELECTED (x86)" in log
          for cfg in both - configs), "local x86 selection")
    check(local("sys/kern/av_focus.c")[0] == both, "local shared selection")
    check(local(x86, "--all-configs")[0] == both, "local all configurations")
    check(local(x86, "--gate", "weekly")[0] == both, "local weekly selection")
    check(local(x86, "--config", "core")[0] == {"core"}, "local explicit configuration")

    configs, log = local("docs/INDEX.md", "--mutate")
    check(not configs and all(f"{cfg}: NOT_SELECTED (docs)" in log for cfg in both),
          "local empty selection")
    check(local("docs/INDEX.md", selector=("--class", link["class"]))[0] == both,
          "explicit class selects both architectures for docs")

    result, entries = plan("tools/ci/land_gate.py")
    check(result["pc98"] == "none" and result["powerpc"] == []
          and {("landing_evidence", "local"), ("collection_contract", "local")} <= entries, "gate scope")
    result, entries = plan("tests/infra/p2v.py")
    check(result["pc98"] == "none" and result["powerpc"] == []
          and {("p2v", "pc98"), ("p2v", "link-sh")} <= entries, "independent cross checks")
    result, entries = plan("docs/INDEX.md")
    check(result["pc98"] == "none" and result["powerpc"] == []
          and entries == {(r["id"], "local") for r in rows if r["id"].startswith("docs_")}, "docs scope")
    for path in (".claude/skills/os32-land/SKILL.md", "AGENTS.md", "CLAUDE.md"):
        doc, selected = plan(path)
        check(doc["pc98"] == "none" and not doc["powerpc"] and selected == entries, f"docs scope: {path}")
    jobs = {job: {"result": "success"} for job in ("plan", "checks-host")}
    jobs.update({job: {"result": "skipped"} for job in ("artifacts", "powerpc", "checks-x86-early", "checks-x86-late", "checks-ppc")})
    jobs["plan"]["outputs"] = dict(x86_early="[]", x86_late="[]")
    consumers = ci.pc98_consumers(rows)
    check(not job_errors(jobs, result, [{"bundle": "host"}], consumers), "planned skip rejected")
    jobs["checks-ppc"]["result"] = "success"
    check(not job_errors(jobs, result, [{"bundle": name} for name in
                        ("host", "ppc-net-1", "ppc-guest-1")], consumers), "PPC matrix success rejected")
    jobs["checks-ppc"]["result"] = "skipped"
    result = impact(rows, ["docs/INDEX.md", "tests/infra/p2v.py"], inventory)
    check(not result["full"] and result["pc98"] == "fd" and result["powerpc"] == ["core"]
          and ["p2v", "pc98"] in result["entries"] and ["docs_links", "local"] in result["entries"],
          "mixed docs and checks scope")
    verify_deleted_paths(registered)
    jobs["artifacts"]["result"] = "success"
    check(job_errors(jobs, result, [{"bundle": "host"}], consumers), "missing required boot medium accepted")
    for path in ("sdk/kapi.json", "sys/include/ide_contract.h", "sys/kern/exec/os32x_hdr.h",
                 "build/image.mk", ".github/workflows/restructure-build.yml", "tests/registry.toml",
                 "unknown/path", "sys/kern/kstring.h"):
        result, entries = plan(path)
        check(result["full"] and result["sdk"] and result["userland"] and not result["skipped"]
              and len(entries) == sum(len(c) for r in rows for c in r["arch"].values()), "full scope")

    # Check fixed plans before walking every path. Only string syntax is reusable.
    from functools import cache
    from tests.support import registry
    original = registry.relative
    cached = cache(original)

    def relative(name):
        return cached(name) if isinstance(name, str) else original(name)

    with patch.object(registry, "relative", relative):
        verify_fixed_plans(registered, inventory)

    spec_paths = {row["spec"]["path"] for row in rows}
    for path in sorted(inventory.paths):
        result, entries = plan(path)
        configs = {config for config, _ in declared.get(path, ())}
        selected = set(result["powerpc"])
        if result["pc98"] == "distribution":
            selected.add("pc98")
        check(configs <= selected, f"declared images: {path}: {sorted(configs - selected)}")
        if path in spec_paths:
            check(("test_registration", "local") in entries, f"spec input: {path}")

    docs_entries = {(row["id"], "local") for row in rows if row["id"].startswith("docs_")}
    for path in ("docs/design/tools/checks/tests_v2.md", "docs/design/tools/ci/ci_v2.md",
                 "docs/CONSTRAINTS.md"):
        result, entries = plan(path)
        check(result["pc98"] == "none" and result["powerpc"] == []
              and entries == docs_entries | {("test_registration", "local")}, f"spec scope: {path}")
    _, entries = plan("docs/KAPI_SPEC.md")
    check(entries == docs_entries | {("test_registration", "local")}, "KAPI document input")
    verify_candidate_registry()



def verify_link(component):
    with tempfile.TemporaryDirectory() as tmp:
        output = Path(tmp).resolve()
        directory = output / "evidence" / "first" / "local"
        directory.mkdir(parents=True)
        marker = directory / "serial.log"
        marker.write_text("existing")
        linked = output / component
        with patch.object(Path, "is_symlink", lambda path: path == linked), patch("shutil.rmtree") as remove:
            try:
                clear_selected_evidence([({"id": "first"}, "host", "local")], SimpleNamespace(output=output))
            except ValueError:
                pass
            else:
                raise Failure(f"accepted linked component {component}")
            remove.assert_not_called()
        check(marker.read_text() == "existing", "existing evidence changed")


def verify_placement():
    selector = SimpleNamespace(check=None, config=None, bundle=None)
    check(list(selection([], selector)) == [], "empty groups")
    weights = [("unknown", {"z": None, "a": None}), ("over", {"x": 721}),
               ("edge", {"x": 720}), ("light", {"x": 10}),
               ("equal", {"b": 400, "a": 400}), ("mid", {"x": 399})]
    rows = [dict(id=name, arch={"ppc": list(configs)}, level="L1", environment="python",
                 ppc_seconds={cfg: sec for cfg, sec in configs.items() if sec is not None})
            for name, configs in weights]
    # Three starting bins. The third 399+ second row needs an extra bin.
    expected = [7, 6, 5, 1, 4, 3, 2, 4]
    for inputs in (rows, list(reversed(rows))):
        assigned = {(row["id"], cfg): bundle for row, bundle, cfg in selection(inputs, selector)}
        keys = [(row["id"], cfg) for row in inputs for cfg in row["arch"]["ppc"]]
        check(list(assigned) == keys, "registration order")
        numbers = [assigned[name, cfg] for name, configs in weights for cfg in configs]
        check(numbers[:2] == ["ppc-build-7", "ppc-build-6"], "unmeasured PPC isolation")
        check(numbers == [f"ppc-build-{n}" for n in expected], "PPC weight order")
    selector.check = "mid"
    check([bundle for _, bundle, _ in selection(rows, selector)] == ["ppc-build-4"],
          "filtered PPC placement")

    selector.check = None
    x86 = dict(id="sample", arch={"x86": ["a", "b", "c", "d", "e", "f"]},
               weekly_only=["f"], x86_seconds={"a": 200, "b": 130, "c": 100, "d": 301, "f": 1})
    check([name for _, name, _ in selection([x86], selector)] ==
          ["x86-checks-1", "x86-checks-2", "x86-checks-2", "x86-checks-3",
           "x86-checks-4", "x86-weekly-1"], "x86 weight order and isolation")


def verify_weight_warnings(out):
    out.mkdir()
    args = SimpleNamespace(output=out, gate="main", mutate=True, mutation=None)
    identity = dict(sha="fixture", run="local", attempt="1", mutate=True, gate="main")
    plan = []
    for name, bundle, weights in (("slow", "ppc-build-1", {"ppc_seconds": {"test": 10}}),
                                  ("unknown", "x86-checks-1", {}), ("host_check", "host", {})):
        mutations = [{"id": "probe", "config": "test"}] if name == "slow" else []
        row = dict(id=name, gates=["main"], mutations=mutations, **weights)
        plan.append((row, bundle, "test"))
        outcomes = {"probe": dict(result="RED", seconds=90)} if mutations else {}
        record = dict(id=name, config="test", status="PASS", reason="passed", log=name + ".log",
                      seconds=10, mutation_wall=90 if mutations else 0, mutations=outcomes)
        duration = 901 if bundle == "host" else 10 + sum(m["seconds"] for m in outcomes.values())
        (out / f"bundle-{bundle}.json").write_text(json.dumps(
            dict(identity=identity, records=[record], seconds=duration)))
    check(collect(plan, args, identity) == 0, "weight warnings changed collection status")
    warnings = json.loads((out / "summary.json").read_text())["weight_warnings"]
    check(dict(kind="over", target="slow/test", seconds=100, weight=10) in warnings,
          "weight warning missing")
    check(dict(kind="budget", target="bundle-host", seconds=901, weight=900) in warnings,
          "bundle budget warning missing")
    check(len(warnings) == 3 and dict(kind="unmeasured", target="unknown/test", seconds=10,
                                      weight=None) in warnings, "unmeasured weight warning missing")


def verify_x86_workflow(workflow):
    import yaml
    jobs = yaml.safe_load(Path(".github/workflows/restructure-build.yml").read_text())["jobs"]
    cache = yaml.safe_load(Path(".github/actions/ccache/action.yml").read_text())["runs"]["steps"]
    check('$(digest "$tools-' in cache[0]["run"] and "steps.keys.outputs.branch" in cache[1]["with"]["key"],
          "compiler cache toolchain missing from key")
    plan = jobs["plan"]
    script = next(step["run"] for step in plan["steps"] if step.get("id") == "plan")
    check('--github-output "$GITHUB_OUTPUT"' in script, "missing plan outputs")
    for phase, limit in (("early", 12), ("late", 1)):
        key = "x86_" + phase
        job = jobs["checks-x86-" + phase]
        inputs = dict(bundle="${{ matrix.bundle }}", kapi_base="${{ needs.plan.outputs.kapi_base }}",
                      ci_image="${{ needs.plan.outputs.ci_image }}")
        condition = f"!cancelled() && needs.plan.result == 'success' && needs.plan.outputs.{key} != '[]'"
        if phase == "late":
            inputs["pc98_artifact"] = "${{ needs.artifacts.outputs.name }}"
            condition += (" && needs.plan.outputs.pc98 == 'distribution' && needs.artifacts.result == 'success'"
                          " && needs.artifacts.outputs.name != ''")
        check(plan["outputs"][key] == "${{ steps.plan.outputs." + key + " }}"
              and job["needs"] == (["plan"] if phase == "early" else ["plan", "artifacts"])
              and job["if"] == condition and job["with"] == inputs
              and job["uses"] == "./.github/workflows/restructure-check-bundle.yml"
              and job["strategy"] == {"fail-fast": False, "max-parallel": limit,
                                      "matrix": {"bundle": "${{ fromJSON(needs.plan.outputs." + key + ") }}"}},
              f"invalid {phase} dependencies or inputs")
    collector = jobs["collect"]
    check(set(collector["needs"]) == {"plan", "artifacts", "powerpc", "checks-host", "checks-ppc",
                                      "checks-x86-early", "checks-x86-late"}
          and collector["if"] == "always() && needs.plan.outputs.candidate == ''"
          and collector["env"]["OS32_CI_COLLECT"] == "1"
          and collector["env"]["OS32_JOB_RESULTS"] == "${{ toJSON(needs) }}"
          and any(step.get("with", {}).get("pattern") == "checks-${{ github.run_attempt }}-*"
                  and step["with"]["merge-multiple"] for step in collector["steps"]), "invalid CI collect")
    steps = [step for job in workflow["jobs"].values() for step in job["steps"]]
    check(any(step.get("id") == "run_checks" and step["env"]["OS32_CI_BUNDLE"] == "1" for step in steps)
          and any(step.get("with", {}).get("name") == "checks-${{ github.run_attempt }}-${{ inputs.bundle }}"
                  and step["if"] == "always()" for step in steps), "invalid bundle environment or upload")


def verify_x86_ci(root):
    from tests.support import media
    for path in Path("tests").rglob("*.py"):
        if "OS32_PRODUCT_DIR" in path.read_text():
            check(str(path) in {"tests/infra/ci.py", "tests/support/media.py", "tests/infra/build_identity.py",
                                "tests/infra/collection_contract.py"}, f"direct product lookup: {path}")

    out = root / "x86"
    plan = out / "plan.json"
    outputs = root / "outputs"
    product = root / "products"
    sums = product / "pc98/SHA256SUMS"
    rows = [dict(id=name, arch={"x86": ["alias"]}, level="L1", subsystem="infra", environment="python",
                 sources=[], gates=["main"], mutations=[], x86_seconds={"alias": weight})
            for name, weight in (("peer", 5), ("media", 5), ("early", 400), ("weekly", 1))]
    rows[1]["pc98_distribution"] = ["alias"]
    rows[3].update(pc98_distribution=["alias"], weekly_only=["alias"])
    rows[0]["mutations"] = [dict(id="probe", config="alias", replace="probe", old="good",
                                 new="bad", fail="detected")]
    keys = [[row["id"], "alias"] for row in rows]
    selected = dict(entries=keys, pc98="distribution", powerpc=[], skipped={}, omitted_products={})

    def snapshot(tree):
        bodies = tree / "tests/infra"
        bodies.mkdir(parents=True)
        (tree / "probe").write_text("good")
        for row in rows:
            (bodies / (row["id"] + ".py")).write_text(
                "import os\nfrom pathlib import Path\n"
                "assert os.getenv('OS32_CI_BUNDLE') == '1'\n"
                f"assert ('OS32_PRODUCT_DIR' in os.environ) == {row['id'] == 'media'}\n"
                "if Path('probe').read_text() == 'bad': print('detected'); exit(1)\n")

    def invoke(command, *options):
        argv = ["ci", command, "--mutate", "--output", str(out), *map(str, options)]
        with patch.object(sys, "argv", argv), redirect_stdout(io.StringIO()):
            return ci.main()

    def reject(command, reason, *options):
        try:
            invoke(command, *options)
        except ValueError as exc:
            check(reason in str(exc), str(exc))
            return
        raise Failure(f"accepted {reason}")

    def generate(*options):
        outputs.unlink(missing_ok=True)
        check(invoke("plan", "--github-output", outputs, *options) == 0, "x86 plan")
        return dict(line.split("=", 1) for line in outputs.read_text().splitlines())

    with (patch.object(ci, "load", return_value=rows), patch.object(ci, "snapshot", snapshot),
          patch.object(ci, "Inventory"), patch.object(ci, "comparison", return_value=selected),
          patch.dict(ci.os.environ, OS32_CI_BASE="base", OS32_CI_BUNDLE="1", OS32_PRODUCT_DIR=""),
          patch.object(ci.subprocess, "check_output", return_value="fixture 0")):
        with patch.object(media, "make", side_effect=Failure("unexpected make")) as make:
            for call in (media.x86_build, media.x86_verify):
                for config in ("alias", "pc98"):
                    try:
                        call(config)
                    except Failure as exc:
                        check("missing PC-98 distribution" in str(exc), str(exc))
                    else:
                        raise Failure("undeclared PC-98 access")
            make.assert_not_called()
        for mode in ("none", "fd"):
            selected["pc98"] = mode
            reject("plan", "distribution required", "--github-output", outputs)
            selected["entries"] = keys[:1]
            check(generate() == dict(x86_early='["x86-checks-1"]', x86_late="[]"), "excluded consumer")
            selected["entries"] = keys
        selected["pc98"] = "distribution"
        selected["entries"] = []
        check(generate() == dict(x86_early="[]", x86_late="[]"), "empty selection")
        selected["entries"] = keys[1:2]
        check(generate() == dict(x86_early="[]", x86_late='["x86-checks-1"]'), "late only")
        selected["entries"] = keys
        check(json.loads(generate("--gate", "weekly")["x86_late"]) == ["x86-checks-1", "x86-weekly-1"],
              "multiple late bundles")
        rows[1]["x86_seconds"]["alias"] = 400
        check(generate()["x86_late"] == '["x86-checks-3"]', "renumbered consumer")
        rows[1]["x86_seconds"]["alias"] = 5
        split = generate()
        early, late = "x86-checks-2", "x86-checks-1"
        check(split == dict(x86_early=json.dumps([early]), x86_late=json.dumps([late])), "mixed selection")
        options = ["--plan-file", plan, "--bundle"]
        reject("run", "does not match", *options, late)
        check(invoke("run", *options, early) == 0, "early execution")
        with patch.dict(ci.os.environ, OS32_PRODUCT_DIR=str(product)):
            reject("run", "does not match", *options, early)
            reject("run", "SHA256SUMS", *options, late)
            sums.parent.mkdir(parents=True)
            sums.touch()
            check(invoke("run", *options, late) == 0, "co-located row environment")

        jobs = {name: dict(result="skipped") for name in ("powerpc", "checks-host", "checks-ppc")}
        jobs.update({name: dict(result="success") for name in ("plan", "artifacts", "checks-x86-early",
                                                               "checks-x86-late")})
        jobs["plan"]["outputs"] = split
        jobs["artifacts"]["outputs"] = dict(name="distribution")
        ci.os.environ["OS32_CI_COLLECT"] = "1"

        def gather():
            ci.os.environ["OS32_JOB_RESULTS"] = json.dumps(jobs)
            return invoke("collect", "--plan-file", plan)

        check(gather() == 0, "valid CI collect")
        reject("collect", "--plan-file")
        for key in ("OS32_CI_BASE", "OS32_JOB_RESULTS"):
            with patch.dict(ci.os.environ, {key: ""}):
                reject("collect", "requires", "--plan-file", plan)
        for value in (None, "!", "[]", json.dumps([early, early]), json.dumps([late])):
            with patch.dict(split, x86_early=value):
                check(gather() == 2, "invalid early output")
        with patch.dict(jobs["artifacts"]["outputs"], name=""):
            check(gather() == 2, "empty product name")
        for job in ("plan", "checks-x86-early", "checks-x86-late"):
            with patch.dict(jobs[job], result="cancelled"):
                check(gather() == 2, f"cancelled {job}")
        with (patch.dict(jobs["artifacts"], result="failure"),
              patch.dict(jobs["checks-x86-late"], result="skipped")):
            check(gather() == 2, "failed product build")
            errors = json.loads((out / "summary.json").read_text())["errors"]
            for job in ("artifacts", "checks-x86-late"):
                check(any(job in error for error in errors), f"missing {job} error")
        original = plan.read_bytes()
        plan.unlink()
        check(gather() == 2, "missing plan")
        plan.write_bytes(original)
        bundle = out / f"bundle-{late}.json"
        data = json.loads(bundle.read_text())
        bundle.unlink()
        check(gather() == 2, "missing late bundle")
        (out / "bundle-all.json").write_text(json.dumps(data))
        check(gather() == 2, "bundle-all substitution")
        (out / "bundle-all.json").unlink()
        data["identity"]["attempt"] += "0"
        bundle.write_text(json.dumps(data))
        check(gather() == 2, "wrong attempt")
        data["identity"]["attempt"] = data["identity"]["attempt"][:-1]
        mutations = data["records"][0]["mutations"]
        data["records"][0]["mutations"] = {}
        bundle.write_text(json.dumps(data))
        check(gather() == 1, "missing mutation")
        data["records"][0]["mutations"] = mutations
        missing = data["records"].pop()
        bundle.write_text(json.dumps(data))
        check(gather() == 1, "missing row")
        summary = json.loads((out / "summary.json").read_text())
        check([(r["id"], r["config"]) for r in summary["rows"] if r["status"] == "NOT_RUN"]
              == [(missing["id"], missing["config"])], "missing row must be NOT_RUN")


def verify_plan_files(rows, root):
    def invoke(command, output, *options):
        argv = ["ci", command, "--full", "--output", str(output), *map(str, options)]
        with patch.object(sys, "argv", argv), redirect_stdout(io.StringIO()):
            return ci.main()

    full, filtered = root / "full", root / "filtered"
    selector = ["--bundle", "ppc-guest-1"]
    # Gate exemptions let the runner write real results without a guest image.
    rows = [dict(row, gates=["push"]) for row in rows]
    with (patch.object(ci, "load", return_value=rows), patch.object(ci, "snapshot"),
          patch.object(ci, "Inventory"), patch.dict(ci.os.environ, {"OS32_CI_BASE": ""}),
          patch.object(ci.subprocess, "check_output", return_value="fixture 0")):
        check(invoke("plan", full) == 0 and invoke("plan", filtered, *selector) == 0,
              "plan generation")
        for path in (full / "plan.json", filtered / "plan.json"):
            for command in ("run", "collect"):
                check(invoke(command, filtered, *selector, "--plan-file", path) == 0,
                      f"{command} rejected {path.parent.name} plan")
        path = filtered / "plan.json"
        damaged = json.loads(path.read_text())
        damaged["entries"][0]["bundle"] = "host"
        path.write_text(json.dumps(damaged))
        check(invoke("collect", filtered, *selector, "--plan-file", path) == 2,
              "accepted incorrect placement in filtered plan")


def verify_mutation_workers(root):
    source = root / "worker-source"
    source.mkdir()
    mutations = []
    for name in ("a", "b"):
        (source / name).write_text("original")
        mutations.append(dict(id=name, config="local", replace=name, old="original",
                              new=name, fail="detected"))
    row = dict(id="workers", subsystem="infra", gates=["main"], mutations=mutations)
    out = root / "workers"
    out.mkdir()
    args = SimpleNamespace(output=out, gate="main", bundle=None, mutate=True, mutation_jobs=2, mutation=None)
    body = source / "tests/infra/workers.py"
    body.parent.mkdir(parents=True)
    body.write_text("pass")
    invoke = subprocess.run
    for mark, marked in ((None, False), ("powermac", False), ("local", True), (True, True)):
        if mark is not None:
            row["parallel_mutations"] = mark
        trees = []
        clock = 0
        lock = threading.Lock()
        barrier = threading.Barrier(2)

        def run(cmd, **kwargs):
            nonlocal clock
            if cmd[-1] == "verify" and kwargs["stdout"] == subprocess.PIPE:
                trees.append(kwargs["cwd"])
                if marked:
                    barrier.wait(timeout=10)
                    with lock:
                        clock += 100
                return subprocess.CompletedProcess(cmd, 1, "detected")
            return invoke(cmd, **kwargs)

        with patch.object(ci.subprocess, "run", run), patch.object(ci.time, "monotonic", lambda: clock):
            run_bundle(source, [(row, "host", "local")], args, {}, {})
        path = out / "bundle-all.json"
        item, = json.loads(path.read_text())["records"]
        check(len(trees) == 2 and len(set(trees)) == (2 if marked else 1),
              "mutation trees are shared" if marked else "unmarked row ran in parallel")
        if marked:
            check(item["seconds"] == 0 and item["mutation_wall"] == 200
                  and sum(m["seconds"] for m in item["mutations"].values()) >= 300,
                  "negative normal seconds")
            ci.read_bundle(path, {})


def verify(config):
    import yaml
    for component in ("evidence", "evidence/first", "evidence/first/local"):
        verify_link(component)
    verify_placement()
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        verify_mutation_workers(root)
        verify_weight_warnings(root / "weights")
        source = root / "source"
        bodies = source / "tests/infra"
        bodies.mkdir(parents=True)
        out = root / "results"
        out.mkdir()
        args = SimpleNamespace(gate="main", output=out, mutate=False, bundle=None, mutation=None)
        plan = []
        for name, cpu, rc in (("first", "host", 1), ("second", "ppc", 1), ("last", "host", 0)):
            (bodies / f"{name}.py").write_text(f'import sys\nif sys.argv[-1] == "verify":\n    print("{name} diagnostic")\n    sys.exit({rc})\n')
            plan.append((dict(id=name, subsystem="infra", gates=["main"], mutations=[],
                              environment="python", sources=[]), cpu, "test"))
        rows = [dict(row, arch={cpu: [cfg]}, level="L4", environment=env)
                for (row, cpu, cfg), env in zip(plan, ("python", "qemu-ppc-net", "qemu-ppc"))]
        rows[-1]["arch"] = {"ppc": ["test"]}
        verify_plan_files(rows, root)
        selector = SimpleNamespace(check=None, config=None, bundle=None)
        plan = list(selection(rows, selector))
        check([bundle for _, bundle, _ in plan] == ["host", "ppc-net-1", "ppc-guest-1"],
              "PPC runner separation")
        identity = dict(sha="fixture", run="local", attempt="1", mutate=False, gate="main")
        for args.bundle in ("host", "ppc-net-1", "ppc-guest-1"):
            run_bundle(source, [r for r in plan if r[1] == args.bundle], args, {}, identity)
        args.github_output = root / "github-output"
        output = io.StringIO()
        with redirect_stdout(output):
            check(collect(plan, args, identity) == 1, "two failures must block collection")
        summary = json.loads((out / "summary.json").read_text())
        check([r["status"] for r in summary["rows"]] == ["FAIL", "FAIL", "PASS"],
              "remaining check did not run")
        check(args.github_output.read_text().splitlines() == [
            "failure_logs<<END_LOGS", str(out / "first-test.log"), str(out / "second-test.log"),
            "END_LOGS"], "failure log selection")
        check(all(f"{name} diagnostic" in output.getvalue() for name in ("first", "second")),
              "missing failure tails")
        guest = out / "bundle-ppc-guest-1.json"
        path = out / "bundle-host.json"
        bundle = json.loads(path.read_text())
        payload = json.loads(guest.read_text())
        record, = payload["records"]
        isolated = root / "isolated"
        isolated.mkdir()
        isolated_args = SimpleNamespace(**(vars(args) | {"output": isolated}))
        for records, host_records, code, reason in [
                ([record], [], 0, "PASS"),
                ([], [record], 2, "misplaced"), ([], [], 1, "missing row"),
                ([record, record], [], 2, "duplicate")]:
            (isolated / guest.name).write_text(json.dumps(dict(payload, records=records)))
            (isolated / path.name).write_text(json.dumps(dict(bundle, records=host_records)))
            with redirect_stdout(io.StringIO()) as log:
                check(collect(plan[-1:], isolated_args, identity) == code and reason in log.getvalue(),
                      f"collection failed to diagnose {reason}")
        bundle["records"][-1]["status"] = "REUSED"
        path.write_text(json.dumps(bundle))
        check(collect(plan, args, identity) == 2, "REUSED must be rejected")
        path.unlink()
        check(collect(plan, args, identity) == 1, "missing bundle must block collection")
        summary = json.loads((out / "summary.json").read_text())
        check(summary["rows"][0]["status"] == "NOT_RUN", "missing result must be NOT_RUN")
        row, cpu, cfg = plan[0]
        row.update(environment="linux-x86-cross")
        args.bundle = "host"
        (out / "bundle-ppc-net-1.json").unlink()
        (out / "bundle-ppc-guest-1.json").unlink()
        row.update(environment="qemu-ppc-net")
        import socket
        def which(tool):
            return None if Path(tool).name in ("qemu-system-ppc", "powerpc-elf-gcc") else str(tool)
        # Model a complete cross installation on hosts without a PPC toolchain.
        def open_prerequisite(path, mode="r", **kwargs):
            if mode == "rb":
                return io.BytesIO(b"x")
            return open(path, mode, **kwargs)

        with patch.object(Path, "open", open_prerequisite):
            with patch("shutil.which", side_effect=which), patch("socket.socket") as udp:
                try:
                    check_prerequisites([plan[0]], args, identity)
                except OSError as exc:
                    check(all(name in str(exc) for name in ("qemu-system-ppc", "powerpc-elf-gcc")),
                          "missing prerequisites incomplete")
                else:
                    raise Failure("missing prerequisites accepted")
                with redirect_stdout(io.StringIO()) as report:
                    check(collect([plan[0]], args, identity) == 2, "missing prerequisites accepted")
                check(all(name in report.getvalue() for name in ("qemu-system-ppc", "powerpc-elf-gcc")),
                      "missing prerequisites incomplete")
                udp.assert_called_once_with(socket.AF_INET, socket.SOCK_DGRAM)
            with patch("shutil.which", return_value="tool"), patch("socket.socket", side_effect=OSError):
                try:
                    check_prerequisites([plan[0]], args, identity)
                except OSError as exc:
                    check(str(exc) == "loopback UDP bind (AF_INET)", "loopback-only prerequisite")
                else:
                    raise Failure("missing loopback accepted")
                row.update(environment="qemu-ppc")
                check_prerequisites([plan[0]], args, identity)

        row.update(deferred=dict(ledger="fixture-approved", config=cfg, gates=["main"]))
        run_bundle(source, [plan[0]], args, {}, identity)
        check(collect([plan[0]], args, identity) == 0, "approved deferral was rejected")
        del row["deferred"]
        check(collect([plan[0]], args, identity) == 2, "unapproved deferral was accepted")
        row.update(gates=["push"])
        run_bundle(source, [plan[0]], args, {}, identity)
        check(collect([plan[0]], args, identity) == 0, "gate exemption was rejected")
        check(json.loads((out / "summary.json").read_text())["rows"][0]["status"] == "NOT_APPLICABLE",
              "gate exemption missing")

        args.mutate = True
        row.update(environment="python", gates=["main"])
        (source / "flag").write_text("good")
        (bodies / "first.py").write_text(
            "import os, sys\nfrom pathlib import Path\n"
            "if sys.argv[-1] == 'verify':\n"
            "    work = Path(os.environ['OS32_VERIFY_OUT'])\n"
            "    assert work.parent == Path.cwd() and not list(work.iterdir())\n"
            "    flag = Path('flag').read_text()\n"
            "    case = Path('evidence/7450/boot')\n"
            "    case.mkdir(parents=True)\n"
            "    (case / 'serial.log').write_text(flag * 300000)\n"
            "    print(flag + ' diagnostic')\n"
            "    sys.exit(int(flag != 'good'))\n")
        row["mutations"] = [dict(id=value, config=cfg, replace="flag", old="good", new=value,
                                 fail=value + " diagnostic" if value != "unexpected_failure" else "absent")
                            for value in ("expected", "second_red", "third_red", "unexpected_failure")]
        args.mutation_jobs = 2
        row["parallel_mutations"] = True
        run_bundle(source, [plan[0]], args, {}, identity)
        check(collect([plan[0]], args, identity) == 1, "undetected mutation accepted")
        item = json.loads((out / "summary.json").read_text())["rows"][0]
        log = (out / item["log"]).read_text()
        expected = [(m["id"], "UNDETECTED" if m["id"] == "unexpected_failure" else "RED")
                    for m in row["mutations"]]
        check([(mid, outcome["result"]) for mid, outcome in item["mutations"].items()] == expected
              and [line for line in log.splitlines() if line.endswith((" RED", " UNDETECTED"))]
              == [f"{mid} {result}" for mid, result in expected], "mutation outcome order")
        check("expected diagnostic" not in log and "unexpected_failure diagnostic" in log,
              "expected RED forwarded")
        expected_log = ["good diagnostic"]
        for mid, result in expected:
            if result == "UNDETECTED":
                expected_log.append(f"{mid} diagnostic")
            expected_log.append(f"{mid} {result}")
        check(log.splitlines() == expected_log + ["build and verify passed"], "mutation outcome order")
        dest = out / "evidence/first/test"
        check({p.name for p in dest.iterdir()} == {"unexpected_failure"}, "failure evidence selection")
        case = dest / "unexpected_failure/7450/boot"
        check((case / "serial.log").read_bytes() == (b"unexpected_failure" * 300000)[:256 * 1024]
              and json.loads((case / "manifest.json").read_text())["truncated_bytes"]["serial.log"] > 0
              and item["mutations"]["unexpected_failure"]["reason"] == "unexpected_failure diagnostic",
              "failure evidence or reason missing")
        workflow = yaml.safe_load(Path(".github/workflows/restructure-check-bundle.yml").read_text())
        verify_x86_workflow(workflow)
        verify_x86_ci(root)
        uploads = [step["with"]["path"].splitlines() for job in workflow["jobs"].values()
                   for step in job["steps"] if step.get("uses", "").startswith("actions/upload-artifact@")]
        check(["${{ steps.temp.outputs.dir }}/results/bundle-*.json", "${{ steps.run_checks.outputs.failure_logs }}",
               "${{ steps.temp.outputs.dir }}/results/evidence/"] in uploads,
              "failure evidence upload missing")

    # Finish the independent runner checks before the expensive selection checks.
    verify_selection()


if __name__ == "__main__":
    main(lambda config: None, verify)
