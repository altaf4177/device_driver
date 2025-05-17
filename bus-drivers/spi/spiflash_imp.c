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
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/mutex.h>
#include <linux/i2c.h>
#include <linux/slab.h>
#include <linux/sysfs.h>
#include <linux/fs.h>
#include <linux/property.h>
#include <linux/spi/spi.h>
#include <linux/gpio.h>
#include "spi.h"  /* This header must define W25_READ, W25_WRITE, W25_WREN, W25_SEC_ERASE,
                     and the structure 'struct W25_priv' */

/*===========================================================================
 * ANSI Color Code Definitions for Print Messages
 *===========================================================================*/
#define KRED   "\033[0;31m"
#define KGRN   "\033[0;32m"
#define KBLU   "\033[0;34m"
#define KCYN   "\033[0;36m"
#define KYEL   "\033[0;33m"
#define KNRM   "\033[0m"

/* Global pointer to our private device structure (declared in spi.h) */
struct W25_priv *obj = NULL;

/*===========================================================================
 * Sysfs Attribute: Read Operation
 *
 * This function is invoked when a user reads the sysfs file (e.g.:
 *   cat /sys/.../spiflash/w25q32 )
 *
 * It constructs a 4-byte command (W25_READ followed by a 3-byte address)
 * and then reads 256 bytes from the flash device.
 *===========================================================================*/
static ssize_t read(struct kobject *kobj, struct kobj_attribute *attr,
		    char *buf)
{
	unsigned retval;
	u8 tx_buf[4];

	pr_info(KCYN "w25q32_sysfs: Read function invoked\n" KNRM);

	/* Prepare the command:
	 * tx_buf[0] = Read command (W25_READ)
	 * tx_buf[1-3] = 3-byte address (big-endian) */
	tx_buf[0] = W25_READ;
	tx_buf[1] = obj->offset >> 16;
	tx_buf[2] = obj->offset >> 8;
	tx_buf[3] = obj->offset;

	/* Perform SPI transaction: write command and then read 256 bytes */
	retval = spi_write_then_read(obj->spi, tx_buf, 4, buf, 256);
	if (retval) {
		pr_info(KRED "w25q32_sysfs: spi_write_then_read failed (retval=%u)\n" KNRM, retval);
	}
	else {
		pr_info(KGRN "w25q32_sysfs: Successfully read 256 bytes from offset 0x%06lx\n" KNRM, obj->offset);
	}

	/* Always return 256 bytes read */
	return 256;
}

/*===========================================================================
 * Sysfs Attribute: Write Operation
 *
 * This function is invoked when a user writes to the sysfs file (e.g.:
 *   echo "data" > /sys/.../spiflash/w25q32 )
 *
 * It first sends a Write Enable (W25_WREN) command, then prepares a write
 * command by prepending the Page Program command (W25_WRITE) and the 3-byte
 * address to the user data, and finally writes the combined data via SPI.
 *===========================================================================*/
static ssize_t write(struct kobject *kobj, struct kobj_attribute *attr,
		     const char *buf, size_t count)
{
	u8 cmd = W25_WREN;
	u8 tx_buf[260] = { 0 };
	unsigned retval, i, j;

	/* Prepare the Page Program command with 3-byte address */
	tx_buf[0] = W25_WRITE;
	tx_buf[1] = obj->offset >> 16;
	tx_buf[2] = obj->offset >> 8;
	tx_buf[3] = obj->offset;

	/* Copy user data into our transmit buffer */
	j = 4;
	for (i = 0; i < count; i++) {
		tx_buf[j++] = buf[i];
	}

	/* Issue Write Enable command */
	retval = spi_write(obj->spi, &cmd, 1);
	if (retval)
		pr_info(KRED "w25q32_sysfs: Write Enable (WREN) spi_write failed (retval=%u)\n" KNRM, retval);

	/* Issue Page Program command along with the data */
	retval = spi_write(obj->spi, tx_buf, count + 4);
	if (retval)
		pr_info(KRED "w25q32_sysfs: Page Program spi_write failed (retval=%u)\n" KNRM, retval);
	else
		pr_info(KGRN "w25q32_sysfs: Successfully wrote %zu bytes to offset 0x%06lx\n" KNRM, count, obj->offset);

	return count;
}

