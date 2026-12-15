# SYNTH L4　Host Services からホストの FluidSynth を鳴らす
> 状態: 確定 (2026-12-13、sol 第 3 回の条件 5 点を反映、ユーザー決定)

## ユーザー決定
- L4 だけを実装し、L7 は作らない。OS32 は MIDI バイト列を運び、ソフトウェア MIDI 音源を実装しない。
- 時刻指定は即時だけとする。
- ホスト側は WSL または Ubuntu の supervisor の下で動かす。
- ホストの FluidSynth に標準入出力の対話シェル経由で発音を指示する（ユーザー決定 2026-12-14）。PortMidi は使わない。
- 今回の提供は PC-98。PowerMac は後続の段 E で提供する。
- pc98emu と実機の接続相手の Ubuntu ノートには、どちらにも FluidSynth が導入済み。

確定時の main は 4c35601d8。§1 以下のソース参照は第3稿の照合基点 7b42c39d26c92624f6dd82a796d92e78e7a70877 による。
L7、GM→OPN、音色表・打音、SOFT/FM への振分け、PortMidi、時刻予約は廃止。既存 chip、PCM、pump、V86、mucom は変更しない。DOS 実音 IL は別件。

実施順は A → B → C → D。標準入出力による接続を両配備先で確認する（§10）。

## 段 A　最初に実配備で成立を判定する
以下は実測前の受入値。§5 の supervisor と同じ利用者・環境・起動引数で各ケースを3回ずつ実行し、全回合格でのみ B/C に進む。最大時間を単調時計で記録する。
1. 起動から準備確認まで5秒以内。FluidSynth の PID が持つソケットと IPv4・IPv6 の全 IF の待受一覧を照合し、ループバック・全アドレス指定を含め待受0件。
   配備先ごとにサービスの UID・起動環境・Pulse の実ソケットパスと接続結果を記録。起動権限不足時は503、公開待受0。
2. stdout の初期表示・プロンプト・入力の復唱と stderr を別々に時刻付きで保存。正常列、未知コマンド、正しい書式で存在しない音色ファイルを load する実行失敗を各々別の印まで採取。失敗を先頭・途中・末尾に置き、誤成功・誤失敗とも0件。
   各バッチ末尾の echo と連番は境界だけを示す。stdout の成功出力とエラー出力の実例を判定表に固定。stderr だけに出る場合は同じ列までの出力完了を同期して識別できることが必要。別ストリームの到着順や無出力時間では判定しない。識別不能なら A 不合格。
3. 配備版のヘルプと `fonts` の生応答を保存し、指定 SF2 だけ1件と、子 PID・指定出力先が一致する Pulse 稼働ストリーム1件を確認。発音は Pulse 稼働ストリームとシェル応答で判定し、実音は必要な時だけユーザーが耳で確かめる。音色読込失敗と Pulse 不通は シェル応答を模擬しても準備判定（PROBE 相当）503、誤200は0件。
   §5 の実装を初回と自動再起動で通す。別 PID のストリームだけ、起動後の Pulse 断、stderr をパイプ容量超まで連続出力して準備不能の各例で誤200は0。起動不成立は開始から5秒以内に打切り、以後2秒以内に回収。
4. ch 0/15、CC0=1、32=2 → prog で選択要求バンク130（音色代替と区別）、bend 0/8192/16383 を確認。別音保持中に未発音キーと消音済みキーへの noteoff を送り、該当なし固有の応答だけは成功、他音の中断0。一般失敗と区別不能なら保留。
5. C0＋データ511個の512バイトを511行に変換した最大列と、消音49行を別々に測り、各々先頭送信開始から echo 送信・終端と結果の読切り・判定まで250ms以内。RESET/CLOSE でシェルだけの応答欠落・失敗を起こし、Link と agent が応答可能なら各500の送出、旧所有失効、子停止を確認。部分送信・agent 強制終了が先行する場合は§6 の断と回収を B で確認。健全時は各200。判定には試験用呼出しを使う。
6. 準備完了前の失敗・停止、準備完了後、最大列途中、agent 強制終了で停止要求または異常検出から2秒以内にpactl subscribe の監視・音源・ゾンビ各0、残存 fd 0。通常サービス停止は全体5秒以内。設定・版・許諾・生出力・時間を配備記録に残す。
   同じ権限で群 TERM に応じる例と TERM を無視して群 KILL に至る例を別走行し、送信結果・wait 結果を記録。起動後の Pulse 断はノートで試験対象の FluidSynth 出力ノードだけを破棄して3/3を確認する。ストリームを落とせない WSLg ではこの項目を理由付き SKIP とし、他の全項目3/3が必要。未達なら B/C 保留、§10へ。

