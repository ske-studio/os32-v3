%include "boot/memmap_defs.inc"
%include "boot/pc98_defs.inc"
%include "boot/realmode_defs.inc"
%include "boot/gdt_defs.inc"
%include "boot/hex_defs.inc"
%include "boot/boot_probe.inc"

;; ============================================================
;; loader_hdd_new.asm — OS32 HDD 新ローダー (ext2 + LZ4)
;;
;; boot_hdd.asm (IPL) により 0000:8000 にロードされ実行開始。
;; PM移行後、Cのboot_main()を呼び出してext2からvmkernel.lz4を
;; 読み込み→LZ4展開し、カーネルにジャンプする。
;;
;; 入力 (IPLからレジスタ渡し):
;;   AL = DA/UA, AH = ヘッド数, BL = セクタ/トラック
;;
;; メモリマップ:
;;   0x7C00 から下  実モードのスタック
;;   0x7E00-0x7E3F  ブート情報域 (sys/include/bootinfo.h v2、kernel_main が写す)
;;   0x7F00-0x7F11  パラメータ受け渡し (16bit→32bit、+16/+17 は読みの CF/AH)
;;   0x8000-0x9FFF  ローダー自身 (8KB)
;;   0x10000-       vmkernel.lz4 一時読み込み先
;;   0x100000       カーネル展開先
;;   0x9FFFC        PM スタック頂上
;; ============================================================

cpu 386

; HDD-only GDT entries (not the kernel user/TSS selectors).
BOOT_PM16_CS EQU 0x18
BOOT_RM_DS EQU 0x20
; cdecl arguments: saved EBP + return address precede the first word.
READ_ARG_LBA EQU 8
READ_ARG_BUF EQU 12
PRINT_ARG_TVRAM EQU 8
PRINT_ARG_MSG EQU 12

;; 16bit→32bit パラメータ受け渡し用の固定アドレス
;; (ELFシンボル参照を16bitコードで回避するため)
PARAM_AREA      EQU     MEM_BOOT_BIOS_PARAM_BASE
PARAM_DA_OFF    EQU     0       ;; 7F00h
PARAM_HEADS_OFF EQU     1       ;; 7F01h
PARAM_SPT_OFF   EQU     2       ;; 7F02h
PARAM_CYL_OFF   EQU     4       ;; 7F04h
PARAM_HEAD_OFF  EQU     6       ;; 7F06h
PARAM_SEC_OFF   EQU     7       ;; 7F07h
PARAM_BUF_SEG   EQU     8       ;; 7F08h
PARAM_BUF_OFF_16 EQU    10      ;; 7F0Ah
PARAM_RET_EIP   EQU     12      ;; 7F0Ch
PARAM_ST_CF     EQU     16      ;; 7F10h  直前の INT 1Bh 読みの CF (0/1)
PARAM_ST_AH     EQU     17      ;; 7F11h  同 AH (状態)

;; ブート情報域 (0x7E00) の番地とオフセット。正典は sys/include/bootinfo.h。
%include "boot/bootinfo.inc"

section .text

;; ============================================================
;; 16bit エントリ (リアルモード)
;; -f elf32 のデフォルトは bits 32 なので明示的に bits 16 が必要
;; ============================================================
bits 16

global loader_entry
loader_entry:
        ;; IPLからのジオメトリ情報を固定アドレスに保存
        ;; (CS=0, DS未初期化なので cs: オーバーライド使用)
        mov     [cs:PARAM_AREA + PARAM_DA_OFF], al
        mov     [cs:PARAM_AREA + PARAM_HEADS_OFF], ah
        mov     [cs:PARAM_AREA + PARAM_SPT_OFF], bl

        ;; セグメント初期化
        xor     ax, ax
        mov     ds, ax
        mov     ss, ax
        mov     sp, MEM_BOOT_RM_STACK_TOP

        ;; ============================================================
        ;; ブート情報域 (票 TASK_HDD_INSTALL 段 0 / N2)。
        ;; **まず無効 (magic 0) にしてから** IPL から受けた DA に
        ;; INT 1Bh AH=84h。記録は DA の下位 1 ビットの位置
        ;; (80h → drive[0]、81h → drive[1])。問い合わせない方は queried 0。
        ;; ============================================================
        sti
        mov     al, BOOTINFO_SRC_HDD
        call    bi_clear
        mov     al, [PARAM_AREA + PARAM_DA_OFF]
        mov     si, MEM_BOOTINFO_BASE + BI_OFF_DRIVE0
        test    al, 1
        jz      .bi_slot
        add     si, BI_DRIVE_SIZE
