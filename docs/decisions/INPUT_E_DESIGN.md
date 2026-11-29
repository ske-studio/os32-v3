# 入力の HAL の段 E (実行中の仕事の中断) — E-x / E-p の細目

> 状態: **設計中 (2026-11-29)** — 設計は確定 (起草 astra r1・r2、レビュー claude-opus-5-5 2 回、r2 で「確定してよい」、PM が P3 を反映)。実装を待つ。親の設計は [INPUT_HAL_DESIGN](INPUT_HAL_DESIGN.md) §10.4 の E-x / E-p の行、キーの割り当ては [INPUT_BIND_DESIGN](INPUT_BIND_DESIGN.md) §3 の F3 (ユーザー決定 2026-11-29) と「中断の前の先打ち」(同)。

実装の依頼では「長い無出力ループ」の対象の組込 (例: copy・hw run の poll) を列挙する (レビューの補足)。

r1→r2: F3 と先行 BYTE の扱いをユーザー決定として反映。境界ごとの消去、組込の安全点、hw run の救済・通常中断の対照を受入条件に追加。arch adapter の所属、差分上限、PPC の有効化時期を明記。

INPUT_HAL_DESIGN §10.4 の CUI 系列では U2 の次は E-x / E-p。両方が済んで L に渡す。G は別系列で、初段の実打鍵→Key 接続は既に main。
TASK_INPUT_HAL の冒頭・状態表は古い。依頼時点の進捗は A0z・6b・G 初段・U2 が main。G 全体の完了を意味しない。

## 前提と入力の出口

- A0z の前景 owner/exec_gen、U2 の初回・復帰 prompt と組込 begin/end、M6 の中断印と表示復帰、M7/S4/S4i の IME 優先を使う。6b の反復無効化を保つ。新 KAPI は不要。
- 現在 sys/input/input_policy.c の ikm_capture_terminal は ACTION の前景だけに入る。U2 は実行前に BYTE に戻すため、Action 読取側に exec の処理を足しても通常の組込・外部子には届かない。
- 物理救済と IME の判定後、CUI 前景 RUNNING+ISIG は BYTE/ACTION のどちらでも、通常文字セルの設定 VINTR または表の明示 INTERRUPT の初回 make を採取する。同じ入力を cooked・Action にも送らない。RLDN の旧制御値 03、break、反復からは発火しない。
- 共通の操作結果は「実行中のその仕事だけを一度中断し、次の prompt が使える」。PC-98 は Ctrl+C / 裸 STOP、Mac は Ctrl+C / Cmd+.（従来の Ctrl+C=27 は廃止）。LINE_EDIT の VINTR は行取消、BYTE_INPUT と ISIG 無効の通常文字は byte。PC-98 の変換中は STOP/ETX が一回だけ変換取消になり、変換を抜けた後の新しい打鍵で中断する。
- 両機種ともユーザー決定「次の行に残す」に従い、中断の印になった一打だけを消費する。それ以前に BYTE に入った文字は順序を保って次の prompt に渡す。
- GUI では WM が焦点の宛先を決める。PC-98 Ctrl+C / Mac Cmd+C は編集窓のコピー。裏の RUNNING を止めない。独占中の in2、PC-98 の V86 退出、表・IME・独占に依存しない物理救済（CTRL+STOP / Ctrl+Pause）を保つ。

## 小段と受入（各段は登録・試験・所有宣言込みで差分は原則 ≤350 行、INPUT_HAL_DESIGN §10.4 の上限は各 ≤380 行）

|段|製品の入口と完了条件|独立に RED にする変異例|
|---|---|---|
|E-x1 共通採取|実鍵盤入口から M6 の一枠に採取時の owner/exec_gen/command_gen/reason を保存。後着時は先頭を維持。未接続機種では消費を開かず、採取と消費を揃えた候補で公開する。|ACTION 限定に戻す、03 の低位値だけで採取、押し続けを再採取、IME 取消を通常路にも流す|
|E-x2 実行・待機|x86 の外部子は既存 abort 着地点で終了。待機は解除して後始末を済ませる。組込は共通口 exec_cmd_interrupted() を出力のたび・待機点・hw run の既存安全点で呼び、長い無出力ループにも明示的な確認点を置く。hw run は exec_hwb_abort_take() と通常中断を短絡せず両方消費し、どちらでも rc=ABORT。shell は次の prompt に戻る。|待ち解除、出力・待機・ループの確認を個別に外す。hw run で片方の印だけを読む、両印で後者を読み残す、組込で shell を終了|
|E-x3 境界と表示|旧要求の配送を防ぐ根拠は IRQ 排他下での消去。begin・end・delivery_set・exec_exit（子の終了）で消去する (境目で消しているので、IRQ 採取の時点で古い印は残っていない)。take は実行対象と前景を確かめ owner/exec_gen/command_gen を排他内で再照合する二重の守り。表示 owner/resource_gen は別に保持し、FG1 の end/exit/STOP 回収でテキストに戻す。|begin・end・delivery_set・exec_exit の消去を一か所ずつ外し、各境界直後の残存印を検出。end で表示印を消す、owner だけで再取得資源を解放|
|E-p1 PowerPC 接続|E-p1 まで PPC では採取せず、今の経路のまま。ここで USB の物理 Pause と通常 Cmd+. を別々に接続し、協調 poll/yield・明示待機で配送。組込は E-x2 と同じ共通口・呼出箇所を使い、hw run は両印を消費しどちらでも rc=ABORT。非協調の外部子に中断期限を設けない。|協調口または組込の各確認点を外す、hw run の HW 印・通常印の消費を個別に外す、USB 救済を ISIG に従属、Cmd+. を byte にも渡す|
|E-p2 両像の対照|PC-98 本体/HID と Mac HID で prompt・組込・同期子・親復帰を照合。両機種で hw run 中に e → Ctrl+C → rc=ABORT → 次の prompt で cho と引数を入力し、echo の出力で先行 e の保持と中断文字の消費を確認。|先行 BYTE を消す、中断文字を親へ渡す、GUI で裏 slot を選ぶ|