## 1　基点との差
- docs/tasks/v3/TASK_SYNTH_OPNA.md（状態・段表） は両経路を残件とし旧 FM voice を記載。段4後の chip HAL と今回の L4 を分ける。
- docs/decisions/sound/AV_HAL_DESIGN.md（以下 AV）§7-4/7-5、L4 とその試験、§12追補3-1/3-3、L6〜V8 の段表、ミキサの層の時刻補間、装置選択、ミキサ入力の指示・図・段表を改訂。以前の承認経緯を残し今回の決定で置換する範囲を明記。V86 の選択案は現在の v86_boot2 の経路と区別する。
- docs/tasks/DEFERRED_TESTS.md（SYNTH-L4） は下記 D 後に判定。SYNTH-L7 は決定により取り下げと記録し、合格に数えない。既存 sndl_test の voice 2フレームと過去の PPC 試験は MIDI の証拠にならない。
- docs/design/tools/host_services.md（os32.midi） の os32.midi は予定名。tools/host_services.py（Registry.__init__ / register） の登録、tools/host_agent.py（_on_request・_serve） の処理は未設。sys/net/link_host_api.inc（link_decl_len） に本文長規則を増やさず要求行に収める。
- userland/lib/host/host_call.c（host_exchange・host_call） はアプリの kapi で毎回閉じる。共有像は userland/lib/snd/live.h の sound_api で既設の owner 付き要求を使い、OPEN を保持する。
- SDK は chip まで。共有表は実装18＋予約14。build/os32snd.mk（SND_OBJ） は4本＋除算。ホストのためにカーネル常駐部、時刻キュー、別スレッドを足さない。

## 2　公開 API（GNU89、添字18〜24、上から順）
~~~c
typedef struct { u32 size, kind; char name[32]; } SNDL_MidiInfo;
int sndl_midi_count(void);
int sndl_midi_info(u32 i, SNDL_MidiInfo *o);
int sndl_midi_open(u32 i, u32 *h);
int sndl_midi_short(u32 h, u32 msg, u32 at_us);
int sndl_midi_long(u32 h, const void *p, u32 n);
int sndl_midi_reset(u32 h);
int sndl_midi_close(u32 h);
~~~
- 装置は 0 Host MIDI のみ（旧稿の1は未公開）。count は使用中または PROBE 成功で1、他は0。info は size 一致、kind=1（HOST）、name は Host MIDI、末尾ゼロ。未取得なら PROBE しエラーを返す。
- count 以外は成功0。open 成功時だけ非零の通し番号を出力しアプリ内1枠、二重取得 BUSY。番号違い、古い h、NULL、サイズ違いは INVAL。reset は h を保ち close は失敗でも外す。
- short は下位から status,d1,d2,0、C/D は d2=0、未使用欄非零やデータ上位bitは INVAL。明示 status 必須。at_us≠0 は NOSYS で送らない。long は即時の生バイト列1〜512バイト、完全なイベント単位でまとめる。short と running status を共有。同期呼出し中は pump に戻れない旨を SDK に記す。
- SDK に§4の部分集合を明記。short は h、時刻の順に確認後、status 欠落は INVAL、A/D・F0〜FF はデータ欄の検査より先に NOSYS（D0 の余分な d2 も同じ）。対応 status だけ上記のデータ検査を行う。
- 90 3c 64 40 を受けた呼出元が末尾40を保留して sndl_midi_long(h, buf, 3) を呼び、次に 40 50 を渡す。90 3c だけなら両方保留。SDK は自動分割しない。4バイトをそのまま渡せば INVAL、全体無出力で旧 status 維持。90 3c F8 64 も全体を NOSYS とする。
- 保持中の count/info は取得時のキャッシュ。空本文 DONE の200は書き換わらず子の死後も1を返し得る。次の SEND/RESET/CLOSE で失効を検知して枠を外し、再度 PROBE → OPEN。
- 共有表 v1、基底、32欄、0〜17・25〜31、loader 下限10（sys/kern/mm/shlib.c（load_image））、bind 下限18を維持。新 stub は bind 不可または nfunc≦添字で NOSYS。旧像の予約は userland/lib/snd/header.asm（SND_RESERVED） の NOSYS。包装の名前と順は tools/mkshlib.py（sound_table） で照合。
- [ABI] sdk/kapi.json（Host Services・時刻・yield） の既設口で足りる。版・生成物は変更なし。将来 KAPI を追加するなら別票で JSON 末尾追加、版上げ、cdecl ラッパー等再生成、make clean → make all（KAPI_SPEC §3-1）。

## 3　要求と所有
- Registry 末尾に os32.midi 版1 builtin handler=None。LIST は音源不在でも実装を示す。_serve の重複判定後、汎用 dispatch 前に名前一致で midi.dispatch(rid,args) → _answer。現 sess/epoch は CONFIRM で渡す。
- ASCII 空白区切り。以下は先頭に os32.midi を付ける。token は8桁 hex、列は各バイト2桁連結、最長1048字で1400以内。WDATA なし。
- PROBE は利用可能なら200＋自身の rid を LE 4バイトで返す。予約なし。open 直前に取り直し、分割読みで全量取得し閉じる。バイトから復元し CPU の endian に依存しない。
- OPEN token は200空本文で (sess,epoch,OPEN rid,token) を1組保持。本文が共有受信リングを占めるのを避ける。占有409、準備不足503。OPEN の Host h だけ保持。
- SEND token hex、RESET token、CLOSE token は各別 rid。成功200空本文。CLOSE 後にゲストは OPEN の host_close を必ず実施。失効・不一致410、形式400、非対応501、出力失敗500。
- sys/kapi/kapi_host.c（host_open/status/read/close） の host_open/status/read/close を使い要求ごとに get_tick 差100（1秒）まで AGAIN/FULL は sys_yield。発行後は同じ h で待つ。成功の長さ照合、一時 h と成立不明の OPEN は全出口で閉じる。
- 400→INVAL、409→BUSY、410→STALE、501・503・旧 agent の404空本文→NOSYS、本文付き404・異常応答・500→IO、期限→TIMEOUT、輸送負値は保持。SEND の400/501 は枠維持。断線・期限・致命障害では先頭エラー保持、OPEN 解放、h 失効。既送200の遅着は次操作の410でも検出する。
- 各反復で KAPI 結果を先に評価し、1秒無進捗の HOSTDOWN と SDK 期限が重なれば HOSTDOWN。未完のまま100 tick 到達なら TIMEOUT。close 失敗後も旧 h は再利用不可。再接続・新鮮な ALIVE 確認・音源準備・旧所有回収後に新規 open 可。未回収なら409。
- agent ACTIVE_MAX=2、ゲスト8枠。OPEN が1枠を使う。NO_SLOT は sys/net/link_rx.inc（link_on_response） の同 rid 再試行に任せる。重複 SEND は台帳応答だけを再提示。
- 終了・STOP・例外は sys/net/link_host_api.inc（link_host_owner_exit・link_free_handle） の owner 回収→RELEASE。一致する OPEN rid だけ回収。SEND の解放、旧 rid、重複 CONFIRM は現音に触れない。

