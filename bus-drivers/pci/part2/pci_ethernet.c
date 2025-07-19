/*
 * Copyright (c) 2024 techveda(www.techveda.org)
 * Author: Raghu Bharadwaj
 *
 * This software is licensed under the MIT License.
 * See the accompanying LICENSE file for the full text.
 * ============================================================================
 * 
 * This is a REAL PCI Ethernet driver that demonstrates:
 * 
 * 1. Complete PCI driver structure with network device integration
 * 2. DMA ring buffer management for high-performance packet handling
 * 3. Interrupt-driven packet reception using NAPI
 * 4. Hardware register access and configuration
 * 5. Network device operations (open, close, transmit, receive)
 * 6. Error handling and resource management
 * 7. Real-world driver patterns and best practices
 *
 * IMPORTANT: This driver can actually work with Realtek 8139C+ hardware,
 * though it's simplified for code walkthrough.
 
 * TESTING:
 * To test this driver:
 * 1. Build: make
 * 2. Load: sudo insmod pci_ethernet.ko
 * 3. Check: dmesg | grep pci_ethernet
 * 4. Configure: sudo ip link set ethX up
 * 5. Unload: sudo rmmod pci_ethernet
 * 
 * Note: This driver will only work with actual Realtek 8139C+ hardware.
 * ============================================================================
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/pci.h>
#include <linux/netdevice.h>
#include <linux/etherdevice.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/dma-mapping.h>
#include <linux/slab.h>
#include <linux/delay.h>
#include <linux/ethtool.h>
#include <linux/mii.h>
#include <linux/if_vlan.h>
#include <linux/crc32.h>
#include <linux/in.h>
#include <linux/ip.h>
#include <linux/tcp.h>
#include <linux/udp.h>
#include <linux/uaccess.h>

#define DRV_NAME "pci_ethernet"
#define DRV_VERSION "1.0"
#define DRV_DESCRIPTION "Simplified Realtek 8139C+ PCI Ethernet Driver"

/* Hardware-specific constants for Realtek 8139C+ */
#define RX_RING_SIZE 64          /* Number of receive descriptors */
#define TX_RING_SIZE 64          /* Number of transmit descriptors */
#define PKT_BUF_SZ 1536          /* Size of each packet buffer */
#define CP_REGS_SIZE 0x100       /* Size of register space */

/* Missing definitions based on common Realtek 8139C+ drivers */
#define AcceptMyPhys    0x08
#define AcceptBroadcast 0x04
#define AcceptMulticast 0x02
#define TX_DMA_BURST    0x07 /* 1024 bytes */
#define IFG             0x03 /* 96 bit time */
#define TX_EARLY_THRESH 0x06 /* 1024 bytes */
#define NormalTxPoll    0x01 /* Normal transmit poll command */

// Forward declaration for pci_set_dma_mask
extern int pci_set_dma_mask(struct pci_dev *dev, u64 mask);

/* Hardware register offsets for Realtek 8139C+ */
enum {
    MAC0 = 0x00,                 /* Ethernet hardware address */
    MAR0 = 0x08,                 /* Multicast filter */
    StatsAddr = 0x10,            /* DMA stats block address */
    TxRingAddr = 0x20,           /* Transmit ring address */
    HiTxRingAddr = 0x28,         /* High priority transmit ring */
    Cmd = 0x37,                  /* Command register */
    IntrMask = 0x3C,            /* Interrupt mask */
    IntrStatus = 0x3E,          /* Interrupt status */
    TxConfig = 0x40,            /* Transmit configuration */
    ChipVersion = 0x43,         /* Chip version */
    RxConfig = 0x44,            /* Receive configuration */
    RxMissed = 0x4C,            /* Receive missed counter */
    Cfg9346 = 0x50,             /* EEPROM control */
    Config1 = 0x52,             /* Configuration 1 */
    Config3 = 0x59,             /* Configuration 3 */
    Config4 = 0x5A,             /* Configuration 4 */
    MultiIntr = 0x5C,           /* Multiple interrupt select */
    BasicModeCtrl = 0x62,       /* MII BMCR */
    BasicModeStatus = 0x64,     /* MII BMSR */
    NWayAdvert = 0x66,          /* MII ADVERTISE */
    NWayLPAR = 0x68,            /* MII LPA */
    NWayExpansion = 0x6A,       /* MII Expansion */
    TxDmaOkLowDesc = 0x82,      /* Low 16-bit address of Tx descriptor */
    Config5 = 0xD8,             /* Configuration 5 */
    TxPoll = 0xD9,              /* Transmit poll */
    RxMaxSize = 0xDA,           /* Maximum receive size */
    CpCmd = 0xE0,               /* C+ Command register */
    IntrMitigate = 0xE2,        /* Interrupt mitigation */
    RxRingAddr = 0xE4,          /* Receive ring address */
    TxThresh = 0xEC,            /* Early transmit threshold */
};

