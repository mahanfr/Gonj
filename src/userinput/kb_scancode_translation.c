#include "kb_scancode_translation.h"
#include <stdint.h>
#include <stdbool.h>

const char UI_KB_QWERTY_ASCIITable[] = {
    0 ,  0 ,  '1', '2',
    '3', '4', '5', '6',
    '7', '8', '9', '0',
    '-', '=',  0 ,  0 ,
    'q', 'w', 'e', 'r',
    't', 'y', 'u', 'i',
    'o', 'p', '[', ']',
    0 ,  0 ,  'a', 's',
    'd', 'f', 'g', 'h',
    'j', 'k', 'l', ';',
    '\'','`',  0 , '\\',
    'z', 'x', 'c', 'v',
    'b', 'n', 'm', ',',
    '.', '/',  0 , '*',
    0 , ' '
};

const char UI_KB_QWERTY_ASCIITable_Shifted[] = {
    0 ,  0 , '!', '@',
    '#', '$', '%', '^',
    '&', '*', '(', ')',
    '_', '+',  0 ,  0 ,
    'Q', 'W', 'E', 'R',
    'T', 'Y', 'U', 'I',
    'O', 'P', '{', '}',
    0 ,  0 , 'A', 'S',
    'D', 'F', 'G', 'H',
    'J', 'K', 'L', ':',
    '"','~',  0 , '|',
    'Z', 'X', 'C', 'V',
    'B', 'N', 'M', '<',
    '>', '?',  0 , '*',
    0 , ' '
};

// Converts a set-1 scancode to ASCII, using the shifted table when
// uppercase is requested and returning 0 for unmapped keys.
char UI_KB_QWERTY_Translate(uint8_t scancode, bool uppercase) {
    if (scancode > 57) return 0;

    if (uppercase) return UI_KB_QWERTY_ASCIITable_Shifted[scancode];
    else           return UI_KB_QWERTY_ASCIITable[scancode];
}