## 4　バイト列からシェルへ
SEND 全体を仮の status で先に検証し、固定の語と十進整数と LF だけを生成する。任意文字列をシェルへ渡さない。ch=status & 15、データ0〜127。
|上位 nibble|データ|生成する1行|
|---|---|---|
|8|k v|noteoff ch k（解放速度は捨てる）|
|9|k v|noteon ch k v、v=0 は noteoff ch k|
|B|c v|cc ch c v（ペダル・バンクを含め値をそのまま渡す）|
|C|p|prog ch p（0起点）|
|E|lo hi|pitch_bend ch (lo + 128 × hi) の計算結果。中央8192|
- 80〜EF で status 更新。次のデータ始まりは直前の status を再使用。例 90 3c 64 40 00 → noteon 0 60 100、noteoff 0 64。次の SEND が 43 64 なら noteon 0 67 100。
- 長さ・hex 不正は400。次に F0〜FF（SysEx、リアルタイム、単独 F7 含む）がどこかにあれば501。残りは左から最初の違反で決定。イベント先頭の A/D は501、データ位置の A/D を含む channel status は400（90 3c D0 も400）。先行 status なしのデータ、途中切れも400。GM 初期化には RESET を使う。
- CC0/32 は mma の MSB×128＋LSB、次の prog に適用。noteoff の対象なしは段 A で確認した無害な結果に限り続行。
- 400/501 は要求全体を無出力、直前の確定 status を保持。全行成功時だけ更新。OPEN・RESET・回収で消去。途中まで出た I/O 失敗は再送せず§6へ。

## 5　WSL/Linux の起動案
PM の実測（12/13）は -a pulseaudio -s -i -g 1.0 -o shell.port=9800 と FluidR3_GM.sf2 で音階・和音が Windows から連続発音、読込約0.8秒、1行送信0.1ms未満。待受は *:9800。これはゲスト経由や消音の確認を含まない。
- Ubuntu ノートで非特権 user 名前空間を作れないため、両配備先で対話シェルの標準入出力を使う。TCP サーバーは起動しない。
- tools/host_agent_config.py に midi（bool、既定 false）。host_agent_service.py は iface lock 下で有効時だけ commands の agent と専用 Unix socketpair を結ぶ。音源の起動・停止は supervisor が所有し、agent の再起動と独立に旧音源を引き継がない。
- supervisor は子孫を引き取る subreaper になり、専用プロセス群の先頭に FluidSynth を直接起動する。標準入出力と標準エラーは別々のパイプとし、制御 fd は継承しない。
- 初回・再起動ともsupervisorが生成時から stdout/stderr を別々に非同期で読み、保持量を制限して排出を続ける。標準入力にコマンドを送り、標準出力から `fonts` と終端を読み指定 SF2 だけ1件、Pulse の出力一覧で子 PID・指定出力先に一致する稼働ストリーム1件を確認する。対応不明なら準備不可。
- 診断の保持上限は送信列ごとに戻し、超過した列を失敗とする。列間に監視が捨てた診断はバイト数を記録し、失敗に数えない。
- supervisor は起動時に LANG=C・LC_ALL=C と XDG_RUNTIME_DIR（未設定時 /run/user/UID）を含む環境を固定し、音源と全 pactl に渡す。pactl subscribe で Pulse の変更を購読し子とストリームを監視する。起動から5秒で準備判定を打ち切る。agent とは世代を付けた制御口で要求と結果をやり取りし、音源のパイプは渡さない。
- 現世代の準備完了通知があり§6 の Link 条件も成立して初めて PROBE 200。Pulse 断・対象消滅・監視断は監視側から即通知、準備解除、503へ戻し§6 の子故障と同じ回収・再起動。旧世代の通知 は破棄。
- 初回は echo OS32BEGIN の応答で初期表示を区切る。各列は連番の echo 応答と次のプロンプトまで読み、送信行と一致する復唱だけを取り除く。残る応答を段 A の表で判定する。停止時は群を終了し、wait とパイプの閉鎖を行う。
- /usr/bin/fluidsynth -n -a pulseaudio -g 1.0 -K 16 -f /dev/null -o synth.midi-bank-select=mma /usr/share/sounds/sf2/FluidR3_GM.sf2。暗黙の個人・システム設定を排除し有効値を A で記録。WSLg または Ubuntu の Pulse の pathname Unix socket を使い、外部 MIDI 入力なし。診断は常時非同期に排出し、溢れて結果不明なら失敗。
- ホスト導入の別プロセス（PACK 指定 LGPL-2.1）。音色も外部導入、像・部品・SDK にコード、ライブラリ、音色を含めない [L1]。配備時に版、実行パス、音色 hash、許諾、Pulse 出力先を記録。
- 初期化中・未導入・Pulse 不通・起動失敗は理由をホストログへ、PROBE は503、他サービス継続。応答確認は冒頭の段 Aを先に行う。
- Unix の OperatorSocket は従来通り設定値（省略時127.0.0.1:8027）。wait_for_stream、retry_wait、接続後 select の全てで操作を処理し、終了・子の状態も巡回。Windows 直起動、操作口無効化は不要。

