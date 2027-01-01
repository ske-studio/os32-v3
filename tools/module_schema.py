"""KMOD v1 wire order and component policies (TASK_T4_T6_MODULES §2-1).

gen_module_schema.py emits the C view; mkmod consumes this source directly.
"""

# (ELF data encoding, ELF machine, KMOD version, target tag, fixup bytes)
from typing import NamedTuple


class ModuleFormat(NamedTuple):
    encoding: int
    machine: int
    version: int
    tag: int
    reloc_bytes: int


MODULE_FORMATS = {
    'x86-pc98': ModuleFormat(1, 3, 1, 0, 4),
    'ppc-powermac': ModuleFormat(2, 20, 2, 20, 12),
}

HEADER_FIELDS = (
    'MAGIC', 'FORMAT', 'HEADER_SIZE', 'IMAGE_SIZE',
    'KAPI', 'LAYOUT', 'ABI', 'ID', 'PHASE', 'FLAGS',
    'MEM_SIZE', 'PAYLOAD_OFF', 'PAYLOAD_SIZE',
    'TEXT_OFF', 'TEXT_SIZE', 'RO_OFF', 'RO_SIZE',
    'DATA_OFF', 'DATA_SIZE', 'BSS_OFF', 'BSS_SIZE',
    'RELOC_OFF', 'RELOC_COUNT', 'IMPORT_OFF', 'IMPORT_COUNT',
    'EXPORT_OFF', 'EXPORT_COUNT', 'NAMES_OFF', 'NAMES_SIZE',
    'INIT', 'STOP', 'PAIR_CRC', 'IMAGE_CRC', 'OPS_VERSION',
    'RESERVED0', 'RESERVED1',
)
SYMBOL_KINDS = {'FUNC': 1, 'GETTER': 2, 'SETTER': 3, 'PTR': 4, 'OP': 5}
CONSTANTS = dict(
    HEADER_SIZE=144, PAGE_SIZE=4096, NAME_MAX=63, RECORD_SIZE=12,
    WORD_BYTES=4, RELOC_ENTRY_SIZE=MODULE_FORMATS['x86-pc98'].reloc_bytes,
    PPC_RELOC_ENTRY_SIZE=MODULE_FORMATS['ppc-powermac'].reloc_bytes,
    PPC_FORMAT_VERSION=MODULE_FORMATS['ppc-powermac'].version,
    PPC_TARGET_TAG=MODULE_FORMATS['ppc-powermac'].tag,
    IMPORT_HASH_OFF=0, IMPORT_VERSION_OFF=4, IMPORT_KIND_OFF=6, IMPORT_SLOT_OFF=8,
    EXPORT_HASH_OFF=0, EXPORT_SLOT_OFF=4, EXPORT_VERSION_OFF=6, EXPORT_ADDR_OFF=8,
    SYM_KIND_MIN=min(SYMBOL_KINDS.values()), SYM_KIND_MAX=max(SYMBOL_KINDS.values()),
    SECTION_COUNT=4, SECTION_BSS=3,
    TABLE_COUNT=4, RECORD_TABLES=3, TABLE_NAMES=3,
    NAME_HASH_BASIS=2166136261, NAME_HASH_PRIME=16777619,
    MAGIC=0x444f4d4b, FORMAT_VERSION=MODULE_FORMATS['x86-pc98'].version,
    PHASE_POST_ROOT=2, FLAG_PAIR=1,
)
# Consecutive section/table descriptors are (offset, size/count) word pairs.
PAIR_STRIDE = HEADER_FIELDS.index('RO_OFF') - HEADER_FIELDS.index('TEXT_OFF')
# Preserve existing IDs; AWACS follows PCM86.
MODULE_RECORD_CAP = 32
KDEBUG_OPS_NAMES = (
    'selftest_run', 'selftest_post_exec', 'audit',
    'selftest_post_probe', 'crt_diag_bootlog', 'gcap_capture',
    'gcap_active', 'gcap_keep_if', 'gcap_insn_abort', 'gcap_port_passed',
    'gcap_pass_in', 'gcap_pass_out', 'gcap_note_in', 'gcap_note_out',
    'gcap_detach', 'gcap_release', 'nic_trace', 'dbg_call', 'hwdev_core_get',
)
# These fields also define struct module_component_policy's generated row order.
POLICY_FIELDS = (
    'module_id', 'phase', 'required_flags', 'allowed_flags', 'stop_allowed',
    'ops_version', 'ops_slots', 'image_max', 'mem_max',
    'reloc_max', 'export_max', 'load_span_max',
)
COMPONENTS = (
    dict(
        name='KDEBUG', path='/boot/kdebug.bin',
        dependencies=(), required=False,
        module_id=1, phase=CONSTANTS['PHASE_POST_ROOT'],
        required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
        stop_allowed=0, positional_imports=1, ops_version=6, ops_slots=len(KDEBUG_OPS_NAMES),
        image_max=262144, mem_max=262144,
        reloc_max=16384, export_max=64, load_span_max=524288,
        init_symbol='kdebug_init', imports_symbol='kdebug_import_slots',
        ops_symbol='kdebug_ops', ops_names=KDEBUG_OPS_NAMES,
    ),

    # T4c-1 paired POST_ROOT SQLite; initialize returns the typed facade.
    dict(
        name='SQLITE', path='/boot/sqlite.mod',
        dependencies=(), required=True,
        module_id=2, phase=CONSTANTS['PHASE_POST_ROOT'],
        required_flags=CONSTANTS["FLAG_PAIR"], allowed_flags=CONSTANTS["FLAG_PAIR"], stop_allowed=0, positional_imports=0,
        ops_version=3, ops_slots=1, image_max=524288, mem_max=524288,
        reloc_max=4096, export_max=1, load_span_max=544768,
        init_symbol='sqlite_module_init', imports_symbol='sqlite_import_slots',
        ops_symbol='sqlite_module_ops', ops_names=('initialize',),
    ),

    # T5a-2 paired FEP depends on the private SQLite engine at POST_ROOT.
    dict(
        name='FEP', path='/boot/fep.mod',
        dependencies=(2,), required=True,
        module_id=3, phase=CONSTANTS['PHASE_POST_ROOT'],
        required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
        stop_allowed=0, positional_imports=0, ops_version=9, ops_slots=1,
        image_max=131072, mem_max=131072,
        reloc_max=4096, export_max=1, load_span_max=147456,
        init_symbol='fep_module_init', imports_symbol='fep_import_slots',
        ops_symbol='fep_module_ops', ops_names=('initialize',),
    ),

    # T5c-1: typed ROM glyph reader; Unicode and old font path stay core.
    dict(
        name='KCG', path='/boot/kcg.mod',
        dependencies=(), required=False,
        module_id=5, phase=CONSTANTS['PHASE_POST_ROOT'],
        required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
        stop_allowed=0, positional_imports=0, ops_version=1, ops_slots=1,
        image_max=16384, mem_max=81920,
        reloc_max=256, export_max=1, load_span_max=86016,
        init_symbol='kcg_module_init', imports_symbol='kcg_import_slots',
        ops_symbol='kcg_module_ops', ops_names=('initialize',),
    ),

    # T5c-2a: FM driver and snd share a tick and Key-OFF lifetime.
    dict(
        name='FM', path='/boot/fm.mod',
        dependencies=(), required=False,
        module_id=6, phase=CONSTANTS['PHASE_POST_ROOT'],
        required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
        stop_allowed=0, positional_imports=0, ops_version=7, ops_slots=1,
        image_max=65536, mem_max=65536,
        reloc_max=2048, export_max=1, load_span_max=81920,
        init_symbol='fm_module_init', imports_symbol='fm_import_slots',
        ops_symbol='fm_module_ops', ops_names=('initialize',),
    ),

    # T5c-2b: PCM keeps IRQ/tick and DMA stop evidence in one lifetime.
    dict(
        name='PCM', path='/boot/pcm.mod',
        dependencies=(), required=False,
        module_id=7, phase=CONSTANTS['PHASE_POST_ROOT'],
        required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
        stop_allowed=0, positional_imports=0, ops_version=2, ops_slots=1,
        image_max=65536, mem_max=65536,
        reloc_max=2048, export_max=1, load_span_max=81920,
        init_symbol='pcm_module_init', imports_symbol='pcm_import_slots',
        ops_symbol='pcm_module_ops', ops_names=('initialize',),
    ),

    # T5c-3: BIOS/I/O body; mandatory PTE and exception returns remain core.
    dict(
        name='V86', path='/boot/v86.mod',
        dependencies=(), required=False,
        module_id=8, phase=CONSTANTS['PHASE_POST_ROOT'],
        required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
        stop_allowed=0, positional_imports=0, ops_version=5, ops_slots=1,
        image_max=65536, mem_max=65536,
        reloc_max=2048, export_max=1, load_span_max=81920,
        init_symbol='v86_module_init', imports_symbol='v86_import_slots',
        ops_symbol='v86_module_ops', ops_names=('initialize',),
    ),

    # 82557 adapter and driver.
    dict(
        name='E82557', path='/boot/e82557.mod',
        dependencies=(), required=False,
        module_id=9, phase=CONSTANTS['PHASE_POST_ROOT'],
        required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
        stop_allowed=0, positional_imports=0, ops_version=7, ops_slots=1,
        image_max=65536, mem_max=65536,
        reloc_max=2048, export_max=1, load_span_max=81920,
        init_symbol='e82557_module_init', imports_symbol='e82557_import_slots',
        ops_symbol='e82557_module_ops', ops_names=('initialize',),
    ),

    # T5c-5b: HAL/board/chip body; permanent windows and identify stay core.
    dict(
        name='CIRRUS', path='/boot/cirrus.mod',
        dependencies=(), required=False,
        module_id=10, phase=CONSTANTS['PHASE_POST_ROOT'],
        required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
        stop_allowed=0, positional_imports=0, ops_version=3, ops_slots=1,
        image_max=65536, mem_max=65536,
        reloc_max=2048, export_max=1, load_span_max=81920,
        init_symbol='cirrus_module_init', imports_symbol='cirrus_import_slots',
        ops_symbol='cirrus_module_ops', ops_names=('initialize',),
    ),
    dict(name='HWDEV', path='/boot/hwdev.mod', dependencies=(1,), required=False,
         module_id=11, phase=CONSTANTS['PHASE_POST_ROOT'],
         required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
         stop_allowed=0, positional_imports=0, ops_version=2, ops_slots=2,
         image_max=262144, mem_max=262144, load_span_max=327680,
         reloc_max=16384, export_max=2,
         init_symbol='hwdev_init', imports_symbol='hwdev_import_slots',
         ops_symbol='hwdev_ops', ops_names=('initialize', 'get_probe_decls')),
    # HAL v2 A0 changes MODULE_ABI_GEN through the facade contract hash.
    # The ops slot layout/version stays unchanged (v2 is inside GfxBackend).
    dict(name='GEFORCE', path='/boot/geforce.mod', dependencies=(), required=False,
         module_id=12, phase=CONSTANTS['PHASE_POST_ROOT'],
         required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
         stop_allowed=0, positional_imports=0, ops_version=10, ops_slots=2,
         # HAL v2 I3 PM decision (2026-11-11): measured mem end 305,616 B;
         # pgalloc has no fixed band. Keep 64 KiB prefix allowance above mem_max.
         image_max=512 * 1024, mem_max=768 * 1024, load_span_max=832 * 1024,
         reloc_max=16384, export_max=2,
         init_symbol='geforce_module_init', imports_symbol='geforce_import_slots',
         ops_symbol='geforce_module_ops', ops_names=('initialize', 'get_probe_decls')),
    dict(name='TRIDENT', path='/boot/trident.mod', dependencies=(), required=False,
         module_id=13, phase=CONSTANTS['PHASE_POST_ROOT'],
         required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
         # F16 v2 context loans diagnostic ops (including poll), like GeForce;
         # get_probe_decls appends the private probe declaration export.
         stop_allowed=0, positional_imports=0, ops_version=6, ops_slots=4,
         image_max=65536, mem_max=65536, load_span_max=81920,
         reloc_max=2048, export_max=4,
         init_symbol='trident_module_init', imports_symbol='trident_import_slots',
         ops_symbol='trident_module_ops', ops_names=('initialize', 'prepare', 'restore', 'get_probe_decls')),

    dict(name='USB', path='/boot/usb.mod', dependencies=(), required=False,
         module_id=14, phase=CONSTANTS['PHASE_POST_ROOT'],
         required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
         stop_allowed=0, positional_imports=0, ops_version=1, ops_slots=1,
         image_max=65536, mem_max=65536, load_span_max=81920,
         reloc_max=2048, export_max=1,
         init_symbol='usb_module_init', imports_symbol='usb_import_slots',
         ops_symbol='usb_module_ops', ops_names=('initialize',)),

    dict(name='OHCI', path='/boot/ohci.mod', dependencies=(14,), required=False,
         module_id=21, phase=CONSTANTS['PHASE_POST_ROOT'],
         required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
         stop_allowed=0, positional_imports=0, ops_version=1, ops_slots=1,
         image_max=65536, mem_max=65536, load_span_max=81920,
         reloc_max=2048, export_max=1,
         init_symbol='ohci_module_init', imports_symbol='ohci_import_slots',
         ops_symbol='ohci_module_ops', ops_names=('initialize',)),

    dict(name='EHCI', path='/boot/ehci.mod', dependencies=(14,), required=False,
         module_id=22, phase=CONSTANTS['PHASE_POST_ROOT'],
         required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
         stop_allowed=0, positional_imports=0, ops_version=1, ops_slots=1,
         image_max=65536, mem_max=65536, load_span_max=81920,
         reloc_max=2048, export_max=1,
         init_symbol='ehci_module_init', imports_symbol='ehci_import_slots',
         ops_symbol='ehci_module_ops', ops_names=('initialize',)),

    dict(name='XGIP', path='/boot/xgip.mod', dependencies=(14,), required=False,
         module_id=25, phase=CONSTANTS['PHASE_POST_ROOT'],
         required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
         stop_allowed=0, positional_imports=0, ops_version=1, ops_slots=1,
         image_max=65536, mem_max=65536, load_span_max=81920,
         reloc_max=2048, export_max=1,
         init_symbol='xgip_module_init', imports_symbol='xgip_import_slots',
         ops_symbol='xgip_module_ops', ops_names=('initialize',)),

    dict(name='HIDPAD', path='/boot/hidpad.mod', dependencies=(14,), required=False,
         module_id=28, phase=CONSTANTS['PHASE_POST_ROOT'],
         required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
         stop_allowed=0, positional_imports=0, ops_version=1, ops_slots=1,
         image_max=65536, mem_max=65536, load_span_max=81920,
         reloc_max=2048, export_max=1,
         init_symbol='hidpad_module_init', imports_symbol='hidpad_import_slots',
         ops_symbol='hidpad_module_ops', ops_names=('initialize',)),

    dict(name='USBMOUSE', path='/boot/usbmouse.mod', dependencies=(14,), required=False,
         module_id=24, phase=CONSTANTS['PHASE_POST_ROOT'],
         required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
         stop_allowed=0, positional_imports=0, ops_version=1, ops_slots=1,
         image_max=65536, mem_max=65536, load_span_max=81920,
         reloc_max=2048, export_max=1,
         init_symbol='usbmouse_module_init', imports_symbol='usbmouse_import_slots',
         ops_symbol='usbmouse_module_ops', ops_names=('initialize',)),

    dict(name='USBKBD', path='/boot/usbkbd.mod', dependencies=(14,), required=False,
         module_id=23, phase=CONSTANTS['PHASE_POST_ROOT'],
         required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
         stop_allowed=0, positional_imports=0, ops_version=1, ops_slots=1,
         image_max=65536, mem_max=65536, load_span_max=81920,
         reloc_max=2048, export_max=1,
         init_symbol='usbkbd_module_init', imports_symbol='usbkbd_import_slots',
         ops_symbol='usbkbd_module_ops', ops_names=('initialize',)),

    dict(name='USBSTOR', path='/boot/usbstor.mod', dependencies=(14,), required=False,
         module_id=26, phase=CONSTANTS['PHASE_POST_ROOT'],
         required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
         stop_allowed=0, positional_imports=0, ops_version=1, ops_slots=1,
         image_max=65536, mem_max=65536, load_span_max=81920,
         reloc_max=2048, export_max=1,
         init_symbol='usbstor_module_init', imports_symbol='usbstor_import_slots',
         ops_symbol='usbstor_module_ops', ops_names=('initialize',)),

    dict(name='PCM86', path='/boot/pcm86.mod', dependencies=(), required=False,
         module_id=15, phase=CONSTANTS['PHASE_POST_ROOT'],
         required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
         stop_allowed=0, positional_imports=0, ops_version=1, ops_slots=1,
         image_max=65536, mem_max=65536, load_span_max=81920,
         reloc_max=2048, export_max=1,
         init_symbol='pcm86_module_init', imports_symbol='pcm86_import_slots',
         ops_symbol='pcm86_module_ops', ops_names=('initialize',)),

    dict(name='AWACS', path='/boot/awacs.mod', dependencies=(), required=False,
         module_id=16, phase=CONSTANTS['PHASE_POST_ROOT'],
         required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
         stop_allowed=0, positional_imports=0, ops_version=1, ops_slots=1,
         image_max=65536, mem_max=65536, load_span_max=81920,
         reloc_max=2048, export_max=1,
         init_symbol='awacs_module_init', imports_symbol='awacs_import_slots',
         ops_symbol='awacs_module_ops', ops_names=('initialize',)),
    dict(name='OPNA', path='/boot/opna.mod', dependencies=(), required=False,
         module_id=17, phase=CONSTANTS['PHASE_POST_ROOT'],
         required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
         stop_allowed=0, positional_imports=0, ops_version=1, ops_slots=1,
         image_max=262144, mem_max=262144, load_span_max=327680,
         reloc_max=16384, export_max=1,
         init_symbol='opna_module_init', imports_symbol='opna_import_slots',
         ops_symbol='opna_module_ops', ops_names=('init',)),
    dict(
        name='LGY98', path='/boot/lgy98.mod',
        dependencies=(), required=False,
        module_id=18, phase=CONSTANTS['PHASE_POST_ROOT'],
        required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
        stop_allowed=0, positional_imports=0, ops_version=1, ops_slots=1,
        image_max=65536, mem_max=65536,
        reloc_max=2048, export_max=1, load_span_max=81920,
        init_symbol='lgy98_module_init', imports_symbol='lgy98_import_slots',
        ops_symbol='lgy98_module_ops', ops_names=('initialize',),
    ),
    dict(
        name='GEM', path='/boot/gem.mod',
        dependencies=(), required=False,
        module_id=19, phase=CONSTANTS['PHASE_POST_ROOT'],
        required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
        stop_allowed=0, positional_imports=0, ops_version=1, ops_slots=1,
        image_max=65536, mem_max=65536,
        reloc_max=2048, export_max=1, load_span_max=81920,
        init_symbol='gem_module_init', imports_symbol='gem_import_slots',
        ops_symbol='gem_module_ops', ops_names=('initialize',),
    ),
    dict(
        name='ATAPI', path='/boot/atapi.mod',
        dependencies=(), required=False,
        module_id=20, phase=CONSTANTS['PHASE_POST_ROOT'],
        required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
        stop_allowed=0, positional_imports=0, ops_version=1, ops_slots=1,
        image_max=65536, mem_max=65536,
        reloc_max=2048, export_max=1, load_span_max=81920,
        init_symbol='atapi_module_init', imports_symbol='atapi_import_slots',
        ops_symbol='atapi_module_ops', ops_names=('initialize',),
    ),
    dict(
        name='FATX', path='/boot/fatx.mod',
        dependencies=(), required=False,
        module_id=30, phase=CONSTANTS['PHASE_POST_ROOT'],
        required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
        stop_allowed=0, positional_imports=0, ops_version=2, ops_slots=1,
        image_max=131072, mem_max=131072,
        reloc_max=4096, export_max=1, load_span_max=147456,
        init_symbol='fatx_module_init', imports_symbol='fatx_import_slots',
        ops_symbol='fatx_module_ops', ops_names=('initialize',),
    ),
    dict(name='RAGE128', path='/boot/rage128.mod', dependencies=(), required=False,
         module_id=31, phase=CONSTANTS['PHASE_POST_ROOT'],
         required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
         stop_allowed=0, positional_imports=0, ops_version=6, ops_slots=1,
         image_max=256 * 1024, mem_max=384 * 1024, load_span_max=448 * 1024,
         reloc_max=8192, export_max=1,
         init_symbol='rage128_module_init', imports_symbol='rage128_import_slots',
         ops_symbol='rage128_module_ops', ops_names=('initialize',)),
    dict(name='ES1370', path='/boot/es1370.mod', dependencies=(), required=False,
         module_id=32, phase=CONSTANTS['PHASE_POST_ROOT'],
         required_flags=CONSTANTS['FLAG_PAIR'], allowed_flags=CONSTANTS['FLAG_PAIR'],
         stop_allowed=0, positional_imports=0, ops_version=1, ops_slots=1,
         image_max=65536, mem_max=65536, load_span_max=81920,
         reloc_max=2048, export_max=1,
         init_symbol='es1370_module_init', imports_symbol='es1370_import_slots',
         ops_symbol='es1370_module_ops', ops_names=('initialize',)),
)


