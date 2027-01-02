# tools/check_isa386.py — 設計
> 状態: **現行 (2026-12-28)** — 出所: RUST_VS_C11 の契約を今のソースと照らして要約
ソース: `tools/check_isa386.py`・`tests/infra/ring3_instructions.py`

PC-98 の OS の側の実行コードに 386/387 に無い命令が入っていないかを見る ([MEMMAP_V3](../../decisions/MEMMAP_V3.md) D36)。

## 1. なぜ最終の ELF を見るか

- LLVM は `cpu=i386` を指定しても `bswap`・`cmpxchg`・`xadd` を出す (LLVM #58470)。CPU の指定も道具の更新も、合格の根拠にならない。
- NP21/W も実機も新しい命令を実行できるので、動いた事は証拠にならない。
- `core`・`compiler_builtins`・asm はリンクで入る。`.o`・`.rlib` ではなく、最終リンクの後の ELF を見る。

## 2. 判定

- `i386-elf-objdump -d` の命令を、386/387 の**許可表**と照らす。接頭辞と大きさの接尾辞は外す。表に無い命令、operand の付いた `nop`、MMX/SSE 等のレジスタは違反。`ud2` は 386 でも #UD で止まるので許す。
- `--integer-only` は x87 の命令も断る。
- 戻り値は 0 = 違反なし、1 = 違反あり、2 = 道具か ELF が無い。

## 3. 使っている所

- `tests/sound/mucom88_abi.py` と `tests/sound/sndl_pcm_le.py` が `--integer-only` で呼ぶ。
- 常駐シェル・gshell と `/sys/lib` の共有ライブラリは、別の検査 `ring3_instructions` が自前の表で見る。アプリは 386 に限らず、特権命令だけを見る (U230)。

## 4. 違反が出た時の避け方

byte の入れ替えは i386 の asm か、`-march=i386` で組んだ外部の C 関数に出す。atomic の read-modify-write は使わない。避けられない部品は Rust で作らない。