## 6　期限と回収
- HELLO SYN は空。CONFIRM の Notify.session から現世代で実送済みの ALIVE が累積 ACK で inflight から消えた時だけ単調時計を記録。既存 acked、重複 WINDOW、他通知で更新しない。
- sys/net/link_notify.c はセッション開始から最初の連続 NOTIFY 受理まで100 tick ごとに初回 WINDOW を再提示。reset で時刻と受理印を消す。既存の ACK・再送は維持。
- 失効時は全 inflight の ALIVE を確認対象外にし、再送でも戻さない。正窓・非 silent 復帰後に新規採番し初送したものだけ対象。復帰 ACK 自体は対象外。期限判定を ACK 適用より先に行う。
- PROBE/OPEN は確立、正窓、非 silent、確認後10秒未満、子が応答可能の全条件を要求。5秒周期の確認が続く休符は維持。窓0・silent・10秒満了で確認を破棄し回収。窓0の ACK は数えず、復帰に正窓で新たな ALIVE 確認を要す。
- PROBE 200 の台帳に音源世代を記録。初回・重複 REQUEST・STATUS の応答作成時と各フレーム送出直前に、上記 Link 条件と§5 の現世代・準備状態・パイプの健全性 を再照合する。旧世代は再起動後も無効。保持中の count/info は§2 のまま。
- 失効時、4バイト本文を予告する RESPONSE が未送出なら旧成功を破棄し503空本文に確定する。RESPONSE 送出後で本文配送中なら接続を切り、残りの本文も差替え応答も送らない。配送完了後の再提示も送出前に照合する。
- tick、ACK 適用前、REQUEST/STATUS 再提示前、各フレーム送信前後で期限と停止を判定。FrameStream は長さ＋本体を1回の sendall、MIDI 有効の時は上限250ms (MIDI 無効の時は期限を付けず従来どおり)。部分送信・timeout/OSError は ConnectionError で接続を捨てる。処理途中で終了なら残りのフレームを送らない。
- 新規 MIDI 処理開始前、結果を台帳へ確定する直前、重複を含む各業務応答の sendall 直前にも再判定。ACK 送信中の満了も含め、失効したら当該所有に依存する成功列を廃棄し接続を切る。既に回収済みの台帳への再照会には410。送出開始後のバイトは撤回できない。
- SFS CALL の同期ファイル I/O、他サービスの同期処理、log の flush（supervisor から継承する stdout/stderr、配備先を A で記録）は停止し得る。supervisor の監視ループでは同期ログ・ファイル操作・子の待ち合わせをしない。制御は非ブロッキング、50ms以内ごとに監視。
- agent は有効な ACK の観測時刻＋10秒を絶対期限として supervisor に通知。音源世代と OPEN 所有を対応付け、監視登録の確認後だけ OPEN 成功可。古い通知で延長しない。失効通知・制御断・agent 死・期限到達で監視側からも回収開始。登録中の更新不能は失効扱い。解除は消音確認後のみ。
- 回収開始から最大350msだけ agent の消音完了を待つ。停止フラグは通常列を中断するが、応答境界が確定していれば回収専用に開始から250msの絶対期限で消音する。境界不明なら即座に群停止へ。監視側は猶予切れ、制御断、agent 死で次の強制回収へ。agent は処理再開時と成功送出直前に制御断・音源世代変更も調べ、該当時は接続を破棄する。
- 強制回収では監視登録を失効させ旧制御口を閉じ、音源群と旧 agent の両方に TERM、250ms 後の残存者に KILL。非同期 wait で両者とpactl subscribe の監視の回収を確認するまで再取得禁止。通常の回収は開始から2秒以内。次の絶対期限が先ならそちらを優先し、超過は受入失敗。未回収のまま重ねて起動しない。
- フレーム側 TCP 断を host agent が処理できる場合は断から2秒以内に消音確認または故障群の回収を完了する。supervisor はフレーム側 EOF を監視しない。無通信と、SFS・ログ等の固着で agent が断に気づけない場合は最後の有効な ALIVE 確認時刻 T から11秒以内とする。
- 後者の絶対期限は T＋11秒。T＋10秒満了から検知に最大50ms、消音猶予350ms（消音処理250msを含む）、TERM から KILL まで250ms、残り350msで群消滅と旧 agent・pactl subscribe の監視・音源の wait 完了。各上限は T＋10.050、10.400、10.650、11.000秒。巡回や再試行で延長しない。正常に消音できた場合は同期限までに消音応答を確認する。
- サービス継続時は回収完了から2秒後に supervisor が新 socketpair・新世代で agent と音源を起動。旧ログの詰まりを継承しないよう再起動時の agent 出力は独立した非同期排出先へ。旧 SFS 要求は再実行しない。Link 再接続・新 CONFIRM・新 ALIVE 確認と§5 の準備後に新 PROBE→OPEN。停止中は再起動なし。
- シェルの標準入出力も非ブロッキング、送受信合わせて1要求250msの絶対期限。行ごとに期限を延ばさない。通常50ms巡回、連続入力中も停止確認。応答を読み捨てず段 A の終端まで消費。期限切れ・EOF・エラーは内部結果500、故障した子に追送しない。
- 明示 CLOSE、OPEN RELEASE、新世代確定の台帳破棄前、切断、期限、子の死、停止、外側 finally は同じ回収へ。先に所有を外し、回収中はゲストへの送信なし。二度目の回収は消音を重ねない。
- OPEN/SEND/RESET の成功台帳に (sess,epoch,OPEN rid,token,音源世代) を保存。重複 REQUEST と STATUS の双方で応答作成時と送出直前に現所有・準備済み世代と照合。回収済み・不一致なら ACTIVE の200を410空本文として返し再実行しない。ALIVE が新鮮でも同じ。RELEASED・未知は復元しない。
- 同じ sess/epoch で当該 rid が ACTIVE、接続有効なら CLOSE 自身の確定結果、失敗応答、既存サービスの応答は所有照合の対象外で従来通り再提示。新 CONFIRM で世代が変われば旧台帳を捨てる。
- 健全な子へ ch 0..15 の各々に cc ch 123 0、121 0、120 0 の順で48行、最後に reset。持続ペダルと残音も消す。RESET は同じ列の成功時だけ所有を維持。通常 CLOSE は確認成功で200、子は温存。RESET/CLOSE のシェル失敗時は旧所有を破棄し子を停止。Link と agent が応答可能なら回収後に500を送出（SDK は IO）。フレーム部分送信や監視側の agent 強制終了が先行した場合は接続断と回収を確認し、500の受信は求めない。SDK は§3 の輸送エラー・期限規則に従う。
- 通常 CLOSE は消音確認後に監視登録だけ解除し、同じ agent・制御口・準備済み音源で次の OPEN を受ける。
- 子が既に死んだら送信せずsupervisor が wait、音声ストリーム終了で消音、旧 token は410。固着時は supervisor が群に TERM、250ms後なお生存なら kill、wait で回収。再起動は2秒以上空け1回、再失敗ならサービス再起動まで503。新規 PROBE/OPEN のみ許可し旧音を再生しない。
- 子故障時に agent が350ms以内に失効・旧世代の使用停止を確認応答できれば agent と socketpair を維持。監視解除は群終了確認後。同じ制御口で新音源世代の準備結果を渡す。応答不能なら強制回収へ。
- supervisor 停止時は再起動を止め agent に先に TERM、同時に上記猶予を開始。agent は TERM/INT をフラグ化し finally で回収・操作口閉鎖。他サービスも並行停止し、停止開始4秒で残存子を kill、5秒以内に回収。agent が固着しても音源群には短い方の期限を適用。OS 停止・出力機器故障時の実音は保証外。

