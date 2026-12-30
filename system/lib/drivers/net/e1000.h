#ifndef DRIVERS_NET_E1000
#define DRIVERS_NET_E1000

#include "stdbool.h"
#include "../../../gonj_ipc.h"
#include <stdint.h>

#define DMA_BYTES         (21 * 4096) // 84 KiB
#define NUM_TX_DESC       8
#define NUM_RX_DESC       32
#define TX_RING_BUF_SIZE  (NUM_TX_DESC * 16)
#define RX_RING_BUF_SIZE  (NUM_RX_DESC * 16)
#define TX_BUF_SIZE       (NUM_TX_DESC * 2048) // 16 KiB
#define RX_BUF_SIZE       (NUM_RX_DESC * 2048) // 64 KiB

#define REG_CTRL     0x0000
#define REG_STAT     0x0008
#define REG_EEPROM   0x0014
#define REG_IMC      0x00D8
#define REG_RCTL     0x0100
#define REG_TCTL     0x0400
#define REG_TIPG     0x0410
#define REG_RDBAL    0x2800
#define REG_RDBAH    0x2804
#define REG_RDLEN    0x2808
#define REG_RDH      0x2810
#define REG_RDT      0x2818
#define REG_TDBAL    0x3800
#define REG_TDBAH    0x3804
#define REG_TDLEN    0x3808
#define REG_TDH      0x3810
#define REG_TDT      0x3818
#define REG_MTA      0x5200
#define REG_RAL0     0x5400
#define REG_RAH0     0x5404

#define TCTL_EN      (1u << 1)
#define TCTL_PSP     (1u << 3)
#define TCTL_CT      (0x0F << 4)
#define TCTL_COLD    (0x40 << 12)

#define RCTL_EN      (1u << 1)
#define RCTL_BAM     (1u << 15)
#define RCTL_SECRC   (1u << 26)

#define CTRL_SLU     (1u << 6)
#define CTRL_RST     (1u << 26)

#define CMD_EOP      (1 << 0)    // End of Packet
#define CMD_IFCS     (1 << 1)    // Insert FCS
#define CMD_IC       (1 << 2)    // Insert Checksum
#define CMD_RS       (1 << 3)    // Report Status
#define CMD_RPS      (1 << 4)    // Report Packet Sent
#define CMD_VLE      (1 << 6)    // VLAN Packet Enable
#define CMD_IDE      (1 << 7)    // Interrupt Delay Enable

#define H_CFG  0
#define H_BAR  1
#define H_DMA  2

typedef struct {
    volatile uint64_t addr;
    volatile uint16_t length;
    volatile uint16_t checksum;
    volatile uint8_t status;
    volatile uint8_t errors;
    volatile uint16_t special;
} __attribute__((packed)) e1000_rx_desc;

typedef struct {
    volatile uint64_t addr;
    volatile uint16_t length;
    volatile uint8_t cso;
    volatile uint8_t cmd;
    volatile uint8_t status;
    volatile uint8_t css;
    volatile uint16_t special;
} __attribute__((packed)) e1000_tx_desc;

typedef struct {
    // MMIO Base Address
    volatile uint8_t* mem_base;
    // A flag indicating if eeprom exists
    bool eeprom_exists;
    // A buffer for storing the mack address
    uint64_t macAddr;
    // Transmit Ring Buffers
    e1000_tx_desc* tx_ring;
    // Receive Ring Buffers
    e1000_rx_desc* rx_ring;
    // Current Transmit Descriptor Buffer
    uint16_t tx_cur;
    // Current Receive Descriptor Buffer
    uint16_t rx_cur;
    // Virtual memory
    uint8_t* dma;
} E1000;


bool e1000_init(E1000* dev, int cfg, int bar, uint64_t barSize, int dma);
bool e1000_send(E1000* dev, const void* frame, uint16_t len);
int  e1000_receive(E1000* dev, uint8_t* out, uint16_t cap);
bool e1000_enable_irq(E1000* dev, int pool, int ep, uint64_t bits);
void e1000_irq_begin(E1000* dev);
void e1000_irq_end(E1000* dev);

#endif // !DRIVERS_NET_E1000
