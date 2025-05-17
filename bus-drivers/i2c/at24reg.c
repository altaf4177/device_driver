/*
 * Copyright (c) 2024 Techveda
 * Author: Raghu Bharadwaj
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

/*===========================================================================
 * Include Files
 *===========================================================================*/
#include <linux/module.h>
#include <linux/i2c.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/cdev.h>
#include <linux/ioctl.h>
#include <linux/slab.h>
#include <linux/delay.h>
#include <linux/regmap.h>
#include <linux/property.h>
#include <linux/kernel.h>  /* For do_div() and other definitions */
#include "at24_ioctl.h"    /* Defines EEPROM_IOCTL_SET_PAGE_OFFSET, EEPROM_IOCTL_PAGE_READ,
                              and EEPROM_IOCTL_PAGE_WRITE */

/*===========================================================================
 * ANSI Color Code Definitions for Print Messages
 *===========================================================================*/
#define KRED   "\033[0;31m"
#define KGRN   "\033[0;32m"
#define KBLU   "\033[0;34m"
#define KCYN   "\033[0;36m"
#define KYEL   "\033[0;33m"
#define KNRM   "\033[0m"

/*===========================================================================
 * Private Data Structure Definition
 *
 * This structure holds all necessary configuration for the EEPROM device.
 *===========================================================================*/
struct eeprom_data {
    struct i2c_client *client;
    struct regmap *regmap;
    struct mutex lock;
    unsigned int page_offset;    /* Current page offset (in pages) */
    unsigned int size;           /* EEPROM size in bytes */
    unsigned int pagesize;       /* EEPROM page size in bytes */
    unsigned int address_width;  /* EEPROM address width (in bits) */
    struct cdev cdev;
    dev_t devt;
};

static struct class *eeprom_class;

/*===========================================================================
 * File Operations: Read
 *
 * Reads 'count' bytes from the EEPROM starting at the file offset,
 * using regmap_bulk_read. All variable declarations are at the top.
 *===========================================================================*/
static ssize_t eeprom_read(struct file *file, char __user *buf,
                           size_t count, loff_t *ppos)
{
    struct eeprom_data *data = file->private_data;
    char *kbuf;
    int ret;

    if (*ppos >= data->size)
        return 0;
    if (*ppos + count > data->size)
        count = data->size - *ppos;
    if (count == 0)
        return 0;

    kbuf = kmalloc(count, GFP_KERNEL);
    if (!kbuf)
        return -ENOMEM;

    ret = regmap_bulk_read(data->regmap, *ppos, kbuf, count);
    if (ret < 0) {
        kfree(kbuf);
        dev_err(&data->client->dev, KRED "regmap_bulk_read failed at offset 0x%06llx\n" KNRM, *ppos);
        return ret;
    }
    if (copy_to_user(buf, kbuf, count)) {
        kfree(kbuf);
        return -EFAULT;
    }
    kfree(kbuf);
    pr_info(KGRN "EEPROM regmap: Read %zu bytes at offset 0x%06llx\n" KNRM, count, *ppos);
    *ppos += count;
    return count;
}

/*===========================================================================
 * File Operations: Write
 *
 * Writes 'count' bytes to the EEPROM starting at the file offset using
 * regmap_bulk_write. Writes are split so they do not cross page boundaries.
 *===========================================================================*/
static ssize_t eeprom_write(struct file *file, const char __user *buf,
                            size_t count, loff_t *ppos)
{
    struct eeprom_data *data = file->private_data;
    char *kbuf;
    int ret;
    size_t remaining;
    size_t write_size;
    loff_t pos;
    unsigned int page_off;

    if (*ppos >= data->size)
        return -EINVAL;
    if (*ppos + count > data->size)
        count = data->size - *ppos;

    kbuf = kmalloc(count, GFP_KERNEL);
    if (!kbuf)
        return -ENOMEM;
    if (copy_from_user(kbuf, buf, count)) {
        kfree(kbuf);
        return -EFAULT;
    }

    remaining = count;
    pos = *ppos;
    while (remaining > 0) {
        page_off = pos % data->pagesize;
        write_size = min(remaining, (size_t)(data->pagesize - page_off));
        ret = regmap_bulk_write(data->regmap, pos, kbuf + (count - remaining), write_size);
        if (ret < 0) {
            kfree(kbuf);
            dev_err(&data->client->dev, KRED "regmap_bulk_write failed at offset 0x%06llx\n" KNRM, pos);
            return ret;
        }
        remaining -= write_size;
        pos += write_size;
        msleep(5);  /* Wait for write cycle to complete */
    }
    kfree(kbuf);
    pr_info(KGRN "EEPROM regmap: Wrote %zu bytes starting at offset 0x%06llx\n" KNRM, count, *ppos);
    *ppos = pos;
    return count;
}

