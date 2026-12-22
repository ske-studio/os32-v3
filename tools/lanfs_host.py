#!/usr/bin/env python3
import sys

if __name__ == "__main__":
    print("lanfs_host.py は host_agent に統合しました。設定例とサービス運用は docs/08_build.md「LAN 配信の起動」を参照。"
          "手動起動例 sudo python3 tools/host_agent_service.py --config /etc/os32/host-agent/enp1s0.json",
          file=sys.stderr)
    sys.exit(2)