def validate_components(rows=COMPONENTS):
    """Reject incomplete policies before either mkmod or C generation uses them."""
    def require(ok, message):
        if not ok:
            raise ValueError(message)
    require(len(rows) <= MODULE_RECORD_CAP, 'module record capacity exceeded')
    ids = [row['module_id'] for row in rows]
    require(len(set(ids)) == len(ids), 'duplicate module ID')
    require(all(mid >= 1 for mid in ids), 'invalid module ID')
    for field in ('name', 'path'):
        require(len({row[field] for row in rows}) == len(rows), 'duplicate ' + field)
    by_id = {row['module_id']: row for row in rows}
    visiting, done = set(), set()
    def visit(mid):
        require(mid in by_id, 'unknown dependency ID')
        require(mid not in visiting, 'dependency cycle')
        if mid in done:
            return
        visiting.add(mid)
        row = by_id[mid]
        require(row['phase'] == CONSTANTS['PHASE_POST_ROOT'], 'unknown module phase')
        require(len(set(row['dependencies'])) == len(row['dependencies']), 'duplicate dependency')
        for dep in row['dependencies']:
            visit(dep)
            require(by_id[dep]['phase'] <= row['phase'], 'dependency phase')
        visiting.remove(mid)
        done.add(mid)
    for mid in ids:
        visit(mid)


validate_components()
ALLOWED_MODULE_IDS = {row['name']: row['module_id'] for row in COMPONENTS}
CONSTANTS.update(('ID_' + name, value) for name, value in ALLOWED_MODULE_IDS.items())
POLICIES = {row['module_id']: row for row in COMPONENTS}
