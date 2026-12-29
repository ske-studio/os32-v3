---
name: os32-ci-inventory
description: 旧 CI と現行 CI の全件所要、登録検査と変異の数を比較する。
---

# os32-ci-inventory — CI の所要の棚卸し

旧 CI と切り替え直後の全件所要・登録数・変異数は [ci_v2 §7](../../../docs/design/tools/ci/ci_v2.md#7-旧経路の停止と撤去)、所要の定義と束の規則は [§6](../../../docs/design/tools/ci/ci_v2.md#6-全件の所要)、行ごとの重みは `tests/registry.toml`。
現行の所要は `tests.infra.ci collect` の bundle 別秒数と、同じ workflow 実行のジョブ所要を照合する。

PowerPC の束の重み (`ppc_seconds`) の採取・更新・更新後の照合は [registry_v2.md「PowerPC の構成別重み」](../../../docs/design/tools/checks/registry_v2.md#powerpc-の構成別重みppc_seconds) に従う。標本は成功した attempt の `summary-<N>` だけ。旧 workflow の `check-times-*` は使わない。

## G13 の並列化の記録

| 検査 / 構成 | 標本 run 48729117756 の行実測 | 並列化 | 理由 |
|---|---:|---|---|
| gfx2_draw_abi / pc98 | 460.51 秒 | 並列にしていない | `run_host` を使わず、段 C の `run_cases` 移行の対象外（CI_SPEED_DESIGN §5.6） |
