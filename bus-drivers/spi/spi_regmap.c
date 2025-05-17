/*
 * w25q32_regmap.c - SPI flash char driver for Winbond W25Q32 using regmap API
 *
 * Copyright (c) 2024 Techveda
 * Author: Raghu Bharadwaj
 * SPDX-License-Identifier: MIT
 *
 * This driver uses the regmap API to abstract flash read/write operations.
 * It creates a character device interface with read, write, and ioctl support.
 *
 * IOCTL interface:
 *   - W25_IOC_SET_OFFSET: Set flash offset (using a struct w25_offset: block, sector, page)
 *   - W25_IOC_GET_OFFSET: Get current flash offset
 *   - W25_IOC_ERASE:      Erase a sector (using a struct w25_erase: block, sector)
 *
 * Device properties (from device tree):
 *   - w25,size
 *   - w25,pagesize
 *   - w25,address-width
 *
 * Flash Commands (per Winbond W25Q32 datasheet):
 *   - W25_READ      (0x03): Standard Read Data command.
 *   - W25_WRITE     (0x02): Page Program command.
 *   - W25_WREN      (0x06): Write Enable command.
 *   - W25_SEC_ERASE (0x20): 4KB Sector Erase command.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/spi/spi.h>
#include <linux/slab.h>
#include <linux/cdev.h>
#include <linux/fs.h>
#include <linux/mutex.h>
#include <linux/regmap.h>
#include <linux/ioctl.h>
#include <linux/property.h>
#include <linux/delay.h>

/* ANSI color codes for printk messages */
#define KRED   "\033[0;31m"
#define KGRN   "\033[0;32m"
#define KBLU   "\033[0;34m"
#define KYEL   "\033[0;33m"
#define KCYN   "\033[0;36m"
#define KNRM   "\033[0m"

/* Flash command definitions for W25Q32 */
#define W25_READ      0x03
#define W25_WRITE     0x02
#define W25_WREN      0x06
#define W25_SEC_ERASE 0x20

/* IOCTL definitions for user-space operations */
#define W25_IOC_MAGIC       'W'
#define W25_IOC_SET_OFFSET  _IOW(W25_IOC_MAGIC, 1, struct w25_offset)
#define W25_IOC_GET_OFFSET  _IOR(W25_IOC_MAGIC, 2, unsigned int)
#define W25_IOC_ERASE       _IOW(W25_IOC_MAGIC, 3, struct w25_erase)

/*
 * struct w25_offset - Used with W25_IOC_SET_OFFSET ioctl
 * @block: Block number (each block is 64KB)
 * @sector: Sector number within block (each sector is 4KB)
 * @page: Page number within sector (each page is 256 bytes)
 */
struct w25_offset {
	unsigned int block;
	unsigned int sector;
	unsigned int page;
};

/*
 * struct w25_erase - Used with W25_IOC_ERASE ioctl
 * @block: Block number (64KB each)
 * @sector: Sector number within block (4KB each)
 */
struct w25_erase {
	unsigned int block;
	unsigned int sector;
};

/*
 * struct w25_priv - Private device data structure.
 * @spi: SPI device pointer.
 * @regmap: Pointer to regmap instance.
 * @offset: Current flash offset (absolute address).
 * @size: Flash size in bytes.
 * @page_size: Flash page size.
 * @addr_width: Address width in bytes (typically 3).
 * @cdev: Character device structure.
 * @devt: Device number.
 * @lock: Mutex to serialize SPI and regmap operations.
 */
struct w25_priv {
	struct spi_device *spi;
	struct regmap *regmap;
	unsigned int offset;
	unsigned int size;
	unsigned int page_size;
	unsigned int addr_width;
	struct cdev cdev;
	dev_t devt;
	struct mutex lock;
};

static struct class *w25_class;  /* For device_create() */

/*===========================================================================
 * Regmap Bus Callbacks
 * These functions implement the low-level read/write operations used by
 * the regmap API. They automatically prepend the proper flash command and
 * transmit the 3-byte address.
 *===========================================================================*/

