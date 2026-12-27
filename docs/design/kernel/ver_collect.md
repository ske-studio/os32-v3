# sys/kern/ver_collect.c — 設計
> 状態: **現行 (2026-10-31)** — 出所: VER_INFO_DESIGN (D1 で移した)
ソース: `sys/kern/ver_collect.c`

`x86 32-bit PM+Paging; calib=measured/default`。
型番・メーカー・MHz は unknown 相当として表示しない。較正は周波数測定でも CPUID 判定でもない

| 行 | 出す値／取り方 | 取れないとき／意味の限界 |
|---|---|---|
| PIT | `8254 tick=100Hz input=1996800Hz`。pit_get_setup() の valid/hz/clk_hz（sys/platform/pc98/pit.c） | valid=0 なら `PIT: unknown`。PIT_HZ の表示だけで実設定を代用しない |
| KBD | `8251-compatible; IRQ1 (configured)`。既存 KBD IRQ 定義を使用 | ドライバ構成を表示。kbd_diag の IRQ 数ゼロを未搭載判定に使わず、I/O 読出しも不要 |
| SER | `8251 baud=9600 mode=compat FIFO=yes/no`。serial_get_status()（sys/dev/char/serial.c） | 戻り負なら `SER: not initialized`。FIFO 搭載と VFAST 動作中を分ける |
| SND | `OPN=configured PCM=CS4231 (default), PC-9801-86` など。snd2_dev_info の登録順で既定に (default) を付ける | FM 実在は unknown。sys/dev/sound/fm/fm.c の BUSY 成功はチップ同定ではない。PCM の none は未検出またはモジュール未読込 |
| GFX | `98/PEGC/Cirrus WxHxB bpp; active/GUI target`。下記 getter の保存値 | Cirrus が候補で未 probe の間、または寸法・backend が不明なときは unknown。CUI 時の target を実描画モードと呼ばない |

- drivers/sound/fm/snd_engine.c の snd_init は再生状態の初期化であり、FM 搭載検出ではない。

- ver_collect はゼロ初期化後、保存値を集める。両機種とも DB フックがあれば services_ver_state を呼び、なければ MINIMAL、public=0 とする。PC-98 は FPU・PIT・割込みベクタ・PCM を、PowerMac は PVR・MPIC と FD 像の起動元を記録する。
- boot_image_info と kapi_mem_stat の既存取得関数を直接呼ぶ。公開 KAPI をカーネルから再入呼出ししない。
