/* コンソールの機種ごとの方針 (PowerMac)。固定名のヘッダで、共通の
 * sys/kern/console/console.c が読む (設計は docs/design/lib/kprintf.md)。 */
#ifndef PLATFORM_CONSOLE_H
#define PLATFORM_CONSOLE_H

/* UTF-8 の文字列 (shell_print_utf8) は fd 1 と同じ console_write の道に流す (鏡も 1 回)。 */
#define CONSOLE_UTF8_AS_STREAM 1


#endif /* PLATFORM_CONSOLE_H */