/*
 * w25_regmap_spi_read_range() - Read multiple bytes from flash.
 * @context: Pointer to our device private data.
 * @reg: The starting flash address.
 * @count: Number of bytes to read.
 * @val: Buffer to store the read data.
 *
 * This function sends a 4-byte command: [W25_READ, addr[23:16], addr[15:8], addr[7:0]]
 * then reads 'count' bytes from the flash.
 */
static int w25_regmap_spi_read_range(void *context, unsigned int reg,
				     unsigned int count, void *val)
{
	struct w25_priv *priv = context;
	int ret;
	u8 cmd_buf[4];

	cmd_buf[0] = W25_READ;
	cmd_buf[1] = (reg >> 16) & 0xff;
	cmd_buf[2] = (reg >> 8) & 0xff;
	cmd_buf[3] = reg & 0xff;

	mutex_lock(&priv->lock);
	ret = spi_write_then_read(priv->spi, cmd_buf, sizeof(cmd_buf), val, count);
	mutex_unlock(&priv->lock);
	if (ret < 0)
		dev_err(&priv->spi->dev, KRED "regmap read_range failed at 0x%06x\n" KNRM, reg);
	return ret < 0 ? ret : 0;
}

/*
 * w25_regmap_spi_write_range() - Write multiple bytes to flash.
 * @context: Pointer to our device private data.
 * @reg: The starting flash address.
 * @count: Number of bytes to write.
 * @val: Buffer containing the data to write.
 *
 * This function sends a write-enable command, then sends a 4-byte command:
 * [W25_WRITE, addr[23:16], addr[15:8], addr[7:0]] followed by the data.
 * The write must be within one flash page.
 */
static int w25_regmap_spi_write_range(void *context, unsigned int reg,
				      unsigned int count, const void *val)
{
	struct w25_priv *priv = context;
	int ret;
	u8 wren = W25_WREN;
	u8 *tx_buf;

	if (count > priv->page_size) {
		dev_err(&priv->spi->dev, KRED "write_range: count %u exceeds page size %u\n" KNRM, count, priv->page_size);
		return -EINVAL;
	}

	tx_buf = kmalloc(count + 4, GFP_KERNEL);
	if (!tx_buf)
		return -ENOMEM;

	tx_buf[0] = W25_WRITE;
	tx_buf[1] = (reg >> 16) & 0xff;
	tx_buf[2] = (reg >> 8) & 0xff;
	tx_buf[3] = reg & 0xff;
	memcpy(tx_buf + 4, val, count);

	mutex_lock(&priv->lock);
	/* Issue Write Enable */
	ret = spi_write(priv->spi, &wren, 1);
	if (ret < 0) {
		mutex_unlock(&priv->lock);
		kfree(tx_buf);
		dev_err(&priv->spi->dev, KRED "write_range: WREN failed\n" KNRM);
		return ret;
	}
	ret = spi_write(priv->spi, tx_buf, count + 4);
	mutex_unlock(&priv->lock);
	kfree(tx_buf);
	if (ret < 0) {
		dev_err(&priv->spi->dev, KRED "write_range: Page Program failed at 0x%06x\n" KNRM, reg);
		return ret;
	}
	msleep(5);  /* Wait for write cycle to complete */
	return 0;
}

/*
 * w25_regmap_spi_read() - Read a single byte from flash.
 * Wraps the read_range callback for a single byte.
 */
static int w25_regmap_spi_read(void *context, unsigned int reg, unsigned int *val)
{
	u8 data;
	int ret = w25_regmap_spi_read_range(context, reg, 1, &data);
	if (ret < 0)
		return ret;
	*val = data;
	return 0;
}

/*
 * w25_regmap_spi_write() - Write a single byte to flash.
 * Wraps the write_range callback for a single byte.
 */
static int w25_regmap_spi_write(void *context, unsigned int reg, unsigned int val)
{
	u8 data = val & 0xff;
	return w25_regmap_spi_write_range(context, reg, 1, &data);
}

/*
 * Define the regmap bus structure for the flash device.
 */
