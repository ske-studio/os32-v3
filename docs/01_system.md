## 第1部 システム概要

### §1-1 アーキテクチャ

OS32は、PC-9801シリーズ上で動作する32ビットプロテクトモードOSである。  
GCC および NASM を用いてクロスコンパイルし、D88フロッピーディスクイメージまたはNHD HDDイメージとしてNP21/Wエミュレータ上で実行する。

| 項目 | 仕様 |
|------|------|
| ターゲットCPU | i386互換 (32ビットプロテクトモード) |
| ブートメディア | PC-98 2HD FDD (D88) / IDE HDD (NHD) |
| コンパイラ | GCC (i386-elf) / NASM |
| メモリモデル | フラットモデル (32ビット) |
| 動作環境 | NP21/W (Neko Project 21/W x64) |

### §1-2 ブートシーケンス

#### HDD ブート (プライマリ)

```
電源ON
  ↓
BIOS POST → HDD セクタ0 から IPL 読込 (1FC0:0000)
  ↓
boot_hdd.asm (16bit リアルモード) — IPL (512B)
  ├── テキストVRAMにブートメッセージ表示
  ├── INT 1Bh × 16回: LBA 2-17 → 0x8000 (8KB, ローダー)
  ├── ジオメトリ情報をレジスタに設定 (AL=DA/UA, AH=heads, BL=SPT)
  └── far jmp 0000:8000h
  ↓
loader_hdd.asm (16bit → 32bit) — 第2段階ローダー (ELF + C)
  ├── A20ゲート有効化 (ポート0xF2)
  ├── GDT設定 + CR0.PE=1 → プロテクトモード遷移
  ├── ESP = 0x9FFFC
  ├── BSS ゼロクリア
  └── call boot_main
  ↓
boot_main.c (32bit プロテクトモード) — Cメインロジック
  ├── PC-98パーティションテーブル (LBA 1) からext2パーティション特定
  ├── ext2 ミニドライバで /boot/vmkernel.lz4 を集積域 [0x500000,0x600000) に読み込み
  ├── VK32 v2 の検査 + LZ4展開 (kernel.bin→0x100000、core 1 本) — boot/vk32_boot.c
  │   完全長・entry_count・入力と展開先の範囲・decoded == raw_size・展開後とファイル全体の
  │   CRC32 を見て、外れたら理由を出す (画面の先頭を 0 行目として、通常の像は 5 行目、救済は 10 行目)
  ├── 起動中の印があるか、通常の像の読込み・検査に失敗すれば /boot/rescue.img を一度試す
  │   (救済も失敗すれば止まる。[救済の起動](03_disk.md#hdd-から救済用のシステムを起動する))
  ├── 起動したイメージの CRC をブート情報域 (0x7E00) のイメージ欄へ
  └── return 0 (ASMに復帰)
  ↓
loader_hdd.asm (32bit PM 復帰)
  ├── メモリプロービング (1MB-16MB, 512KB刻み)。16MB 超はカーネルが 0594h で追加 (K6-RAM、旧 16MB 上限なし、登録上端は MEM_PHYS_RAM_CEILING)
  └── far jmp 0x08:0x100000 (kernel_main へジャンプ)
  ↓
kernel.c :: kernel_main(u32 mem_kb, u32 boot_drive)
  ├── tvram_clear()
  ├── idt_init() → pic_init() → pit_init(100Hz)
  ├── cpu_calibrate() (PITベースCPU速度測定)
  ├── kbd_init() / mouse_init()
  ├── ime_init() (FEP)
  ├── loop_dev_init() (ループバックブロックデバイス)
  ├── fdc_init()
  ├── dev_init() → path_init() → FS初期化 (ext2/fat(FatFs)/iso9660/hostdrv)
  ├── ide_init() → auto mount (ルート・サブマウント・HostDrv)。FD 以外の通常の根は hd0 の ext2、
  │   救済の起動では読み取り専用の rd0 と /tmp (rd1)
  ├── 根の設定を読んだ後、ext2 の根に /boot/rescue.img があれば起動中の印を書く
  ├── kmalloc_init() → paging_init() → paging_reclaim_conventional()
  ├── FPU初期化 → memory_boot_init() (モデル経路の池) → shm_init()
  ├── fd_redirect_init() / pipe_buffer_init()
  ├── exec_init() (KernelAPIテーブル構築)
  ├── Unicodeテーブルロード / ime_init()
  ├── snd_init() / os32_sqlite_start() (/boot/sqlite.mod の対 CRC 検査・owner 割当)
  ├── /etc/system.cfg 読み取り (sysconfig.c: GUI=0/1、GFX=pc98|pegc|cirrus|geforce|trident|hal_emu|auto → gfx_set_backend_pref)
  ├── boot_splash() (ブートスプラッシュ。ここで最初の gfx_init → HAL バックエンドの probe/init)
  └── シェル起動ループ: exec_run("/sys/shell.bin" または GUI=1 なら "/bin/gshell.bin")
      ├── シェル内で /etc/profile を自動実行 (環境変数・パス初期化)
      ├── 常駐シェルの準備ができると起動中の印を消す (通常の再起動でも消す)
      ├── CUI の `os32gui` / gshell の ESC は sys_switch_shell() で次シェルを予約して exit →
      │   ループが gui_take_next_shell() (consume 方式) で読んで入れ替える (両方ともシェル帯 0x400000)
      └── gshell はロード失敗 / 連続 fault なら CUI へ戻す (保険)
```

