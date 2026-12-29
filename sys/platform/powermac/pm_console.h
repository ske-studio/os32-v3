#ifndef POWERMAC_CONSOLE_H
#define POWERMAC_CONSOLE_H
#include "sys/kern/console/fbcon.h"
/* Target and font must outlive the attachment. Detach before closing target. */
int pm_console_attach(struct gfx_console_target *, const KcgModuleApi *, unsigned);
int pm_gfx_oneshot(const char *tag);
int pm_console_park(void);
int pm_console_retarget(struct gfx_console_target *);
int pm_console_text_start(void);
/* Size of the attached text target in pixels; 0 when none was opened. */
void pm_console_text_size(u32 *width, u32 *height);
void pm_console_detach(void);
void pm_console_set_colors(const u8 ink[8], u8 bg);
void pm_console_halt(void);
extern int pm_console_halted;
void pm_console_fault(const char *title, u32 vector, u32 pc, u32 addr, const char *status, int halt);
#endif
