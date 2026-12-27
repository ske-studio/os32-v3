/* Adapt the common address-space owner to the entry store contract. */
static int exec_entry_store(void *owner, u32 va, const void *src, u32 bytes)
{
    return app_store(owner, va, src, bytes);
}

static int exec_import_error(const char *path, const char *why)
{
    shell_print("Error loading ", ATTR_RED);
    shell_print(path, ATTR_RED);
    shell_print(": ", ATTR_RED);
    shell_print(why, ATTR_RED);
    shell_print("\n", ATTR_RED);
    return EXEC_ERR_GENERAL;
}

static int exec_read_imports(const char *path, const OS32Header *hdr,
                             struct exec_imports *im, u32 *stack_top)
{
    u8 wire[32];
    int fd = vfs_open(path, 0);
    if (fd < 0) return exec_import_error(path, "cannot open");
    if (vfs_seek(fd, OS32X_HDR_SIZE + hdr->text_size, 0) < 0 ||
        vfs_read_fd(fd, wire, 12) != 12 || kstrncmp((const char *)wire, "OSLK", 4) ||
        le32_rd(wire + 8)) goto invalid;
    im->count = le32_rd(wire + 4);
    if (!im->count || im->count > hdr->text_size / sizeof(OS32Import)) goto invalid;
    im->items = kmalloc(im->count * sizeof(*im->items));
    if (!im->items) {
        vfs_close(fd);
        return exec_import_error(path, "out of memory");
    }
    for (u32 i = 0; i < im->count; i++) {
        OS32Import *decl = &im->items[i].decl;
        if (vfs_read_fd(fd, wire, sizeof(wire)) != sizeof(wire) || wire[23]) goto invalid;
        kmemcpy(decl->name, wire, 24);
        decl->version = le32_rd(wire + 24);
        decl->base = le32_rd(wire + 28); /* Offset of the application's base word. */
        if (decl->base < hdr->code_size || decl->base > hdr->text_size - 4) goto invalid;
    }
    vfs_close(fd);
    for (u32 i = 0; i < im->count; i++) {
        struct exec_import *item = &im->items[i];
        const char *why;
        if (exec_shlib_acquire(item->decl.name, item->decl.version, ring3_wait_pending,
                               &item->lib, &why)) {
            char file[sizeof(SYS_SHLIB_DIR ".shlib") + 24] = SYS_SHLIB_DIR;
            kstrcat(file, item->decl.name);
            kstrcat(file, ".shlib");
            return exec_import_error(file, why);
        }
        if (*stack_top > item->lib->base) *stack_top = item->lib->base;
    }
    return 0;
invalid:
    vfs_close(fd);
    return EXEC_ERR_INVALID;
}