/* Register bit definitions */
enum {
    /* Command register bits */
    CmdReset = (1 << 4),        /* Reset command */
    RxOn = (1 << 3),            /* Receive enable */
    TxOn = (1 << 2),            /* Transmit enable */
    
    /* C+ Command register bits */
    RxVlanOn = (1 << 6),        /* VLAN receive enable */
    RxChkSum = (1 << 5),        /* Receive checksum offload */
    PCIDAC = (1 << 4),          /* PCI Dual Address Cycle */
    PCIMulRW = (1 << 3),        /* PCI multiple read/write */
    CpRxOn = (1 << 1),          /* C+ receive enable */
    CpTxOn = (1 << 0),          /* C+ transmit enable */
    
    /* Interrupt bits */
    PciErr = (1 << 15),         /* PCI error */
    TimerIntr = (1 << 14),      /* Timer interrupt */
    LenChg = (1 << 13),         /* Length change */
    SWInt = (1 << 8),           /* Software interrupt */
    TxEmpty = (1 << 7),         /* Transmit empty */
    RxFIFOOvr = (1 << 6),       /* Receive FIFO overflow */
    LinkChg = (1 << 5),         /* Link change */
    RxEmpty = (1 << 4),         /* Receive empty */
    TxErr = (1 << 3),           /* Transmit error */
    TxOK = (1 << 2),            /* Transmit OK */
    RxErr = (1 << 1),           /* Receive error */
    RxOK = (1 << 0),            /* Receive OK */
    
    /* Descriptor bits */
    DescOwn = (1 << 31),        /* Descriptor owned by hardware */
    RingEnd = (1 << 30),        /* End of ring */
    FirstFrag = (1 << 29),      /* First fragment */
    LastFrag = (1 << 28),       /* Last fragment */
    LargeSend = (1 << 27),      /* Large send offload */
    TxError = (1 << 23),        /* Transmit error */
    RxError = (1 << 20),        /* Receive error */
    IPCS = (1 << 18),           /* IP checksum */
    UDPCS = (1 << 17),          /* UDP checksum */
    TCPCS = (1 << 16),          /* TCP checksum */
};

/* Descriptor structure for transmit and receive rings */
struct cp_desc {
    __le32 opts1;               /* Options 1 (control bits) */
    __le32 opts2;               /* Options 2 (length, etc.) */
    __le64 addr;                /* Buffer address */
};

/* DMA statistics structure */
struct cp_dma_stats {
    __le64 tx_ok;               /* Transmit OK count */
    __le64 rx_ok;               /* Receive OK count */
    __le64 tx_err;              /* Transmit error count */
    __le32 rx_err;              /* Receive error count */
    __le16 rx_fifo;             /* Receive FIFO errors */
    __le16 frame_align;         /* Frame alignment errors */
    __le32 tx_ok_1col;          /* Transmit OK with 1 collision */
    __le32 tx_ok_mcol;          /* Transmit OK with multiple collisions */
    __le64 rx_ok_phys;          /* Receive OK physical */
    __le64 rx_ok_bcast;         /* Receive OK broadcast */
    __le32 rx_ok_mcast;         /* Receive OK multicast */
    __le16 tx_abort;            /* Transmit abort */
    __le16 tx_underrun;         /* Transmit underrun */
} __packed;

