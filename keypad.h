#ifndef KEYPAD_H
#define KEYPAD_H

#include <stdint.h>
#include "stm32f405xx.h"

/* ===================== User configuration ===================== */

/* Row pins: PC0–PC3 */
#define ROW_PORT   GPIOC
#define ROW_GPIO_ENR_BIT   RCC_AHB1ENR_GPIOCEN
#define ROW0_PIN   0   // R1 = PC0 (Pin 8)
#define ROW1_PIN   1   // R2 = PC1 (Pin 9)
#define ROW2_PIN   2   // R3 = PC2 (Pin 10)
#define ROW3_PIN   3   // R4 = PC3 (Pin 11)

/* Column pins: PA8–PA11 */
#define COL_PORT   GPIOA
#define COL_GPIO_ENR_BIT   RCC_AHB1ENR_GPIOAEN
#define COL0_PIN   8   // C1 = PA8 (Pin 41)
#define COL1_PIN   9   // C2 = PA9 (Pin 42)
#define COL2_PIN   10  // C3 = PA10 (Pin 43)
#define COL3_PIN   11  // C4 = PA11 (Pin 44)

/* Keymap */
static const char KEYPAD_MAP[4][4] = {
    { '1','2','3','A' },
    { '4','5','6','B' },
    { '7','8','9','C' },
    { '*','0','#','D' }
};

/* =============================================================== */

/* API */
void Keypad_Init(void);
char Keypad_GetKey(void);

#endif /* KEYPAD_H */
