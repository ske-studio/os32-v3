#include "sys/dev/usb/usb_parts.h"
#include "usb_imports.h"
#include "ohci_imports.h"
#include "xgip_imports.h"
#include "usbkbd_imports.h"
#include "usbstor_imports.h"
#include "usbmouse_imports.h"
#include "hidpad_imports.h"
#include "usb_boot.h"
#include "platform_module_pair.h"
#include "config.h"
#include "os32_generations.h"
#include "os32_kapi_shared.h"

extern const u32 usb_kexports[];
extern const struct module_symbol_contract usb_import_contracts[], usb_export_contracts[];

extern const u32 ohci_kexports[];
extern const struct module_symbol_contract ohci_import_contracts[], ohci_export_contracts[];

extern const u32 xgip_kexports[];
extern const struct module_symbol_contract xgip_import_contracts[], xgip_export_contracts[];

extern const u32 usbkbd_kexports[];
extern const u32 usbstor_kexports[];
extern const struct module_symbol_contract usbkbd_import_contracts[], usbkbd_export_contracts[];
extern const struct module_symbol_contract usbstor_import_contracts[], usbstor_export_contracts[];

extern const u32 usbmouse_kexports[];
extern const struct module_symbol_contract usbmouse_import_contracts[], usbmouse_export_contracts[];

extern const u32 hidpad_kexports[];
extern const struct module_symbol_contract hidpad_import_contracts[], hidpad_export_contracts[];

int pm_usb_load(void)
{
    u32 pair = 0;
    int pair_valid = platform_module_pair(&pair);
    const struct module_request requests[] = {
        {
            .path = SYS_USB_MOD, .name = "usb",
            .policy = {KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, USB_MODULE_ABI_GEN,
                       pair, 1, pair_valid, USB_IMPORT_COUNT, usb_import_contracts,
                       usb_export_contracts, MODULE_ID_USB},
            .imports = usb_kexports
        }, {
            .path = SYS_OHCI_MOD, .name = "ohci",
            .policy = {KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, OHCI_MODULE_ABI_GEN,
                       pair, 1, pair_valid, OHCI_IMPORT_COUNT, ohci_import_contracts,
                       ohci_export_contracts, MODULE_ID_OHCI},
            .imports = ohci_kexports
        }, {
            .path = SYS_XGIP_MOD, .name = "xgip",
            .policy = {KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, XGIP_MODULE_ABI_GEN,
                       pair, 1, pair_valid, XGIP_IMPORT_COUNT, xgip_import_contracts,
                       xgip_export_contracts, MODULE_ID_XGIP},
            .imports = xgip_kexports
        }, {
            .path = SYS_USBKBD_MOD, .name = "usbkbd",
            .policy = {KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, USBKBD_MODULE_ABI_GEN,
                       pair, 1, pair_valid, USBKBD_IMPORT_COUNT, usbkbd_import_contracts,
                       usbkbd_export_contracts, MODULE_ID_USBKBD},
            .imports = usbkbd_kexports
        }, {
            .path = SYS_USBSTOR_MOD, .name = "usbstor",
            .policy = {KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, USBSTOR_MODULE_ABI_GEN,
                       pair, 1, pair_valid, USBSTOR_IMPORT_COUNT, usbstor_import_contracts,
                       usbstor_export_contracts, MODULE_ID_USBSTOR},
            .imports = usbstor_kexports
        }, {
            .path = SYS_USBMOUSE_MOD, .name = "usbmouse",
            .policy = {KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, USBMOUSE_MODULE_ABI_GEN,
                       pair, 1, pair_valid, USBMOUSE_IMPORT_COUNT, usbmouse_import_contracts,
                       usbmouse_export_contracts, MODULE_ID_USBMOUSE},
            .imports = usbmouse_kexports
        }, {
            .path = SYS_HIDPAD_MOD, .name = "hidpad",
            .policy = {KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, HIDPAD_MODULE_ABI_GEN,
                       pair, 1, pair_valid, HIDPAD_IMPORT_COUNT, hidpad_import_contracts,
                       hidpad_export_contracts, MODULE_ID_HIDPAD},
            .imports = hidpad_kexports
        }
    };
    return usb_parts_load(requests, sizeof(requests) / sizeof(requests[0]));
}