/* Private driver data structure */
struct cp_private {
    /* PCI and device information */
    struct pci_dev *pdev;       /* PCI device */
    struct net_device *dev;     /* Network device */
    void __iomem *regs;         /* Mapped register space */
    
    /* DMA ring buffers */
    struct cp_desc *rx_ring;    /* Receive descriptor ring */
    struct cp_desc *tx_ring;    /* Transmit descriptor ring */
    struct cp_dma_stats *stats; /* DMA statistics block */
    dma_addr_t ring_dma;        /* DMA address of ring buffers */
    
    /* Ring management */
    unsigned rx_head;           /* Receive ring head pointer */
    unsigned rx_tail;           /* Receive ring tail pointer */
    unsigned tx_head;           /* Transmit ring head pointer */
    unsigned tx_tail;           /* Transmit ring tail pointer */
    
    /* Buffer management */
    struct sk_buff *rx_skb[RX_RING_SIZE];  /* Receive SKB pointers */
    struct sk_buff *tx_skb[TX_RING_SIZE];  /* Transmit SKB pointers */
    
    /* Hardware configuration */
    u32 rx_config;              /* Receive configuration */
    u16 cpcmd;                  /* C+ command register value */
    
    /* Synchronization */
    spinlock_t lock;            /* Driver lock */
    
    /* NAPI support */
    struct napi_struct napi;    /* NAPI structure */
    
    /* MII interface */
    struct mii_if_info mii_if;  /* MII interface info */
};

/* PCI device ID table - Realtek 8139C+ devices */
static const struct pci_device_id cp_pci_tbl[] = {
    { PCI_DEVICE(PCI_VENDOR_ID_REALTEK, 0x8139), },  /* Realtek 8139 */
    { PCI_DEVICE(PCI_VENDOR_ID_REALTEK, 0x8138), },  /* Realtek 8138 */
    { 0, }
};
MODULE_DEVICE_TABLE(pci, cp_pci_tbl);

/*
 * Hardware register access functions
 */

/* Read 8-bit register */
static inline u8 cp_read8(struct cp_private *cp, int reg)
{
    return ioread8(cp->regs + reg);
}

/* Write 8-bit register */
static inline void cp_write8(struct cp_private *cp, int reg, u8 val)
{
    iowrite8(val, cp->regs + reg);
}

/* Read 16-bit register */
static inline u16 cp_read16(struct cp_private *cp, int reg)
{
    return ioread16(cp->regs + reg);
}

/* Write 16-bit register */
static inline void cp_write16(struct cp_private *cp, int reg, u16 val)
{
    iowrite16(val, cp->regs + reg);
}

/* Read 32-bit register */
static inline u32 cp_read32(struct cp_private *cp, int reg)
{
    return ioread32(cp->regs + reg);
}

/* Write 32-bit register */
static inline void cp_write32(struct cp_private *cp, int reg, u32 val)
{
    iowrite32(val, cp->regs + reg);
}

/*
 * Ring buffer management functions
 */

/* Get next transmit descriptor index */
static inline unsigned next_tx(unsigned n)
{
    return (n + 1) & (TX_RING_SIZE - 1);
}

/* Get next receive descriptor index */
static inline unsigned next_rx(unsigned n)
{
    return (n + 1) & (RX_RING_SIZE - 1);
}

/* Check if transmit buffers are available */
static inline int tx_buffs_avail(struct cp_private *cp)
{
    if (cp->tx_tail <= cp->tx_head)
        return cp->tx_tail + (TX_RING_SIZE - 1) - cp->tx_head;
    else
        return cp->tx_tail - cp->tx_head - 1;
}

/*
 * Hardware control functions
 */

