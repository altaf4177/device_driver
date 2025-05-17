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

/*===========================================================================
 * Include Files
 *===========================================================================*/
#include <linux/module.h>
#include <linux/i2c.h>
#include <linux/sysfs.h>
#include <linux/slab.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/kobject.h>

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
 * Global Data Structure Declaration
 *
 * 'data' points to our private device data which includes the I2C client,
 * configuration parameters read from device properties, and a sysfs kobject.
 *===========================================================================*/
struct eeprom_data {
    struct i2c_client *client;
    struct mutex lock;
    unsigned int page_offset;   /* Current page offset */
    unsigned int size;          /* Total EEPROM size */
    unsigned int pagesize;      /* EEPROM page size */
    unsigned int address_width; /* Address width (in bytes) */
    struct kobject *eeprom_kobj; /* Sysfs kobject for this device */
};

struct eeprom_data *data = NULL;

/*===========================================================================
 * Sysfs File Operations: Read (Page Read)
 *
 * This function is invoked when user-space reads the sysfs attribute (e.g.,
 * "cat /sys/at24c32_eeprom/at24c32"). It sends a 2-byte address (derived
 * from the current page offset) then reads one full page from the EEPROM.
 *===========================================================================*/
static ssize_t eeprom_page_read(struct kobject *kobj, struct kobj_attribute *attr, char *buf)
{
    int ret;
    char addr[2];
    unsigned int address = data->page_offset * data->pagesize;

    /* Construct the EEPROM address in big-endian order */
    addr[0] = (address >> 8) & 0xFF;
    addr[1] = address & 0xFF;

    pr_info(KCYN "at24c32_sysfs: Reading page from EEPROM at offset 0x%04x\n" KNRM, address);

    mutex_lock(&data->lock);
    ret = i2c_master_send(data->client, addr, 2);
    if (ret < 0) {
        mutex_unlock(&data->lock);
        pr_err(KRED "at24c32_sysfs: i2c_master_send failed (ret=%d)\n" KNRM, ret);
        return ret;
    }
    msleep(2);

    ret = i2c_master_recv(data->client, buf, data->pagesize);
    mutex_unlock(&data->lock);
    if (ret < 0) {
        pr_err(KRED "at24c32_sysfs: i2c_master_recv failed (ret=%d)\n" KNRM, ret);
        return ret;
    }
    if (ret != data->pagesize) {
        pr_err(KRED "at24c32_sysfs: Incomplete read: expected %u bytes, got %d bytes\n" KNRM, data->pagesize, ret);
        return -EIO;
    }
    pr_info(KGRN "at24c32_sysfs: Successfully read %u bytes from page offset %u\n" KNRM, data->pagesize, data->page_offset);
    return data->pagesize;
}

/*===========================================================================
 * Sysfs File Operations: Write (Page Write)
 *
 * This function is invoked when user-space writes to the sysfs attribute (e.g.,
 * "echo <data> > /sys/at24c32_eeprom/at24c32"). It first builds a transmit buffer
 * containing a 2-byte address (from the current page offset) followed by the user data.
 *===========================================================================*/
static ssize_t eeprom_page_write(struct kobject *kobj, struct kobj_attribute *attr, const char *buf, size_t count)
{
    int ret;
    char *buffer;
    unsigned int address;

    /* Reject writes that exceed the EEPROM page size */
    if (count > data->pagesize)
        return -EINVAL;

    buffer = kmalloc(2 + count, GFP_KERNEL);
    if (!buffer)
        return -ENOMEM;

    /* Calculate EEPROM address based on current page offset */
    address = data->page_offset * data->pagesize;
    buffer[0] = (address >> 8) & 0xFF;
    buffer[1] = address & 0xFF;
    memcpy(buffer + 2, buf, count);

    pr_info(KCYN "at24c32_sysfs: Writing %zu bytes to EEPROM at offset 0x%04x\n" KNRM, count, address);

    mutex_lock(&data->lock);
    ret = i2c_master_send(data->client, buffer, 2 + count);
    mutex_unlock(&data->lock);
    kfree(buffer);
    if (ret < 0) {
        pr_err(KRED "at24c32_sysfs: i2c_master_send (write) failed (ret=%d)\n" KNRM, ret);
        return ret;
    }
    msleep(5);  /* Wait for the write cycle to complete */
    pr_info(KGRN "at24c32_sysfs: Write complete for %zu bytes at page offset %u\n" KNRM, count, data->page_offset);
    return count;
}

/*===========================================================================
 * Sysfs File Operations: Show Page Offset
 *
 * This function returns the current page offset value as a string.
 *===========================================================================*/
static ssize_t eeprom_page_offset_show(struct kobject *kobj, struct kobj_attribute *attr, char *buf)
{
    return sprintf(buf, "%u\n", data->page_offset);
}

