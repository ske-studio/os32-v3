#!/usr/bin/env python3
"""Register the private kernel targets for the SDK's per-unit stamp wrapper."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'sdk'))
import rustc_stamp

if __name__ == '__main__':
    sys.exit(rustc_stamp.main({
        'x86-pc98-kernel': 'i386-os32-opna-kernel.json',
        'ppc-powermac-kernel': 'powerpc-os32-kernel.json',
    }))
