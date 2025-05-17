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
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 * 
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */


#include <linux/module.h>
#include <linux/i2c.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/cdev.h>
#include <linux/ioctl.h>
#include <linux/slab.h>
#include <linux/delay.h>
#include "at24_ioctl.h"

struct eeprom_data {
    struct i2c_client *client;
    struct mutex lock;
    unsigned int page_offset;
    unsigned int size;
    unsigned int pagesize;
    unsigned int address_width;
    struct cdev cdev;
    dev_t devt;
};

static struct class *eeprom_class;

static ssize_t eeprom_read(struct file *file, char __user *buf, size_t count, loff_t *ppos)
{
    struct eeprom_data *data = file->private_data;
    char *kbuf;
    int ret;

    
    if (*ppos + count > data->size)
        count = data->size - *ppos;

    if (count == 0)
        return 0;

    kbuf = kmalloc(count, GFP_KERNEL);
    if (!kbuf)
        return -ENOMEM;

    mutex_lock(&data->lock);

    /* Set the EEPROM read address based on the file offset */
    char addr[2];
    addr[0] = (*ppos >> 8) & 0xFF;
    addr[1] = *ppos & 0xFF;

    ret = i2c_master_send(data->client, addr, 2);
    if (ret < 0) {
        mutex_unlock(&data->lock);
        kfree(kbuf);
        return ret;
    }
    msleep(2);

    /* Read the data from EEPROM */
    ret = i2c_master_recv(data->client, kbuf, count);
    mutex_unlock(&data->lock);

    if (ret < 0) {
        kfree(kbuf);
        return ret;
    }

    if (copy_to_user(buf, kbuf, count)) {
        kfree(kbuf);
        return -EFAULT;
    }

    kfree(kbuf);

    /* Update the file offset */
    *ppos += count;

    return count;
}

static ssize_t eeprom_write(struct file *file, const char __user *buf, size_t count, loff_t *ppos)
{
    struct eeprom_data *data = file->private_data;
    char *kbuf;
    char *buffer;
    int ret;
    int offset = 0;

    if (count > data->size)
        return -EINVAL;

    kbuf = kmalloc(count, GFP_KERNEL);
    if (!kbuf)
        return -ENOMEM;

    if (copy_from_user(kbuf, buf, count)) {
        kfree(kbuf);
        return -EFAULT;
    }

    buffer = kmalloc(data->pagesize + 2, GFP_KERNEL);
    if (!buffer) {
        kfree(kbuf);
        return -ENOMEM;
    }

    while (count > 0) {
        int write_size = min((size_t)data->pagesize, count);
        int address = offset;

        buffer[0] = (address >> 8) & 0xFF;
        buffer[1] = address & 0xFF;
        memcpy(buffer + 2, kbuf + offset, write_size);

        mutex_lock(&data->lock);
        ret = i2c_master_send(data->client, buffer, write_size + 2);
        mutex_unlock(&data->lock);

        if (ret < 0) {
            kfree(kbuf);
            kfree(buffer);
            return ret;
        }

        offset += write_size;
        count -= write_size;
        msleep(5);  // Wait for write cycle to complete
    }

    kfree(kbuf);
    kfree(buffer);
    return offset;
}