/*===========================================================================
 * File Operations: IOCTL
 *
 * This function implements three custom IOCTL commands:
 *  - EEPROM_IOCTL_SET_PAGE_OFFSET: Set the page offset (an unsigned int).
 *  - EEPROM_IOCTL_PAGE_READ:       Read a full page from the EEPROM.
 *  - EEPROM_IOCTL_PAGE_WRITE:      Write a full page to the EEPROM.
 *
 * For the AT24 EEPROM, we use a simple unsigned int to represent the page offset.
 *===========================================================================*/
static long eeprom_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    struct eeprom_data *data = file->private_data;
    int ret = 0;
    char *kbuf;
    unsigned int address;

    switch (cmd) {
    case EEPROM_IOCTL_SET_PAGE_OFFSET:
        if (copy_from_user(&data->page_offset, (unsigned int __user *)arg,
                           sizeof(data->page_offset)))
            return -EFAULT;
        pr_info(KBLU "EEPROM regmap: Page offset set to %u\n" KNRM, data->page_offset);
        break;

    case EEPROM_IOCTL_PAGE_READ:
        kbuf = kmalloc(data->pagesize, GFP_KERNEL);
        if (!kbuf)
            return -ENOMEM;
        address = data->page_offset * data->pagesize;
        ret = regmap_bulk_read(data->regmap, address, kbuf, data->pagesize);
        if (ret < 0) {
            kfree(kbuf);
            return ret;
        }
        if (copy_to_user((char __user *)arg, kbuf, data->pagesize)) {
            kfree(kbuf);
            return -EFAULT;
        }
        kfree(kbuf);
        pr_info(KGRN "EEPROM regmap: Page read from offset 0x%06x\n" KNRM, address);
        break;

    case EEPROM_IOCTL_PAGE_WRITE:
        kbuf = kmalloc(data->pagesize, GFP_KERNEL);
        if (!kbuf)
            return -ENOMEM;
        if (copy_from_user(kbuf, (char __user *)arg, data->pagesize)) {
            kfree(kbuf);
            return -EFAULT;
        }
        address = data->page_offset * data->pagesize;
        ret = regmap_bulk_write(data->regmap, address, kbuf, data->pagesize);
        kfree(kbuf);
        if (ret < 0)
            return ret;
        msleep(5);  /* Wait for write cycle to complete */
        pr_info(KYEL "EEPROM regmap: Page written to offset 0x%06x\n" KNRM, address);
        break;

    default:
        return -ENOTTY;
    }
    return ret;
}

/*===========================================================================
 * File Operations Structure
 *===========================================================================*/
static int eeprom_open(struct inode *inode, struct file *file)
{
    struct eeprom_data *data = container_of(inode->i_cdev, struct eeprom_data, cdev);
    file->private_data = data;
    return 0;
}

static int eeprom_release(struct inode *inode, struct file *file)
{
    return 0;
}

static const struct file_operations eeprom_fops = {
    .owner          = THIS_MODULE,
    .read           = eeprom_read,
    .write          = eeprom_write,
    .unlocked_ioctl = eeprom_ioctl,
    .open           = eeprom_open,
    .release        = eeprom_release,
};

/*===========================================================================
 * I2C Driver Probe Function
 *
 * Reads EEPROM configuration from the device tree, initializes the regmap,
 * and registers a character device for user-space access.
 *===========================================================================*/
