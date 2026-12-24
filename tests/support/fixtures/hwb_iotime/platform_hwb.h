u32 platform_hwb_iotime(struct hw_time_req *t);
static inline u32 platform_hwb_abort_take(void) { return 0; }
static inline u32 platform_hwb_phys_check(u32 a, u32 w, u32 b) { return HW_ARG; }
static inline u32 platform_hwb_block(struct hw_block_req *b) { return HW_ARG; }
static inline u32 platform_hwb_io(struct hw_req *r) { return HW_ARG; }
static inline u32 platform_hwb_phys(struct hw_req *r) { return HW_ARG; }
