# サウンド・入力の HAL (DirectSound・XInput 相当の土台)

> 状態: **実装中 (2026-12-13)** — A0・AV0・R0a/b/c・F1 と IS は main。合成時計は KAPI v95、ソフト OPNA の装置化の段1〜4と snd2_chip_run は KAPI v97 として main。ソフト OPNA は lead 7、合成・出力は 22.05 kHz (U53)。段5の PowerMac PCM は別票。欠音 (SND-SOFT-GAP) は追加の採取を打ち切って閉じた (94249a41c)。IRQ は S2/S3 が実装済みで、86 と 118 の同時オンは NP21/W の受入。IF=0・IRQ0 など診断の像の 3 件は 2026-12-30 に台帳から閉じた (8b17ef5be)。内蔵 PCM の製品 S4 は別に照合し、IRQ12 の入口の計測を足した後 (4bd62e358) の再測定と製品の合否は未確認。パッドの [P0 の設計](../../decisions/sound/PADMAP_P0_DESIGN.md) は確定。P0〜P2 (P2e まで) と一般の HID (hidpad.mod、P4・P5 に当たる) は main、P3 (Xbox 360) は main (ae6604231、xgip_pad.c)、残りは Ra266 の確認 (台帳 XUSB-RA266)。IS の NP21/W 測定条件は §0 の決定を参照。

## 0. ユーザー決定 (原文)
- IS 受入 (2026-11-25):「実機で測ってから決める (推奨)」。選択肢の説明「実機で 0 なら NP21/W の DMA の粗さによるものとして、NP21/W の受入は lead を 1 増やす等で扱う」。
- 照合結果: 11-25 の決定に基づく Ra266 の通常再生は lead 3・60 秒で欠音報告なし、underrun 0。NP21/W は lead 3 の間欠欠音を記録済み。lead 4 で生 PCM とゲスト計数を照合し、冷起動は SND-WAVE-COLDSTART で追い、2026-12-18 に pc98emu req349 (冷えた起動 2 回で underruns=0) で閉じた (閉鎖台帳 `docs/archive/v3/DEFERRED_CLOSED.md`)。記録: `~/os32-tmp/run/snd-accept3/RA266.md`、`~/os32-tmp/run/snd-gap/OBS.md`。
- QEMU の PCM の試験の装置 (2026-11-24、PowerPC の PM 経由で起こし本線で原文を確かめた):「ES1370」(PCI)、設計は [ES1370_DESIGN](../../decisions/sound/ES1370_DESIGN.md)。実装する (DECISIONS U212)。始めるのは PowerMac の側の今の仕事の後。
- 承認 (2026-11-14):「推奨: 16 枠に広げ、上限は定数 1 か所 (IN2_MAX_DEV) で持つ」→「OK」。
決定の全文の原文は確定設計の冒頭が参照する記録 (~/os32-tmp/run/hal-av/DECISIONS.md) にある。主なもの:
- 「一つのアプリが占有する作りで大丈夫です。」「これはシングルタスク」/「1khz tickの実装前提」
- 「synthの置き場は変更して構いません。出来るだけシンプルにするのでHAL側に寄せるほうが良いです。ただ、カーネルに直にミキサーを実装するのは反対です。」
- 「入力に関しては現代のデバイスのほとんどがXinputなのでこれをベースに考えてdirectx世代に互換ラッパーを用意するほうが良いと思います。」
- 「MMLを一旦廃止にしても良い」/「V86側を変更して対処」/「libos32sndを廃止して新しい仕組みで統合」
- 「カーネルのサウンド要件にFM音源やPSG音源の口がない。ネイティブ側にあればこちらを使う様にしたい。」/「ハードウェアより上位を求められればソフトウェアにするか未対応扱いにするかはユーザーの判断で変えられるように。…」
- 承認 (2026-11-09):「その他はOK」— ミキサはカーネルと HAL の間の層として明記 (追記 3)、MML の KAPI 10 欄は「v3の最後のKAPIの整理時の削除対象」、game は「開発中なので無視でいいです」。

