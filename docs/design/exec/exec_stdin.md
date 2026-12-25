# sys/kern/exec/exec_stdin.inc — GUI stdin の syscall 再実行

> 状態: **現行 (2026-11-08)**

GUI・CPL3 の現在のアプリが、WM 内部ではなく sys_read 自身の syscall に入っている時だけ
`exec_stdin_state()` が AppSlot 末尾の `stdin_read` を返す。ほかは NULL。
行読取の本文と状態型は [vfs_fd_stdin](../fs/vfs_fd_stdin.md) に集約する。

## park と resume

kbd 待ちの park は従来どおり int80 フレームを保存して longjmp する。
`APP_RESUME_SRC_KBD` かつ active の resume は、検査後に `kbd_inject_peek_for` で配送先を指定して
入力の存在だけを確認する。既存 inj_read と同じ lock・配送規則を使い、文字を消費しない。
空なら AGAIN でフレーム・状態・進捗を変えない。

既存の caller_context、setjmp、resume_commit、mark_scheduled、abort_check、context 復元を経て、
`arch_user_resume` の直前にだけ `arch_user_restart` を呼ぶ。保存結果・slot・引数は保持する。
共通 C は opaque context を所有し、x86 provider が保存 EIP を2バイト戻す。
slot の照会も `arch_syscall_slot` を使い、生存中の syscall view だけを借用する。
スタブの int 0x80 が再実行され、通常 dispatch の caller/guard、引数とポインタ検査、
入口・出口の abort と完了時 STOP の処理を通る。子の CR3 と owner の下で done から続ける。
入力が再び空なら新しい int80 フレームを保存して park するため、EIP の巻戻しは累積しない。

active でない getchar/getkey は従来どおり1文字を EAX に返す。POLL/YIELD/KEEP は従来どおり。
完了した sys_read の STOP は active=0 と確定件数を保存し、KEEP 再開で EIP と EAX を保持する。
待機中 kill と実行中 fault/abort は既存の回収経路へ進み、slot_zero が状態も消す。
追加の解放資源や公開 ABI の変更はない。

`sys_read` は input service の kbd provider を使い、GUI の FEP 確定入力は端末の注入リングへ来る。

## 試験とゲスト受入

`test_exec_r1.py` は実 exec_resume と setjmp/longjmp の着地で EIP・EAX・非消費・空入力・
再 park と既存の着地を確認する。`test_kstop.py` は STOP と slot 初期化を確認する。

通常 dispatch の再実行、ポインタ再検査、実 CR3 と例外帰属の通しの確認はゲストに残る。
