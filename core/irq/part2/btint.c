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


#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/gpio.h>
#include <linux/gpio/consumer.h>
#include <linux/slab.h>
#include <linux/io.h>

#define GPIO_PIN 45 // GPIO1_13 corresponds to GPIO number 45

static unsigned int irq;
static int irq_counter = 0;
static struct gpio_desc *gpio_button;

static irqreturn_t interrupt_handler(int irq, void *dev_id)
{
    irq_counter++;
    pr_info("In the ISR; counter = %d\n", irq_counter);
    return IRQ_HANDLED;
}

static int __init gpio_irq_init(void)
{
    int ret;

    pr_info("GPIO Interrupt Module Init\n");

    gpio_button = gpio_to_desc(GPIO_PIN);
    if (!gpio_button)
    {
        pr_err("gpio_to_desc failed\n");
        return -EINVAL;
    }

    ret = gpiod_direction_input(gpio_button);
    if (ret)
    {
        pr_err("gpiod_direction_input failed\n");
        return ret;
    }

    gpiod_set_debounce(gpio_button, 200);

    irq = gpiod_to_irq(gpio_button);
    if (irq < 0)
    {
        pr_err("gpiod_to_irq failed\n");
        return irq;
    }

    ret = request_irq(irq, interrupt_handler, IRQF_TRIGGER_RISING, "gpio_button_interrupt", NULL);
    if (ret)
    {
        pr_err("request_irq failed\n");
        return ret;
    }

    pr_info("GPIO Interrupt Module Loaded Successfully\n");
    return 0;
}

static void __exit gpio_irq_exit(void)
{
    pr_info("GPIO Interrupt Module Exit\n");
    free_irq(irq, NULL);
    gpiod_put(gpio_button);
    pr_info("GPIO Interrupt Module Unloaded Successfully\n");
}

module_init(gpio_irq_init);
module_exit(gpio_irq_exit);

MODULE_AUTHOR("Raghu Bharadwaj <raghu@techveda.org>");
MODULE_DESCRIPTION("GPIO Interrupts using GPIO Descriptor API on BeagleBone Black");
MODULE_LICENSE("Dual MIT/GPL");
