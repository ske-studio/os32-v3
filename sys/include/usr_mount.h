#ifndef USR_MOUNT_H
#define USR_MOUNT_H

/* hdN and hdNp1 can name the same partition. Let VFS check the range first. */
static inline int usr_attach(const char *dev, const char *(*name)(const char *),
                             int (*detach)(const char *),
                             int (*attach)(const char *, const char *, const char *))
{
    int rc = attach("/usr", dev, "ext2");
    if (rc != OS32_ERR_EXIST || *name("/usr")) return rc;

    char child[] = "/hd0";
    child[3] = dev[2];
    const char *s = name(child);
    if (!s || s[0] != 'h' || s[1] != 'd' || s[2] != dev[2] || s[3]) return rc;
    rc = detach(child);
    if (rc) return rc;
    rc = attach("/usr", dev, "ext2");
    if (rc) {
        /* Restore in the same order as kernel_mount_children. */
        if (attach(child, child + 1, "ext2") && attach(child, child + 1, "iso9660"))
            attach(child, child + 1, "fat");
    }
    return rc;
}

#endif
