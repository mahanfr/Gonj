#ifndef IO_SERIAL_HEADER
#define IO_SERIAL_HEADER

// COM1, 115200 8N1. Your Makefile's `-serial stdio` shows it in the terminal that runs QEMU.
void Serial_Init(void);
void Serial_WriteLine(const char* s);

#endif // !IO_SERIAL_HEADER
