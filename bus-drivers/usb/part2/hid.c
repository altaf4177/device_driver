/*
 * Copyright (c) 2024 Techveda
 * Author: Raghu Bharadwaj
 * SPDX-License-Identifier: MIT
 *
 * HID USB Driver - Part 2: Human Interface Devices
 * 
 * This example demonstrates:
 * - Setup of HID class devices
 * - Handling HID-specific protocols
 * - Reading and parsing HID reports
 */

#include <linux/kernel.h>
#include <linux/errno.h>
#include <linux/init.h>
#include <linux/slab.h>
#include <linux/module.h>
#include <linux/usb.h>
#include <linux/hid.h>

#define USB_VENDOR_ID 0x1234
#define USB_PRODUCT_ID 0x5678

/* Our device structure */
struct hid_usb_dev {
    struct usb_device *udev;
    struct usb_interface *interface;
    struct urb *intr_urb;
    unsigned char *intr_buffer;
    struct usb_endpoint_descriptor *intr_endp;
};

static struct usb_device_id hid_usb_table[] = {
    { USB_INTERFACE_INFO(USB_INTERFACE_CLASS_HID, USB_INTERFACE_SUBCLASS_BOOT, USB_INTERFACE_PROTOCOL_KEYBOARD) },
    { }
};
MODULE_DEVICE_TABLE(usb, hid_usb_table);

/*
 * URB completion callback for HID interrupt URB
 */
static void hid_intr_callback(struct urb *urb)
{
    struct hid_usb_dev *dev = urb->context;
    int retval;

    retval = urb->status;

    if (retval) {
        dev_err(&dev->interface->dev, "URB failed with status %d\n", retval);
        return;
    }

    dev_info(&dev->interface->dev, "HID data received: %*ph\n",
             urb->actual_length, dev->intr_buffer);

    /* Resubmit URB for continuous HID input handling */
    usb_submit_urb(urb, GFP_ATOMIC);
}

static int hid_usb_probe(struct usb_interface *interface,
                         const struct usb_device_id *id)
{
    struct usb_device *udev = interface_to_usbdev(interface);
    struct hid_usb_dev *dev;
    int retval;

    dev_info(&interface->dev, "HID USB driver attached\n");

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

        if (endpoint->bEndpointAddress & USB_DIR_IN &&
            (endpoint->bmAttributes & USB_ENDPOINT_XFERTYPE_MASK) == USB_ENDPOINT_XFER_INT) {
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
    dev->intr_buffer = kmalloc(le16_to_cpu(dev->intr_endp->wMaxPacketSize), GFP_KERNEL);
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
     * Fill URB for HID interrupt transfers
     * ====================================
     * usb_fill_int_urb() configures an interrupt URB for HID input reports:
     * 
     * urb:        The URB structure to initialize for HID data reception
     * dev:        Target USB HID device
     * pipe:       Interrupt pipe configuration
     *            - usb_rcvintpipe(): Creates IN interrupt pipe for HID reports
     *            - HID devices use interrupt IN endpoints for input reports
     *            - Endpoint address contains direction bit (0x80 | endpoint_num)
     * buffer:     Buffer to store incoming HID input reports
     * length:     Maximum packet size from endpoint descriptor
     *            - le16_to_cpu(): Converts little-endian wMaxPacketSize to host format
     *            - HID reports are typically small (8-64 bytes)
     * callback:   Function to process received HID input reports
     * context:    Private HID device context passed to callback
     * interval:   HID polling interval (typically 1-32ms for keyboards/mice)
     *            - bInterval from endpoint descriptor
     *            - Determines input responsiveness vs. USB bandwidth usage
     */
    usb_fill_int_urb(dev->intr_urb,
                     dev->udev,
                     usb_rcvintpipe(dev->udev, dev->intr_endp->bEndpointAddress),
                     dev->intr_buffer,
                     le16_to_cpu(dev->intr_endp->wMaxPacketSize),
                     hid_intr_callback,
                     dev,
                     dev->intr_endp->bInterval);

    /* Submit URB */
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

static void hid_usb_disconnect(struct usb_interface *interface)
{
    struct hid_usb_dev *dev = usb_get_intfdata(interface);

    usb_set_intfdata(interface, NULL);
    usb_kill_urb(dev->intr_urb);
    usb_free_urb(dev->intr_urb);
    kfree(dev->intr_buffer);
    usb_put_dev(dev->udev);
    kfree(dev);

    dev_info(&interface->dev, "HID USB driver disconnected\n");
}

static struct usb_driver hid_usb_driver = {
    .name       = "hid",
    .probe      = hid_usb_probe,
    .disconnect = hid_usb_disconnect,
    .id_table   = hid_usb_table,
};

static int __init hid_init(void)
{
    return usb_register(&hid_usb_driver);
}

static void __exit hid_exit(void)
{
    usb_deregister(&hid_usb_driver);
}

module_init(hid_init);
module_exit(hid_exit);

MODULE_LICENSE("Dual MIT/GPL");
MODULE_AUTHOR("raghu@techveda.org");
MODULE_DESCRIPTION("HID USB Driver");
MODULE_VERSION("1.0");