static const struct regmap_bus w25_regmap_spi_bus = {
	.reg_format_endian = REGMAP_ENDIAN_BIG,  /* Addresses are sent in big-endian */
	.val_format_endian = REGMAP_ENDIAN_BIG,  /* Data is in big-endian (8-bit) */
	.read = w25_regmap_spi_read,
	.write = w25_regmap_spi_write,
	.read_range = w25_regmap_spi_read_range,
	.write_range = w25_regmap_spi_write_range,
};

/*
 * Regmap configuration.
 *   - reg_bits: 24 (3-byte addresses)
 *   - val_bits: 8  (8-bit data)
 *   - max_register: Set later based on flash size.
 *   - cache_type: No caching is used.
 */
static struct regmap_config w25_regmap_config = {
	.reg_bits = 24,
	.val_bits = 8,
	.max_register = 0, /* to be set in probe (size - 1) */
	.cache_type = REGCACHE_NONE,
};

/*===========================================================================
 * Character Device File Operations
 * These functions implement open, read, write, and ioctl using the regmap API.
 *===========================================================================*/

/*
 * w25_open() - Open the device.
 */
static int w25_open(struct inode *inode, struct file *file)
{
	struct w25_priv *priv = container_of(inode->i_cdev, struct w25_priv, cdev);
	file->private_data = priv;
	pr_info(KCYN "w25q32_regmap: Device opened\n" KNRM);
	return 0;
}

/*
 * w25_release() - Close the device.
 */
static int w25_release(struct inode *inode, struct file *file)
{
	pr_info(KCYN "w25q32_regmap: Device closed\n" KNRM);
	return 0;
}

/*
 * w25_read() - Read data from flash using regmap_bulk_read.
 * Reads 'count' bytes from the current offset and updates the offset.
 */
static ssize_t w25_read(struct file *file, char __user *buf, size_t count, loff_t *ppos)
{
	struct w25_priv *priv = file->private_data;
	char *kbuf;
	int ret;

	if (*ppos >= priv->size)
		return 0;
	if (*ppos + count > priv->size)
		count = priv->size - *ppos;
	if (!count)
		return 0;

	kbuf = kmalloc(count, GFP_KERNEL);
	if (!kbuf)
		return -ENOMEM;

	ret = regmap_bulk_read(priv->regmap, *ppos, kbuf, count);
	if (ret < 0) {
		kfree(kbuf);
		dev_err(&priv->spi->dev, KRED "regmap_bulk_read failed at offset 0x%06x\n" KNRM, *ppos);
		return ret;
	}
	if (copy_to_user(buf, kbuf, count)) {
		kfree(kbuf);
		return -EFAULT;
	}
	kfree(kbuf);
	pr_info(KGRN "w25q32_regmap: Read %zu bytes at offset 0x%06x\n" KNRM, count, *ppos);
	*ppos += count;
	return count;
}

/*
 * w25_write() - Write data to flash using regmap_bulk_write.
 * Writes 'count' bytes at the current offset. To respect flash page boundaries,
 * the write is split as necessary.
 */
static ssize_t w25_write(struct file *file, const char __user *buf, size_t count, loff_t *ppos)
{
	struct w25_priv *priv = file->private_data;
	char *kbuf;
	int ret;
	unsigned int page_offset, write_size;
	size_t remaining = count;
	loff_t pos = *ppos;

	if (pos >= priv->size)
		return -EINVAL;
	if (pos + count > priv->size)
		count = priv->size - pos;

	kbuf = kmalloc(count, GFP_KERNEL);
	if (!kbuf)
		return -ENOMEM;
	if (copy_from_user(kbuf, buf, count)) {
		kfree(kbuf);
		return -EFAULT;
	}

	/* Write in chunks that do not cross page boundaries */
	while (remaining > 0) {
		page_offset = pos % priv->page_size;
		write_size = min(remaining, (size_t)(priv->page_size - page_offset));
		ret = regmap_bulk_write(priv->regmap, pos, kbuf + (count - remaining), write_size);
		if (ret < 0) {
			kfree(kbuf);
			dev_err(&priv->spi->dev, KRED "regmap_bulk_write failed at offset 0x%06x\n" KNRM, pos);
			return ret;
		}
		remaining -= write_size;
		pos += write_size;
		msleep(5);  /* Wait for write cycle to complete */
	}
	kfree(kbuf);
	pr_info(KGRN "w25q32_regmap: Wrote %zu bytes at offset 0x%06x\n" KNRM, count, *ppos);
	*ppos = pos;
	return count;
}