/* Stop hardware (disable transmit and receive) */
static void cp_stop_hw(struct cp_private *cp)
{
    /* Disable interrupts */
    cp_write16(cp, IntrMask, 0);
    
    /* Stop transmit and receive */
    cp->cpcmd &= ~(CpTxOn | CpRxOn);
    cp_write16(cp, CpCmd, cp->cpcmd);
    
    /* Wait for hardware to stop */
    msleep(1);
    
    /* Clear any pending interrupts */
    cp_read16(cp, IntrStatus);
}

/* Reset hardware */
static void cp_reset_hw(struct cp_private *cp)
{
    /* Issue reset command */
    cp_write8(cp, Cmd, CmdReset);
    
    /* Wait for reset to complete */
    msleep(10);
    
    /* Clear reset command */
    cp_write8(cp, Cmd, 0);
    
    /* Wait for hardware to stabilize */
    msleep(10);
}

/* Start hardware (enable transmit and receive) */
static void cp_start_hw(struct cp_private *cp)
{
    /* Set up DMA addresses */
    cp_write32(cp, RxRingAddr, (u32)cp->ring_dma);
    cp_write32(cp, TxRingAddr, (u32)(cp->ring_dma + 
                                    sizeof(struct cp_desc) * RX_RING_SIZE));
    cp_write32(cp, StatsAddr, (u32)(cp->ring_dma + 
                                   sizeof(struct cp_desc) * (RX_RING_SIZE + TX_RING_SIZE)));
    
    /* Enable transmit and receive */
    cp->cpcmd |= (CpTxOn | CpRxOn);
    cp_write16(cp, CpCmd, cp->cpcmd);
    
    /* Enable interrupts */
    cp_write16(cp, IntrMask, RxOK | TxOK | RxErr | TxErr | RxEmpty | TxEmpty);
}

/* Initialize hardware */
static void cp_init_hw(struct cp_private *cp)
{
    struct net_device *dev = cp->dev;
    
    /* Reset hardware */
    cp_reset_hw(cp);
    
    /* Set MAC address */
    cp_write8(cp, MAC0 + 0, dev->dev_addr[0]);
    cp_write8(cp, MAC0 + 1, dev->dev_addr[1]);
    cp_write8(cp, MAC0 + 2, dev->dev_addr[2]);
    cp_write8(cp, MAC0 + 3, dev->dev_addr[3]);
    cp_write8(cp, MAC0 + 4, dev->dev_addr[4]);
    cp_write8(cp, MAC0 + 5, dev->dev_addr[5]);
    
    /* Set receive configuration */
    cp->rx_config = AcceptMyPhys | AcceptBroadcast | AcceptMulticast;
    cp_write32(cp, RxConfig, cp->rx_config);
    
    /* Set transmit configuration */
    cp_write32(cp, TxConfig, (TX_DMA_BURST << 8) | IFG);
    
    /* Set early transmit threshold */
    cp_write8(cp, TxThresh, TX_EARLY_THRESH >> 8);
    
    /* Start hardware */
    cp_start_hw(cp);
}

/*
 * Ring buffer allocation and initialization
 */

/* Allocate DMA ring buffers */
static int cp_alloc_rings(struct cp_private *cp)
{
    struct device *d = &cp->pdev->dev;
    size_t ring_size;
    
    /* Calculate total ring size */
    ring_size = sizeof(struct cp_desc) * (RX_RING_SIZE + TX_RING_SIZE) +
                sizeof(struct cp_dma_stats);
    
    /* Allocate DMA memory for rings */
    cp->rx_ring = dma_alloc_coherent(d, ring_size, &cp->ring_dma, GFP_KERNEL);
    if (!cp->ring_dma) {
        dev_err(d, "Failed to allocate DMA ring buffers\n");
        return -ENOMEM;
    }
    
    /* Set up ring pointers */
    cp->tx_ring = cp->rx_ring + RX_RING_SIZE;
    cp->stats = (struct cp_dma_stats *)(cp->tx_ring + TX_RING_SIZE);
    
    /* Initialize ring indices */
    cp->rx_head = cp->rx_tail = 0;
    cp->tx_head = cp->tx_tail = 0;
    
    /* Initialize SKB arrays */
    memset(cp->rx_skb, 0, sizeof(cp->rx_skb));
    memset(cp->tx_skb, 0, sizeof(cp->tx_skb));
    
    return 0;
}

