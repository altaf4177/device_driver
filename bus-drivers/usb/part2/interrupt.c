/*
 * Copyright (c) 2024 Techveda
 * Author: Raghu Bharadwaj
 * SPDX-License-Identifier: MIT
 *
 * Interrupt USB Driver - Part 2: Interrupt Transfers
 * 
 * This example demonstrates:
 * - Handling interrupt URBs for fast and periodic data
 * - Understanding and setting up interrupt endpoints
 * - Proper error handling for real-time operations
 */

#include <linux/kernel.h>
#include <linux/errno.h>
#include <linux/init.h>
#include <linux/slab.h>
#include <linux/module.h>
#include <linux/usb.h>

#define USB_VENDOR_ID 0x1234
#define USB_PRODUCT_ID 0x5678
#define INTR_BUFFER_SIZE 8

/* Our device structure */
struct interrupt_usb_dev {
    struct usb_device *udev;
    struct usb_interface *interface;
    struct urb *intr_urb;
    unsigned char *intr_buffer;
    struct usb_endpoint_descriptor *intr_endp;
};

static struct usb_device_id interrupt_usb_table[] = {
    { USB_DEVICE(USB_VENDOR_ID, USB_PRODUCT_ID) },
    { }
};
MODULE_DEVICE_TABLE(usb, interrupt_usb_table);

/*
 * URB completion callback for interrupt URB
 */
static void intr_callback(struct urb *urb)
{
    struct interrupt_usb_dev *dev = urb->context;
    int status = urb->status;

    if (status == 0) {
        dev_info(&dev->interface->dev, "Interrupt data received: %*ph\n",
                 INTR_BUFFER_SIZE, dev->intr_buffer);
        /* Resubmit URB for continuous interrupt handling */
        usb_submit_urb(urb, GFP_ATOMIC);
    } else {
        dev_err(&dev->interface->dev, "Interrupt URB failed with status: %d\n", status);
    }
}

static int interrupt_usb_probe(struct usb_interface *interface,
                               const struct usb_device_id *id)
{
    struct usb_device *udev = interface_to_usbdev(interface);
    struct interrupt_usb_dev *dev;
    int retval;

    dev_info(&interface->dev, "Interrupt USB driver attached\n");

    /* Allocate device structure */
    dev = kzalloc(sizeof(*dev), GFP_KERNEL);
    if (!dev)
        return -ENOMEM;

    dev->udev = usb_get_dev(udev);
    dev->interface = interface;

    /* Find and configure interrupt endpoint */
    struct usb_host_interface *iface_desc = interface->cur_altsetting;
    struct usb_endpoint_descriptor *endpoint;
    int i;

    for (i = 0; i < iface_desc->desc.bNumEndpoints; i++) {
        endpoint = &iface_desc->endpoint[i].desc;

        if ((endpoint->bmAttributes & USB_ENDPOINT_XFERTYPE_MASK) == USB_ENDPOINT_XFER_INT) {
            dev->intr_endp = endpoint;
            dev_info(&interface->dev, "Found interrupt endpoint: 0x%02X\n",
                     endpoint->bEndpointAddress);
            break;
        }
    }

    if (!dev->intr_endp) {
        dev_err(&interface->dev, "No interrupt endpoint found\n");
        retval = -ENODEV;
        goto error;
    }

    /* Allocate interrupt buffer and URB */
    dev->intr_buffer = kmalloc(INTR_BUFFER_SIZE, GFP_KERNEL);
    if (!dev->intr_buffer) {
        dev_err(&interface->dev, "Failed to allocate interrupt buffer\n");
        retval = -ENOMEM;
        goto error;
    }

    dev->intr_urb = usb_alloc_urb(0, GFP_KERNEL);
    if (!dev->intr_urb) {
        dev_err(&interface->dev, "Failed to allocate interrupt URB\n");
        retval = -ENOMEM;
        goto error;
    }

    /*
     * Fill URB for interrupt transfer
     * ================================
     * usb_fill_int_urb() initializes an interrupt URB with the following parameters:
     * 
     * urb:        Pointer to the URB structure to initialize
     * dev:        USB device to communicate with
     * pipe:       Encoded pipe information (direction + endpoint + transfer type)
     *            - usb_rcvintpipe(): Creates RECEIVE interrupt pipe
     *            - Combines device + endpoint address + IN direction
     *            - Endpoint address includes direction bit (bit 7: 1=IN, 0=OUT)
     * buffer:     Data buffer for the transfer (where received data will be stored)
     * length:     Maximum number of bytes to transfer per URB
     * callback:   Function called when URB completes (success or failure)
     * context:    Private data passed to the callback function
     * interval:   Polling interval from endpoint descriptor (in frames/microframes)
     *            - Determines how often the host polls this interrupt endpoint
     *            - Value depends on USB speed (LS/FS: frames, HS/SS: microframes)
     */
    usb_fill_int_urb(dev->intr_urb,
                     dev->udev,
                     usb_rcvintpipe(dev->udev, dev->intr_endp->bEndpointAddress),
                     dev->intr_buffer,
                     INTR_BUFFER_SIZE,
                     intr_callback,
                     dev,
                     dev->intr_endp->bInterval);

    /* Submit URB for first time */
    retval = usb_submit_urb(dev->intr_urb, GFP_KERNEL);
    if (retval) {
        dev_err(&interface->dev, "Failed to submit interrupt URB: %d\n", retval);
        goto error;
    }

    usb_set_intfdata(interface, dev);
    return 0;

error:
    if (dev->intr_urb)
        usb_free_urb(dev->intr_urb);
    kfree(dev->intr_buffer);
    usb_put_dev(dev->udev);
    kfree(dev);
    return retval;
}

static void interrupt_usb_disconnect(struct usb_interface *interface)
{
    struct interrupt_usb_dev *dev = usb_get_intfdata(interface);

    usb_set_intfdata(interface, NULL);
    usb_kill_urb(dev->intr_urb);
    usb_free_urb(dev->intr_urb);
    kfree(dev->intr_buffer);
    usb_put_dev(dev->udev);
    kfree(dev);

    dev_info(&interface->dev, "Interrupt USB driver disconnected\n");
}

static struct usb_driver interrupt_usb_driver = {
    .name        = "interrupt",
    .probe       = interrupt_usb_probe,
    .disconnect  = interrupt_usb_disconnect,
    .id_table    = interrupt_usb_table,
};

static int __init interrupt_init(void)
{
    return usb_register(&interrupt_usb_driver);
}

static void __exit interrupt_exit(void)
{
    usb_deregister(&interrupt_usb_driver);
}

module_init(interrupt_init);
module_exit(interrupt_exit);

MODULE_LICENSE("Dual MIT/GPL");
MODULE_AUTHOR("raghu@techveda.org");
MODULE_DESCRIPTION("Interrupt USB Driver");
MODULE_VERSION("1.0");

