#ifndef USB_XHCI_HEADER
#define USB_XHCI_HEADER

#include <stdbool.h>
#include <stdint.h>
#include "../pci/pci.h"
#include "usb.h"
#include "../io/register.h"

// capability registers
#define CAP_CAPLENGTH           0x00
#define CAP_HCSPARAMS1          0x04
#define CAP_HCSPARAMS2          0x08
#define CAP_HCCPARAMS1          0x10
#define CAP_DBOFF               0x14
#define CAP_RTSOFF              0x18
// operational registers
#define OP_USBCMD               0x00
#define OP_USBSTS               0x04
#define OP_PAGESIZE             0x08
#define OP_CRCR                 0x18
#define OP_DCBAAP               0x30
#define OP_CONFIG               0x38
#define OP_PORTSC(n)            (0x400 + 0x10 * (n))
// runtime registers (interrupter 0)
#define RT_IMAN                 0x20
#define RT_ERSTSZ               0x28
#define RT_ERSTBA               0x30
#define RT_ERDP                 0x38

#define CMD_RS                  (1u << 0)
#define CMD_HCRST               (1u << 1)
#define STS_HCH                 (1u << 0)
#define STS_CNR                 (1u << 11)

#define PORTSC_CCS              (1u << 0)
#define PORTSC_PP               (1u << 9)
#define PORTSC_PED              (1u << 1)
#define PORTSC_PR               (1u << 4)
#define PORTSC_CSC              (1u << 17)
#define PORTSC_PRC              (1u << 21)
#define PORTSC_CHANGES          0x00FE0000u
// PORTSC_KEEP ((1u << 9) | (3u << 14) | (1u << 16) | (7u << 25))
#define PORTSC_KEEP             0x0E01C200u

#define EVT_TRANSFER            0x20
#define EVT_CMD_DONE            0x21
#define EVT_PORT_STATUS         0x22
#define RING_TRBS               0x100

#define TRB_NORMAL              0x01
#define TRB_SETUP               0x02
#define TRB_DATA                0x03
#define TRB_STATUS              0x04
#define TRB_LINK                0x06
#define TRB_CMD_ENABLE_SLOT     0x09
#define TRB_CMD_DISABLE_SLOT    0x0A
#define TRB_CMD_ADDRESS_DEVICE  0x0B
#define TRB_CMD_CONF_ENDPOINT   0x0C
#define TRB_CMD_EVAL_CONTEXT    0x0D
#define TRB_CMD_RESET_ENDPOINT  0x0E
#define TRB_CMD_STOP_ENDPOINT   0x0F
#define TRB_CMD_SET_TR_DEQUEUE  0x10
#define TRB_CMD_NOOP            0x17
#define TRB_TC                  (1u << 1)
#define TRB_ISP                 (1u << 2)
#define TRB_IOC                 (1u << 5)
#define TRB_IDT                 (1u << 6)
#define TRB_DIR_IN              (1u << 16)
#define TRB_TYPE(ctl)           (((ctl) >> 10) & 0x3F)

typedef struct {
    uint64_t param;
    uint32_t status;
    uint32_t control;
} XHCI_TRB;

typedef struct {
    uint64_t base;
    uint32_t size;
    uint32_t rsv;
} XHCI_ERSTEntry;

typedef struct {
    bool     done;
    uint32_t code;
    uint32_t residual;
    uint64_t trb;
} XferResult;

typedef struct {
    uint32_t slotId, port, speed;               // port is always the root port

    // topology
    uint32_t parentSlot;                        // 0 = attached to a root port
    uint32_t parentPort;                        // 1-based port on the parent hub
    uint32_t depth;                             // hubs above this device
    uint32_t routeString;
    uint32_t ttSlot, ttPort;                    // transaction translator for LS/FS behind a HS hub
    uint8_t  devClass;

    void* devCtx;
    void* inCtx;
    volatile XHCI_TRB* ep0Ring;
    uint32_t ep0Enq, ep0Cycle;
    uint32_t ep0Mps;
    uint8_t* ctrlBuf;
    XferResult xfer[32];

    // keyboard class
    USBIntrEp kbd;
    bool hasKbd, noKbd;
    volatile XHCI_TRB* kbdRing;
    uint32_t kbdEnq, kbdCycle, kbdDci;
    uint8_t* kbdBuf;
    bool kbdActive, kbdRecover;
    uint32_t kbdLastCode, kbdFailures;

    // hub class
    bool isHub;
    uint32_t hubPorts, hubMask, hubPending, hubDci, hubLen;
    uint8_t childSlot[16];                      // slot on hub port n+1, 0 = empty
    volatile XHCI_TRB* hubRing;
    uint32_t hubEnq, hubCycle;
    uint8_t* hubBuf;
    bool hubActive, hubRecover;
} XHCIDevice;

typedef struct {
    PCIDeviceHeader* pci;
    volatile uint8_t *cap, *op, *rt, *db;
    uint32_t maxSlots, maxPorts, ctxSize;
    bool s64;
    uint64_t* dcbaa;
    volatile XHCI_TRB* cmdRing;
    uint32_t cmdEnq, cmdCycle;
    volatile XHCI_TRB* evRing;
    uint32_t evDeq, evCycle;
    XHCIDevice* devs[256];
    bool     cmdDone;
    uint32_t cmdCode, cmdSlot;
    bool portPending[256];
    bool portForceReset[256];
    bool servicing;
} XHCI;

_Static_assert(sizeof(XHCI_TRB) == 16, "TRB must be 16 bytes");
_Static_assert(sizeof(XHCI_ERSTEntry) == 16, "ERST entry must be 16 bytes");

// controller entry points
bool USB_Init(PCIDeviceHeader* pci);
void USB_Poll(void);

volatile uint32_t* XHCI_Ctx(XHCI* x, void* base, uint32_t index);
bool XHCI_CmdWait(XHCI* x, uint32_t* code, uint32_t* slot);
void XHCI_CmdSubmit(XHCI* x, uint64_t param, uint32_t status, uint32_t control);
bool XHCI_ControlTransfer(XHCI* x, XHCIDevice* d, const USBSetupPacket* setup, void* buf);
bool XHCI_SendRequest(XHCI* x, XHCIDevice* d, uint8_t reqType, uint8_t req, uint16_t value, uint16_t index);
bool XHCI_ReadConfigDescriptor(XHCI* x, XHCIDevice* d, uint16_t* totalOut);
bool XHCI_AddIntrEndpoint(XHCI* x, XHCIDevice* d, const USBIntrEp* ep, uint32_t ttt, volatile XHCI_TRB** ring, uint8_t** buf, uint32_t* dci);
void XHCI_QueueIntr(XHCI* x, XHCIDevice* d, volatile XHCI_TRB* ring, uint32_t* enq, uint32_t* cycle, uint32_t dci, uint8_t* buf, uint32_t len);
void XHCI_BringUpDevice(XHCI* x, uint32_t rootPort, uint32_t speed, XHCIDevice* parent, uint32_t parentPort);
void XHCI_TeardownDevice(XHCI* x, XHCIDevice* d);

#endif // !USB_XCHI_HEADER
