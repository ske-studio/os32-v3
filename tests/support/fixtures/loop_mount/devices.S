.section .rodata
.globl fat_image
fat_image:
.incbin "fat.img"

/* Only the foreground LAN lifecycle and floppy reads are exercised. */
.text
.macro unused name
.globl \name
\name:
    ud2
.endm
unused clock_read_date
unused disk_write
unused diskio_set_hdd_drive
unused diskio_set_hdd_ide_phys_size
unused diskio_set_hdd_partition
unused diskio_set_hdd_sector_size
unused fdc_media_gen
unused idle_wait_step
unused port_gate_get
unused port_gate_put
unused port_gate_set
unused port_get_status
unused port_hold_dropped
unused port_hold_take
unused port_putchar
unused sfs_client_quiesce
unused sfs_ensure_session
unused sfs_persistent_generation
unused sfs_request_deadline
unused sys_time_now
.section .note.GNU-stack,"",@progbits