/*===========================================================================
 * Sysfs Attribute: Get Offset
 *
 * This function outputs the current flash offset.
 *===========================================================================*/
static ssize_t get_offset(struct kobject *kobj, struct kobj_attribute *attr,
			  char *buf)
{
	return sprintf(buf, "%ld", obj->offset);
}

/*===========================================================================
 * Sysfs Attribute: Set Offset
 *
 * This function sets the flash offset. The user is expected to provide
 * a string in the format "<block>:<sector>:<page>" where:
 *   - Each block is 64KB.
 *   - Each sector is 4KB.
 *   - Each page is 256 bytes.
 *===========================================================================*/
static ssize_t set_offset(struct kobject *kobj, struct kobj_attribute *attr,
			  const char *buf, size_t count)
{
	unsigned block, sect, page;

	/* Parse the input string */
	sscanf(buf, "%u:%u:%u", &block, &sect, &page);

	/* Validate the values */
	if ((block > 64) || (sect > 16) || (page > 16)) {
		pr_info(KRED "w25q32_sysfs: Invalid offset values: block=%u, sect=%u, page=%u\n" KNRM, block, sect, page);
		return -EAGAIN;
	}

	/* Calculate and update the absolute offset */
	obj->offset = (block * 64 * 1024) + (sect * 4 * 1024) + (page * 256);
	pr_info(KBLU "w25q32_sysfs: Offset set to 0x%06lx (block=%u, sect=%u, page=%u)\n" KNRM,
	        obj->offset, block, sect, page);
	return count;
}

/*===========================================================================
 * Sysfs Attribute: Erase Operation
 *
 * This function erases a flash sector. The user must supply a string in the
 * format "<block>:<sector>" where:
 *   - Each block is 64KB.
 *   - Each sector is 4KB.
 *
 * The function sends a Write Enable command, then issues the Sector Erase command.
 *===========================================================================*/
static ssize_t erase(struct kobject *kobj, struct kobj_attribute *attr,
		     const char *buf, size_t count)
{
	unsigned blockno, sectno, offset, status;
	u8 cmd = W25_WREN, arr[4];

	/* Parse the erase command input */
	sscanf(buf, "%u:%u", &blockno, &sectno);

	/* Validate the input parameters */
	if ((blockno > 64) || (sectno > 16)) {
		pr_info(KRED "w25q32_sysfs: Invalid erase parameters: block=%u, sect=%u\n" KNRM, blockno, sectno);
		return -EAGAIN;
	}

	/* Calculate the absolute sector address */
	offset = (blockno * 64 * 1024) + (sectno * 4 * 1024);

	/* Issue Write Enable command before erasing */
	status = spi_write(obj->spi, &cmd, 1);
	if (status) {
		pr_info(KRED "w25q32_sysfs: Write Enable failed in erase (status=%u)\n" KNRM, status);
		return status;
	}

	/* Prepare the Sector Erase command with 3-byte address */
	arr[0] = W25_SEC_ERASE;
	arr[1] = offset >> 16;
	arr[2] = offset >> 8;
	arr[3] = offset;

	/* Issue the Sector Erase command */
	status = spi_write(obj->spi, arr, 4);
	if (status)
		pr_info(KRED "w25q32_sysfs: Sector Erase spi_write failed (status=%u)\n" KNRM, status);
	else
		pr_info(KYEL "w25q32_sysfs: Erased sector at offset 0x%06u (block=%u, sect=%u)\n" KNRM, offset, blockno, sectno);

	return count;
}

/*===========================================================================
 * Sysfs Attribute Group and Definitions
 *
 * The following definitions create three sysfs attributes:
 *   - "w25q32": for read and write operations.
 *   - "offset": for getting/setting the flash offset.
 *   - "erase": for erasing sectors.
 *===========================================================================*/
