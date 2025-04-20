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
#include <linux/kernel.h>

static int __init readnode_init(void)
{
    int my_int;
    const char *my_string;
    int array[5];
    bool my_bool;
    
    struct device_node *node;

    node = of_find_compatible_node(NULL, NULL, "example,testnode");
    if (!node) {
        pr_err("No compatible device found.\n");
        return -ENODEV;
    }

    pr_info("Found device at %pOFn\n", node);

    // Reading an integer property
    if (of_property_read_u32(node, "my-int-property", &my_int))
        pr_err("Failed to read my-int-property\n");
    else
        pr_info("my-int-property = %d\n", my_int);

    // Reading a string property
    if (of_property_read_string(node, "my-string-property", &my_string))
        pr_err("Failed to read my-string-property\n");
    else
        pr_info("my-string-property = %s\n", my_string);

    // Reading an array property
    if (of_property_read_u32_array(node, "my-array-property", array, 5))
        pr_err("Failed to read my-array-property\n");
    else
        pr_info("my-array-property = %d, %d, %d, %d, %d\n",
                 array[0], array[1], array[2], array[3], array[4]);

    // Reading a boolean property
    my_bool = of_property_read_bool(node, "my-bool-property");
    pr_info("my-bool-property is %s\n", my_bool ? "true" : "false");
    return 0;
}
static void __exit readnode_exit(void)
{
    pr_info("Exit\n");
}

module_init(readnode_init);
module_exit(readnode_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Raghu Bharadwaj<raghu@techveda.org>");
MODULE_DESCRIPTION("Module to access DT node props");