/*===========================================================================
 * Sysfs File Operations: Store Page Offset
 *
 * This function updates the page offset. The user must supply a numeric value.
 *===========================================================================*/
static ssize_t eeprom_page_offset_store(struct kobject *kobj, struct kobj_attribute *attr, const char *buf, size_t count)
{
    unsigned int offset;

    if (kstrtouint(buf, 10, &offset))
        return -EINVAL;
    if (offset >= data->size / data->pagesize) {
        pr_err(KRED "at24c32_sysfs: Invalid page offset %u (max=%u)\n" KNRM, offset, data->size / data->pagesize);
        return -EINVAL;
    }
    data->page_offset = offset;
    pr_info(KBLU "at24c32_sysfs: Page offset set to %u\n" KNRM, data->page_offset);
    return count;
}

/*===========================================================================
 * Sysfs Attribute Declarations
 *
 * Two attributes are defined:
 *   - "at24c32": for reading/writing a full page.
 *   - "page_offset": for getting/setting the current page offset.
 *===========================================================================*/
static struct kobj_attribute at24c32_attr = __ATTR(at24c32, 0664, eeprom_page_read, eeprom_page_write);
static struct kobj_attribute page_offset_attr = __ATTR(page_offset, 0664, eeprom_page_offset_show, eeprom_page_offset_store);

static struct attribute *eeprom_attrs[] = {
    &at24c32_attr.attr,
    &page_offset_attr.attr,
    NULL,  /* NULL terminate the attribute list */
};

static const struct attribute_group eeprom_attr_group = {
    .attrs = eeprom_attrs,
};

/*===========================================================================
 * I2C Driver Probe Function
 *
 * This function is invoked when the I2C device is detected. It allocates
 * the private data structure, reads device properties from the device tree,
 * and creates a sysfs group for user-space access.
 *===========================================================================*/
static int eeprom_probe(struct i2c_client *client, const struct i2c_device_id *id)
{
    int ret;

    data = devm_kzalloc(&client->dev, sizeof(*data), GFP_KERNEL);
    if (!data) {
        pr_err(KRED "at24c32_sysfs: Memory allocation failed\n" KNRM);
        return -ENOMEM;
    }

    data->client = client;
    mutex_init(&data->lock);
    data->page_offset = 0;

    /* Read device properties from device tree */
    if (device_property_read_u32(&client->dev, "at24,size", &data->size)) {
        dev_err(&client->dev, KRED "at24c32_sysfs: Missing 'at24,size' property\n" KNRM);
        return -EINVAL;
    }
    if (device_property_read_u32(&client->dev, "at24,pagesize", &data->pagesize)) {
        dev_err(&client->dev, KRED "at24c32_sysfs: Missing 'at24,pagesize' property\n" KNRM);
        return -EINVAL;
    }
    if (device_property_read_u32(&client->dev, "at24,address-width", &data->address_width)) {
        dev_err(&client->dev, KRED "at24c32_sysfs: Missing 'at24,address-width' property\n" KNRM);
        return -EINVAL;
    }

    i2c_set_clientdata(client, data);

    /* Create a sysfs directory for the EEPROM device */
    data->eeprom_kobj = kobject_create_and_add("at24c32_eeprom", NULL);
    if (!data->eeprom_kobj) {
        pr_err(KRED "at24c32_sysfs: Failed to create sysfs kobject\n" KNRM);
        return -ENOMEM;
    }
    ret = sysfs_create_group(data->eeprom_kobj, &eeprom_attr_group);
    if (ret) {
        dev_err(&client->dev, KRED "at24c32_sysfs: Failed to create sysfs group (ret=%d)\n" KNRM, ret);
        kobject_put(data->eeprom_kobj);
        return ret;
    }

    dev_info(&client->dev, KGRN "at24c32_sysfs: EEPROM driver probed successfully\n" KNRM);
    return 0;
}

/*===========================================================================
 * I2C Driver Remove Function
 *
 * This function cleans up the sysfs attributes and releases allocated resources
 * when the I2C device is removed.
 *===========================================================================*/
static void eeprom_remove(struct i2c_client *client)
{
    struct eeprom_data *data = i2c_get_clientdata(client);
    sysfs_remove_group(data->eeprom_kobj, &eeprom_attr_group);
    kobject_put(data->eeprom_kobj);
    pr_info(KYEL "at24c32_sysfs: EEPROM driver removed\n" KNRM);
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
    { },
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

/*===========================================================================
 * Module Information
 *===========================================================================*/
MODULE_LICENSE("GPL");
MODULE_AUTHOR("Raghu Bharadwaj <raghu@techveda.org>");
MODULE_DESCRIPTION("Custom EEPROM driver");

