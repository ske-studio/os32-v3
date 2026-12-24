/* ======================================================================== */
/*  TYPES.H — OS32 共通型定義                                               */
/*                                                                          */
/*  全モジュールで使用する基本型を定義する。                                 */
/*  os32_kapi_shared.h が先にインクルードされている場合は重複定義しない。     */
/* ======================================================================== */

#ifndef TYPES_H
#define TYPES_H

typedef unsigned long long u64;
typedef signed long long i64;

#define U8_MAX 0xFFu
#define BITS_PER_BYTE 8
#define U32_MAX 0xFFFFFFFFUL
#define U16_MAX 0xFFFFu
#define S32_MAX 0x7FFFFFFFL
#define BITS_PER_U32 32
#define BITMAP_BYTES(n) (((n) + BITS_PER_BYTE - 1) / BITS_PER_BYTE)
#define BITMAP_WORDS(n) (((n) + BITS_PER_U32 - 1) / BITS_PER_U32)

/* os32_kapi_shared.h で既に定義されている場合はスキップ */
#ifndef OS32_KAPI_SHARED_H

#include "callconv.h"

typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned long  u32;
typedef signed char    i8;
typedef signed short   i16;
typedef signed long    i32;

/* NULLポインタ */
#ifndef NULL
#define NULL ((void *)0)
#endif

#endif /* OS32_KAPI_SHARED_H */

/* ポインタ幅の整数 (P2V / V2P の中継ぎ、TASK_T1_LEDGER §3-4)。32 ビット限定の
 * 決定 (2026-09-17) の範囲で u32 と同じ幅。「ポインタを整数で持つ」印。 */
#ifndef OS32_UPTR_DEFINED
#define OS32_UPTR_DEFINED
typedef unsigned long uptr;
#endif

/* コンパイル時アサーション (C11 の _Static_assert、[C1])。
 * cond が偽だとコンパイルエラーになる。cond は整数定数式で書くこと — 規格外の式
 * (例: 旧 tss.c の &((T *)0)->m) でも GCC が畳み込めれば黙って通るので、拒否を
 * 当てにしない (offsetof を使う)。呼び出しの形
 * STATIC_ASSERT(式, 識別子) は C89 の負サイズ配列の頃のまま (識別子は文字列化して
 * 診断に出す)。gnu89 で読む SQLite 系・ホスト試験でも GCC は _Static_assert を通す。
 * 二重定義に見える定数の一致 (SHM サイズ等) やレイアウトの隣接関係は
 * コメントでなくこれで担保する。 */
#ifndef STATIC_ASSERT
#define STATIC_ASSERT(cond, name) _Static_assert(cond, #name)
#endif

#endif /* TYPES_H */

