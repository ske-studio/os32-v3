---
name: os32-pm-tick
description: PM の定期の確認 (30 分ごと・待ちに入る前・取り込みの後)。依頼・CI・pc98emu の進み、実装枠の空き、別の機械のセッションの承認待ち、終わって次を出していない物、main に入っていない枝を順に見る。/loop から呼ぶ。
---

# os32-pm-tick — PM の定期の確認

正典は [PM_ENV §6](../../../docs/tasks/agents/PM_ENV.md#6-pm-の定期の確認-30-分ごと) と [ROLES §2「待ちに入る前に」・§6](../../../docs/tasks/agents/ROLES.md)。ここは毎回の順。

1. `~/os32-tmp/bin/pm_status.sh` — 依頼・CI・PM_PENDING の行数を集める。
2. `ListAgents` で別の機械のセッション (pc98emu・実機ノート・os32powerpc) の状態を見る。
   - 向こうで承認待ちなら、その場でユーザーに「どのセッションが何の承認を待っているか」を知らせる。pc98emu の枠の ini は、恒久の変更だけ向こうでユーザーの直接の承認が要る (ROLES §6)。
   - 別の機械が 1 つも出ないなら、このセッションが Remote Control につながっていない。ユーザーに `/remote-control` を頼む (os32-realhw-update の冒頭)。
3. pc98emu の最後の知らせ (SendMessage) から時間が空いていないかを見る。空いていれば pc98emu に聞く (ssh で progress.txt を読まない、U83)。
4. 終わった依頼は `pm_take.sh` で受け取る。終わっていて次の手を出していない物は、すぐ出す (ROLES §2)。
5. 実装枠 (作業木 a・b): `pm_status.sh` の「実装枠」と `~/os32-tmp/run/QUEUE.md` を見て、空いた枠に条件の揃った仕事を上から出す。決まりは PM_ENV §6 の 5。
6. 1 時間に 1 回: main に入っていない `wt/`・`wip/` の枝 (ROLES §6「本線の PM は本線の票を回す」) と、残った待ちのプロセス (PM_ENV §5)。
7. 運用の決め事が `~/os32-tmp/run/PM_PENDING.md` か正典にあるか (PM_BRIEF §7)。

レビューに出すか、どの段を候補に組むか、受入の合否、取り込みは PM が判断する (PM_ENV §6)。
