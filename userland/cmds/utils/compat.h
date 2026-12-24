#include <stdio.h>
#include <limits.h>
#include <errno.h>

// sbase uses perror(NULL) after printing the command and path.
static inline void command_perror(const char *prefix)
{
    if (!prefix && errno == EOVERFLOW)
        fputs("file too large\n", stderr);
    else
        perror(prefix);
}
#define perror command_perror
#ifndef SSIZE_MAX
#define SSIZE_MAX INT_MAX
#endif
static inline ssize_t getline(char **line, size_t *size, FILE *fp)
{
    return __getline(line, size, fp);
}
#ifndef NAME_MAX
#define NAME_MAX 255
#endif

// The commands pass bytes of UTF-8 text as plain char. newlib indexes a table
// with the argument, so a negative value reads outside it.
#include <ctype.h>
#undef isblank
#undef iscntrl
#undef isspace
#undef isxdigit
#undef isdigit
#define isblank(c) (isblank)((unsigned char)(c))
#define iscntrl(c) (iscntrl)((unsigned char)(c))
#define isspace(c) (isspace)((unsigned char)(c))
#define isxdigit(c) (isxdigit)((unsigned char)(c))
#define isdigit(c) (isdigit)((unsigned char)(c))