.bi_slot:
        push    si
        call    bi_sense
        pop     si
        call    bi_seal

        ;; IPL に焼いた幾何 (heads/SPT) と BIOS の答えが違えば止まる
        ;; (IPL の値の陳腐化。違う幾何で読み進めると別のセクタを読む)。
        ;; AH=84h が使えない答えなら比べられないので、警告だけ出して進む。
        cmp     byte [si + BI_DRV_VALID], 1
        jne     .geo_unknown
        mov     al, [si + BI_DRV_DH]
        cmp     al, [PARAM_AREA + PARAM_HEADS_OFF]
        jne     .geo_mismatch
        mov     al, [si + BI_DRV_DL]
        cmp     al, [PARAM_AREA + PARAM_SPT_OFF]
        jne     .geo_mismatch
        jmp     .geo_ok

.geo_unknown:
        mov     ax, (TVRAM_CHAR_BASE >> RM_SEGMENT_SHIFT)
        mov     es, ax
        mov     di, 7 * TVRAM_BPR  ;; 7 行目 (PM の表示は 5 行目まで)
        mov     si, msg_geo_unknown
        call    rm_print
        xor     ax, ax
        mov     es, ax
        jmp     .geo_ok

.geo_mismatch:
        ;; "HDD geom mismatch: IPL H/S=hh/ss BIOS H/S=hh/ss" を出して止まる
        push    si
        mov     ax, (TVRAM_CHAR_BASE >> RM_SEGMENT_SHIFT)
        mov     es, ax
        mov     di, 6 * TVRAM_BPR  ;; 6 行目
        mov     si, msg_geo_mis1
        call    rm_print
        mov     al, [PARAM_AREA + PARAM_HEADS_OFF]
        call    rm_hex8
        mov     si, msg_slash
        call    rm_print
        mov     al, [PARAM_AREA + PARAM_SPT_OFF]
        call    rm_hex8
        mov     si, msg_geo_mis2
        call    rm_print
        pop     si
        push    si
        mov     al, [si + BI_DRV_DH]
        call    rm_hex8
        mov     si, msg_slash
        call    rm_print
        pop     si
        mov     al, [si + BI_DRV_DL]
        call    rm_hex8
        cli
.geo_halt:
        hlt
        jmp     .geo_halt

.geo_ok:

        ;; A20 ゲート有効化 (PC-98: ポート 0xF2)
        mov     al, CPU_A20_ENABLE
        out     CPU_A20_PORT, al

        ;; 割り込み・NMI 禁止
        cli
        xor     al, al
        out     NMI_RESET, al

        ;; GDT ロード (インラインGDT — ELFシンボル参照を回避)
        ;; CS=0なのでGDTの線形アドレス = GDTのオフセットアドレス
        ;; gdtr16 は 0x8000 以降のどこかに配置されるが、
        ;; ここでは即値で計算して書き込む
        xor     eax, eax
        mov     ax, cs
        shl     eax, RM_SEGMENT_SHIFT  ;; CS ベースアドレス (= 0)
        add     eax, dword gdt16    ;; GDTの線形アドレス
        mov     [dword gdtr16_base], eax
        lgdt    [dword gdtr16]

        ;; PM 遷移
        mov     eax, cr0
        or      al, 1
        mov     cr0, eax

        ;; 32bit PM へ far jmp (手動エンコード)
        db      066h
        db      0EAh
        dd      pm_entry
        dw      GDT_KERNEL_CS

;; --- 16bitセクション内のインラインGDT ---
;; (bits 16 セクションに配置。リンカ配置アドレスは dword 参照で解決)
gdt16:
        dq      0
        ;; セレクタ 0x08: コード (base=0, limit=4GB, 32bit, Ring 0)
        dw      0FFFFh
        dw      0
        db      0
        db      09Ah
        db      0CFh
        db      0
        ;; セレクタ 0x10: データ (base=0, limit=4GB, 32bit, Ring 0)
        dw      0FFFFh
        dw      0
        db      0
        db      092h
        db      0CFh
        db      0
        ;; セレクタ 0x18: コード (base=0, limit=64KB, 16bit, Ring 0)
        dw      0FFFFh
        dw      0
        db      0
        db      09Ah
        db      0
        db      0
        ;; セレクタ 0x20: データ (base=0, limit=64KB, 16bit, Ring 0)
        dw      0FFFFh
        dw      0
        db      0
        db      092h
        db      0
        db      0