新規 sys/arch/x86/input_interrupt.c と sys/arch/ppc/input_interrupt.c は CPU 所属。HAL 中心期の入力判定は共通に保ち、CPU 固有の復帰・協調安全点への接続を arch に置く。ownership.mk で所有・コンパイル対象を宣言し、src_owner・build_sources・include_layers・link_layers で検査する。
E-x2/3 は同一候補で揃える。x86 の IRQ1 は EOI・V86 反射後のユーザー復帰点、syscall は wrap の外で処理する。IRQ は要求・表示世代の記録だけを行い、資源回収や handler の強制脱出は行わない。
常駐 ls の表示 callback は要求を採取せず、VFS の列挙ループが組込の中断印を非消費で照会する。列挙側がディレクトリを閉じてからシェルが exec_cmd_interrupted() で採取し、後続パスを開始せずに戻る。ext2 はサイズ取得の後、表示 callback を呼ぶ直前にも同じ中断印を照会する。

cp・recv・push と別 FS への mv は、既存の宛先と同じディレクトリで stat が不存在を返した 8.3 の作業名に書く。両 FD を閉じて転送バイト数を元と作業ファイルのサイズに照合し、中断がなければ rename で公開する。ext2 と SerialFS のホストは既存名を置換できる。新規宛先は stat で不存在を確かめた名前自体を作業名とし、rename のない RAMFS でも同じ後始末とサイズ照合を通す。FAT などが既存名への rename を拒否した場合は旧名を保持して失敗を返す。open が作成後に失敗した場合も含め、公開前の失敗・中断では作業名だけを unlink し、回収に失敗すればそのパスを表示する。別 FS の mv は公開成功後に中断を確認してから元を消す。ext2 の公開後の後処理が失敗した場合や SerialFS で rename の応答だけが失われた場合、宛先には検証済みの写しが公開済みの可能性があり、移動元は保持する。

PC-98 の既存救済分岐は sys/kern/exec/exec_abort.inc、PowerMac の呼出しは sys/platform/powermac/link_platform.c。通常中断をそこへ無条件に流すと、CUI shell 用 HW 印や GUI の WM 停止要求に化ける。

## 検証の引渡し

- 機種別の実入口を通す T_exec を登録。各変異を単独で --mutate、最終差分で正常対照を再実行。input_policy_abi・input_shell_policy・input_exec_entry で U2 の行編集・親復帰を再確認し、src_owner・build_sources・include_layers・link_layers・ppc_common_compile で接続を検査する。
- 同じ slot の再利用、同じ owner の次の組込、ls 中断→hwb、二度 take、待機解除の直前の IRQ、表示の二度 drain と同じ owner の表示再取得を含める。GUI は編集窓と裏の実行を並べ、物理救済を通常中断と独立に観測する。
- hw run の退行対照は tests/system/ppc_hwb_command.py の e → Ctrl+Pause または LAN の \x03 → ABORT → cho と、PC-98 の同じ並びの CTRL+STOP。E-p2 の Ctrl+C でも同じ終了結果と echo 出力を要求する。
- PC-98 は NP21/W で入力・IME・描画復帰と CTRL+STOP。PPC は QEMU 起動後に協調待機・親復帰を確認し、G4 7450/7455 はそれぞれ USB 実打鍵・Ctrl+Pause・GUI 復帰を記録する。LAN の既存 CUI 疎通と、L で初めて検査する LAN VINTR を区別する。

## U2 から持ち越した範囲とユーザー判断

- L は両 E 後。rshell シリアル受信リングと GUI 注入の set/reset 境界を L の試験に置く。serial/LAN は sc=0、採取時の前景で一度解釈し、peek は無作用。WM の解釈済み注入を再評価しない。
- G の後続は provider 初期化成功時の WM 切替で旧 raw と退避を清算する。失敗時は旧 pump を継続。E の表交換や通常中断を理由に旧 raw を空にしない。
- 前景一本でも、親復帰・次の組込・slot 再利用・IRQ 境界があるため境界での消去と表示の別寿命が要る。多宛先キュー、優先度、ロック階層、約40億回の世代一周対策は追加しない。
- F3 はユーザー決定（2026-11-29）「F3 のとおり」。予算超過時は不要な処理を削り、観測を kdebug 側へ移して有無両像で再測定し、製品像でも不足するときだけ予算変更を諮る。
