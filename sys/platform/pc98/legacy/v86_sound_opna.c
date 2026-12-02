#include "v86_sound.h"

int v86_sound_io(struct boot_fm *fm, u16 port, int writing, u8 data, u32 *value)
{
    if (!fm || !fm->device.state || !value || port < 0x188 || port > 0x18f) return OS32_ERR_INVAL;
    unsigned bank = (port >> 2) & 1;
    unsigned reg = bank * 256 + fm->index[bank];
    if (port & 1) {
        *value = 255;
        return 0;
    }
    if (!writing) {
        unsigned result;
        int edge = soft_opna_read(&fm->device, reg, !(port & 2), &result);
        *value = result;
        if (port & 2) {
            if (reg == 14) *value = 255; /* Joystick A disconnected. */
            else if (reg < 16) *value = fm->psg[reg];
            else if (reg != 0xff && reg != 0x108)
                *value = fm->index[bank];
        }
        return edge;
    }
    if (!(port & 2)) {
        fm->index[bank] = data;
        if (bank || data < 0x2d || data > 0x2f) return 0;
        reg = data;
        data = 0;
    } else if (reg >= 0x2d && reg <= 0x2f) return 0;
    if (reg < 16) fm->psg[reg] = data;
    return soft_opna_write(&fm->device, reg, data);
}
