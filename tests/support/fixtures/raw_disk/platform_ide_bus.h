#define PLATFORM_IDE_HPA_LIFT 1
void disk_select(int bank);
u8 disk_status(void);
void disk_register(int reg, u8 value);
u16 disk_word(void);
void disk_data(void);
static inline void ide_bus_init(void) {}
static inline void ide_bus_select(int bank) { disk_select(bank); }
static inline u8 ide_bus_in(int reg) { return disk_status(); }
static inline void ide_bus_out(int reg, u8 value) { disk_register(reg, value); }
static inline u8 ide_bus_alt(void) { return disk_status(); }
static inline void ide_bus_ctl(u8 value) {}
static inline u16 ide_bus_data_word(void) { return disk_word(); }
static inline void ide_bus_data_read(void *dst, u32 words) { disk_data(); }
static inline void ide_bus_data_write(const void *src, u32 words) { disk_data(); }

static inline int ide_bus_mode_max(int drive, int kind) { return -1; }
static inline void ide_bus_mode_set(int drive, int kind, int mode) {  }
static inline void ide_bus_unit(int drive) {  }
static inline int ide_bus_dma_prepare_in(void *dst, u32 bytes) { return -1; }
static inline void ide_bus_dma_prepare(const void *src, u32 bytes) {  }
static inline void ide_bus_dma_start(void) {  }
static inline int ide_bus_dma_active(void) { return 0; }
static inline int ide_bus_dma_stop(void *dst, u32 bytes) { return -1; }