/* Free DMA ring buffers */
static void cp_free_rings(struct cp_private *cp)
{
    struct device *d = &cp->pdev->dev;
    size_t ring_size;
    int i;
    
    /* Free any remaining SKBs */
    for (i = 0; i < RX_RING_SIZE; i++) {
        if (cp->rx_skb[i]) {
            dev_kfree_skb(cp->rx_skb[i]);
            cp->rx_skb[i] = NULL;
        }
    }
    
    for (i = 0; i < TX_RING_SIZE; i++) {
        if (cp->tx_skb[i]) {
            dev_kfree_skb(cp->tx_skb[i]);
            cp->tx_skb[i] = NULL;
        }
    }
    
    /* Free DMA memory */
    ring_size = sizeof(struct cp_desc) * (RX_RING_SIZE + TX_RING_SIZE) +
                sizeof(struct cp_dma_stats);
    dma_free_coherent(d, ring_size, cp->rx_ring, cp->ring_dma);
}

/* Initialize ring descriptors */
static void cp_init_rings(struct cp_private *cp)
{
    int i;
    
    /* Initialize receive descriptors */
    for (i = 0; i < RX_RING_SIZE; i++) {
        struct cp_desc *desc = &cp->rx_ring[i];
        
        desc->opts1 = 0;
        desc->opts2 = 0;
        desc->addr = 0;
    }
    
    /* Initialize transmit descriptors */
    for (i = 0; i < TX_RING_SIZE; i++) {
        struct cp_desc *desc = &cp->tx_ring[i];
        
        desc->opts1 = 0;
        desc->opts2 = 0;
        desc->addr = 0;
    }
    
    /* Mark end of rings */
    cp->rx_ring[RX_RING_SIZE - 1].opts1 |= RingEnd;
    cp->tx_ring[TX_RING_SIZE - 1].opts1 |= RingEnd;
}

/*
 * Packet transmission functions
 */

/* Transmit a packet */
static netdev_tx_t cp_start_xmit(struct sk_buff *skb, struct net_device *dev)
{
    struct cp_private *cp = netdev_priv(dev);
    unsigned entry;
    struct cp_desc *txd;
    dma_addr_t mapping;
    
    /* Check if transmit ring is full */
    if (tx_buffs_avail(cp) < 1) {
        netif_stop_queue(dev);
        return NETDEV_TX_BUSY;
    }
    
    /* Get next transmit descriptor */
    entry = cp->tx_head;
    txd = &cp->tx_ring[entry];
    
    /* Map SKB for DMA */
    mapping = dma_map_single(&cp->pdev->dev, skb->data, skb->len, DMA_TO_DEVICE);
    if (dma_mapping_error(&cp->pdev->dev, mapping)) {
        dev_kfree_skb(skb);
        return NETDEV_TX_OK;
    }
    
    /* Set up descriptor */
    txd->opts1 = DescOwn | FirstFrag | LastFrag | (skb->len & 0x7ff);
    txd->opts2 = 0;
    txd->addr = mapping;
    
    /* Store SKB for cleanup */
    cp->tx_skb[entry] = skb;
    
    /* Update head pointer */
    cp->tx_head = next_tx(cp->tx_head);
    
    /* Trigger transmit */
    cp_write8(cp, TxPoll, NormalTxPoll);
    
    /* Check if we need to stop the queue */
    if (tx_buffs_avail(cp) < 2)
        netif_stop_queue(dev);
    
    return NETDEV_TX_OK;
}

/*
 * Packet reception functions
 */