gdt16_end:
gdtr16:         dw      gdt16_end - gdt16 - 1
gdtr16_base:    dd      0

;; --- BIOS トランポリン (16bit PM -> RM -> BIOS -> PM) ---
pm16_trampoline:
        ;; 16bitデータセグメント (0x20)
        mov     ax, BOOT_RM_DS
        mov     ds, ax
        mov     es, ax
        mov     fs, ax
        mov     gs, ax
        mov     ss, ax
        
        ;; PEビットクリア
        mov     eax, cr0
        and     eax, ~1
        mov     cr0, eax
        
        ;; リアルモードへ far jmp
        jmp     0:rm_trampoline

rm_trampoline:
        ;; リアルモード (CS=0)
        xor     ax, ax
        mov     ds, ax
        mov     ss, ax
        sti
        
        ;; BIOSパラメータセット
        mov     al, [PARAM_AREA + PARAM_DA_OFF]
        mov     bx, BOOTINFO_SECLEN
        mov     cx, [PARAM_AREA + PARAM_CYL_OFF]
        mov     dh, [PARAM_AREA + PARAM_HEAD_OFF]
        mov     dl, [PARAM_AREA + PARAM_SEC_OFF]
        mov     es, [PARAM_AREA + PARAM_BUF_SEG]
        mov     bp, [PARAM_AREA + PARAM_BUF_OFF_16]
        
        mov     ah, BIOS_DISK_READ
        int     BIOS_INT_DISK
        ;; CF と AH を残す (PM 側の pm_read_sector が見て、失敗なら止まる。
        ;; F14 / Codex B9 — 以前は CF を見ずに読めたことにしていた)。
        ;; DS は BIOS が保存する。setc / mov はフラグを変えない順で。
        setc    byte [PARAM_AREA + PARAM_ST_CF]
        mov     [PARAM_AREA + PARAM_ST_AH], ah
        
        cli
        
        ;; PEビットセット
        mov     eax, cr0
        or      eax, 1
        mov     cr0, eax
        
        ;; 32bit PM へ far jmp
        db      066h
        db      0EAh
        dd      pm32_return_trampoline
        dw      GDT_KERNEL_CS

;; ============================================================
;; 実モードの表示 (ES = A000h、DI = TVRAM オフセット、SI = 文字列)
;; ============================================================
rm_print:
        push    ax
.loop:
        lodsb
        or      al, al
        jz      .done
        mov     ah, 0
        mov     es:[di], ax
        mov     byte es:[di + (TVRAM_ATTR_BASE - TVRAM_CHAR_BASE)], TATTR_WHITE
        add     di, TVRAM_CELL_BYTES
        jmp     .loop
.done:
        pop     ax
        ret

;; AL を 16 進 2 桁で出す (ES:DI、DI を進める)
rm_hex8:
        push    ax
        push    ax
        shr     al, HEX_NIBBLE_BITS
        call    .nib
        pop     ax
        and     al, HEX_DIGIT_MASK
        call    .nib
        pop     ax
        ret
.nib:
        and     al, HEX_DIGIT_MASK
        add     al, '0'
        cmp     al, '9'
        jbe     .put
        add     al, HEX_ALPHA_BIAS
.put:
        mov     ah, 0
        mov     es:[di], ax
        mov     byte es:[di + (TVRAM_ATTR_BASE - TVRAM_CHAR_BASE)], TATTR_WHITE
        add     di, TVRAM_CELL_BYTES
        ret

;; ブート情報域を書く手続き (bi_clear / bi_sense / bi_seal)。
;; FD ローダと同じ 1 つのファイル。
%include "boot/bootinfo_rm.inc"


;; ============================================================
;; 32bit PM コード
;; ============================================================
bits 32

