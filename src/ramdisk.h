/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _RAMDISK_H
#define _RAMDISK_H

#include <linux/blkdev.h>
#include <linux/blk-mq.h>
#include <linux/genhd.h>
#include <linux/atomic.h>
#include <linux/spinlock.h>
#include <linux/vmalloc.h>

#define RAMDISK_NAME     "ramdisk"
#define RAMDISK_MINORS   1
#define SECTOR_SIZE      512

struct ramdisk_dev {
    u8                    *data;
    u64                    size;        /* bytes */
    spinlock_t             lock;
    struct gendisk        *disk;
    struct blk_mq_tag_set  tag_set;

    /* sysfs stats */
    atomic64_t  reads;
    atomic64_t  writes;
    atomic64_t  read_bytes;
    atomic64_t  write_bytes;
};

/* sysfs.c에서 정의, ramdisk.c에서 사용 */
extern const struct attribute_group *ramdisk_attr_groups[];

#endif /* _RAMDISK_H */
