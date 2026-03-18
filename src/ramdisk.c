// SPDX-License-Identifier: GPL-2.0
/*
 * ramdisk.c — RAM-backed block device driver
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/blkdev.h>
#include <linux/blk-mq.h>
#include <linux/vmalloc.h>
#include "ramdisk.h"

static int size_mb = 256;
module_param(size_mb, int, 0444);
MODULE_PARM_DESC(size_mb, "Size of RAM disk in MB (default: 256)");

static struct ramdisk_dev *rd_dev;

static void ramdisk_do_bvec(struct ramdisk_dev *rd, struct page *page,
                             unsigned int len, unsigned int off,
                             blk_opf_t op, sector_t sector)
{
    void *mem;
    u64 disk_off = sector * SECTOR_SIZE;

    mem = kmap_local_page(page);
    if (op_is_write(op)) {
        memcpy(rd->data + disk_off, mem + off, len);
        atomic64_inc(&rd->writes);
        atomic64_add(len, &rd->write_bytes);
    } else {
        memcpy(mem + off, rd->data + disk_off, len);
        atomic64_inc(&rd->reads);
        atomic64_add(len, &rd->read_bytes);
    }
    kunmap_local(mem);
}

static blk_status_t ramdisk_queue_rq(struct blk_mq_hw_ctx *hctx,
                                      const struct blk_mq_queue_data *bd)
{
    struct request *req = bd->rq;
    struct ramdisk_dev *rd = req->q->queuedata;
    struct bio_vec bvec;
    struct req_iterator iter;
    sector_t sector = blk_rq_pos(req);

    blk_mq_start_request(req);

    if (blk_rq_pos(req) + blk_rq_sectors(req) >
        get_capacity(rd->disk)) {
        blk_mq_end_request(req, BLK_STS_IOERR);
        return BLK_STS_IOERR;
    }

    rq_for_each_segment(bvec, req, iter) {
        ramdisk_do_bvec(rd, bvec.bv_page, bvec.bv_len,
                        bvec.bv_offset, req->cmd_flags, sector);
        sector += bvec.bv_len >> SECTOR_SHIFT;
    }

    blk_mq_end_request(req, BLK_STS_OK);
    return BLK_STS_OK;
}

static const struct blk_mq_ops ramdisk_mq_ops = {
    .queue_rq = ramdisk_queue_rq,
};

static const struct block_device_operations ramdisk_fops = {
    .owner = THIS_MODULE,
};

static int __init ramdisk_init(void)
{
    struct ramdisk_dev *rd;
    int ret;

    rd = kzalloc(sizeof(*rd), GFP_KERNEL);
    if (!rd)
        return -ENOMEM;

    rd->size = (u64)size_mb * 1024 * 1024;
    spin_lock_init(&rd->lock);

    rd->data = vmalloc(rd->size);
    if (!rd->data) {
        ret = -ENOMEM;
        goto err_data;
    }

    rd->tag_set.ops          = &ramdisk_mq_ops;
    rd->tag_set.nr_hw_queues = 1;
    rd->tag_set.queue_depth  = 128;
    rd->tag_set.numa_node    = NUMA_NO_NODE;
    rd->tag_set.flags        = BLK_MQ_F_SHOULD_MERGE;
    ret = blk_mq_alloc_tag_set(&rd->tag_set);
    if (ret)
        goto err_tag_set;

    rd->disk = blk_mq_alloc_disk(&rd->tag_set, rd);
    if (IS_ERR(rd->disk)) {
        ret = PTR_ERR(rd->disk);
        goto err_disk;
    }

    rd->disk->first_minor  = 0;
    rd->disk->minors       = RAMDISK_MINORS;
    rd->disk->fops         = &ramdisk_fops;
    rd->disk->private_data = rd;
    rd->disk->flags       |= GENHD_FL_NO_PART;
    snprintf(rd->disk->disk_name, DISK_NAME_LEN, RAMDISK_NAME);
    ret = device_add_disk(NULL, rd->disk, ramdisk_attr_groups);
    if (ret)
        goto err_add_disk;
    set_capacity(rd->disk, rd->size >> SECTOR_SHIFT);

    rd_dev = rd;
    pr_info("ramdisk: loaded, size=%dMB\n", size_mb);
    return 0;

err_add_disk:
    put_disk(rd->disk);
err_disk:
    blk_mq_free_tag_set(&rd->tag_set);
err_tag_set:
    vfree(rd->data);
err_data:
    kfree(rd);
    return ret;
}

static void __exit ramdisk_exit(void)
{
    if (!rd_dev)
        return;

    del_gendisk(rd_dev->disk);
    put_disk(rd_dev->disk);
    blk_mq_free_tag_set(&rd_dev->tag_set);
    vfree(rd_dev->data);
    kfree(rd_dev);
    rd_dev = NULL;

    pr_info("ramdisk: unloaded\n");
}

module_init(ramdisk_init);
module_exit(ramdisk_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("ramdisk project");
MODULE_DESCRIPTION("RAM-backed block device driver (blk-mq)");
