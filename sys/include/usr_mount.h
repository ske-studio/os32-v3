#ifndef USR_MOUNT_H
#define USR_MOUNT_H

/* Detach the automatic child mount only, never the running root. */
static inline int usr_attach(const char *dev, const char *(*name)(const char *),
                             int (*detach)(const char *),
                             int (*attach)(const char *, const char *, const char *))
{
    char child[] = "/hd0";
    child[3] = dev[2];
    const char *s = name(child);
    int i = 0;
    while (s && dev[i] && dev[i] == s[i]) i++;
    if (s && !dev[i] && !s[i]) {
        int rc = detach(child);
        if (rc) return rc;
    }
    return attach("/usr", dev, "ext2");
}

#endif