/*
 * w25_ioctl() - Handle custom IOCTL commands:
 *   - W25_IOC_SET_OFFSET: Set flash offset (struct w25_offset).
 *   - W25_IOC_GET_OFFSET: Get current flash offset.
 *   - W25_IOC_ERASE:      Erase a flash sector (struct w25_erase).
 */
static long w25_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct w25_priv *priv = file->private_data;
	int ret = 0;
	struct w25_offset user_off;
	struct w25_erase user_erase;
	u8 cmd_buf[4];
	u8 wren;

	switch (cmd) {
	case W25_IOC_SET_OFFSET:
		if (copy_from_user(&user_off, (void __user *)arg, sizeof(user_off)))
			return -EFAULT;
		if (user_off.block > 64 || user_off.sector > 16 || user_off.page > 16)
			return -EINVAL;
		priv->offset = (user_off.block * 64 * 1024) +
			       (user_off.sector * 4 * 1024) +
			       (user_off.page * 256);
		pr_info(KBLU "w25q32_regmap: Offset set to 0x%06x (Block: %u, Sector: %u, Page: %u)\n" KNRM,
			priv->offset, user_off.block, user_off.sector, user_off.page);
		break;

	case W25_IOC_GET_OFFSET:
		if (copy_to_user((void __user *)arg, &priv->offset, sizeof(priv->offset)))
			return -EFAULT;
		pr_info(KBLU "w25q32_regmap: Current offset is 0x%06x\n" KNRM, priv->offset);
		break;

	case W25_IOC_ERASE:
		if (copy_from_user(&user_erase, (void __user *)arg, sizeof(user_erase)))
			return -EFAULT;
		if (user_erase.block > 64 || user_erase.sector > 16)
			return -EINVAL;
		{
			unsigned int erase_offset = (user_erase.block * 64 * 1024) +
						    (user_erase.sector * 4 * 1024);
			mutex_lock(&priv->lock);
			wren = W25_WREN;
			ret = spi_write(priv->spi, &wren, 1);
			if (ret < 0) {
				mutex_unlock(&priv->lock);
				dev_err(&priv->spi->dev, KRED "spi_write (WREN) failed in erase\n" KNRM);
				return ret;
			}
			cmd_buf[0] = W25_SEC_ERASE;
			cmd_buf[1] = (erase_offset >> 16) & 0xff;
			cmd_buf[2] = (erase_offset >> 8) & 0xff;
			cmd_buf[3] = erase_offset & 0xff;
			ret = spi_write(priv->spi, cmd_buf, sizeof(cmd_buf));
			mutex_unlock(&priv->lock);
			if (ret < 0) {
				dev_err(&priv->spi->dev, KRED "spi_write (Sector Erase) failed\n" KNRM);
				return ret;
			}
			pr_info(KYEL "w25q32_regmap: Erased sector at offset 0x%06x (Block: %u, Sector: %u)\n" KNRM,
				erase_offset, user_erase.block, user_erase.sector);
		}
		break;

	default:
		return -ENOTTY;
	}
	return ret;
}

/*===========================================================================
 * File Operations Structure
 *===========================================================================*/
static const struct file_operations w25_fops = {
	.owner          = THIS_MODULE,
	.open           = w25_open,
	.release        = w25_release,
	.read           = w25_read,
	.write          = w25_write,
	.unlocked_ioctl = w25_ioctl,
};

/*===========================================================================
 * SPI Driver Probe and Remove Functions
 *===========================================================================*/

/*
 * w25_spi_probe() - Probe routine invoked when the SPI device is detected.
 *
 * Reads device properties from the device tree, initializes our custom regmap
 * using the SPI bus callbacks, and registers the character device.
 */
