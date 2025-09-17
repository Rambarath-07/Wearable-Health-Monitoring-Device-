#include "keypad.h"

/* ===== Small delay functions ===== */
static void delay_us(uint32_t us) {
    for (volatile uint32_t i = 0; i < (us * 50); i++) {
        __NOP();
    }
}

static void delay_ms(uint32_t ms) {
    while (ms--) delay_us(1000);
}

/* ===== GPIO helpers ===== */
static inline void pin_as_output(GPIO_TypeDef *port, uint32_t pin) {
    port->MODER &= ~(0x3U << (pin*2));
    port->MODER |=  (0x1U << (pin*2));
    port->OTYPER &= ~(1U << pin);
    port->OSPEEDR |= (0x3U << (pin*2));
}

static inline void pin_as_input_pullup(GPIO_TypeDef *port, uint32_t pin) {
    port->MODER  &= ~(0x3U << (pin*2));
    port->PUPDR  &= ~(0x3U << (pin*2));
    port->PUPDR  |=  (0x1U << (pin*2));   // pull-up
}

static inline void pin_write(GPIO_TypeDef *port, uint32_t pin, uint32_t val) {
    if (val) port->BSRR = (1U << pin);
    else     port->BSRR = (1U << (pin + 16U));
}

static inline uint32_t pin_read(GPIO_TypeDef *port, uint32_t pin) {
    return (port->IDR >> pin) & 1U;
}

/* ===== Pin arrays ===== */
static const uint8_t row_pins[4] = { ROW0_PIN, ROW1_PIN, ROW2_PIN, ROW3_PIN };
static const uint8_t col_pins[4] = { COL0_PIN, COL1_PIN, COL2_PIN, COL3_PIN };

/* Keep last pressed state to avoid repeats */
static uint16_t last_pressed_mask = 0;

/* ===== Initialization ===== */
void Keypad_Init(void) {
    /* Enable GPIO clocks */
    RCC->AHB1ENR |= ROW_GPIO_ENR_BIT | COL_GPIO_ENR_BIT;
    (void)RCC->AHB1ENR;

    /* Configure rows as outputs (idle HIGH) */
    for (int r = 0; r < 4; r++) {
        pin_as_output(ROW_PORT, row_pins[r]);
        pin_write(ROW_PORT, row_pins[r], 1);
    }

    /* Configure cols as inputs with pull-up */
    for (int c = 0; c < 4; c++) {
        pin_as_input_pullup(COL_PORT, col_pins[c]);
    }

    last_pressed_mask = 0;
}

/* ===== Scan function ===== */
char Keypad_GetKey(void) {
    for (int r = 0; r < 4; r++) {
        /* Drive current row LOW */
        pin_write(ROW_PORT, row_pins[r], 0);
        delay_us(5);

        /* Scan all columns */
        for (int c = 0; c < 4; c++) {
            uint16_t bit = (1U << (r*4 + c));

            if (pin_read(COL_PORT, col_pins[c]) == 0) {  // key pressed
                delay_ms(10); // debounce
                if (pin_read(COL_PORT, col_pins[c]) == 0) {
                    if ((last_pressed_mask & bit) == 0) {
                        last_pressed_mask |= bit;
                        pin_write(ROW_PORT, row_pins[r], 1);
                        return KEYPAD_MAP[r][c];
                    }
                }
            } else {
                last_pressed_mask &= ~bit;  // key released
            }
        }

        /* Release row back HIGH */
        pin_write(ROW_PORT, row_pins[r], 1);
    }

    return '\0';
}
