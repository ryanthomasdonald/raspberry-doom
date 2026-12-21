/*
 * rdoom-datapart - adds the card's data partition (platform/datapart.h) on
 * its first boot, from /usr/sbin/rdoom-data:
 *
 *     rdoom-datapart /dev/mmcblk0
 *
 * prints one of:
 *     added START SIZE    (sectors) the third partition is in the table,
 *                         and the kernel knows it (/dev/mmcblk0p3)
 *     exists              there is a third partition already
 *     no room             the card is too small for one
 * and exits 0; 1 on an error (a card it can't read or write, or one
 * without an MBR partition table: left as it is).
 *
 * Only the table's third entry is written (the rest of the first sector
 * is kept as it was); the kernel is told with BLKPG, which works while the
 * card's other partitions are in use (no restart).
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __linux__
#include <linux/blkpg.h>
#include <linux/fs.h>
#endif

#include "../platform/datapart.h"

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: rdoom-datapart DISK\n");
        return 1;
    }
    const char *disk = argv[1];
    int fd = open(disk, O_RDWR);
    if (fd < 0) {
        fprintf(stderr, "rdoom-datapart: %s: %s\n", disk, strerror(errno));
        return 1;
    }
    uint8_t mbr[512];
    struct stat st;
    uint64_t bytes = 0;
    if (pread(fd, mbr, sizeof(mbr), 0) != (ssize_t)sizeof(mbr) || fstat(fd, &st) != 0) {
        fprintf(stderr, "rdoom-datapart: %s: can't read it\n", disk);
        close(fd);
        return 1;
    }
    int block = S_ISBLK(st.st_mode);
#ifdef BLKGETSIZE64
    if (block && ioctl(fd, BLKGETSIZE64, &bytes) != 0)
        bytes = 0;
#endif
    if (!block)
        bytes = (uint64_t)st.st_size;       /* (an image file: for tests) */
    uint32_t start, size;
    int r = datapart_plan(mbr, bytes / 512, 0, &start, &size);
    if (r == DATAPART_ADD) {
        /* a filesystem there already (the card written with a newer
         * image): the partition as large as it is */
        uint8_t boot[512];
        uint64_t fs = 0;
        if (pread(fd, boot, sizeof(boot), (off_t)start * 512) == (ssize_t)sizeof(boot))
            fs = datapart_fs_sectors(boot);
        if (fs)
            r = datapart_plan(mbr, bytes / 512, fs, &start, &size);
    }
    switch (r) {
      case DATAPART_EXISTS:
        puts("exists");
        close(fd);
        return 0;
      case DATAPART_NO_ROOM:
        puts("no room");
        close(fd);
        return 0;
      case DATAPART_BAD:
        fprintf(stderr, "rdoom-datapart: %s has no MBR partition table\n", disk);
        close(fd);
        return 1;
      default:
        break;
    }
    datapart_set(mbr, start, size);
    uint8_t back[512];
    if (pwrite(fd, mbr, sizeof(mbr), 0) != (ssize_t)sizeof(mbr) || fsync(fd) != 0
        || pread(fd, back, sizeof(back), 0) != (ssize_t)sizeof(back)
        || memcmp(back, mbr, sizeof(mbr)) != 0) {
        fprintf(stderr, "rdoom-datapart: %s: can't write its partition table\n", disk);
        close(fd);
        return 1;
    }
#ifdef BLKPG
    if (block) {
        struct blkpg_partition part;
        memset(&part, 0, sizeof(part));
        part.start = (long long)start * 512;
        part.length = (long long)size * 512;
        part.pno = 3;
        struct blkpg_ioctl_arg a;
        memset(&a, 0, sizeof(a));
        a.op = BLKPG_ADD_PARTITION;
        a.datalen = sizeof(part);
        a.data = &part;
        if (ioctl(fd, BLKPG, &a) != 0 && errno != EBUSY)
            fprintf(stderr, "rdoom-datapart: the kernel will see it after a restart (%s)\n",
                    strerror(errno));
    }
#endif
    close(fd);
    printf("added %u %u\n", start, size);
    return 0;
}