static int eeprom_probe(struct i2c_client *client, const struct i2c_device_id *id)
{
    int ret;
    struct eeprom_data *data_local;
    struct regmap_config regmap_cfg;

    data_local = devm_kzalloc(&client->dev, sizeof(*data_local), GFP_KERNEL);
    if (!data_local)
        return -ENOMEM;

    data_local->client = client;
    mutex_init(&data_local->lock);
    data_local->page_offset = 0;

    /* Read EEPROM configuration from device properties */
    ret = device_property_read_u32(&client->dev, "at24,size", &data_local->size);
    if (ret < 0) {
        dev_err(&client->dev, KRED "Failed to get EEPROM size from device properties\n" KNRM);
        return -EINVAL;
    }
    if (data_local->size == 0) {
        dev_err(&client->dev, KRED "EEPROM size is zero\n" KNRM);
        return -EINVAL;
    }
    ret = device_property_read_u32(&client->dev, "at24,pagesize", &data_local->pagesize);
    if (ret < 0) {
        dev_err(&client->dev, KRED "Failed to get EEPROM page size from device properties\n" KNRM);
        return -EINVAL;
    }
    ret = device_property_read_u32(&client->dev, "at24,address-width", &data_local->address_width);
    if (ret < 0) {
        dev_err(&client->dev, KRED "Failed to get EEPROM address width from device properties\n" KNRM);
        return -EINVAL;
    }

    i2c_set_clientdata(client, data_local);

    /* Initialize regmap configuration.
     * Since your device tree provides the address width in bits (e.g., 12),
     * but most EEPROM protocols use 16 bits for I2C transactions,
     * enforce a minimum of 16 bits.
     */
    memset(&regmap_cfg, 0, sizeof(regmap_cfg));
    if (data_local->address_width < 16)
        regmap_cfg.reg_bits = 16;
    else
        regmap_cfg.reg_bits = data_local->address_width;
    regmap_cfg.val_bits = 8;
    regmap_cfg.max_register = data_local->size - 1;
    regmap_cfg.reg_stride = 1;
    regmap_cfg.use_single_read = true;
    regmap_cfg.use_single_write = true;
    regmap_cfg.cache_type = REGCACHE_NONE;

    data_local->regmap = devm_regmap_init_i2c(client, &regmap_cfg);
    if (IS_ERR(data_local->regmap)) {
        ret = PTR_ERR(data_local->regmap);
        dev_err(&client->dev, KRED "Failed to initialize regmap: %d\n" KNRM, ret);
        return ret;
    }

    /* Allocate and add the character device */
    ret = alloc_chrdev_region(&data_local->devt, 0, 1, "eeprom");
    if (ret < 0) {
        dev_err(&client->dev, KRED "Failed to allocate chrdev region\n" KNRM);
        return ret;
    }
    cdev_init(&data_local->cdev, &eeprom_fops);
    data_local->cdev.owner = THIS_MODULE;
    ret = cdev_add(&data_local->cdev, data_local->devt, 1);
    if (ret < 0) {
        dev_err(&client->dev, KRED "Failed to add cdev\n" KNRM);
        unregister_chrdev_region(data_local->devt, 1);
        return ret;
    }
    eeprom_class = class_create(THIS_MODULE, "eeprom");
    if (IS_ERR(eeprom_class)) {
        ret = PTR_ERR(eeprom_class);
        cdev_del(&data_local->cdev);
        unregister_chrdev_region(data_local->devt, 1);
        return ret;
    }
    device_create(eeprom_class, NULL, data_local->devt, NULL, "eeprom%d", MINOR(data_local->devt));

    dev_info(&client->dev, KGRN "EEPROM regmap driver probed\n" KNRM);
    return 0;
}

/*===========================================================================
 * I2C Driver Remove Function
 *===========================================================================*/
static void eeprom_remove(struct i2c_client *client)
{
    struct eeprom_data *data_local = i2c_get_clientdata(client);
    device_destroy(eeprom_class, data_local->devt);
    class_destroy(eeprom_class);
    cdev_del(&data_local->cdev);
    unregister_chrdev_region(data_local->devt, 1);
}

/*===========================================================================
 * I2C Device ID and OF Matching Table
 *===========================================================================*/
static const struct i2c_device_id eeprom_id[] = {
    { "at24", 0 },
    { }
};
MODULE_DEVICE_TABLE(i2c, eeprom_id);

static const struct of_device_id eeprom_of_match[] = {
    { .compatible = "e2prom", },
    { }
};
MODULE_DEVICE_TABLE(of, eeprom_of_match);

/*===========================================================================
 * I2C Driver Structure
 *===========================================================================*/
static struct i2c_driver eeprom_driver = {
    .driver = {
        .name = "eeprom_driver",
        .of_match_table = eeprom_of_match,
    },
    .probe = eeprom_probe,
    .remove = eeprom_remove,
    .id_table = eeprom_id,
};

module_i2c_driver(eeprom_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Raghu Bharadwaj");
MODULE_DESCRIPTION("Custom EEPROM driver for AT25C32 with regmap API and char device interface");

/*===========================================================================
 * __aeabi_ldivmod Stub (for ARM platforms)
 *===========================================================================*/
#if defined(CONFIG_ARM)
#include <linux/types.h>
#include <linux/kernel.h>
asmlinkage long __aeabi_ldivmod(long a, long b)
{
    if (b == 0) {
        pr_err("divide by zero in __aeabi_ldivmod: a=%ld, b=%ld\n", a, b);
        return 0;
    }
    {
        u64 n = a;  /* Promote dividend to 64-bit */
        u32 divisor = b;
        long quotient = do_div(n, divisor);
        return quotient;
    }
}
EXPORT_SYMBOL(__aeabi_ldivmod);
#endif

