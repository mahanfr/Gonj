#include "serial.h"
#include <stdbool.h>
#include <stdint.h>
#include "io.h"

#define COM1 0x3F8

static bool TxReady(void) {
    for (uint32_t i = 0; i < 100000; i++)
        if (IO_InByte(COM1 + 5) & 0x20) return true;
    return false;
}

static void PutChar(char c) {
    if (TxReady()) IO_OutByte(COM1, (uint8_t) c);
}

void Serial_Init(void) {
    // no interrupts
    IO_OutByte(COM1 + 1, 0x00);
    // DLAB on
    IO_OutByte(COM1 + 3, 0x80);
    // divisor 1 = 115200 baud
    IO_OutByte(COM1 + 0, 0x01);
    IO_OutByte(COM1 + 1, 0x00);
    // 8N1, DLAB off
    IO_OutByte(COM1 + 3, 0x03);
    // FIFO on
    IO_OutByte(COM1 + 2, 0xC7);
    // DTR, RTS, OUT2
    IO_OutByte(COM1 + 4, 0x0B);
}

void Serial_WriteLine(const char* s) {
    while (*s) PutChar(*s++);
    PutChar('\r');
    PutChar('\n');
}
