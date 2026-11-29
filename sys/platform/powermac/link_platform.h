/* PPC_P3_DESIGN v2 §2: link-SH foreground work; EE is unchanged. */
#ifndef PM_LINK_PLATFORM_H
#define PM_LINK_PLATFORM_H
void pm_link_enable_lan(void);
void pm_link_enable_usb(void);
void pm_link_service_once(void);
#endif
