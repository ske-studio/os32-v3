# sys/fs/ext2/ext2_inode.c — ext2 inode とブロック管理

> 状態: **現行 (2026-12-24)**

inode の読書きとブロック・inode の割当てを扱う。
間接ブロック表の操作と解放を行う。
read 入口は [inode 1 枠](ext2_inode_cache.md)、bmap は [間接表 2 枠](ext2_inode_indirect_cache.md)
へ接続する。同期writeは [bitmap](ext2_inode_write_bitmap.md)・
[表](ext2_inode_write_bmap.md)・[生inode](ext2_inode_write_cache.md) を別枠へ保持する。全失効の薄い束ね口は [ext2_priv](ext2_priv.md) の契約に従う。

## 解放のまとめ書き

削除・切り詰め・置き換えでは、inode の参照を媒体から外した後、データ、配下を返し終えた間接表の順で返す。
同じグループの bitmap を保持し、グループの切替時、256 個の消去ごと、最後に変更分を書く。
書けた bitmap は同じグループで再読しない。既に空きのビットは数えず、書けた分だけ SB と GD の空き数を増やす。
書けない時は保持分を捨て、漏れを IO で返す。電源断で増え得る漏れは最大 256 KiB。

登録検査 `ext2_free_run` は 24 MiB の模型で 9 MiB のファイルが 1〜255 個をためたままグループをまたぐ配置を確かめる。
rm・O_TRUNC・rename で旧ファイルを返す間の bitmap は読み 8 回以下、書き 48 回以下、1 回に消すのは最大 256 ビット。
残ったファイルも消し、3 枚の bitmap と VFS・媒体の SB・GD の空き数が元に戻ることを照合する。
1 ブロックの rm は読み 1 回・書き 1 回。

## 落とし穴

- **解放中の scratch**: 歩きの間は `ctx->aux_buf` に bitmap を持ち越す。三重間接の根は閉じた書き込みの作業域の
  枠 0、単間接と二重間接の外側は `ctx->block_buf`、内側は `ctx->data_buf` に置く。aux を使う割当・単独解放・bmap 更新を挟まない。

- **参照を外してから解放**: inode が指すブロックを先に再利用すると、失敗時に別ファイルと共有される。
  inode のポインタをゼロにして媒体へ書いてから解放し、失敗時は漏れを許して参照を守る (`sys/fs/ext2/ext2_inode.c`, `sys/fs/ext2/ext2_inode.c`)。
  最後の名前が消えた時だけ file_acl も外し、ext2_inode_xattr.inc で属性の参照を減らす。
  共有なら見出しを読み書きし、単独なら見出しを読んでビットマップを読み書きする。
  属性を返した後でも、データ解放と空き数の同期が済む前の停止では漏れや数のずれが残り得る。
  I/O 失敗を空きや不存在に変換しない。回帰は `test_b8_open.py (旧版 6455da9bbf55)`。

D6の未公開builderはext2_write_release_blocksを使い、同じ解放走査でmetadata IO後の
書込みを止める。既存truncate/unlink等の境界と解放契約はext2_release_blocksへ残す。
