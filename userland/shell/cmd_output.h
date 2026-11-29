#ifndef OS32_SHELL_CMD_OUTPUT_H
#define OS32_SHELL_CMD_OUTPUT_H

/* Sample the command mark at each output. Finish this write (including HW
 * terminal records), then let the command return through its cleanup path.
 * Keeping the original KAPI call also preserves its variadic calling ABI. */
#ifndef __PPC__
#define kprintf(attr, ...) kprintf((exec_cmd_interrupted(), (attr)), __VA_ARGS__)
#define shell_putchar(ch, attr) shell_putchar((ch), (exec_cmd_interrupted(), (attr)))
#define shell_print_utf8(s, attr) shell_print_utf8((s), (exec_cmd_interrupted(), (attr)))
#define serial_putchar(ch) serial_putchar((exec_cmd_interrupted(), (ch)))
#define serial_puts(s) serial_puts((exec_cmd_interrupted(), (s)))
#define sys_write(fd, buf, size) sys_write((fd), (buf), (exec_cmd_interrupted(), (size)))
#endif
#endif