## 1. 詳細設計 (確定) の要約
全文は [AV_HAL_DESIGN](../../decisions/sound/AV_HAL_DESIGN.md)。
- カーネル: 装置の一覧と能力の表・PCM 1 本・位置・DSP の口・FM/PSG チップの口 (追記 2)・前景・入力 (raw 128・独占・パッド 4 台・1ms)。ミキサ無し。
- libos32snd はミキサ・voice・MIDI と実チップの選択を扱う。PC-98 の MUCOM は仮想 OPNA を chip HAL から開き、装置が PCM を提出する。
- 段: HAL v2 A0・KAPI v89 の容量拡張 → AV0 (宣言と MML の廃止) → 入力の段 → 1kHz tick 段 B → 音の段 (S・C) → 合成器の照らし直し → L・V → USB 段 1 の後に P。約 8,600 行。

## 2. 音の段の状態
| 段 | 状態 |
|---|---|
| IS・K1・E1・C2/C3 | PCM 補充、v1 shim、音源の列挙・回収は main (`248ba9a42`・`e821bda12`)。IRQ12 の S2/S3 は `be91d5ed0`・`c6a9d17ec`。IS の実機通常再生は合格。初段 S4 の NP21/W は req84 で合格。Ra266 の製品 IRQ12 S4 は未測定。実 86+WSS／実 118 の物理ボードは無いので、NP21/W で 86 と 118 を両方オンにして動いた物を正とする (ユーザー 2026-12-02「物理デバイスがないのでNP21Wで86と118をオンにして動作したものを正とする」)。受入は pc98emu で両方オンの構成の PCM・FM・V86 の FM を確かめて閉じる。記録: `~/os32-tmp/run/int1127v-boot-pc98/req84-report.txt`。 |
| 合成時計 | MUCOM・V86 の SOFT 経路は main (`c36d99df7`・`fdf30fc5d`・`b1fd2381f`、KAPI v95)。旧 V/L/Q の各段との対応は未確認。 |
| U53 段 1〜3 | ソフト OPNA の装置化、リズム、HAL の chip 登録と MUCOM の接続は main (`9664bb464`・`ea283704e`・`7596cf4ba`、KAPI v97)。合成・出力 22.05 kHz と lead 7 の試聴記録は [決定一覧](../restructure/DECISIONS.md) U53。転送一括化 `92aa68a98` の受入は未確認。 |
| U55 受入 | 86+118 は NP21/W で同時オンにして PCM・FM・V86 FM を確認。Ra266 内蔵 PCM の製品 S4 は実機で確認する。 |
| U53 段 4・5 | 段 4 (PC-98 の MUCOM は chip HAL の仮想装置だけ、ユーザーランドの合成を撤去、曲の終わりは装置の DRAIN) は main `b94645d20`・`adda25314`。段 5 (PowerMac の PCM の出口) は[設計済み](../../decisions/ppc/PPC_SOUND_DESIGN.md) (2026-12-23、段 S1〜S6)。対象は PowerMac3,3 の Screamer だけ (ユーザー 2026-12-23: 7450・7455 の実機は「ない（故障中）」)。LAN_BULK の実装の後に S1 から着手 (ユーザー 2026-12-23「PPCがLANの実装が終わったら音の出口に。」)。S1 は装置 0 のまま KAPI と診断を接続。起動確認待ち。S2 は awacs 本体・host 模型・kmemset を実装。S3 は OF 捕捉・非キャッシュ写像・awacs.mod の同梱と登録を実装。S5 の整数専用核を M2 で opna.mod に移し、S6 で G4 全機種にソフト OPNA を登録。試験像の QEMU 7450 で両部品の起動 rc = 0。S4 (PCM) は G4 の実機で合格 (2027-01-01、録音とユーザーの耳で途切れ無し、ユーザー「音は受け入れとして良い」)。S6 (ソフト OPNA) の実機の余裕は台帳 PPC-OPNA-S6。 |

- PowerMac の KAPI で提供者が無いまま残る口は音だけ: `snd2_*`・`pcm_*` は段 5 で提供する。旧 FM・SSG の 6 口は無くてよい (ユーザー決定 2026-11-18)。`buz_on`・`buz_off` は音の出口ができた後に、不在のままでよいかを再判定する (票 TASK_PPC_KAPI_FILL から、2026-12-23)。

ソフト OPNA の段 4 で PC-98 の MUCOM は chip HAL の仮想装置を使う。合成と PCM 提出は装置が担う。段 5 で PowerMac の製品にも mucom のコンパイルと再生を揃えた。