/* Image launch, context handoff and entry. Included by exec.c. */
/* ======================================================================== */
/*  exec_launch — 外部プログラムのロードと実行 (exec_run / exec_start の実体) */
/*                                                                          */
/*  gui = 0: 従来の exec_run。子が終わるまで呼び出し元を塞ぐ。               */
/*  gui = 1: K5b の exec_start。子が最初の OP_WAIT で park した時点でも戻る。 */
/*                                                                          */
/*  違いは **どこで longjmp を受けるか** の 1 点だけで、ロードもレイアウトも  */
/*  共通。仮想レイアウト (app.ld / memmap.h の RING3_*) は 1 バイトも         */
/*  動かない (I12/I13) — 動いたのは「物理をどこから取るか」だけ。            */
/* ======================================================================== */
static int exec_launch_image(const char *cmdline, int gui_arg, int line_edit, struct exec_imports *im)
{
    if (exec_font_guard_active()) return OS32_ERR_BUSY;
    if (exec_legacy_lowmap_busy()) return EXEC_ERR_INVALID;
    if (exec_legacy_pinned()) return EXEC_ERR_INVALID;
    /* longjmp 復帰側で読む gui。caller_context は setjmp 前の値から不変。
     * volatile でフレーム上に固定する
     * — レジスタに置かれると longjmp で失われる (他は全部グローバルで判断)。 */
    volatile int gui = gui_arg;
    u32 load_base;
    u32 max_size;
    u32 stack_top;
    u32 guard_a, guard_b;
    u32 exec_heap_base, exec_heap_size;
    u32 sbrk_end;            /* 実際に物理を張る sbrk の上端 (= sbrk 上限) */
    u32 stack_size = MEM_EXEC_STACK_SIZE;
    int is_shell;
    int launcher_id;
    int id;
    u32 need_pages;

    u8 *load_addr;
    OS32Header decoded_hdr, *hdr = &decoded_hdr;
    int sz;
    u32 text_sz, bss_sz, heap_sz, entry_off;
    u32 entry;
    AppSlot *ctx;
    int want_ring3 = 0;      /* 常駐シェル以外は CPL=3 */

    char path[VFS_MAX_PATH];
    /* 解決済みのパス。ヘッダを先に 1 ページ読むので、本体の読み込みでは
     * 同じ探索をやり直さずこちらを使う (探索でヒットした綴りを保つ)。 */
    char resolved[VFS_MAX_PATH];
    /* ヘッダだけを先に読むカーネル側バッファ。本体を読む先の物理は、
     * ヘッダの text_size / bss_size / heap_size を見るまで決まらない
     * (D1 の「起動時の順序」手順 2)。 */
    u8 hdrbuf[OS32X_HDR_SIZE];
    u32 launcher_pd = paging_current_cr3();
    int launch_cmd_len = 0, launch_read_failed = 0;
    while (launch_read_byte(launcher_pd, cmdline + launch_cmd_len, &launch_read_failed)) {
        if ((u32)launch_cmd_len == S32_MAX) return EXEC_ERR_INVALID;
        launch_cmd_len++;
    }
    if (launch_read_failed) {
        shell_print("Error: unreadable launch command\n", ATTR_RED);
        return EXEC_ERR_INVALID;
    }
    const char *p = cmdline;
    int i = 0;

    launcher_id = appslot_cur();
    is_shell = (exec_nest_level == 0);
    if (is_shell) g_layout_reject = 0;   /* 0 段の起動ごとに消す (子では触らない) */

    id = APP_ID_SHELL;

    /* コマンドラインからパスを抽出。**切り詰めない** (票 TASK_VFS_FD_PATH
     * v3 の追記): 以前は 255 バイトで切って、切った名前の別のプログラムを
     * 起動し得た。収まらなければ「見つからない」と同じ戻り方で断る。 */
    while (*p == ' ') p++;
    while (*p && *p != ' ' && i < (int)sizeof(path) - 1) {
        path[i++] = *p++;
    }
    path[i] = '\0';
    if (*p && *p != ' ') {
        shell_print("Error: command name too long\n", ATTR_RED);
        return EXEC_ERR_NOT_FOUND;
    }

    /* ====== Level に応じたメモリレイアウト決定 ====== */
    if (is_shell) {
        /* 常駐シェル: 専用のシェル帯。 */
        load_base = MEM_SHELL_LOAD_ADDR;
        max_size  = MEM_DMA_POOL_BASE - MEM_SHELL_LOAD_ADDR;
        guard_a   = 0;
    } else {
        load_base = MEM_EXEC_LOAD_ADDR;
        stack_top = MEM_APP_STACK_TOP;
        guard_a = guard_b = sbrk_end = exec_heap_base = exec_heap_size = 0;
        max_size = MEM_EXEC_HEAP_BASE - load_base;

    }

    load_addr = (u8 *)load_base;

    /* ====== ヘッダだけ先読み (master CR3、カーネルバッファ) ======
     * 現行のように全部読んでから枚数を決めることはできない — 読む先の
     * 物理がまだ無いため (D1 の手順 2)。 */
    kstrncpy(resolved, path, VFS_MAX_PATH);
    sz = vfs_read(resolved, hdrbuf, (int)sizeof(hdrbuf));

    /* フォールバック: パスにスラッシュがない場合、標準ディレクトリを順に検索 */
    /* 注意: SYS_DEFAULT_PATH (config.h) と整合させること */
    if (sz <= 0) {
        int has_slash = 0;
        int pi;
        for (pi = 0; path[pi]; pi++) {
            if (path[pi] == '/') { has_slash = 1; break; }
        }
        if (!has_slash) {
            static const char *search_dirs[] = {
                "/bin/", "/sbin/", "/usr/bin/", (const char *)0
            };
            int di;
            for (di = 0; search_dirs[di]; di++) {
                /* 連結が溢れる候補は切り詰めて試さない (別の名前になる) */
                if (kstrlen(search_dirs[di]) + kstrlen(path) + 1 > VFS_MAX_PATH)
                    continue;
                kstrncpy(resolved, search_dirs[di], VFS_MAX_PATH);
                kstrncat(resolved, path, VFS_MAX_PATH);
                sz = vfs_read(resolved, hdrbuf, (int)sizeof(hdrbuf));
                if (sz > 0) break;
            }
        }
    }

    if (sz <= 0) {
        return EXEC_ERR_NOT_FOUND;
    }

    int decode_rc = os32x_decode(hdr, hdrbuf, (u32)sz);

    /* ---- KAPI データ欄の配置の照合 (票 TASK_KAPI_DATA_FIELDS、ヘッダ v3) ----
     * v62 以前のバイナリはデータ欄 (sbrk_heap_limit / shm_base) を別の
     * オフセットで読む。走らせると malloc が全部 ENOMEM になったり共有メモリの
     * 番地を取り違えたりするので、**常駐シェルも含めて**ここで断る
     * (シェルの停止と案内は kernel.c が exec_layout_rejected() を見て出す)。 */
    {
        int lrc = decode_rc != OS32X_LAYOUT_OK ? decode_rc :
                  os32x_layout_check(hdr, (u32)sz, (u32)KAPI_DATA_FIELDS_OFF);
        if (lrc != OS32X_LAYOUT_OK) {
            if (lrc == OS32X_LAYOUT_MIN_API) {
                if (is_shell) g_layout_reject = EXEC_REJECT_MIN_API;
                console_printf(ATTR_YELLOW, "[exec] %s: requires KAPI %u, kernel %u; update kernel\n",
                               path, hdr->min_api_ver, (u32)KAPI_VERSION);
                return EXEC_ERR_INVALID;
            }
            if (is_shell) g_layout_reject = 1;
            console_printf(ATTR_YELLOW, "[exec] %s: %s (bin=%x kernel=%x)\n", path,
                    os32x_layout_reason(lrc),
                    lrc == OS32X_LAYOUT_ABI ? hdr->kapi_abi_generation :
                    lrc == OS32X_LAYOUT_MISMATCH ? hdr->kapi_data_off : 0u,
                    lrc == OS32X_LAYOUT_ABI ? (u32)OS32_KAPI_ABI_GENERATION :
                    (u32)KAPI_DATA_FIELDS_OFF);
            shell_print(os32x_layout_reason(lrc), ATTR_RED);
            shell_print("; rebuild required\n", ATTR_RED);
            return EXEC_ERR_INVALID;
        }
    }

    {
        const char *reason = exec_image_reject_reason(hdr, is_shell, load_base, max_size);
        if (reason) {
            if (is_shell) g_layout_reject = 1;
            shell_print(reason, ATTR_RED);
            return EXEC_ERR_INVALID;
        }
    }
    text_sz   = hdr->text_size;
    bss_sz    = hdr->bss_size;
    heap_sz   = hdr->heap_size;
    entry_off = hdr->entry_offset;

    /* ---- CUI 専用の宣言 (票 T8-2、受入 F5 の不合格を受けて) ----
     * `--cpl0` の砦 (下) は CPL=0 のプログラムしか捕まえない。v86.bin は
     * flags 0x0 の **CPL=3** プログラムで、V86 へは KAPI (v86_*) を通して
     * カーネル側から入るので素通りしていた。OS32X_FLAG_CUI_ONLY
     * (mkos32x --cui-only / app.conf の 4 列目 `cui`) を見て、GUI からの
     * 起動 (exec_start) だけをここで断つ。CUI の exec_run は無変更。
     * 帯も池もまだ 1 つも動かしていない位置に置くこと。 */
    if (!is_shell && appslot_cui_only_admit(gui, hdr->flags) < 0) {
        shell_print("Error: cui only - run this from CUI mode\n", ATTR_RED);
        return OS32_ERR_INVAL;
    }

    want_ring3 = !is_shell;
    if (want_ring3) {
        if (hdr->shlib_protocol) {
            int rc = exec_read_imports(resolved, hdr, im, &stack_top);
            if (rc) return rc;
        }
        if (exec_stack_bytes(stack_top, hdr->stack_size, (u32)launch_cmd_len, &stack_size))
            return EXEC_ERR_INVALID;
        guard_b = stack_top - stack_size - PAGE_SIZE;
    }

    if (!is_shell) {
        /* USER 初期量: libc は BSS 端の端数 + 1 page、exec_heap は最低 64KiB。 */
        exec_heap_base = MEM_EXEC_HEAP_BASE;
        exec_heap_size = MEM_EXEC_HEAP_MIN;
        if (heap_sz) {
            if (heap_sz > guard_b - exec_heap_base) return EXEC_ERR_NOMEM;
            exec_heap_size = PAGE_ALIGN_UP(heap_sz);
            if (exec_heap_size < MEM_EXEC_HEAP_MIN) exec_heap_size = MEM_EXEC_HEAP_MIN;
        }
        sbrk_end = PAGE_ALIGN_UP(load_base + text_sz + bss_sz) + PAGE_SIZE;
        guard_a = sbrk_end;
        /* 加算と必要ページの算出より先に VA を検査する。 */
        if (sbrk_end + PAGE_SIZE > exec_heap_base || exec_heap_size > guard_b - exec_heap_base)
            return EXEC_ERR_NOMEM;
    } else {
        struct shell_extent se;
        if (shell_extent_layout(text_sz, bss_sz, heap_sz, &se))
            return EXEC_ERR_NOMEM;
        if (shell_extent_claim(se.shift)) {
            shell_print("Error: not enough memory for resident shell\n", ATTR_RED);
            return EXEC_ERR_NOMEM;
        }
        sbrk_end = exec_heap_base = se.base;
        exec_heap_size = se.heap_size;
        stack_top = MEM_SHELL_STACK_TOP + se.shift;
        guard_b = MEM_SHELL_GUARD + se.shift;
    }

    /* ======== 物理の勘定 (D5)。入らなければ拒否、切り詰めない ======== */
    need_pages = 0;
    if (want_ring3) {
        need_pages = exec_ring3_pages(load_base, sbrk_end, exec_heap_size, stack_top, stack_size, im);
        if (need_pages > pgalloc_free_pages()) {
            shell_print("[DBG] NOMEM: need pages=", ATTR_WHITE);
            shell_print_dec(need_pages, ATTR_WHITE);
            shell_print(" free=", ATTR_WHITE);
            shell_print_dec(pgalloc_free_pages(), ATTR_WHITE);
            shell_print("\n", ATTR_WHITE);
            return EXEC_ERR_NOMEM;
        }
    }

    /* ======== 起動元のヒープ使用量を控える (I7) ========
     * ここから先の失敗 (exec_launch_abort) は起動元の状態を戻すので、
     * **失敗しうる操作より前に**控えておく。後ろに置くと、巻き戻しが
     * 古い exec_heap_used で起動元のヒープ管理変数を上書きする。 */
    if (!is_shell) {
        id = appslot_start_reserve(gui);
        if (id < 0) return id;
        exec_heap_save_state(&appslot_at(launcher_id)->exec_heap_used);
    }

    /* ======== スロットに諸元を書く (まだ commit しない) ======== */
    ctx = appslot_at(id);
    if (is_shell) appslot_shell_reserve_generation();
    ctx->load_addr = load_base;
    ctx->stack_top = stack_top;
    ctx->stack_size = stack_size;
    ctx->stack_base = stack_top - stack_size;
    ctx->guard_a = guard_a;
    ctx->guard_b = guard_b;
    ctx->exec_heap_base = exec_heap_base;
    ctx->exec_heap_size = exec_heap_size;
    ctx->exec_heap_used = 0;
    ctx->sbrk_heap_limit = sbrk_end;
    ctx->cpl3 = 0;
    ctx->disk_write_authorized = exec_disk_write_path_allowed(resolved);
    /* 票 T8 D1a: 全画面 GFX の宣言 (OS32X_FLAG_GFX) を見るのは gfx_init を
     * 呼ばれた瞬間なので、起動時にヘッダの flags を控えておく。 */
    ctx->hdr_flags = hdr->flags;
    ctx->band_top = MEM_APP_STACK_TOP;
    ctx->band_pdes = MEM_APP_BAND_MAX_PDES;
    ctx->pages = need_pages;

    /* ======== CPL=3: アドレス空間と per-app 物理 (D1) ======== */
    if (want_ring3) {
        u32 as_owner;

        /* AS owner は AS 作成の直前に取り、struct addrspace に持つ
         * (TASK_T1_LEDGER §4-8)。返却は exec_teardown_app。 */
        if (!ledger_owner_new(LEDGER_KIND_AS, (u32)id, "app", &as_owner)) {
            shell_print("Error: ring3 addrspace create failed\n", ATTR_RED);
            appslot_start_release(id);
            return EXEC_ERR_NOMEM;
        }
        paging_load_cr3(paging_kernel_pd_phys());
        ctx->as = kmalloc(sizeof(*ctx->as));
        if (!ctx->as || paging_addrspace_create_lease(ctx->as, as_owner) != 0) {
            if (ctx->as) kfree(ctx->as);
            ctx->as = 0;
            (void)ledger_owner_retire(as_owner);
            appslot_start_release(id);
            exec_restore_context(launcher_id);
            return EXEC_ERR_NOMEM;
        }
        ctx->cpl3 = 1;
        appmem_init(ctx->as, load_base + text_sz + bss_sz, sbrk_end,
                    exec_heap_base + exec_heap_size, ctx->guard_b);

        /* 3 領域を per-app 物理で張る。連続が取れなければページ単位へ倒す
         * (D10 の断片化の申し送り)。ガードは張らない = 非 present のまま。 */
        if (app_map_region(ctx->as, load_base, sbrk_end) != 0 ||
            app_map_region(ctx->as, exec_heap_base,
                           exec_heap_base + exec_heap_size) != 0 ||
            app_map_region(ctx->as, ctx->stack_base, ctx->stack_top) != 0) {
            shell_print("Error: out of physical memory for app\n", ATTR_RED);
            return exec_launch_abort(launcher_id, id, EXEC_ERR_NOMEM);
        }

        if (exec_attach_libraries(ctx->as, im) < 0) {
            shell_print("Error: shlib data attach failed (out of memory)\n", ATTR_RED);
            return exec_launch_abort(launcher_id, id, EXEC_ERR_NOMEM);
        }
    }

    /* ======== setjmp — この ID の呼び出し元へ帰る点 ======== */
    volatile int fp_depth = exec_nest_level;
#ifdef WORK_TIME_DIAG
    volatile u32 io_parent_depth = 0;
#endif
    volatile Ring3CallContext caller_context;
    ring3_context_save(&caller_context);
    if (exec_setjmp(ctx->jmpbuf) != 0) {
        ring3_context_clear();
        /* ======== longjmp復帰ポイント ========
         * ローカル変数は当てにできない (setjmp 後に書き換わったものが
         * 復帰側では読めない)。caller_context は setjmp 前から不変。
         * io_parent_depth は volatile で子 commit 後の深さを保持する。
         *
         * フォルト経由の復帰では例外ゲートが IF をクリアしたまま longjmp
         * してくる (exec_longjmp は EFLAGS を復元しない)。呼び出し元は常に
         * 割り込み有効で動いているので、ここで無条件に開けてよい。 */
        exec_pending_finish();
        arch_fp_restore(&fp_parent[fp_depth]);
        ring3_context_restore(&caller_context);
        _enable();
#ifdef WORK_TIME_DIAG
        io_syscall_resume(launcher_id, io_parent_depth); /* IO_SYSCALL_PARENT */
#endif
        /* 畳み (終了 / fault / CTRL+STOP) も park も、戻す作業は
         * exec_exit / exec_pending_finish / exec_park で済んでいる。 */
        if (g_longjmp_reason == EXEC_LJ_PARK) {
            return g_longjmp_id;      /* app_id (2〜5) — まだ生きている */
        }
        return gui ? 0 : exec_exit_status;
    }

    entry = (u32)(load_addr + entry_off);

    int image_rc = exec_load_image(ctx, resolved, hdr);
    if (image_rc) return exec_launch_abort(launcher_id, id, image_rc);
    for (u32 i = 0; i < im->count; i++) {
        const struct exec_import *item = &im->items[i];
        if (app_store(ctx, load_base + item->decl.base, &item->lib->base, sizeof(u32)))
            return exec_launch_abort(launcher_id, id, EXEC_ERR_INVALID);
    }
    if (want_ring3 && paging_addrspace_protect_code_ro(ctx->as, load_base,
                                                      load_base + hdr->code_size))
        return exec_launch_abort(launcher_id, id, EXEC_ERR_INVALID);

    /* 常駐 CRT と USER の sbrk 上限を公開する。 */
    kapi->sbrk_heap_limit = sbrk_end;
    {
        u32 argv_addr;
        struct exec_entry_args args;

        int argc = exec_build_argv(ctx, launcher_pd, cmdline, launch_cmd_len, &argv_addr);
        if (argc < 0) return exec_launch_abort(launcher_id, id, argc);
        args.argc = (u32)argc;
        args.argv = argv_addr;
        args.api = (u32)kapi;
        args.aux = is_shell ? (u32)(uptr)&g_shell_service : 0;
        if (want_ring3) {
            ((u32 *)ring3_tramp_page)[KAPI_DATA_IDX_SBRK_HEAP_LIMIT] = sbrk_end;
            ((u32 *)ring3_tramp_page)[KAPI_DATA_IDX_SHM_BASE] = kapi->shm_base;
            args.api = ring3_tramp_page;
            g_cur_app = ctx;
        }
        if (arch_entry_prepare(&ctx->entry, argv_addr, entry, want_ring3,
                               &args, exec_entry_store, ctx))
            return exec_launch_abort(launcher_id, id, EXEC_ERR_INVALID);
        /* The heap header needs its user VA; switch only after image and argv. */
        if (want_ring3) paging_load_cr3(ctx->as->pd_phys);
        if (want_ring3) exec_heap_user_init(ctx->as);
        else if (exec_heap_size) exec_heap_init_at(exec_heap_base, exec_heap_size);

        if (want_ring3) exec_selftest_run_audit("AS-launch");

        int initial_gui = is_shell && kstrcmp(resolved, SYS_GSHELL_BIN) == 0;
        u32 context = initial_gui ? INPUT_CONTEXT_GUI :
                      is_shell && line_edit ? INPUT_CONTEXT_LINE_EDIT : INPUT_CONTEXT_RUNNING;
        int rc = exec_enter_prepared(ctx, id, launcher_id, gui, context,
                                     text_sz
#ifdef WORK_TIME_DIAG
                                     , &io_parent_depth
#endif
                                     );
        if (rc) return exec_launch_abort(launcher_id, id, rc);
        /* CPL=0 プログラムから普通に戻ってきた = 正常終了 (§1 事実 15)。 */
        exec_exit(EXEC_SUCCESS, EXEC_KIND_EXITED);
    }

    return EXEC_SUCCESS;
}

static int exec_launch(const char *cmdline, int gui_arg, int line_edit)
{
    struct exec_imports im = {0};
    int shell = exec_nest_level == 0;
    int rc = exec_launch_image(cmdline, gui_arg, line_edit, &im);
    kfree(im.items);
    exec_shlib_release_unused();
    if (shell) shell_extent_release();
    return rc;
}
