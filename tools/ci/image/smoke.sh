#!/usr/bin/env bash
# Runs in the final image with the candidate checkout mounted read-only at /src.
set -euo pipefail
cd /src
for target in i386-elf powerpc-elf; do
    prefix=/opt/cross
    profile=x86-pc98
    receipt=os32-nano-build.json
    if [[ $target == powerpc-elf ]]; then
        prefix=/opt/cross-ppc
        profile=ppc-powermac
        receipt=os32-nano-build-powerpc.json
    fi
    cc="$prefix/bin/$target-gcc"
    for binary in "$cc" "$("$cc" -print-prog-name=cc1)" "$prefix/bin/$target-ld"; do
        ldd "$binary" > /tmp/ldd
        if grep -q 'not found' /tmp/ldd; then cat /tmp/ldd; exit 1; fi
    done
    printf '#include <stdio.h>\n#include <string.h>\nint main(void){return (int)strlen("ok");}\n' |
        "$cc" -x c -fno-builtin - -nostartfiles -Wl,-e,main -o /tmp/probe
    test -s "$prefix/$receipt"
    python3 -B tools/check_nano_inputs.py --target "$profile" --cross-dir "$prefix" | grep -Fx 'nano inputs PASS: build receipt'
done
# Linux user-mode exit(0), using the cross tools to produce static ELF probes.
printf '.global _start\n_start: mov $1,%%eax; xor %%ebx,%%ebx; int $0x80\n' > /tmp/i.S
printf '.global _start\n_start: li 0,1; li 3,0; sc\n' > /tmp/p.S
/opt/cross/bin/i386-elf-gcc -nostdlib /tmp/i.S -o /tmp/i
/opt/cross-ppc/bin/powerpc-elf-gcc -nostdlib /tmp/p.S -o /tmp/p
qemu-i386 /tmp/i
qemu-ppc /tmp/p
test -s /usr/share/qemu/openbios-ppc
sha256sum /usr/share/qemu/openbios-ppc
qemu-system-ppc --version
genisoimage --version
xorriso -version
genisoimage -quiet -o /tmp/probe.iso /tmp/i
dd if=/dev/zero of=/tmp/hfs bs=1M count=2 status=none
hformat -l probe /tmp/hfs
hmount /tmp/hfs
hcopy -r /tmp/i :probe
hcopy -r :probe /tmp/hfs-copy
cmp /tmp/i /tmp/hfs-copy
humount
library=/usr/lib/x86_64-linux-gnu/faketime/libfaketime.so.1
test -f "$library"
test "$(TZ=UTC LD_PRELOAD="$library" FAKETIME='2000-01-02 03:04:05' date '+%F %T')" = '2000-01-02 03:04:05'
rustc -Vv
cargo -V
test -s "$(rustc --print sysroot)/lib/rustlib/src/rust/library/core/src/lib.rs"
pip check
python3 -c 'import clang.cindex, fontTools, lz4, markdown_it, numpy, pandas, PIL, serial, yaml, zopfli'
ccache --version
for family in inconsolata jfdot-shinonome16; do
    python3 tools/fetch_fonts.py --family "$family" --font-dir /opt/os32/fonts --check
done
test -s /usr/share/doc/os32-ci/NOTICE
echo "runtime smoke PASS"
