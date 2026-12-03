"""Run the kdebug SLACK entry and check the acceptance reader independently."""
from pathlib import Path
import subprocess
import sys
import tempfile
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
sys.path.insert(0, str(ROOT / 'tools/ops'))
import kselftest_hdd
from kselftest_slack import verify_slack

FIXTURE = ROOT / 'tests/support/fixtures/kselftest_slack'


def verify_failed_observation(out):
    boot_log = (FIXTURE / 'weekly.txt').read_bytes()
    error = RuntimeError('HDD shell did not start')
    start = subprocess.CompletedProcess(['start'], 0)
    with patch.object(kselftest_hdd, 'observe_boot', side_effect=error), \
            patch.object(kselftest_hdd, 'stop_slot') as stop, \
            patch.object(kselftest_hdd, 'extract_partition') as extract, \
            patch.object(kselftest_hdd, 'debugfs') as read:
        extract.side_effect = lambda *args: stop.assert_called_once()
        read.return_value = subprocess.CompletedProcess(['debugfs'], 0, stdout=boot_log)
        try:
            kselftest_hdd.collect_boot(start, 1, 'api', None, 'exe',
                                     out / 'hdd', out / 'partition', out)
        except RuntimeError as caught:
            if caught is not error:
                raise Failure('original observation error was replaced') from caught
        else:
            raise Failure('original observation error was swallowed')
    log = out / 'boot.log'
    if not log.exists() or log.read_bytes() != boot_log:
        raise Failure('boot.log not recovered after observation failure')


def verify(config):
    layout = (FIXTURE / 'layout.txt').read_text()
    try:
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp)
            (out / 'kernel.map').write_text(layout)
            (out / 'boot.log').write_text((FIXTURE / 'weekly.txt').read_text())
            (out / 'counters.json').write_text((FIXTURE / 'counters.json').read_text())
            kselftest_hdd.verify_boot(out, 'abcdef0' + '1' * 33, '1234abcd', 'weekly')
            (out / 'boot.log').unlink()
            verify_failed_observation(out)
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / 'guest'
            subprocess.run(['gcc', '-Wall', '-Werror', '-I.', FIXTURE / 'guest.c',
                            '-o', exe], check=True)
            def run(marker, pages, busy):
                return subprocess.check_output(['qemu-x86_64', exe, str(marker), str(pages),
                                                str(busy)], text=True)
            for marker, mode in enumerate(('normal', 'weekly')):
                for busy in (0, 2):
                    log = run(marker, 3, busy)
                    verify_slack(layout, log, mode)
                    expected = ('passes=1 fail=0 allocations=1' if not marker else
                                'passes=15 fail=0 allocations=8')
                    if expected not in log.splitlines():
                        raise Failure(f'{mode} counter or allocation imbalance: {log}')
                empty = layout.replace('0x00372000', '0x00375000')
                log = run(marker, 0, 0)
                verify_slack(empty, log, mode)
                if 'passes=1 fail=0 allocations=0' not in log:
                    raise Failure('empty range touched')
            for marker, pages in [(2, 3), (3, 3), (4, 3), (1, -1)]:
                if 'passes=0 fail=1 allocations=0' not in run(marker, pages, 0):
                    raise Failure('invalid marker or reversed range accepted')
    except ValueError as error:
        raise Failure(str(error)) from error


if __name__ == '__main__':
    main(lambda config: None, verify)
