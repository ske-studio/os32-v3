#define PLATFORM_IDE_HPA_LIFT 1
u8 atapi_fake_in(int reg);
void atapi_fake_out(int reg, u8 value);
void atapi_fake_read(void *dst, u32 words);
void atapi_fake_select(int bank);

static inline void ide_bus_select(int bank) { atapi_fake_select(bank); }
static inline u8 ide_bus_in(int reg) { return atapi_fake_in(reg); }
static inline void ide_bus_out(int reg, u8 value) { atapi_fake_out(reg, value); }
static inline u8 ide_bus_alt(void) { return atapi_fake_in(IDE_REG_STATUS); }
static inline void ide_bus_ctl(u8 value) { (void)value; }
static inline u16 ide_bus_data_word(void)
{
    u8 word[2];
    atapi_fake_read(word, 1);
    return (u16)word[0] | ((u16)word[1] << 8);
}
static inline void ide_bus_data_read(void *dst, u32 words) { atapi_fake_read(dst, words); }

static inline int ide_bus_mode_max(int drive, int kind) { return -1; }
static inline void ide_bus_mode_set(int drive, int kind, int mode) {  }
static inline void ide_bus_unit(int drive) {  }
static inline int ide_bus_dma_prepare_in(void *dst, u32 bytes) { return -1; }
static inline void ide_bus_dma_prepare(const void *src, u32 bytes) {  }
static inline void ide_bus_dma_start(void) {  }
static inline int ide_bus_dma_active(void) { return 0; }
static inline int ide_bus_dma_stop(void *dst, u32 bytes) { return -1; }