## 7　変更ファイルと段
S=userland/lib/snd、H=sdk/include/os32、T=tests/sound、F=tests/support/fixtures/midi。以下は実装時の案。
|段|ファイル|変更|
|---|---|---|
|A|tools/host_midi_synth.py（新）|標準入出力での起動、待受なしの確認、応答境界、子監視と停止。まず実配備で成立確認|
|B|tools/host_midi.py（新）|バイト列検証・変換、要求、所有と消音|
|A/B|tools/host_agent_config.py、tools/host_agent_service.py|設定検証、群所有・監視、停止順|
|B|tools/host_services.py、tools/host_notify.py|標準名登録、ALIVE の印と確認時刻|
|B|tools/host_agent.py|dispatch、台帳、送信上限、巡回、終了処理|
|C|sys/net/link_notify.c|初回 WINDOW 再提示|
|C|S/midi.c、S/midi_host.c、S/midi_int.h（新）|公開検証と枠、同期要求、内部宣言|
|C|H/sndl.h、H/os32_sndl_table.h、S/entries.inc、sdk/sndl/stub.c|7宣言と型、表番号、実体、転送|
|C|build/os32snd.mk、build/sources/ownership.mk|SND_OBJ に2本と依存、既存配置配下で pc98 OWN_COMPILE 登録|
|D|userland/diag/sndl_test.c、userland/diag/sndl_midi.inc（新）、build/programs.mk|追加引数だけ分岐、診断、include 依存|
|B|T/host_agent_midi_test.py、T/midi_tcp_test.py（新）|偽時計・偽シェル、実 TCP と supervisor|
|C|T/midi_host.py、T/midi_api.py、T/midi_abi.py、T/midi_link.py、F/host.c、F/api.c、F/link.c（新）|host32、包装互換、実 link 往復|
|D|T/midi_capture.py（新）|Pulse 稼働ストリームと操作・応答の時刻|
|各段|tests/registry.toml|spec、入力、新規検査と変異。既存の隔離配置にも import 先を追加|
|確定後|§1の TASK、AV、台帳、docs/design/tools/host_services.md、docs/design/userland/lib/snd/midi.md|決定・段表、通信仕様、SDK 契約と受入根拠|
A の成立後 B 単体、C は偽 KAPI 単体後に SDK・表・像・登録を同じ取り込みで結合、D は結合後。gfx-lib2 と共有する登録・固定列は先行分を保持して一人が追記。

