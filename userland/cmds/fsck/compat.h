#ifndef OS32_FSCK_COMPAT_H
#define OS32_FSCK_COMPAT_H
#include <sys/types.h>
#include <sys/stat.h>
#include <stdint.h>
#include <inttypes.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <time.h>
#include <errno.h>
#include <limits.h>

#define SMALL 1
typedef int64_t quad_t;
#define UFS_DIRBLKSIZ 512
#define DT_UNKNOWN 0
#define DT_FIFO 1
#define DT_CHR 2
#define DT_DIR 4
#define DT_BLK 6
#define DT_REG 8
#define DT_LNK 10
#define DT_SOCK 12
#define getprogname() "fsck"
#define roundup2 roundup
#define __KERNEL_RCSID(n,x)
#define __dead __attribute__((noreturn))
#define __UNCONST(x) ((void *)(x))
#define bswap16 __builtin_bswap16
#define bswap32 __builtin_bswap32
#define bswap64 __builtin_bswap64
#define off_t int64_t
#define daddr_t int64_t
#define ino_t uint32_t
#define DEV_BSIZE 512
#define btodb(n) ((n) / DEV_BSIZE)
#define NBBY 8
#define howmany(x,y) (((x) + (y) - 1) / (y))
#define roundup(x,y) (howmany(x,y) * (y))
#define powerof2(x) (((x) & ((x) - 1)) == 0)
#define setbit(a,i) ((a)[(i)/8] |= 1u << ((i)%8))
#define clrbit(a,i) ((a)[(i)/8] &= ~(1u << ((i)%8)))
#define isset(a,i) ((a)[(i)/8] & (1u << ((i)%8)))
#define isclr(a,i) (!isset(a,i))
#define IFMT S_IFMT
#define IFREG S_IFREG
#define IFDIR S_IFDIR
#define IFCHR S_IFCHR
#define IFBLK S_IFBLK
#define IFIFO S_IFIFO
#define IFLNK S_IFLNK
#define IFSOCK S_IFSOCK
#define MAXPATHLEN 1024
#define MAXNAMLEN 255
#define ilog2(x) (31 - __builtin_clz(x))

struct dkwedge_info { char dkw_parent[1]; uint64_t dkw_size; };
struct disk_geom { int dg_secsize; };
struct statvfs { long f_flag; };
struct ufs_args { char *fspec; };
#define getdiskinfo(dev,fd,p,g,w) ((w)->dkw_parent[0] = 0, -1)
#define statvfs(...) (-1)
#define mount(...) (-1)
#define MNT_RDONLY 1
#define MNT_UPDATE 2
#define MNT_RELOAD 4
#define sync() ((void)0)
#define signal(s,f) SIG_IGN
#define snprintb(buf,n,fmt,x) snprintf(buf,n,"%x", (unsigned)(x))
#define stat(path,st) ((st)->st_mode = S_IFCHR, 0)
int os32_dev_open(const char *, int);
int os32_dev_close(int);
int os32_dev_read(int, void *, size_t);
int os32_dev_write(int, const void *, size_t);
int64_t os32_dev_seek(int, int64_t, int);
#define open os32_dev_open
#define close os32_dev_close
#define read os32_dev_read
#define write os32_dev_write
#define lseek os32_dev_seek

void fsck_printf(const char *, ...);
int fsck_snprintf(char *, size_t, const char *, ...);
#define printf fsck_printf
#define snprintf fsck_snprintf
extern unsigned fsck_no;
extern int fsck_recheck, fsmodified;
void dropclean(void);
void err(int, const char *, ...) __dead;
void errx(int, const char *, ...) __dead;
void *fsck_must_malloc(size_t);
#ifdef FSCK_MANDATORY_ALLOC
#define malloc fsck_must_malloc
#endif
#endif
