/* The first replacement shrinks from 8 to 2 blocks. A new 10-block
 * file then needs only four blocks beyond the initial allocation. */
static int estimates(void)
{
    u32 offsets[] = {0, 17};
    u8 entries[34] = {1, 0, 1, 0, 0, 8, [16]='a', 1, 0, 1, 0, 0, 40, [33]='b'};
    api = &mock;
    dest = "/a";
    temp = "/.hs~a";
    length = 8192;
    g_inventory = (HsInventory){.count = 2, .offsets = offsets, .data = entries};
    g_inventory_active = 1;
    available = 19;
    if (inventory_room("/")) return 1;
    if (inventory_room("")) return 6;
    available = 20;
    if (!inventory_room("/")) return 2;
    g_inventory.count = 1;
    entries[5] = 32;
    available = 23;
    if (!inventory_room("/")) return 3;
    g_force = 1;
    if (inventory_room("/")) return 4;
    temp_exists = 1;
    if (!inventory_room("/")) return 5;
    temp_exists = g_force = 0;
    /* /a shrinks on the front. Its released blocks cannot fund /db/b. */
    u8 split[] = {1,0,1,0,0,8,[16]='a',1,0,4,0,0,40,[33]='d','b','/','b'};
    g_inventory.data = split;
    g_inventory.count = 2;
    str_ncpy(usr_dev, "hd1", sizeof(usr_dev));
    str_ncpy(usr_path, "/usr", sizeof(usr_path));
    usr_ready = 1;
    available = 18;
    rear_available = 26;
    if (!inventory_room("/")) return 7;
    rear_available--;
    if (inventory_room("/")) return 8;
    /* The same 10 KiB takes three 4 KiB blocks. */
    rear_block = 4096;
    rear_available = 19;
    if (!inventory_room("/")) return 10;
    rear_available--;
    if (inventory_room("/")) return 11;
    rear_block = 1024;
    rear_available = 26;
    available--;
    if (inventory_room("/")) return 9;
    usr_ready = *usr_dev = g_inventory_active = 0;
    g_inventory = (HsInventory){0};
    return !inventory_room("/");
}

void _start(void)
{
    int result = estimates();
    console_printf(0, "estimate=%d blocks=%u,%u,%u,%u\n", result,
                   inst_file_blocks(12288), inst_file_blocks(13312),
                   inst_file_blocks(268 * 1024), inst_file_blocks(269 * 1024));
    length = 1;
    source = "/host/bin/gshell.bin";
    dest = "/hd0/bin/gshell.bin";
    temp = "/hd0/bin/.hs~gshell.bin";
    data[0][0] = 'B';
    data[1][0] = 'A';
    available = 16;
    char *one[] = {"hsync", "--root", "/hd0", "--force-kapi", "bin/gshell.bin"};
    for (int i = 0; i < 2; i++) {
        if (i) {
            available = 100;
            write_error = OS32_ERR_NOSPC;
        }
        attempts = 0;
        int rc = hsync_main(5, one, &mock);
        console_printf(0, "single=%d old=%c temp=%d writes=%d\n", rc, data[1][0], temp_exists, attempts);
    }
    write_error = 0;
    available = 16;
    tree_bytes = sizeof(inventory_data);
    descriptor[24] = inventory_data[8] = tree_bytes;
    inventory_data[12] = 1;
    u8 *record = inventory_data + HSI_HEADER_SIZE;
    record[0] = record[2] = record[4] = 1;
    record[16] = 'a';
    u32 crc = crc32_core_final(crc32_core_update(CRC32_INIT, record, 17));
    for (int i = 0; i < 4; i++) inventory_data[16+i] = crc >> (8*i);
    char *dir[] = {"hsync", "--root", "/hd0", "--force-kapi", ".deploy", "--fep-off", "-n"};
    for (int argc = 6; argc <= 7; argc++) {
        attempts = 0;
        int rc = hsync_main(argc, dir, &mock);
        console_printf(0, "stop=%d writes=%d suspends=%d\n", rc, attempts, suspends);
    }
    __asm__ volatile("int $0x80" :: "a"(1), "b"(0));
}
