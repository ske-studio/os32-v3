# TASK_PPC_KAPI_FILL — PowerMac の KAPI の提供者を埋める

> 状態: **受入完了 (2026-12-23)** — 音の口のほかの段 (1a〜7b・8) は main。残りの音の口と buzzer の再判定は票 TASK_AV_HAL に移して閉じた (PM 決定)。
> 完了の基準: `sdk/kapi_target_ppc.py` の `PROVIDER_GROUPS` に残るのが下の「無くて正しい物」だけになる。

## 決まり (ユーザー決定 2026-11-18・11-20)

- x86 と重複する実装をしない。両機種とも同じ slot が同じ共通のソースに届く。`sys/arch/ppc`・`sys/platform/powermac` に x86 と同じ名前の新しい定義を作らない。
- 音は新しい口だけ (旧 FM・SSG の 6 口は無くてよい)。ソフト FM 音源から PCM の出口へ流す。
- PowerPC の手が空いた時は票 TASK_PPC_ALIGN_X86 の軽い行を取る。

## 無くて正しい物

旧 FM・SSG、buzzer、NP2 の照会、PC-98 の geometry (`hdd_geom_info`・`hd0_root_lba`)、V86。生の ATA と ext2 の整形は IDE の像だけ、`sfs_begin/end` は link の像だけで提供する。

今の作りは [platform/powermac](../../design/platform/powermac/README.md)。
