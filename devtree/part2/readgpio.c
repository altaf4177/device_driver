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


#include <linux/gpio.h>
#include <linux/of_gpio.h>
#include <linux/module.h>

#include <linux/module.h>
#include <linux/of.h>
#include <linux/gpio.h>
#include <linux/leds.h>

static struct gpio_desc *led_gpio;

static int __init test_led_init(void) {
    struct device_node *np;
    int gpio_num;

    np = of_find_compatible_node(NULL, NULL, "example,testled");
    if (!np) {
        pr_err("LED: no compatible node found in the DT\n");
        return -ENODEV;
    }

    gpio_num = of_get_named_gpio(np, "led-gpio", 0);
    if (gpio_num < 0)
        return gpio_num;

    led_gpio = gpio_to_desc(gpio_num);
    if (!led_gpio)
        return -EINVAL;
    gpiod_set_value(led_gpio, 1); // Turn the LED on
    pr_info("LED: GPIO test - LED turned on\n");

    return 0;
}

static void __exit test_led_exit(void) {
    gpiod_set_value(led_gpio, 0); // Turn the LED off
    gpiod_put(led_gpio);
    pr_info("LED: Exit the module\n");
}

module_init(test_led_init);
module_exit(test_led_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Raghu Bharadwaj<raghu@techveda.org>");
MODULE_DESCRIPTION("Accessing gpio props");
