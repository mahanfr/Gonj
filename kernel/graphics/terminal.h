#ifndef GRAPHICS_TERMINAL_HEADER
#define GRAPHICS_TERMINAL_HEADER

#include "../boot/uefi_data.h"
#include "../boot/graphics.h"

void Term_Graphics_Init(UEFIBootData* uefiData);
void Term_ClearBg(void);
void Term_SetBgColor(int bgColor);
void Term_SetColor(int color);
void Term_SetCursor(uint32_t x_offset, uint32_t y_offset);
void Term_ResetCursor(void);
void Term_PutChar(char chr);
void Term_NextLine(void);
void Term_PutTab(void);
void Term_ClearChar(void);
uint32_t Term_GetScreenWidth(void);
uint32_t Term_GetScreenHeight(void);
void print(const char* fmt, ...);

#endif
