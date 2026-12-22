/* ======================================================================== */
/*  IME.C — FEP辞書・状態管理用シェルコマンド                                 */
/*                                                                          */
/*  FEPのON/OFF、入力モード切り替え、辞書切り替え、ユーザー学習辞書の管理を行う。  */
/* ======================================================================== */

#include "os32api.h"
#include <stdio.h>
#include <string.h>

#include "ime_info.inc"

static void print_usage(void)
{
    printf("Usage:\n");
    printf("  ime                      Show current FEP status\n");
    printf("  ime on | off             Enable/Disable FEP\n");
    printf("  ime mode hira|kata       Switch input mode\n");
    printf("  ime dict s|m|l           Switch dictionary variant\n");
    printf("  ime info                 Show dictionary metadata\n");
    printf("  ime user add <yomi> <word>  Register a word (up to 10 kana)\n");
    printf("  ime user list [yomi]     List user dictionary entries\n");
    printf("  ime user delete <yomi> [kanji]  Delete user dictionary entry\n");
    printf("  ime user export [path]   Export user dictionary to CSV\n");
    printf("  ime user clear           Clear all entries, including registered words\n");
}

/* INVAL covers both arguments. Identify the field for the diagnostic. */
static int valid_reading(const char *text)
{
    const unsigned char *p = (const unsigned char *)text;
    if (!*p || strlen(text) >= sizeof(((IME_UserEntry *)0)->yomi)) return 0;
    while (*p) {
        if (p[0] != 0xe3 ||
            !((p[1] == 0x81 && p[2] >= 0x81 && p[2] <= 0xbf) ||
              (p[1] == 0x82 && p[2] >= 0x80 && p[2] <= 0x96) ||
              (p[1] == 0x83 && p[2] == 0xbc))) return 0;
        p += 3;
    }
    return 1;
}