#### FDD ブート (セカンダリ)

```
電源ON
  ↓
BIOS POST → FDD1からIPL読込 (C0/H0/S1 → 1FC0:0000)
  ↓
boot_fat.asm (16bit リアルモード) — FAT12 IPL (1024B、1.44MB 版は 512B)
  ├── テキストVRAMにブートメッセージ表示
  ├── FAT12ルートDirから /LOADER.BIN を検索し、FAT チェーンを EOC まで辿って → 0x8000
  │   (ローダは複数クラスタにまたがる)
  └── far jmp 0000:8000h
  ↓
loader_fat_new.asm (16bit → 32bit) — 第2段階
  ├── FAT12から /VMKRNL.LZ4 を検索、読む前に FAT チェーン全体を検査
  │   (長さ・早期終端・範囲外・循環 = fat_chain_check) してから読み込み (DMA境界対応)
  ├── 小像は直読み後に PM 遷移。大像は 64 KiB 窓ごとに PM で A20 を確認し高位へ転送
  ├── VK32 v2 の検査 + LZ4展開 (kernel.bin→0x100000、core 1 本) — pm_vk32_boot
  │   (HDD ローダと同じ検査・同じ VK32_ERR_*)。起動したイメージの CRC を 0x7E00 へ
  ├── メモリプロービング
  └── far jmp 0x08:0x100000 (kernel_main へジャンプ)
```

---

### §1-3 レイヤー構造と垂直依存性

上位レイヤーは下位レイヤーの機能を利用するが、下位レイヤーが上位レイヤーの具体的な実装に依存すること（逆参照）は原則として禁止する。番地の定義は [sys/include/memmap.h](../sys/include/memmap.h)、配置の説明は [§2-1](02_memory.md) を参照。

```text
[ アプリケーション層 ] (userland/, apps/, game/)   CPL=3、PD 分離
        |                 |
        |        [ 共有ライブラリ ] (libos32gui.shlib は起動時から常駐)
        |                 |
        v                 v
[ シェル層 ] CUI shell.bin / GUI gshell.bin (WM) — シェル帯 0x400000、CPL=0、gui_call の受け手
        |
        v
[ API・システムコール層 ] (kapi/) <--- (kapi.json から自動生成)、int 0x80 トランポリン
        |
        +-----------------------+-----------------------+
        |                       |                       |
[ ファイルシステム層 ] (fs/)  [ グラフィックス HAL ] (gfx/: 9801 / PEGC / Cirrus)  [ 実行制御 ] (exec/)
        |                       |                       |
        +-----------+-----------+-----------+-----------+
                    |           |           |
              [ カーネルコア層 ] (kernel/)
                    |           |
              [ デバイスドライバ層 ] (drivers/)
                    |           |
              [ 共通定義・I/O層 ] (include/, lib/)
```

### §1-4 モジュール別詳細依存関係

#### 共通基盤 (include/, lib/)
*   **依存先:** なし
*   **役割:** 基本型定義 (`types.h`)、I/Oポート操作マクロ (`io.h`)、定数定義。

#### デバイスドライバ (drivers/)
*   **依存先:** `include/`, `kernel/`, `mm/` (kmalloc), `lib/` (kprintf)
*   **役割:** ハードウェア（KBD, FDC, IDE, ATAPI, RTC, Serial, KCG）の直接制御。`drivers/` の下は装置の種類ごと (`base/` `ata/` `block/` `char/` `input/` `video/` など、[08 §8-3](08_build.md))。
*   **特記事項:** `sys/dev/video/kcg/kcg.c` は `gfx/` の描画機能を利用せず、自前でピクセル描画（またはバックバッファ操作）を行う。

#### カーネルコア (init/, kernel/, mm/, arch/x86/kernel/)
*   **依存先:** `include/`, `drivers/` (serial, console用)
*   **役割:** `sys/platform/pc98/kernel.c` (起動の順序), `sys/arch/x86/kernel/idt.c`・`isr_handlers.c` (中断処理), `sys/kern/mm/paging.c`・`sys/kern/mm/kmalloc.c` (メモリ管理), `sys/kern/console/console.c`。`kernel/` の下は `irq/` `time/` `module/` `console/` `ime/` `v86/`

#### ファイルシステム (fs/)
*   **依存先:** `include/`, `sys/dev/ata/atapi.h`, `kernel/`
*   **役割:** VFS（仮想ファイルシステム）による抽象化 (`fs/` 直下) と、FS ごとの下 (`ext2/` `fat/` `isofs/` `hostdrv/` `serialfs/`) の実装。

#### グラフィックス (gfx/)
*   **依存先:** `include/`, `sys/dev/video/kcg/kcg.h`, `kernel/`
*   **役割:** 描画 HAL の共通層 (バックバッファ管理、VRAM転送、スプライト・図形描画)。高速化のためアセンブラルーチンを利用。バックエンドは `drivers/video/<装置>/` の装置の隣。

#### プログラムローダー (exec/)
*   **依存先:** `fs/`, `sys/kern/mm/paging.h`, `kapi/`
*   **役割:** 外部実行ファイル（.EXE/OS32X）のロード、仮想メモリ展開、実行。ヒープ管理（`exec_heap.c`）。

#### KernelAPI (kapi/)
*   **依存先:** `kernel/`, `fs/`, `gfx/`, `exec/`, `drivers/`
*   **役割:** カーネル機能を外部プログラムに公開するためのゲートウェイ。`kapi_generated.c` を自動生成。

---