## 8　合否、試験と変異
登録 ID → spec・fixture と既存入力の対応（T/F は§7）。spec は B が docs/design/tools/host_services.md の MIDI 所有・期限節、C が docs/design/userland/lib/snd/midi.md の同名検査節。各段で該当節を先に作る。
- B　host_agent_midi → T/host_agent_midi_test.py、midi_tcp → T/midi_tcp_test.py（各ファイル内の偽子）。A の実配備と D の T/midi_capture.py は手動受入で登録自動試験と分ける。
- B　powermac の ppc_link_session、ppc_link_overflow、ppc_usb_lan、ppc_usb_lanq、ppc_hwb_command、ppc_product_rshell（operator 含む）、ppc_netcd、ppc_netcd_host。netcd_read_deadline と b04_boot_peer も関連回帰。operator の接続前・再試行・接続後は midi_tcp でも確認。
- C　midi_host、midi_api、midi_abi、midi_link → T/<ID>.py、順に F/host.c、F/api.c、旧新実包装、F/link.c。pc98 の SDK・共有像と host32、共通 Link は B の PPC 群も再走。kapi_abi、kapi_sync、c_dialect、ring3_instructions、sndl_pcm_le は登録対象構成で実施。
各行は正常走行の期待と独立の置換。コンパイル失敗や試験自体の停止は検出に数えない。
|検査|期待|検出する変異|
|---|---|---|
|host_agent_midi|§4 全種、ch両端、bend 0/8192/16383、跨ぎ、512/513、途中不正・SysEx 後も無出力で旧 status 継続|hi の倍率変更、速度0を発音、先頭だけ送信、毎回 status 消去|
|同|LIST、不在、二重取得、重複 SEND、RESET と CLOSE の48行＋reset、シェル単独故障で各500送出・旧所有失効、子死亡と再取得|二重出力、120省略、失敗200、旧 token 復活|
|同|窓0開始、偽 ACK、長い休符、silent 復帰、OPEN 200消失→満了→同 rid REQUEST/STATUS は410|acked で許可、期限倍、再提示時の失効判定削除|
|host_agent_midi|SEND と RESET 各200消失→ALIVE 有効中に子死亡→再起動前後の同 rid REQUEST/STATUS は410、再出力0。CLOSE と既存サービスは確定値維持|再提示時の所有照合削除、世代無視|
|host_agent_midi|PROBE 200消失後に Pulse 断・子死亡を各々発生。再起動前後の同 rid REQUEST/STATUS は503空本文、非保持 count は0|準備再照合削除、旧世代許可|
|midi_tcp|PROBE の RESPONSE 直前の失効は503、送出後の4バイト本文配送中の失効は切断、旧本文の続きと503追送は0|送出直前照合削除、配送続行|
|midi_tcp|RESET/CLOSE 各々でフレーム部分送信と agent 強制終了を別走行し、断と旧所有・音源の回収を確認|部分送信後も接続維持、回収省略|
|midi_tcp|接続前後に操作口応答。偽子で発音後、フレーム受信停止、シェル読取停止、応答欠落、連続送信中の TERM/INT を別走行。外部時計で回収と停止を確認|送信期限削除、行ごと延長、finally 省略|
|host_agent_midi|偽時計で重複 ACK 送信中と OPEN 200 送出直前に各10秒到達、成功送出0。窓0・silent・満了後の旧 ALIVE 遅延 ACK は503、新 ALIVE 確認後200|送出前判定削除、旧 ACK 許可|
|midi_tcp|511行往復と途中停止。SFS・ログ各固着で通常停止と無通信を別走行。停止から2秒、無通信は T から11秒以内に群消滅・wait 完了。§6 の各時刻を外部記録|外部監視解除、停止で消音列も中断、wait 期限超過|
|midi_tcp|発音中の peer 閉鎖を通常時と、ALIVE 確認直後に SFS・ログを個別に固着させ T＋10秒より前に閉じる場合で比較。通常は断から2秒、固着は T から11秒以内に消音または強制回収完了。各回で新 OPEN まで採時|断の処理省略、満了時に2秒を再付与|
|midi_tcp|SFS・ログ各固着を解かず満了→旧 agent と群の wait→新制御口・再接続・新 OPEN 成功、旧音再生0。通常 CLOSE と応答可能な子故障では agent PID 維持|旧 agent 放置、旧世代再利用|
|midi_api|short 90→long 40 50 成功、途中切れ・データ位置 A/D は INVAL、先頭 A/D は NOSYS、各拒否後も旧 status で成功、RESET 後データのみ INVAL|末尾切捨て、A/D 一律501、拒否時更新、RESET 時保持|
|midi_link|初回 WINDOW 1枚破棄後に再提示・取得、遅延 ACK だけでは復帰不可|再提示削除|
|midi_api|子死亡後のキャッシュ1、次操作410、RESET/CLOSE の500で IO、断で旧 h 失効、再取得、同時期限 HOSTDOWN、未完 TIMEOUT|期限優先を逆転、枠残留|
|midi_host|分割 PROBE、404空/本文、503、AGAIN、期限、失敗時 h 漏れなし、非零時刻は通信ゼロ|短読打切り、404一律 IO、OPEN 即解放、時刻検証削除|
|midi_api|未bind合成表17は旧口−1・新口 NOSYS、18は旧のみ、24は reset まで、25/32は全口。loader 9拒否10受理は別試験|境界比較変更、slot交換|
|midi_abi|基点保存の旧 SDK＋新像、新 SDK＋旧像（新口全て NOSYS）、新同士を各別プロセスで実ロード。包装は32欄のみ|予約戻り値変更、旧口番号変更|
|midi_link|下記の同一走行で発音1回、owner 終了で消音1回|NO_SLOT 業務応答化、rid変更、全 RELEASE で消音、OPEN 回収削除|
F/link.c は sys/net/link.c と link_notify.c を host32 で実リンク。NIC をパイプ経由で実 HostAgent.handle/tick＋偽子に接続し双方の時刻を進める。
別走行で ALIVE と他通信を通し OPEN RELEASE だけ初回破棄→再送で回収、初回＋再送5回破棄→新 epoch の CONFIRM で旧台帳破棄前に回収。各消音1回、遅着した旧 RELEASE で新音中断0。変異は再送抑止と CONFIRM 時回収削除。
通常 owner 終了は sys/net/link_host_api.inc（link_free_handle） の20 tick 間隔、sys/net/link.c（link_timers） の上限5で再同期開始まで初送から標準120 tick。初送待ち・再同期・消音も§9 の2秒に含める。
HELLO→OPEN保持→別要求の非空本文を未読保持→SEND の NO_SLOT→fixture が別要求を読み切り close→RELEASE→期限内に同 rid 再送→SEND解放→link_host_owner_exit→OPEN解放。両端の台帳・列を記録する。
実装後は変更入力の登録構成（SDK、sndl_pcm_le、agent 利用の ppc_link_session、ppc_netcd 等）、新設・変更検査の通常と --mutate、src_owner・build_sources・include_layers・link_layers、対象機種 make all。最終差分後の完走ログを残す。
像の区間・包装ページ・媒体空きの前後差、既存 PCM バイト一致を記録。既定容量内、収録漏れなし、起動 FD 増大なし。

