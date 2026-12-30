#ifndef EHCI_REGS_H
#define EHCI_REGS_H
/* EHCI 1.0 §§2.2-2.3, 3.5-3.6; uPD720101 user manual (2004-09).
 * FreeBSD f22d6599 controller/ehcireg.h, ehci.h (BSD-2-Clause). */
#define EHCI_CAPLENGTH 0u
#define EHCI_HCS 4u
#define EHCI_HCC 8u
#define EHCI_PPC (1u << 4)
#define EHCI_USBCMD 0u
#define EHCI_RS 1u
#define EHCI_ASE (1u << 5)
#define EHCI_IAAD (1u << 6)
#define EHCI_FLS_PARK 0xb0cu
#define EHCI_ITC_1 (1u << 16)
#define EHCI_USBSTS 4u
#define EHCI_INT 1u
#define EHCI_ERRINT 2u
#define EHCI_PCD 4u
#define EHCI_HSE 16u
#define EHCI_IAA 32u
#define EHCI_HCH (1u << 12)
#define EHCI_USBINTR 8u
#define EHCI_ASYNCLISTADDR 0x18u
#define EHCI_CONFIGFLAG 0x40u
#define EHCI_PORTSC(p) (0x40u + 4u * (p))
#define EHCI_CS 1u
#define EHCI_CSC (1u << 1)
#define EHCI_PE (1u << 2)
#define EHCI_PEC (1u << 3)
#define EHCI_OCA (1u << 4)
#define EHCI_OCC (1u << 5)
#define EHCI_PR (1u << 8)
#define EHCI_LINE (3u << 10)
#define EHCI_LINE_K (1u << 10)
#define EHCI_PP (1u << 12)
#define EHCI_PO (1u << 13)
#define EHCI_PORT_CHANGE (EHCI_CSC | EHCI_PEC | EHCI_OCC)

#define EHCI_T 1u
#define EHCI_LINK_QH 2u
#define EHCI_HIGH (2u << 12)
#define EHCI_DTC (1u << 14)
#define EHCI_HEAD (1u << 15)
#define EHCI_MULT_1 (1u << 30)
#define EHCI_BABBLE 0x10u
#define EHCI_BUFERR 0x20u
#define EHCI_HALTED 0x40u
#define EHCI_ACTIVE 0x80u
#define EHCI_OUT 0u
#define EHCI_IN (1u << 8)
#define EHCI_SETUP (2u << 8)
#define EHCI_CERR (3u << 10)
#define EHCI_TOGGLE (1u << 31)
#endif
