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
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/io.h>

struct my_device_info {
    unsigned long mem_start;
    unsigned long mem_size;
    int irq_line;
    int local_irq;
};

static int test_device_probe(struct platform_device *pdev)
{
    struct my_device_info *dev_info;
    struct resource *res;
    const int *irq_prop;
    int len;

    dev_info = devm_kzalloc(&pdev->dev, sizeof(*dev_info), GFP_KERNEL);
    if (!dev_info)
        return -ENOMEM;

    // Get memory resource
    res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
    if (!res) {
        dev_err(&pdev->dev, "Failed to get memory resource\n");
        return -ENODEV;
    }
    dev_info->mem_start = res->start;
    dev_info->mem_size = resource_size(res);

    // Get global IRQ resource
    dev_info->irq_line = platform_get_irq(pdev, 0);
    if (dev_info->irq_line < 0) {
        dev_err(&pdev->dev, "No IRQ found or IRQ parsing failed\n");
        return dev_info->irq_line;
    }

    // Directly read the local IRQ number from the DT
    irq_prop = of_get_property(pdev->dev.of_node, "interrupts", &len);
    if (!irq_prop || len < 2 * sizeof(int)) {
        dev_err(&pdev->dev, "IRQ property read failed\n");
        return -EINVAL;
    }
    dev_info->local_irq = be32_to_cpu(irq_prop[1]); // Assuming second cell is the local IRQ

    // Log the information
    dev_info(&pdev->dev, "Device memory starts at 0x%lx and is %lu bytes large\n", dev_info->mem_start, dev_info->mem_size);
    dev_info(&pdev->dev, "Device global IRQ line number is %d\n", dev_info->irq_line);
    dev_info(&pdev->dev, "Device local IRQ number read directly is %d\n", dev_info->local_irq);

    return 0;
}

static int test_device_remove(struct platform_device *pdev)
{
    dev_info(&pdev->dev, "Device removed\n");
    return 0;
}

static const struct of_device_id test_device_of_match[] = {
    { .compatible = "example,testdevice", },
    {},
};
MODULE_DEVICE_TABLE(of, test_device_of_match);

static struct platform_driver test_device_driver = {
    .driver = {
        .name = "my_device_driver",
        .of_match_table = test_device_of_match,
    },
    .probe = test_device_probe,
    .remove = test_device_remove,
};

module_platform_driver(test_device_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Raghu Bharadwaj");
MODULE_DESCRIPTION("Platfrom driver");