## 9　D の発音判定と UX
- pc98emu の NP21/W＋host agent＋FluidSynth で受入。実機は個別承認後、相手の Ubuntu ノートの host agent＋FluidSynth で同じ試験を行う。両方に導入済み（PACK.fs3 の更新を PM_NOTES の導入予定に優先）。各環境で段 A を通し、実機側は実回線・Pulse 出力・聴取先も記録。
- NP21/W は同一候補の test タグ入り HDD NHD（userland/deploy.yaml（test タグ））、共有像と /usr/bin/sndl_test.bin、snd.fm=none。WSL supervisor の np21w backend、frame-endpoint 127.0.0.1:8026 に NP2NETSOCK から接続。設定、版、像 hash と音量を保存。
- sndl_test 引数なしは現状維持。sndl_test midi 0 [close|reset|exit|stop|fault|wait]。成功 MIDI 0 PASS、利用不可 MIDI 0 unavailable (Host MIDI)、他は失敗コードを表示し非成功終了。ホストログには不在・準備中・断線を区別。
- PowerMac は lan_service.c に link があっても build/sources/ownership.mk（sndl） の stub・診断・共有像が pc98 限定。現状は未収録時のシェル表示、対応表には「Host MIDI 利用不可（sndl 共有像・SDK 未提供）」。提供段で同じ C、番号、引数、表示と受入を使う。仮コマンドや x86 像は置かない。
- program 16、A4と和音、running status、ペダル保持を実送し1秒発音。noteoff を送らず close（既定）、reset 後同 h 再発音、明示 close なしの return、yield 中 STOP、faulttest.c 方式の例外を各別走行。
- D でも CC0/32 → prog と bend 両端・中央を送信し A と同じ列・選択結果を照合。
- return/STOP/例外ごとに通常と§8 の RELEASE 消失2例を区別。Link の他通信と再同期が通る条件で owner 終了処理開始を起点に全例2秒以内、消音1回。ALIVE 継続中の RELEASE 消失を無通信扱いにしない。
- wait 中は 処理可能な TCP 断、SFS・ログ各固着中の TCP 断、無通信抜線、supervisor 停止、子の強制終了を別走行。SysEx 拒否直後の close/切断も試す。操作時刻、シェル列・応答または子終了、Pulse 稼働ストリームを記録する。発音は稼働ストリームと応答で判定し、実音は必要な時だけユーザーが耳で確かめる。
- 通常操作は操作から、agent が処理できる TCP 断は断から各2秒以内。無通信・固着で気づけない断は最後の ALIVE 確認 T から11秒以内。§6 に従い消音列の確認時刻、または故障子終了・群消滅・wait 完了の各時刻を記録する。
- 復帰後に新規取得・発音。強制終了系は外部記録で判定。

## 後続 E　PowerMac
PowerMac 用 SDK stub・共有像・診断のビルド、ownership.mk と媒体収録を揃え、§2 の同じ入口と§9 のコマンド・成功・利用不可文言を提供する。PPC の Link で C の ABI・バイト順と D の発音・回収・不在時表示を同じ基準で受け入れる。D 完了時点では機種間 UX 一致は未達。