static int w25_spi_probe(struct spi_device *spi)
{
	int ret;
	struct w25_priv *priv;

	priv = devm_kzalloc(&spi->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	priv->spi = spi;
	mutex_init(&priv->lock);

	ret = device_property_read_u32(&spi->dev, "w25,size", &priv->size);
	if (ret < 0) {
		dev_err(&spi->dev, KRED "Missing property 'w25,size'\n" KNRM);
		return -ENODEV;
	}

	ret = device_property_read_u32(&spi->dev, "w25,pagesize", &priv->page_size);
	if (ret < 0) {
		dev_err(&spi->dev, KRED "Missing property 'w25,pagesize'\n" KNRM);
		return -ENODEV;
	}

	ret = device_property_read_u32(&spi->dev, "w25,address-width", &priv->addr_width);
	if (ret < 0) {
		dev_err(&spi->dev, KRED "Missing property 'w25,address-width'\n" KNRM);
		return -ENODEV;
	}

	priv->offset = 0;

	/* Set maximum register based on flash size */
	w25_regmap_config.max_register = priv->size - 1;

	/* Initialize regmap with our custom SPI bus callbacks */
	priv->regmap = devm_regmap_init(&spi->dev, &w25_regmap_spi_bus, priv, &w25_regmap_config);
	if (IS_ERR(priv->regmap)) {
		ret = PTR_ERR(priv->regmap);
		dev_err(&spi->dev, KRED "Failed to initialize regmap: %d\n" KNRM, ret);
		return ret;
	}

	/* Allocate and add char device */
	ret = alloc_chrdev_region(&priv->devt, 0, 1, "w25q32_regmap");
	if (ret < 0) {
		dev_err(&spi->dev, KRED "Failed to allocate char dev region\n" KNRM);
		return ret;
	}
	cdev_init(&priv->cdev, &w25_fops);
	priv->cdev.owner = THIS_MODULE;
	ret = cdev_add(&priv->cdev, priv->devt, 1);
	if (ret < 0) {
		dev_err(&spi->dev, KRED "Failed to add cdev\n" KNRM);
		unregister_chrdev_region(priv->devt, 1);
		return ret;
	}
	if (!w25_class) {
		w25_class = class_create(THIS_MODULE, "w25q32_regmap");
		if (IS_ERR(w25_class)) {
			ret = PTR_ERR(w25_class);
			cdev_del(&priv->cdev);
			unregister_chrdev_region(priv->devt, 1);
			return ret;
		}
	}
	device_create(w25_class, &spi->dev, priv->devt, NULL, "w25q32_regmap");
	spi_set_drvdata(spi, priv);
	dev_info(&spi->dev, KGRN "w25q32_regmap: SPI flash char driver probed\n" KNRM);
	return 0;
}

/*
 * w25_spi_remove() - Cleanup routine when the SPI device is removed.
 */
static int w25_spi_remove(struct spi_device *spi)
{
	struct w25_priv *priv = spi_get_drvdata(spi);

	device_destroy(w25_class, priv->devt);
	cdev_del(&priv->cdev);
	unregister_chrdev_region(priv->devt, 1);
	dev_info(&spi->dev, KRED "w25q32_regmap: SPI flash char driver removed\n" KNRM);
	return 0;
}

static const struct spi_device_id w25_spi_id_table[] = {
	{ "w25q32", 0 },
	{ }
};
MODULE_DEVICE_TABLE(spi, w25_spi_id_table);

static const struct of_device_id w25_of_match[] = {
	{ .compatible = "winbond,w25q32" },
	{ },
};
MODULE_DEVICE_TABLE(of, w25_of_match);

static struct spi_driver w25_spi_driver = {
	.driver = {
		.name           = "w25q32_regmap_spi",
		.of_match_table = w25_of_match,
	},
	.probe  = w25_spi_probe,
	.remove = w25_spi_remove,
	.id_table = w25_spi_id_table,
};

module_spi_driver(w25_spi_driver);

MODULE_AUTHOR("Raghu Bharadwaj <raghu@techveda.org>");
MODULE_DESCRIPTION("SPI flash char driver for W25Q32 using regmap API");
MODULE_LICENSE("Dual MIT/GPL");