static long eeprom_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    struct eeprom_data *data = file->private_data;
    int ret = 0;
    char *kbuf;
    unsigned int address;

    switch (cmd) {
    case EEPROM_IOCTL_SET_PAGE_OFFSET:
        if (copy_from_user(&data->page_offset, (unsigned int __user *)arg, sizeof(data->page_offset)))
            return -EFAULT;
        break;

    case EEPROM_IOCTL_PAGE_READ:
        kbuf = kmalloc(data->pagesize, GFP_KERNEL);
        if (!kbuf)
            return -ENOMEM;

        address = data->page_offset * data->pagesize;
        {
            char addr_buf[2];
            addr_buf[0] = (address >> 8) & 0xFF;
            addr_buf[1] = address & 0xFF;

            mutex_lock(&data->lock);
            ret = i2c_master_send(data->client, addr_buf, 2);
            if (ret < 0) {
                mutex_unlock(&data->lock);
                kfree(kbuf);
                return ret;
            }

            ret = i2c_master_recv(data->client, kbuf, data->pagesize);
            mutex_unlock(&data->lock);

            if (ret < 0) {
                kfree(kbuf);
                return ret;
            }

            if (copy_to_user((char __user *)arg, kbuf, data->pagesize)) {
                kfree(kbuf);
                return -EFAULT;
            }
        }
        kfree(kbuf);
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
        {
            char *buffer = kmalloc(data->pagesize + 2, GFP_KERNEL);
            if (!buffer) {
                kfree(kbuf);
                return -ENOMEM;
            }

            buffer[0] = (address >> 8) & 0xFF;
            buffer[1] = address & 0xFF;
            memcpy(buffer + 2, kbuf, data->pagesize);

            mutex_lock(&data->lock);
            ret = i2c_master_send(data->client, buffer, data->pagesize + 2);
            mutex_unlock(&data->lock);

            kfree(buffer);

            if (ret < 0) {
                kfree(kbuf);
                return ret;
            }

            msleep(5);  // Wait for write cycle to complete
        }
        kfree(kbuf);
        break;

    default:
        return -ENOTTY;
    }

    return ret;
}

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
    .owner = THIS_MODULE,
    .read = eeprom_read,
    .write = eeprom_write,
    .unlocked_ioctl = eeprom_ioctl,
    .open = eeprom_open,
    .release = eeprom_release,
};

/* Probe and remove functions 
1. Gather config data
2. setup resources
3. register driver with upper-layer as per applicable driver model
*/
static int eeprom_probe(struct i2c_client *client, const struct i2c_device_id *id)
{
    struct eeprom_data *data;
    int ret;

    data = devm_kzalloc(&client->dev, sizeof(*data), GFP_KERNEL);
    if (!data)
        return -ENOMEM;

    data->client = client;
    mutex_init(&data->lock);

    /* Read configuration from device properties */
    if (device_property_read_u32(&client->dev, "at24,size", &data->size)) {
        dev_err(&client->dev, "Failed to get EEPROM size from device properties\n");
        return -EINVAL;
    }
    if (device_property_read_u32(&client->dev, "at24,pagesize", &data->pagesize)) {
        dev_err(&client->dev, "Failed to get EEPROM page size from device properties\n");
        return -EINVAL;
    }
    if (device_property_read_u32(&client->dev, "at24,address-width", &data->address_width)) {
        dev_err(&client->dev, "Failed to get EEPROM address width from device properties\n");
        return -EINVAL;
    }

    /* Initialize and add cdev */
    cdev_init(&data->cdev, &eeprom_fops);
    data->cdev.owner = THIS_MODULE;
    ret = alloc_chrdev_region(&data->devt, 0, 1, "eeprom");
    if (ret < 0) {
        dev_err(&client->dev, "Failed to allocate chrdev region\n");
        return ret;
    }

    ret = cdev_add(&data->cdev, data->devt, 1);
    if (ret < 0) {
        dev_err(&client->dev, "Failed to add cdev\n");
        unregister_chrdev_region(data->devt, 1);
        return ret;
    }

    /* Create device node */
    eeprom_class = class_create(THIS_MODULE, "eeprom");
    if (IS_ERR(eeprom_class)) {
        ret = PTR_ERR(eeprom_class);
        cdev_del(&data->cdev);
        unregister_chrdev_region(data->devt, 1);
        return ret;
    }

    device_create(eeprom_class, NULL, data->devt, NULL, "eeprom%d", MINOR(data->devt));

    i2c_set_clientdata(client, data);
    dev_info(&client->dev, "EEPROM driver probed\n");
    return 0;
}

static void eeprom_remove(struct i2c_client *client)
{
    struct eeprom_data *data = i2c_get_clientdata(client);

    device_destroy(eeprom_class, data->devt);
    class_destroy(eeprom_class);
    cdev_del(&data->cdev);
    unregister_chrdev_region(data->devt, 1);
}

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
MODULE_DESCRIPTION("Custom EEPROM driver for AT25C32");