pm_entry:
        ;; セグメントレジスタ初期化 (フラットモデル)
        mov     eax, GDT_KERNEL_DS
        mov     ds, ax
        mov     es, ax
        mov     fs, ax
        mov     gs, ax
        mov     ss, ax
        mov     esp, MEM_BOOT_STACK_TOP

        ;; 固定アドレスからパラメータを読み出してELFシンボルに保存
        mov     al, [PARAM_AREA + PARAM_DA_OFF]
        mov     [param_da], al
        mov     al, [PARAM_AREA + PARAM_HEADS_OFF]
        mov     [param_heads], al
        mov     al, [PARAM_AREA + PARAM_SPT_OFF]
        mov     [param_spt], al

        ;; 起動メッセージ
        mov     edi, TVRAM_CHAR_BASE
        mov     esi, msg_title
        call    pm_print

        ;; (IDE コントローラ初期化はBIOSに任せるため削除)

        ;; === BSS ゼロクリア (C言語の未初期化変数用) ===
        extern  __bss_start
        extern  __bss_end
        mov     edi, __bss_start
        mov     ecx, __bss_end
        sub     ecx, edi
        shr     ecx, 2           ;; バイト→DWORD
        xor     eax, eax
        rep     stosd

        ;; デバッグ: BSS OK
        mov     edi, TVRAM_CHAR_BASE + 2 * TVRAM_BPR
        mov     esi, msg_dbg05
        call    pm_print

        ;; パラメータを再設定 (BSS ゼロクリアで上書きされた場合)
        mov     al, [PARAM_AREA + PARAM_DA_OFF]
        mov     [param_da], al
        mov     al, [PARAM_AREA + PARAM_HEADS_OFF]
        mov     [param_heads], al
        mov     al, [PARAM_AREA + PARAM_SPT_OFF]
        mov     [param_spt], al


        ;; デバッグ: Cメイン呼び出し前
        mov     edi, TVRAM_CHAR_BASE + 3 * TVRAM_BPR
        mov     esi, msg_dbg1
        call    pm_print

        ;; === C メイン呼び出し ===
        extern  boot_main
        call    boot_main

        ;; デバッグ: boot_main戻り値をTVRAMに表示
        ;; EAXの値を16進1桁で表示 (0=成功, FD/FE/FF=エラー)
        push    eax
        mov     edi, TVRAM_CHAR_BASE + 4 * TVRAM_BPR
        mov     esi, msg_dbg2
        call    pm_print
        ;; 戻り値の下位ニブルを16進文字で表示
        pop     eax
        push    eax
        and     al, HEX_DIGIT_MASK
        add     al, '0'
        cmp     al, '9'
        jbe     .hex_ok
        add     al, HEX_ALPHA_BIAS  ;; 'A'-'9'-1
.hex_ok:
        mov     ah, 0
        mov     [edi], ax
        push    edi
        add     edi, (TVRAM_ATTR_BASE - TVRAM_CHAR_BASE)
        mov     byte [edi], TATTR_WHITE
        pop     edi

        pop     eax

        ;; エラー時 (EAX != 0) は停止
        or      eax, eax
        jnz     pm_halt

        ;; === メモリプロービング (1MB以上, 512KB刻み, 16MB上限) ===
        mov     esi, MEM_1MB
        mov     ecx, MEM_1MB / KIB  ;; 初期値 1024KB

probe_loop:
        mov     eax, [esi]
        mov     dword [esi], BOOT_PROBE_PATTERN_A
        cmp     dword [esi], BOOT_PROBE_PATTERN_A
        jne     probe_done
        mov     dword [esi], BOOT_PROBE_PATTERN_B
        cmp     dword [esi], BOOT_PROBE_PATTERN_B
        jne     probe_done
        mov     [esi], eax
        add     ecx, BOOT_PROBE_STEP_KIB
        add     esi, BOOT_PROBE_STEP_KIB * KIB
        cmp     esi, MEM_BOOT_PROBE_END
        jb      probe_loop

probe_done:
        ;; === カーネルへジャンプ ===
        ;; kernel_main(u32 mem_kb, u32 boot_drive) — cdecl
        movzx   eax, byte [param_da]
        push    eax              ;; 第2引数: boot_drive
        push    ecx              ;; 第1引数: mem_kb
        push    dword 0          ;; ダミーリターンアドレス

        ;; カーネルにジャンプ
        mov     edi, TVRAM_CHAR_BASE + 5 * TVRAM_BPR
        mov     esi, msg_booting
        call    pm_print

        db      0EAh
        dd      KERNEL_LOAD_ADDR  ;; kentry (1MB)
        dw      GDT_KERNEL_CS  ;; CS セレクタ