## 10　決定事項と受入条件
1. FluidSynth は標準入出力でつなぐ（ユーザー決定 2026-12-14）。WSL・Ubuntu とも§5 の起動案で段 A を確認する。公開待受への自動切替なし。
2. SysEx は501、long は完全なイベント列、装置は0とする。任意位置で分割する場合は呼出元で末尾を次回にまとめる。
3. 数値期限は実測前の受入値。PM の単行実測を最大列や停止の保証には使わず A/B/D で測る。今回の起草では実装・検査・配備・実音確認を行っていない。

## REVIEW.fs1 対応表
|指摘|反映した所|
|---|---|
|P1-1|§6 処理前・確定前・送出直前の破棄、§8 偽時計2例|
|P1-2|§5–6 supervisor の独立監視と群回収、§8 同期待ち4走行|
|P1-3|段 A 2–5 応答識別、音声準備、対象なしと失敗の区別|
|P2-1|§6 WINDOW 再提示と初送条件、§8 消失・遅延|
|P2-2|§5 pactl subscribe の監視の wait、§6 回収専用期限、段 A 6|
|P2-3|§2・4 部分集合と分割、§5 設定、段 A 4・§9|
|P2-4|§2–3 キャッシュとエラー優先、§8 再取得|
|P2-5|冒頭と後続 E に PC-98 提供範囲と PowerMac 受入|
|P3-1|§7–8 登録対応・既存入力、段 A 5 と B の511行|

## REVIEW.fs2 対応表
|指摘|反映した所|
|---|---|
|P1-1|§6 成功台帳の所有・音源世代照合と例外、§8 SEND/RESET 応答消失と再提示の変異|
|P1-2|§6 強制回収と新制御口、通常 CLOSE・子故障の復帰、§8 固着継続下の再取得|
|P2-1|段 A 3・§5 初回と再起動の準備判定、診断排出、Pulse 断と大量 stderr|
|P2-2|§2 呼出元の分割、§4 判定順、§8 short/long/RESET の連続試験|
|P2-3|§8 実 Link の RELEASE 消失2例と変異、§9 owner 終了からの2秒|
|P3-1|段 A 1・5・6 配備権限、実パス、群停止と回収、echo を含む往復期限|

## REVIEW.fs3 対応表
|指摘|反映した所|
|---|---|
|P1-1|§6・§9 処理可能な断から2秒、固着時は最後の ALIVE 確認から11秒。§8 発音中の peer 閉鎖と再取得|
|P2-1|段 A 3・§5 `fonts` の生応答、指定 SF2 と子 PID・出力先の一致|
|P2-2|§6 PROBE 再提示前の準備照合、未送出503と本文配送中の切断。§8 両経路の試験|
|P2-3|§6 満了後の50＋350＋250＋350ms、§8 群消滅・wait、§9 消音列確認または故障子終了を採時|
|P3-1|段 A 5・§6・§8 RESET/CLOSE の500送出と旧所有失効、送出不能時の断・回収と§3 の SDK 判定|

- **段 B で決めた事 (ユーザー決定 2026-12-14「送った後は一律に切断」)**: PROBE の 200 の RESPONSE の送出に成功してから本文の配送が終わるまでを「配送中」とし、その間に失効したら、応答が途中で消えた場合も、届いて本文を待っている場合も、接続を切る (Link の通信は変えない)。§8 の 503 の確かめは、送出の前に失効した場合と、配送が終わった後の再提示で行う。
- **段 B で決めた事 2 (ユーザー決定 2026-12-14「agent を群ごと回収」)**: MIDI を有効にした時は、host agent にも専用のプロセスの群を作る。監視の期限などで agent を強制的に回収する時は、旧い agent の群に TERM/KILL を送り、supervisor が引き取った子 (HTTP GET・CLIP など他のサービスの子を含む) を非同期に wait して回収する。その時に進んでいた GET などは中断する (外で既に起きた副作用は戻らない)。普段の動きには触れない。受入に「OPEN と非同期の子がある時の agent の強制終了」を足す。
- **段 B で決めた事 3 (ユーザー決定 2026-12-14「KillMode=mixed を足す」)**: MIDI を有効にした時だけ、ホストのサービスの systemd の unit に KillMode=mixed を足す。止める時は supervisor にだけ TERM が届き、supervisor が §6 の消音と停止の順を守る。期限を過ぎて残った物は systemd が KILL する。

## U71 で外した物

段 C は以下を本文に優先する。

- 初回 WINDOW の 100 tick ごとの再提示と欠落試験・変異を U71 で外した。LAN での欠落時は既存の戻りを保ち、利用者が MIDI を開き直す。
- 旧 SDK と新像、新 SDK と旧像の実ロード試験を U71 で外した。現行同士の試験は残す。
- 合成表とローダの欄数境界試験・変異を U71 で外した。stub の nfunc 確認は残す。
- OPEN RELEASE だけを初回または 6 回連続で捨てる試験と再送・CONFIRM の変異を U71 で外した。
- 旧 RELEASE の再注入と人工的に遅らせた ALIVE ACK の段 C の試験を U71 で外した。
- host_read が指定量を超えて返す場合の分岐を U71 で外した。
