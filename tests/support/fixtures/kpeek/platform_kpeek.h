#define PLATFORM_KPEEK_LAN 0
static inline int platform_kpeek_denied(u32 page) { return page == 0xa0000; }
static inline u32 kpeek_mmio(KdebugPeek *req) { return KDEBUG_PEEK_DENY; }
static inline u32 kpeek_lan_send(const KdebugPeek *req) { return KDEBUG_PEEK_LAN; }
static inline u32 kpeek_lan_probe(KdebugPeek *req) { return KDEBUG_PEEK_LAN; }