static struct kobj_attribute data_attribute =
	__ATTR(w25q32, S_IRUGO | S_IWUSR, read, write);
static struct kobj_attribute offset_attribute =
	__ATTR(offset, S_IRUGO | S_IWUSR, get_offset, set_offset);
static struct kobj_attribute erase_attribute =
	__ATTR(erase, S_IRUGO | S_IWUSR, NULL, erase);

static struct attribute *attrs[] = {
	&data_attribute.attr,
	&offset_attribute.attr,
	&erase_attribute.attr,
	NULL,  /* NULL terminate the attribute list */
};

static struct attribute_group attr_group = {
	.attrs = attrs,
};

/*===========================================================================
 * SPI Driver Probe Function
 *
 * This function is called when the SPI device is detected. It allocates
 * the private data structure, reads device properties from the device tree,
 * and creates a sysfs group (under /sys) for user-space access.
 *===========================================================================*/
static int spi_probe(struct spi_device *spi)
{
	int retval;

	/* Allocate memory for our private structure */
	obj = kmalloc(sizeof(struct W25_priv), GFP_KERNEL);
	if (!obj) {
		pr_info(KRED "w25q32_sysfs: Memory allocation for device structure failed\n" KNRM);
		return -ENOMEM;
	}

	/* Initialize the SPI pointer */
	obj->spi = spi;

	/* Read device tree properties */
	if (device_property_read_u32(&spi->dev, "w25,size", &obj->size) < 0) {
		dev_err(&spi->dev, KRED "w25q32_sysfs: Missing 'w25,size' property\n" KNRM);
		return -ENODEV;
	}
	if (device_property_read_u32(&spi->dev, "w25,pagesize", &obj->page_size) < 0) {
		dev_err(&spi->dev, KRED "w25q32_sysfs: Missing 'w25,pagesize' property\n" KNRM);
		return -ENODEV;
	}
	if (device_property_read_u32(&spi->dev, "w25,address-width", &obj->addr_width) < 0) {
		dev_err(&spi->dev, KRED "w25q32_sysfs: Missing 'w25,address-width' property\n" KNRM);
		return -ENODEV;
	}

	/* Initialize default offset to zero */
	obj->offset = 0;

	/* Create a sysfs directory "spiflash" for our attributes */
	obj->kobj = kobject_create_and_add("spiflash", NULL);
	retval = sysfs_create_group(obj->kobj, &attr_group);
	if (retval) {
		pr_info(KRED "w25q32_sysfs: sysfs_create_group failed (retval=%d)\n" KNRM, retval);
		kobject_put(obj->kobj);
		return retval;
	}

	pr_info(KGRN "w25q32_sysfs: SPI flash driver probed successfully\n" KNRM);
	return 0;
}

static void spi_remove(struct spi_device *spi)
{
	kobject_put(obj->kobj);
	pr_info(KYEL "w25q32_sysfs: SPI flash driver removed\n" KNRM);
}

static const struct spi_device_id w25q32_spi_id_table[] = {
	{ "w25q32", 0 },
	{ }
};
MODULE_DEVICE_TABLE(spi, w25q32_spi_id_table);

static const struct of_device_id w25q32_of_match[] = {
	{ .compatible = "winbond,w25q32" },
	{ },
};
MODULE_DEVICE_TABLE(of, w25q32_of_match);

static struct spi_driver spi_driver = {
	.driver = {
		.name = "w25q32_spi",
		.owner = THIS_MODULE,
	},
	.probe = spi_probe,
	.remove = spi_remove,
	.id_table = w25q32_spi_id_table,
};

module_spi_driver(spi_driver);

MODULE_AUTHOR("Raghu Bharadwaj <raghu@techveda.org>");
MODULE_DESCRIPTION("SPI flash driver for W25Q32 with sysfs interface");
MODULE_LICENSE("Dual MIT/GPL");

