/* ======================================================================== */
/*  PCI_DECODE.H — PCI コンフィギュレーションの純粋な復号                    */
/*                                                                          */
/*  sys/dev/pci/pci.c から「ビットをどう読むか」だけを切り出したもの。          */
/*  ポートも静的配列も構造体の padding も触らないので、**ホストでそのまま**  */
/*  **試験できる**。切り出した理由は、PCI が                                */
/*    **NP21/W に存在しない** (`0CF8h` が実装されていない) ため、            */
/*  走らせて確かめられるのが実機 PC-9821Ra266 だけだから。机上の判断のまま   */
/*  実機へ持って行くと、1 回の実機セッションを復号の間違いで潰す。           */
/*                                                                          */
/*  試験: pci_decode_host.c (旧版 d13fc7147959) + test_pci_decode.py (旧版 a5ba7472a1c6)    */
/*  記録: pci_decode_tdd.md (旧版 c1e937d1c664)                                    */
/*  票  : docs/tasks/realhw/TASK_LAN_82557.md §2 L-A                       */
/*                                                                          */
/*  出典:                                                                   */
/*    - `docs/hw/undocumented/io_pci.md` 76〜109 行 図2 (メカニズム #1       */
/*      Type0 のアドレス語)、111〜141 行 図3 (Type1)、446〜462 行           */
/*      (0CF8h CONFIGURATION ADDRESS REGISTER のビット定義)                 */
/*    - PCI Local Bus Specification の Type 0 コンフィギュレーションヘッダ。 */
/*      同じ並びが Intel 8255x SDM の Table 1 (テキスト版 697〜713 行) に    */
/*      82557 の実装として載っている — こちらが手元で引ける正典             */
/* ======================================================================== */

#ifndef PCI_DECODE_CONSTANTS_H
#define PCI_DECODE_CONSTANTS_H

#define PCI_CFG_WORD_LANE_MASK  2
#define PCI_CFG_BYTE_LANE_MASK  3
#define PCI_CFG_BYTE_BITS       BITS_PER_BYTE

#include "types.h"

/* ======================================================================== */
/*  1. コンフィギュレーションアドレスレジスタ (I/O 0CF8h、DWORD)            */
/*                                                                          */
/*  io_pci.md 446〜456 行:                                                  */
/*    bit 31    : Configuration Enable (CONE) — 1 でメカニズム #1           */
/*    bit 30〜24: Reserved (常に 0)                                         */
/*    bit 23〜16: Bus Number                                                */
/*    bit 15〜11: Device Number   (図2 の XXXXX)                            */
/*    bit 10〜 8: Function Number (図2 の YYY)                              */
/*    bit  7〜 2: Register Offset (図2 の ZZZZZZ)                           */
/*    bit  1〜 0: 常に 0 (PCI アドレスの下位 2 ビットに落ちる)              */
/* ======================================================================== */
#define PCI_CFG_ADDR_PORT       0x0CF8  /* io_pci.md 446 行。**DWORD 必須** */
#define PCI_CFG_DATA_PORT       0x0CFC  /* io_pci.md 468 行 */

#define PCI_CFG_ADDR_ENABLE     0x80000000UL  /* bit31 CONE */
#define PCI_CFG_ADDR_BUS_SHIFT  16
#define PCI_CFG_ADDR_DEV_SHIFT  11
#define PCI_CFG_ADDR_FN_SHIFT   8
#define PCI_CFG_ADDR_REG_MASK   0xFCUL        /* bit7〜2 (下位 2 ビットは 0) */


#define PCI_DEV_COUNT           32            /* 1 バスあたりのデバイス数 */
#define PCI_FN_COUNT            8             /* 1 デバイスあたりのファンクション数 */

/* 「PCI が居るか」を確かめるときに 0CF8h へ書いて読み戻す値。
 * bit31 (CONE) と bit23〜2 の**書き込める全ビット**を使う 2 本立てにする。
 * 0x80000000 だけだと、0CF8h が素通しの 32 ビットラッチである機械
 * (io_pci.md 458 行: bit31=0 のとき 0CF8h〜0CFAh はマーキュリー互換の
 * 別レジスタ) を PCI と誤認し得る。逆に bit1〜0 を立てた値は**本物の**
 * メカニズム #1 でも 0 に落ちて読み戻せないので、ここには入れない。 */
#define PCI_MECH1_PROBE_A       0x80000000UL
#define PCI_MECH1_PROBE_B       0x80FFFFFCUL  /* bus 0xFF / dev 31 / fn 7 / reg 0xFC */

