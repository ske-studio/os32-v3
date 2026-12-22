"""Read the configured virtual CD through the connected mac99 shell."""
# 期待の出所: 本線 sol 6add114 第 1 回 P3
from contextlib import redirect_stderr
from io import StringIO
import json
from tempfile import TemporaryDirectory
from unittest.mock import patch
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.system.ppc_netcd import Failure, connected, media


def iso_options():
    import host_agent

    def reject(args, reason):
        errors = StringIO()
        with patch.object(sys, "argv", ["host_agent", *args]), redirect_stderr(errors), patch.object(host_agent, "HostAgent", side_effect=Failure(reason)) as start:
            try:
                host_agent.main()
            except SystemExit as exc:
                if exc.code == 2 and reason in errors.getvalue() and not start.called:
                    return
            raise Failure(reason)

    reject(["--iso", "cli.iso"], "--iso requires --file-root")
    with TemporaryDirectory() as directory:
        config = dict(iface="en0", root=directory, peer="02:00:5e:00:00:02", backend="bridge",
                      iso="relative.iso")
        config.update({"state-dir": directory, "frame-endpoint": "127.0.0.1:8026",
                       "operator-endpoint": "127.0.0.1:8027"})
        path = Path(directory) / "host.json"
        path.write_text(json.dumps(config))
        args = ["--config", str(path), "--iso", "cli.iso"]
        reject(args, "iso must be an absolute path")
        config["iso"] = str(Path(directory) / "install.iso")
        path.write_text(json.dumps(config))

        class Started(Exception):
            pass

        # LAN_BULK_STAGE8_DESIGN: the command line overrides the configuration.
        for argv, expected in ((args[:2], config["iso"]), (args, "cli.iso")):
            with patch.object(sys, "argv", ["host_agent", *argv]), patch.object(host_agent, "HostAgent", side_effect=Started) as start:
                try:
                    host_agent.main()
                except Started:
                    pass
                start.assert_called_once()
                if start.call_args.kwargs.get("iso") != expected:
                    raise Failure("configured ISO missing at startup")


if __name__ == "__main__" and sys.argv[2] == "verify":
    try:
        iso_options()
        connected(media("connected"))
    except Failure as exc:
        print(exc)
        sys.exit(1)