int main(int argc, char **argv, KernelAPI *api)
{
    int active;
    int mode;
    const char *mode_str;
    int variant;
    int rc;
    const char *prefix;
    IME_UserEntry entries[64];
    int count;
    int i;
    const char *yomi;
    const char *kanji;
    const char *path;
    char confirm[16];

    if (argc < 2) {
        /* FEPの現在の状態を表示 */
        active = api->ime_is_active();
        if (active) {
            mode = api->ime_get_mode();
            mode_str = "Unknown";
            if (mode == IME_MODE_HIRAGANA) {
                mode_str = "Hiragana";
            } else if (mode == IME_MODE_KATAKANA) {
                mode_str = "Katakana";
            }
            printf("FEP: ON (Mode: %s)\n", mode_str);
        } else {
            printf("FEP: OFF\n");
        }
        return 0;
    }

    if (strcmp(argv[1], "info") == 0) {
        return ime_info(api);
    }

    if (strcmp(argv[1], "on") == 0) {
        api->ime_set_mode(IME_MODE_HIRAGANA);
        if (!api->ime_is_active() || api->ime_get_mode() != IME_MODE_HIRAGANA) {
            fprintf(stderr, "ime: could not enable Hiragana mode\n");
            return 1;
        }
        printf("FEP enabled.\n");
        return 0;
    }

    if (strcmp(argv[1], "off") == 0) {
        api->ime_set_mode(IME_MODE_OFF);
        printf("FEP disabled.\n");
        return 0;
    }

    if (strcmp(argv[1], "mode") == 0) {
        if (argc < 3) {
            printf("Error: Missing mode argument (hira|kata).\n");
            return 1;
        }
        if (strcmp(argv[2], "hira") == 0) {
            mode = IME_MODE_HIRAGANA;
            mode_str = "Hiragana";
        } else if (strcmp(argv[2], "kata") == 0) {
            mode = IME_MODE_KATAKANA;
            mode_str = "Katakana";
        } else {
            printf("Error: Invalid mode '%s'. Use 'hira' or 'kata'.\n", argv[2]);
            return 1;
        }
        api->ime_set_mode(mode);
        if (api->ime_get_mode() != mode) {
            fprintf(stderr, "ime: mode switch failed\n");
            return 1;
        }
        printf("Mode switched to %s.\n", mode_str);
        return 0;
    }

    if (strcmp(argv[1], "dict") == 0) {
        if (argc < 3) {
            printf("Error: Missing dictionary size (s|m|l).\n");
            return 1;
        }
        if (strcmp(argv[2], "s") == 0) {
            variant = 0;
        } else if (strcmp(argv[2], "m") == 0) {
            variant = 1;
        } else if (strcmp(argv[2], "l") == 0) {
            variant = 2;
        } else {
            printf("Error: Invalid dictionary variant '%s'. Use 's', 'm', or 'l'.\n", argv[2]);
            return 1;
        }
        rc = api->ime_switch_dict(variant);
        if (rc == 0) {
            printf("Dictionary switched successfully.\n");
        } else {
            printf("Error: Failed to switch dictionary (rc=%d).\n", rc);
            return 1;
        }
        return 0;
    }

    if (strcmp(argv[1], "user") == 0) {
        if (argc < 3) {
            printf("Error: Missing user dictionary command.\n");
            return 1;
        }

        if (strcmp(argv[2], "add") == 0) {
            if (argc != 5) {
                printf("usage: ime user add <yomi> <word>  (quote a word with spaces)\n");
                return 1;
            }
            rc = api->ime_user_add(argv[3], argv[4]);
            if (rc == 0) {
                printf("Entry added.\n");
                return 0;
            }
            if (rc == OS32_ERR_INVAL) {
                if (!valid_reading(argv[3]))
                    printf("ime: reading must be hiragana, up to 10 kana\n");
                else
                    printf("ime: word must be 1 to 31 bytes\n");
            } else if (rc == OS32_ERR_NOSYS) {
                printf("ime: user dictionary is not available\n");
            } else {
                printf("ime: cannot write the user dictionary (rc=%d)\n", rc);
            }
            return 1;
        }

        if (strcmp(argv[2], "list") == 0) {
            prefix = "";
            if (argc >= 4) {
                prefix = argv[3];
            }

            count = api->ime_user_list(prefix, entries, 64);
            if (count < 0) {
                printf("Error: Failed to list user entries (rc=%d).\n", count);
                return 1;
            }

            for (i = 0; i < count; i++) {
                printf("%s,%s,%d\n", entries[i].yomi, entries[i].kanji, entries[i].freq);
            }
            if (count == 64)
                printf("(first 64 by use; add a reading to narrow: ime user list <yomi>)\n");
            return 0;
        }

        if (strcmp(argv[2], "delete") == 0) {
            kanji = "";
            if (argc < 4) {
                printf("Error: Missing yomi to delete.\n");
                return 1;
            }
            yomi = argv[3];
            if (argc >= 5) {
                kanji = argv[4];
            }

            rc = api->ime_user_delete(yomi, kanji);
            if (rc == 0) {
                printf("Entry deleted successfully.\n");
            } else {
                printf("Error: Failed to delete entry (rc=%d).\n", rc);
                return 1;
            }
            return 0;
        }

        if (strcmp(argv[2], "export") == 0) {
            path = "/tmp/userdict.csv";
            if (argc >= 4) {
                path = argv[3];
            }

            rc = api->ime_user_export(path);
            if (rc == 0) {
                printf("User dictionary exported to %s.\n", path);
            } else {
                printf("Error: Failed to export user dictionary (rc=%d).\n", rc);
                return 1;
            }
            return 0;
        }

        if (strcmp(argv[2], "clear") == 0) {
            printf("Are you sure to clear user dict? (y/n): ");
            fflush(stdout);

            if (fgets(confirm, sizeof(confirm), stdin)) {
                if (confirm[0] == 'y' || confirm[0] == 'Y') {
                    rc = api->ime_user_clear();
                    if (rc == 0) {
                        printf("User dictionary cleared.\n");
                    } else {
                        printf("Error: Failed to clear user dictionary (rc=%d).\n", rc);
                        return 1;
                    }
                } else {
                    printf("Cancelled.\n");
                }
            }
            return 0;
        }

        printf("Error: Unknown user command '%s'.\n", argv[2]);
        return 1;
    }

    print_usage();
    return 1;
}