;; ============================================================
;; boot_read_sector_asm — cdecl ラッパー
;;   void boot_read_sector_asm(u32 lba, u8 *buf);
;; ============================================================

global boot_size_error
boot_size_error:
        push    edi
        push    esi
        mov     edi, TVRAM_CHAR_BASE + 6 * TVRAM_BPR
        mov     esi, msg_size
        call    pm_print
        mov     eax, [esp+12]
        mov     ecx, HEX32_DIGITS
        call    pm_hex
        mov     esi, msg_slash
        call    pm_print
        mov     eax, [esp+16]
        mov     ecx, HEX32_DIGITS
        call    pm_hex
        pop     esi
        pop     edi
        ret

;; Called with flat segments and IF clear after the last BIOS read of each
;; block. Only the low byte is changed, including when A20 aliases the pair.
global boot_a20_ready
boot_a20_ready:
        xor     eax, eax
        out     NMI_RESET, al
        mov     al, CPU_A20_ENABLE
        out     CPU_A20_PORT, al
        mov     ecx, MEM_BOOT_COMPRESSED_BASE
        mov     edx, MEM_1MB + MEM_BOOT_COMPRESSED_BASE
        jmp     boot_a20_compare

section .text.a20
;; ECX = low byte, EDX = read-only high peer. The host fixture also exercises
;; the aliased case using the same address for both arguments.
global boot_a20_compare
boot_a20_compare:
        mov     al, [ecx]
        mov     ah, [edx]
        not     ah
        mov     [ecx], ah
        cmp     [ecx], ah
        jne     .restore
        not     ah
        cmp     [edx], ah
        sete    dl
        jmp     .finish
.restore:
        xor     dl, dl
.finish:
        mov     [ecx], al
        cmp     [ecx], al
        sete    al
        and     al, dl
        movzx   eax, al
        ret

section .text
global boot_read_sector_asm
boot_read_sector_asm:
        push    ebp
        mov     ebp, esp
        push    edi
        mov     eax, [ebp+READ_ARG_LBA]  ;; lba
        mov     edi, [ebp+READ_ARG_BUF]  ;; buf
        call    pm_read_sector
        pop     edi
        pop     ebp
        ret


;; ============================================================
;; boot_print_asm — cdecl ラッパー
;;   void boot_print_asm(u32 tvram_addr, const char *msg);
;; ============================================================

global boot_print_asm
boot_print_asm:
        push    ebp
        mov     ebp, esp
        push    edi
        push    esi
        mov     edi, [ebp+PRINT_ARG_TVRAM]  ;; tvram_addr
        mov     esi, [ebp+PRINT_ARG_MSG]  ;; msg
        call    pm_print
        pop     esi
        pop     edi
        pop     ebp
        ret


pm32_return_trampoline:
        cld
        ;; 32bitデータセグメントに戻す
        mov     ax, GDT_KERNEL_DS
        mov     ds, ax
        mov     es, ax
        mov     fs, ax
        mov     gs, ax
        mov     ss, ax
        
        ;; 保存した EIP に戻る
        jmp     [PARAM_AREA + PARAM_RET_EIP]

;; ============================================================
;; pm_read_sector — BIOS トランポリンを使った1セクタ読み込み
;; 入力:  EAX = LBA, EDI = バッファアドレス (物理アドレス, 1MB未満)
;; 出力:  EDI += 512
;; 保存:  全レジスタ (EDI以外)
;; ============================================================

pm_read_sector:
        pushad
        
        ;; バッファアドレス変換 (EDI -> ES:BP)
        mov     ebx, edi
        shr     ebx, RM_SEGMENT_SHIFT
        mov     [PARAM_AREA + PARAM_BUF_SEG], bx
        mov     ebx, edi
        and     ebx, RM_SEGMENT_OFFSET_MASK
        mov     [PARAM_AREA + PARAM_BUF_OFF_16], bx
        
        ;; LBA (EAX) -> CHS 変換
        xor     edx, edx
        movzx   ebx, byte [param_spt]
        div     ebx
        ;; EAX = Cyl*Head, DL = sector (0ベース)
        mov     [PARAM_AREA + PARAM_SEC_OFF], dl
        
        xor     edx, edx
        movzx   ebx, byte [param_heads]
        div     ebx
        ;; EAX = Cylinder, DL = head
        mov     [PARAM_AREA + PARAM_CYL_OFF], ax
        mov     [PARAM_AREA + PARAM_HEAD_OFF], dl
        
        ;; 戻り先アドレスを保存
        mov     dword [PARAM_AREA + PARAM_RET_EIP], .return_here
        
        ;; 16bit PMトランポリンへジャンプ
        jmp     BOOT_PM16_CS:pm16_trampoline
        