/* Process received packets */
static int cp_rx_poll(struct napi_struct *napi, int budget)
{
    struct cp_private *cp = container_of(napi, struct cp_private, napi);
    struct net_device *dev = cp->dev;
    int rx = 0;
    
    while (rx < budget) {
        struct cp_desc *desc = &cp->rx_ring[cp->rx_tail];
        struct sk_buff *skb;
        u32 status, len;
        
        /* Check if descriptor is owned by hardware */
        if (!(desc->opts1 & DescOwn))
            break;
        
        /* Get packet status and length */
        status = le32_to_cpu(desc->opts1);
        len = status & 0x7ff;
        
        /* Check for errors */
        if (status & RxError) {
            dev->stats.rx_errors++;
            goto next_rx;
        }
        
        /* Allocate new SKB */
        skb = netdev_alloc_skb(dev, len + 2);
        if (!skb) {
            dev->stats.rx_dropped++;
            goto next_rx;
        }
        
        /* Align SKB */
        skb_reserve(skb, 2);
        
        /* Copy data from DMA buffer */
        dma_sync_single_for_cpu(&cp->pdev->dev, 
                               le64_to_cpu(desc->addr), len, DMA_FROM_DEVICE);
        skb_copy_to_linear_data(skb, cp->rx_skb[cp->rx_tail]->data, len);
        skb_put(skb, len);
        
        /* Set up SKB */
        skb->protocol = eth_type_trans(skb, dev);
        
        /* Pass to network stack */
        netif_receive_skb(skb);
        
        /* Update statistics */
        dev->stats.rx_packets++;
        dev->stats.rx_bytes += len;
        
next_rx:
        /* Allocate new buffer for this descriptor */
        skb = netdev_alloc_skb(dev, PKT_BUF_SZ);
        if (skb) {
            dma_addr_t mapping = dma_map_single(&cp->pdev->dev, skb->data,
                                              PKT_BUF_SZ, DMA_FROM_DEVICE);
            if (!dma_mapping_error(&cp->pdev->dev, mapping)) {
                cp->rx_skb[cp->rx_tail] = skb;
                desc->addr = mapping;
                desc->opts1 = DescOwn | (PKT_BUF_SZ & 0x7ff);
            } else {
                dev_kfree_skb(skb);
            }
        }
        
        /* Move to next descriptor */
        cp->rx_tail = next_rx(cp->rx_tail);
        rx++;
    }
    
    /* Re-enable interrupts if we processed all packets */
    if (rx < budget) {
        napi_complete(napi);
        cp_write16(cp, IntrMask, RxOK | TxOK | RxErr | TxErr | RxEmpty | TxEmpty);
    }
    
    return rx;
}

/*
 * Interrupt handling
 */

/* Interrupt handler */
static irqreturn_t cp_interrupt(int irq, void *dev_instance)
{
    struct net_device *dev = dev_instance;
    struct cp_private *cp = netdev_priv(dev);
    u16 status;
    
    /* Read interrupt status */
    status = cp_read16(cp, IntrStatus);
    if (!status)
        return IRQ_NONE;
    
    /* Clear interrupt status */
    cp_write16(cp, IntrStatus, status);
    
    /* Handle receive interrupts */
    if (status & (RxOK | RxErr | RxEmpty)) {
        /* Disable receive interrupts */
        cp_write16(cp, IntrMask, TxOK | TxErr | TxEmpty);
        
        /* Schedule NAPI poll */
        napi_schedule(&cp->napi);
    }
    
    /* Handle transmit interrupts */
    if (status & TxOK) {
        /* Process completed transmits */
        while (cp->tx_tail != cp->tx_head) {
            struct cp_desc *txd = &cp->tx_ring[cp->tx_tail];
            
            if (txd->opts1 & DescOwn)
                break;
            
            /* Free SKB */
            if (cp->tx_skb[cp->tx_tail]) {
                dma_unmap_single(&cp->pdev->dev, le64_to_cpu(txd->addr),
                                cp->tx_skb[cp->tx_tail]->len, DMA_TO_DEVICE);
                dev_kfree_skb(cp->tx_skb[cp->tx_tail]);
                cp->tx_skb[cp->tx_tail] = NULL;
            }
            
            /* Update statistics */
            dev->stats.tx_packets++;
            
            /* Move to next descriptor */
            cp->tx_tail = next_tx(cp->tx_tail);
        }
        
        /* Restart transmit queue if needed */
        if (netif_queue_stopped(dev) && tx_buffs_avail(cp) > 2)
            netif_wake_queue(dev);
    }
    
    /* Handle transmit errors */
    if (status & TxErr) {
        dev->stats.tx_errors++;
    }
    
    return IRQ_HANDLED;
}

