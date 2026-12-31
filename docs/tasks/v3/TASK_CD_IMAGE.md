# CD のイメージのマウントと CD の音楽の再生

> 状態: **受入待ち** (2026-12-31) — エミュレータの受入は合格、音の高さは未確認。残りは台帳の CD-AUDIO-RA266・CD-AUDIO-G4・CD-USER-IMAGES。
> 完了の基準: 段 S0〜S5 が main に入り、設計 §11 の受入の手順 1〜4 が PC-98 と PowerMac の両方で合格する。

## §0 ユーザー決定 (2026-12-31、U199)
- 「CDのイメージからマウントしてCDを再生したい」「イメージですがすべてのタイプで対応してください。」、使い方は「両方です」(聴く事と、アプリの BGM)。
- 資料の無い形式 (.ecm・.mdx・.b5t・.pdi・.isz など) は「いらない」、.chd は「はずす」。
- .ccd・.mds・.nrg・.cdi の資料に BizHawk (MIT) を使う (「１．OK」)。欄の位置と値だけを読み、コードは写さない。
- MP3 は「別のmp3デコーダーを設計用意するが今すぐではない。」。それまで MP3 の .cue は「対応していない」。

## §1 詳細設計 (確定)
全文は [CD_IMAGE_DESIGN](../../decisions/fs/CD_IMAGE_DESIGN.md)。解釈はユーザーランドの `libos32cd.a`、カーネルは KAPI `loop_attach_cd` 1 つ (v130)。入口は今の `losetup` と、一覧・書き出しの `cdimg` と再生の `mplay`。

| 段 | 中身 | 状態 |
|---|---|---|
| S0 | 新しいファイルと関数を全部スタブで置く、KAPI v130、dr_flac | 済 (main) |
| S1 | カーネルの対応表の読み、生の像の見分け、`losetup` の受け渡し | 済 (main) |
| S2 | ライブラリの核、.cue、WAVE、`cdplay -l`・`-a`・`-x`、像を作る台本 | 済 (main) |
| S3 | 再生と FLAC | 済 (main) |
| S4 | .toc・.ccd・.mds・.nrg・.cdi・.gdi | 済 (main) |
| S5 | 文書 | 済 (main) |

PM 決定: .cue の AIFF は「対応していない」。GUI の端末が `losetup` を断る件は、この票の範囲に入れない。
