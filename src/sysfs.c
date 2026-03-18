// SPDX-License-Identifier: GPL-2.0
#include <linux/device.h>
#include <linux/sysfs.h>
#include "ramdisk.h"

static struct ramdisk_dev *dev_from_disk(struct gendisk *disk)
{
    return disk->private_data;
}

static ssize_t rd_reads_show(struct device *dev,
                              struct device_attribute *attr, char *buf)
{
    struct ramdisk_dev *rd = dev_from_disk(dev_to_disk(dev));
    return sprintf(buf, "%lld\n", atomic64_read(&rd->reads));
}
static DEVICE_ATTR_RO(rd_reads);

static ssize_t rd_writes_show(struct device *dev,
                               struct device_attribute *attr, char *buf)
{
    struct ramdisk_dev *rd = dev_from_disk(dev_to_disk(dev));
    return sprintf(buf, "%lld\n", atomic64_read(&rd->writes));
}
static DEVICE_ATTR_RO(rd_writes);

static ssize_t rd_read_bytes_show(struct device *dev,
                                   struct device_attribute *attr, char *buf)
{
    struct ramdisk_dev *rd = dev_from_disk(dev_to_disk(dev));
    return sprintf(buf, "%lld\n", atomic64_read(&rd->read_bytes));
}
static DEVICE_ATTR_RO(rd_read_bytes);

static ssize_t rd_write_bytes_show(struct device *dev,
                                    struct device_attribute *attr, char *buf)
{
    struct ramdisk_dev *rd = dev_from_disk(dev_to_disk(dev));
    return sprintf(buf, "%lld\n", atomic64_read(&rd->write_bytes));
}
static DEVICE_ATTR_RO(rd_write_bytes);

static struct attribute *ramdisk_attrs[] = {
    &dev_attr_rd_reads.attr,
    &dev_attr_rd_writes.attr,
    &dev_attr_rd_read_bytes.attr,
    &dev_attr_rd_write_bytes.attr,
    NULL,
};

static const struct attribute_group ramdisk_attr_group = {
    .attrs = ramdisk_attrs,
};

const struct attribute_group *ramdisk_attr_groups[] = {
    &ramdisk_attr_group,
    NULL,
};