/* ======================================================================== */
/*  2. Type 0 コンフィギュレーションヘッダのオフセット                      */
/*                                                                          */
/*  8255x SDM Table 1 (697〜713 行) と PCI 規格。                           */
/* ======================================================================== */
#define PCI_CFG_CACHE_LINE      0x0C  /* u8  */
#define PCI_CFG_LATENCY_TIMER   0x0D  /* u8  */
#define PCI_CFG_BIST            0x0F  /* u8  */
#define PCI_CFG_BAR_STRIDE      4U
#define PCI_REVISION_MASK       0xffU
#define PCI_CFG_MEM_WINDOW      0x20U /* Type 1 memory base/limit */
#define PCI_CFG_PREF_WINDOW     0x24U /* Type 1 prefetch base/limit */
#define PCI_CFG_PREF_BASE_HIGH  0x28U
#define PCI_CFG_PREF_LIMIT_HIGH 0x2cU
#define PCI_CFG_ROM_ENDPOINT    0x30U
#define PCI_CFG_ROM_BRIDGE      0x38U
#define PCI_BRIDGE_WINDOW_MASK   0xfff0U
#define PCI_BRIDGE_WINDOW_SHIFT  16U
#define PCI_BRIDGE_WINDOW_GRANULE 0x100000U

#define PCI_CFG_CAP_PTR         0x34  /* u8 (SDM 4.1.14) */

/* Header Type (0x0E) */
#define PCI_HDR_LAYOUT_MASK     0x7F  /* bit6〜0 */

/* クラスコード (0x0B / 0x0A)。io_pci.md と PCI 規格。 */
#define PCI_CLASS_STORAGE       0x01
#define PCI_CLASS_NETWORK       0x02
#define PCI_CLASS_DISPLAY       0x03
#define PCI_CLASS_MULTIMEDIA    0x04
#define PCI_CLASS_BRIDGE        0x06
#define PCI_SUB_NET_ETHERNET    0x00
#define PCI_SUB_BRIDGE_HOST     0x00
#define PCI_SUB_BRIDGE_ISA      0x01
#define PCI_SUB_BRIDGE_PCI      0x04

/* 狙いのデバイス (票 §2 L-A)。8255x SDM 4.1.1 / 4.1.2 (727〜736 行)。 */
#define PCI_VENDOR_NVIDIA       0x10deU
#define PCI_DEVICE_NV44A        0x0221U
#define PCI_VENDOR_INTEL        0x8086
#define PCI_DEVICE_82557        0x1229

/* ======================================================================== */
/*  3. BAR (Base Address Register) の復号                                   */
/*                                                                          */
/*  bit0 = 1 なら I/O 空間 (番地は bit31〜2)、0 ならメモリ空間 (番地は       */
/*  bit31〜4)。メモリのとき bit2〜1 が型、bit3 が prefetchable。            */
/*                                                                          */
/*  長さの測定と記録は pci_barsize.c が担当する。                           */
/* ======================================================================== */
#define PCI_BAR_MEMRSV  5   /* bit0 = 0、bit2〜1 = 11b (予約) */

#define PCI_BAR_SPACE_IO    0x00000001UL  /* bit0 */
#define PCI_BAR_MEM_TYPE    0x00000006UL  /* bit2〜1 */
#define PCI_BAR_MEM_PREFETCH 0x00000008UL /* bit3 */
#define PCI_BAR_IO_ADDR_MASK  0xFFFFFFFCUL /* ~3 */
#define PCI_BAR_MEM_ADDR_MASK 0xFFFFFFF0UL /* ~0xF */
#define PCI_BAR_MEM_ATTR_MASK 0xfU
#define PCI_BAR_MEM_TYPE32 0U
#define PCI_BAR_MEM_TYPE64 4U
#define PCI_BAR_TYPE_MASK (PCI_BAR_SPACE_IO | PCI_BAR_MEM_TYPE)

/* PCI expansion ROM header and PCIR data structure offsets. */
#define PCI_ROM_SIG0       0x55U
#define PCI_ROM_SIG1       0xaaU
#define PCI_ROM_SIZE_OFF   2U
#define PCI_ROM_SIZE_UNIT  512U
#define PCI_ROM_PCIR_PTR   0x18U
#define PCIR_HEADER_SIZE   0x18U
#define PCIR_VENDOR        4U
#define PCIR_DEVICE        6U

#endif /* PCI_DECODE_CONSTANTS_H */

/* recover.h needs the numeric PCI vocabulary without adding declarations to
 * HWDEV's preprocessed ABI contract. A later normal include still declares
 * the decoder API, even after a constants-only include. */
#if !defined(PCI_DECODE_CONSTANTS_ONLY) && !defined(PCI_DECODE_H)
#define PCI_DECODE_H
/* 組み立て: bit31 | bus<<16 | dev<<11 | fn<<8 | (reg & 0xFC)。
 * bus / dev / fn / reg は呼び手が範囲外を渡しても**隣の欄を侵さない**よう
 * マスクしてから詰める (侵すと別のデバイスの config を読む)。 */
u32 pci_cfg_addr(u32 bus, u32 dev, u32 fn, u32 reg);

#endif /* PCI_DECODE_H */

#include "pci_decode_contract.h"
