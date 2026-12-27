/* コンソールの機種ごとの方針 (PC-98)。固定名のヘッダで、共通の
 * sys/kern/console/console.c が読む (設計は docs/design/lib/kprintf.md)。 */
#ifndef PLATFORM_CONSOLE_H
#define PLATFORM_CONSOLE_H

/* UTF-8 の文字列 (shell_print_utf8) は漢字の描画つきで出す。 */
#define CONSOLE_UTF8_AS_STREAM 0


#endif /* PLATFORM_CONSOLE_H */