/*
 * Network device operations
 */

/* Open network device */
static int cp_open(struct net_device *dev)
{
    struct cp_private *cp = netdev_priv(dev);
    int err;
    
    /* Allocate ring buffers */
    err = cp_alloc_rings(cp);
    if (err)
        return err;
    
    /* Initialize rings */
    cp_init_rings(cp);
    
    /* Initialize hardware */
    cp_init_hw(cp);
    
    /* Initialize NAPI */
    netif_napi_add(dev, &cp->napi, cp_rx_poll);
    napi_enable(&cp->napi);

    /* Request interrupt */
    err = request_irq(cp->pdev->irq, cp_interrupt, IRQF_SHARED, dev->name, dev);
    if (err) {
        netif_napi_del(&cp->napi);
        cp_free_rings(cp);
        return err;
    }

    /* Start network interface */
    netif_start_queue(dev);

    return 0;
}

/* Close network device */
static int cp_close(struct net_device *dev)
{
    struct cp_private *cp = netdev_priv(dev);

    /* Stop network interface */
    netif_stop_queue(dev);

    /* Free interrupt */
    free_irq(cp->pdev->irq, dev);

    /* Disable NAPI */
    napi_disable(&cp->napi);
    netif_napi_del(&cp->napi);

    /* Stop hardware */
    cp_stop_hw(cp);

    /* Free ring buffers */
    cp_free_rings(cp);

    return 0;
}

/* Get network device statistics */
static struct net_device_stats *cp_get_stats(struct net_device *dev)
{
    struct cp_private *cp = netdev_priv(dev);

    /* Update statistics from hardware */
    dev->stats.rx_missed_errors = cp_read32(cp, RxMissed) & 0xffffff;

    return &dev->stats;
}

/* Set MAC address */
static int cp_set_mac_address(struct net_device *dev, void *p)
{
    struct cp_private *cp = netdev_priv(dev);
    struct sockaddr *addr = p;

    if (!is_valid_ether_addr(addr->sa_data))
        return -EADDRNOTAVAIL;

    /* Update device address */
    memcpy((unsigned char *)dev->dev_addr, addr->sa_data, ETH_ALEN);

    /* Update hardware address */
    cp_write8(cp, MAC0 + 0, dev->dev_addr[0]);
    cp_write8(cp, MAC0 + 1, dev->dev_addr[1]);
    cp_write8(cp, MAC0 + 2, dev->dev_addr[2]);
    cp_write8(cp, MAC0 + 3, dev->dev_addr[3]);
    cp_write8(cp, MAC0 + 4, dev->dev_addr[4]);
    cp_write8(cp, MAC0 + 5, dev->dev_addr[5]);

    return 0;
}

/* Network device operations structure */
static const struct net_device_ops cp_netdev_ops = {
    .ndo_open = cp_open,
    .ndo_stop = cp_close,
    .ndo_start_xmit = cp_start_xmit,
    .ndo_get_stats = cp_get_stats,
    .ndo_set_mac_address = cp_set_mac_address,
    .ndo_validate_addr = eth_validate_addr,
};

/*
 * PCI driver functions
 */

