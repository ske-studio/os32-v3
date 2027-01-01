#define PLATFORM_IDE_HPA_LIFT TEST_LIFT
void model_select(int bank);
u8 model_in(int reg);
void model_out(int reg, u8 value);
u16 model_word(void);
void model_data(int write);
static inline void ide_bus_init(void) {}
static inline void ide_bus_select(int bank) { model_select(bank); }
static inline u8 ide_bus_in(int reg) { return model_in(reg); }
static inline void ide_bus_out(int reg, u8 value) { model_out(reg, value); }
static inline u8 ide_bus_alt(void) { return model_in(8); }
static inline void ide_bus_ctl(u8 value) { model_out(8, value); }
static inline u16 ide_bus_data_word(void) { return model_word(); }
static inline void ide_bus_data_read(void *dst, u32 words) { model_data(0); }
static inline void ide_bus_data_write(const void *src, u32 words) { model_data(1); }

static inline int ide_bus_mode_max(int drive, int kind) { return -1; }
static inline void ide_bus_mode_set(int drive, int kind, int mode) {  }
static inline void ide_bus_unit(int drive) {  }
static inline int ide_bus_dma_prepare_in(void *dst, u32 bytes) { return -1; }
static inline void ide_bus_dma_prepare(const void *src, u32 bytes) {  }
static inline void ide_bus_dma_start(void) {  }
static inline int ide_bus_dma_active(void) { return 0; }
static inline int ide_bus_dma_stop(void *dst, u32 bytes) { return -1; }
