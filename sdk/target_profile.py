"""Target capabilities and SDK selections."""
# The SDK selection is one set: C runtime objects, link scripts, the Rust target,
# the linker emulation and the call ABI are chosen together (paths are relative
# to the SDK root: sdk/ in the tree, $(OS32_SDK) in a staged SDK).
SDK_FIELDS = ('call_abi', 'elf_emulation', 'crt_user', 'crt_shared', 'crt_resident',
              'app_link', 'app_sys_link', 'shlib_link', 'rust',
              'prefix', 'cross_dir', 'cflags', 'ldflags')
_X86_ARCH = ('-march=i386',)
_PPC_CPU = ('-mcpu=750',)
_PPC_ENDIAN = ('-mbig-endian',)
_PPC_CALL = ('-mhard-float', '-mcall-sysv', '-mno-eabi')
_PPC_DATA = ('-mno-altivec', '-msdata=none')
_X86_SDK = dict(
    prefix='i386-elf-', cross_dir='CROSS_DIR',
    nano_abi=_X86_ARCH,
    cflags=_X86_ARCH + ('-mno-red-zone', '-fcommon', '-ffunction-sections', '-fdata-sections'),
    ldflags=('-nostdlib', '--nmagic'),
    call_abi='i386-cdecl', elf_emulation='elf_i386',
    crt_user=('crt/crt0.o', 'crt/crt0_c.o', 'crt/syscalls.o', 'crt/makebuf.o', 'crt/help.o'),
    crt_shared=('crt/crt0.o', 'crt/crt0_c.o', 'crt/shared.o'),
    crt_resident=('crt/crt0.o', 'crt/crt0_c.o', 'crt/resident/syscalls.o',
                  'crt/help.o', 'crt/resident/nano_adapter.o'),
    app_link='link/app.ld', app_sys_link='link/app_sys.ld',
    shlib_link='link/shlib.ld', rust='rust/i686-os32-none.json')
_PPC_SDK = dict(
    prefix='powerpc-elf-', cross_dir='PPC_CROSS_DIR',
    nano_abi=_PPC_CPU + ('-m32',) + _PPC_ENDIAN + _PPC_CALL + _PPC_DATA,
    cflags=_PPC_ENDIAN + _PPC_DATA + _PPC_CPU + _PPC_CALL + ('-fno-common',),
    ldflags=('-z', 'noexecstack'),
    call_abi='powerpc-sysv', elf_emulation='elf32ppc',
    crt_user=('crt/ppc/crt0.o', 'crt/ppc/crt0_c.o', 'crt/ppc/syscalls.o', 'crt/ppc/makebuf.o', 'crt/ppc/help.o'),
    crt_shared=('crt/ppc/crt0.o', 'crt/ppc/crt0_c.o', 'crt/ppc/shared.o'),
    crt_resident=('crt/ppc/crt0.o', 'crt/ppc/crt0_c.o', 'crt/ppc/help.o',
                  'crt/ppc/resident/syscalls.o', 'crt/ppc/resident/nano_adapter.o'),
    app_link='link/ppc/app.ld', app_sys_link='link/ppc/app_sys.ld',
    shlib_link='link/ppc/shlib.ld', rust='rust/powerpc-os32-none.json')
PROFILES = {
    'x86-pc98': dict(elf_identity=(1, 1, 3), module_codec=True,
                     nano_builder='build_cross.sh', nano_receipt='os32-nano-build.json',
                     nano_lib='build/out/lib',
                     layout=True, link_guard=True,
                     sdk=True, **_X86_SDK),
    'ppc-powermac': dict(elf_identity=(1, 2, 20), module_codec=True,
                         nano_dry_run=True, nano_macros={b'#define __BIG_ENDIAN__ 1': True, b'_SOFT_FLOAT': False},
                         nano_builder='build_cross_ppc.sh', nano_receipt='os32-nano-build-powerpc.json',
                         nano_lib='build/out/ppc-powermac/user/lib',
                         layout=False, link_guard=True,
                         sdk=True, **_PPC_SDK),
}
MESSAGES = dict(module_codec='module', layout='kernel layout', link_guard='guarded-link',
                sdk='sdk')


class Unsupported(ValueError):
    """The target is unknown or lacks the capability (a refusal, not a defect)."""


def require(target, capability):
    if target not in PROFILES:
        raise Unsupported('unknown target ' + target)
    profile = PROFILES[target]
    if not profile[capability]:
        raise Unsupported('unsupported ' + MESSAGES[capability] + ' target ' + target)
    return profile


def sdk_values(target):
    """The SDK selection of a target. Call this before reading inputs, removing
    outputs or starting a tool: an unsupported target is refused here."""
    profile = require(target, 'sdk')
    values = {field: profile[field] for field in SDK_FIELDS}
    if not all(values.values()):
        raise ValueError('incomplete sdk target ' + target)
    return values


def check_elf_identity(path, profile):
    with open(path, 'rb') as stream:
        data = stream.read(20)
    if len(data) < 20 or data[:4] != b'\x7fELF' or data[5] not in (1, 2):
        raise ValueError('invalid ELF identity: ' + str(path))
    machine = int.from_bytes(data[18:20], 'little' if data[5] == 1 else 'big')
    if (data[4], data[5], machine) != profile['elf_identity']:
        raise ValueError('ELF target mismatch: ' + str(path))