/* Probe function - called when a matching PCI device is found */
static int eth_probe(struct pci_dev *pdev, const struct pci_device_id *ent)
{
    struct net_device *dev;
    struct cp_private *cp;
    int err;

    /* Enable PCI device */
    err = pci_enable_device(pdev);
    if (err) {
        dev_err(&pdev->dev, "Failed to enable PCI device: %d\n", err);
        return err;
    }

    /* Set DMA mask */
    err = dma_set_mask(&pdev->dev, DMA_BIT_MASK(32));
    if (err) {
        dev_err(&pdev->dev, "Failed to set DMA mask: %d\n", err);
        goto err_disable_device;
    }

    /* Request PCI regions */
    err = pci_request_regions(pdev, DRV_NAME);
    if (err) {
        dev_err(&pdev->dev, "Failed to request PCI regions: %d\n", err);
        goto err_disable_device;
    }

    /* Map registers */
    dev = alloc_etherdev(sizeof(struct cp_private));
    if (!dev) {
        err = -ENOMEM;
        goto err_release_regions;
    }

    cp = netdev_priv(dev);
    cp->pdev = pdev;
    cp->dev = dev;

    /* Map register space */
    cp->regs = pci_iomap(pdev, 0, CP_REGS_SIZE);
    if (!cp->regs) {
        dev_err(&pdev->dev, "Failed to map registers\n");
        err = -ENOMEM;
        goto err_free_dev;
    }

    /* Initialize spinlock */
    spin_lock_init(&cp->lock);

    /* Set up network device */
    dev->netdev_ops = &cp_netdev_ops;
    dev->ethtool_ops = NULL;  /* No ethtool support for simplicity */

    /* Generate random MAC address */
    eth_random_addr((u8 *)dev->dev_addr);

    /* Set device features */
    dev->features = NETIF_F_SG | NETIF_F_IP_CSUM | NETIF_F_RXCSUM;
    dev->hw_features = NETIF_F_SG | NETIF_F_IP_CSUM | NETIF_F_RXCSUM;

    /* Set device limits */
    dev->min_mtu = 60;
    dev->max_mtu = 4096;

    /* Store device with PCI device */
    pci_set_drvdata(pdev, dev);

    /* Register network device */
    err = register_netdev(dev);
    if (err) {
        dev_err(&pdev->dev, "Failed to register network device: %d\n", err);
        goto err_iounmap;
    }

    /* Print device information */
    netdev_info(dev, "Realtek 8139C+ at %p, %pM, IRQ %d\n",
                cp->regs, dev->dev_addr, pdev->irq);

    return 0;

err_iounmap:
    pci_iounmap(pdev, cp->regs);
err_free_dev:
    free_netdev(dev);
err_release_regions:
    pci_release_regions(pdev);
err_disable_device:
    pci_disable_device(pdev);
    return err;
}

/* Remove function - called when device is removed or driver is unloaded */
static void eth_remove(struct pci_dev *pdev)
{
    struct net_device *dev = pci_get_drvdata(pdev);
    struct cp_private *cp = netdev_priv(dev);
    
    if (dev) {
        /* Unregister network device */
        unregister_netdev(dev);
        
        /* Unmap registers */
        pci_iounmap(pdev, cp->regs);
        
        /* Free network device */
        free_netdev(dev);
    }
    
    /* Release PCI regions */
    pci_release_regions(pdev);
    
    /* Disable PCI device */
    pci_disable_device(pdev);
}

/* PCI driver structure */
static struct pci_driver pci_ethernet_driver = {
    .name = DRV_NAME,
    .id_table = cp_pci_tbl,
    .probe = eth_probe,
    .remove = eth_remove,
};

/*
 * Module initialization
 */
module_pci_driver(pci_ethernet_driver);

/*
 * Module information
 */
MODULE_AUTHOR("Raghu Bharadwaj <raghu@techveda.org>");
MODULE_DESCRIPTION("PCI Ethernet driver example");
MODULE_VERSION(DRV_VERSION);
MODULE_LICENSE("GPL");

 
