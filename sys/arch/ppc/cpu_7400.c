/* MPC7410UM table 2-22. Only BAT0-3 exist on this pair. */
#include "arch_io.h"
#include "ppc_oea.h"

#define PPC_7400_HID_DOZE 0x00800000

#ifdef PPC_CPU_HOST_TEST
void ppc_cpu_test_stream_stop(void);
#define CPU_DSSALL() ppc_cpu_test_stream_stop()
void ppc_cpu_test_spr(u32 spr, u32 value);
void ppc_cpu_test_sr(u32 sr, u32 value);
#define CPU_SPR(n, v) ppc_cpu_test_spr(n, v)
#define CPU_SR(n, v) ppc_cpu_test_sr(n, v)
#else
#define CPU_DSSALL() __asm__ volatile("dssall" ::: "memory")
#define CPU_SPR(n, v) __asm__ volatile("mtspr %0,%1" :: "i"(n), "r"(v) : "memory")
#define CPU_SR(n, v) __asm__ volatile("mtsr %0,%1" :: "i"(n), "r"(v) : "memory")
#endif

void ppc_7400_stream_stop(void)
{
    CPU_DSSALL();
}

void ppc_7400_disable_bats(void)
{
    ppc_sync();
    CPU_SPR(PPC_SPR_IBAT0U, 0); CPU_SPR(PPC_SPR_IBAT1U, 0);
    CPU_SPR(PPC_SPR_IBAT2U, 0); CPU_SPR(PPC_SPR_IBAT3U, 0);
    CPU_SPR(PPC_SPR_DBAT0U, 0); CPU_SPR(PPC_SPR_DBAT1U, 0);
    CPU_SPR(PPC_SPR_DBAT2U, 0); CPU_SPR(PPC_SPR_DBAT3U, 0);
    ppc_sync();
    ppc_isync();
}

void ppc_7400_power_init(void)
{
    u32 hid = ppc_read_hid0();
    hid = (hid & ~(PPC_HID_NAP | PPC_HID_SLEEP)) | PPC_7400_HID_DOZE | PPC_HID_DPM;
    ppc_sync();
    ppc_write_hid0(hid);
    ppc_sync();
    ppc_isync();
}