.return_here:
        ;; 読みの CF を見る (F14)。失敗なら LBA と AH を出して止まる —
        ;; 読めなかったバッファを ext2 として解釈して進むより、ここで止まる方が
        ;; 原因に近い。
        cmp     byte [PARAM_AREA + PARAM_ST_CF], 0
        jne     .read_fail
        popad
        add     edi, BOOTINFO_SECLEN
        ret

.read_fail:
        popad
        push    eax                     ;; LBA (pushad の前の EAX)
        mov     edi, TVRAM_CHAR_BASE + 6 * TVRAM_BPR  ;; 6 行目
        mov     esi, msg_read_err
        call    pm_print
        mov     esi, msg_ah
        call    pm_print
        movzx   eax, byte [PARAM_AREA + PARAM_ST_AH]
        mov     ecx, HEX8_DIGITS
        call    pm_hex
        mov     esi, msg_lba
        call    pm_print
        pop     eax
        mov     ecx, HEX32_DIGITS
        call    pm_hex
        jmp     pm_halt


;; ============================================================
;; pm_print — TVRAM 文字列表示 (32bit PM)
;; ============================================================

pm_print:
        push    eax
ppr_loop:
        mov     al, [esi]
        inc     esi
        or      al, al
        jz      ppr_done
        mov     ah, 0
        mov     [edi], ax
        push    edi
        add     edi, (TVRAM_ATTR_BASE - TVRAM_CHAR_BASE)
        mov     byte [edi], TATTR_WHITE
        pop     edi
        add     edi, TVRAM_CELL_BYTES
        jmp     ppr_loop
ppr_done:
        pop     eax
        ret


;; ============================================================
;; pm_hex — EAX の下位 ECX 桁を 16 進で表示 (EDI を進める)
;; ============================================================

pm_hex:
        push    ebx
        push    edx
        mov     ebx, ecx
        shl     ebx, HEX_NIBBLE_SHIFT  ;; 桁数 × 4 ビット
.next:
        sub     ebx, HEX_NIBBLE_BITS
        mov     edx, eax
        push    ecx
        mov     ecx, ebx
        shr     edx, cl
        pop     ecx
        and     edx, HEX_DIGIT_MASK
        add     dl, '0'
        cmp     dl, '9'
        jbe     .put
        add     dl, HEX_ALPHA_BIAS
.put:
        mov     dh, 0
        mov     [edi], dx
        mov     byte [edi + (TVRAM_ATTR_BASE - TVRAM_CHAR_BASE)], TATTR_WHITE
        add     edi, TVRAM_CELL_BYTES
        dec     ecx
        jnz     .next
        pop     edx
        pop     ebx
        ret

;; ============================================================
;; pm_halt — 停止
;; ============================================================

pm_halt:
        hlt
        jmp     pm_halt


;; ============================================================
;; パラメータ保存領域 (32bitコードから使用)
;; C コードから extern 参照される
;; ============================================================

global param_da
global param_heads
global param_spt

param_da:       db      0
param_heads:    db      0
param_spt:      db      0


;; ============================================================
;; メッセージ
;; ============================================================

msg_title:      db      'OS32 HDD Loader v3 (ext2+LZ4)', 0
msg_ide_err:    db      'IDE Timeout!', 0
msg_read_err:   db      'HDD read error (INT 1Bh CF=1)', 0
msg_ah:         db      ' AH=', 0
msg_lba:        db      ' LBA=', 0
msg_geo_mis1:   db      'HDD geom mismatch: IPL H/S=', 0
msg_geo_mis2:   db      ' BIOS(84h) H/S=', 0
msg_size:       db 'Image bytes / limit (hex): ',0
msg_slash:      db      '/', 0
msg_geo_unknown: db     'BIOS sense (84h) unusable: geometry not checked', 0
msg_booting:    db      'Booting kernel...', 0
msg_dbg0:       db      '[0]IDE OK', 0
msg_dbg05:      db      '[0.5]BSS CLR', 0
msg_dbg1:       db      '[1]CALL MAIN', 0
msg_dbg2:       db      '[2]MAIN RET', 0
