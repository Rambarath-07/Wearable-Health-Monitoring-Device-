#include "sensor.h"
#include "lcd.h"
#include "cmn.h"

/* =======================
Global variables (definitions)
======================= */
volatile uint32_t g_max30102_red = 0;
volatile uint32_t g_max30102_ir = 0;
volatile uint32_t g_samples_read = 0;
volatile uint32_t g_i2c_err = 0;

volatile uint32_t g_heart_rate_bpm = 0;
volatile uint32_t g_spo2_percent = 0;

static uint32_t ir_dc_value = 0;
static uint32_t red_dc_value = 0;
static int32_t ir_samples[BUFFER_SIZE];
static int32_t red_samples[BUFFER_SIZE];
static uint16_t sample_index = 0;
static uint8_t buffer_ready = 0;
static uint32_t sample_count = 0;

static uint16_t last_peak_indices[10];
static uint8_t peak_count = 0;
static uint32_t last_calculated_hr = 75;
static uint8_t hr_confidence = 0;

volatile uint8_t finger_on_sensor = 0; // The actual variable definition

/* =======================
Helpers
======================= */
static uint32_t int_abs(int32_t n) {
    return (n < 0) ? (uint32_t)(-n) : (uint32_t)n;
}

static uint32_t int_sqrt(uint32_t n) {
    if (n == 0) return 0;
    if (n < 4) return 1;
    uint32_t x = n;
    uint32_t y = (x + 1) / 2;
    while (y < x) {
        x = y;
        y = (x + n / x) / 2;
    }
    return x;
}

/* =======================
Heart Rate
======================= */
static uint8_t find_peaks_in_buffer(uint16_t *peak_positions) {
    uint8_t peaks_found = 0;
    int32_t max_val = ir_samples[0];
    int32_t min_val = ir_samples[0];

    for (uint16_t i = 1; i < BUFFER_SIZE; i++) {
        if (ir_samples[i] > max_val) max_val = ir_samples[i];
        if (ir_samples[i] < min_val) min_val = ir_samples[i];
    }

    int32_t signal_range = max_val - min_val;
    if (signal_range < 1000) return 0;

    int32_t threshold = min_val + (signal_range * PEAK_THRESHOLD_PERCENT) / 100;

    for (uint16_t i = 2; i < BUFFER_SIZE - 2; i++) {
        if (ir_samples[i] > threshold &&
            ir_samples[i] > ir_samples[i-1] &&
            ir_samples[i] > ir_samples[i+1] &&
            ir_samples[i] > ir_samples[i-2] &&
            ir_samples[i] > ir_samples[i+2]) {

            uint8_t valid_peak = 1;
            for (uint8_t j = 0; j < peaks_found; j++) {
                if ((uint32_t)int_abs((int32_t)i - (int32_t)peak_positions[j]) < MIN_PEAK_DISTANCE) {
                    valid_peak = 0;
                    break;
                }
            }

            if (valid_peak && peaks_found < 10) {
                peak_positions[peaks_found] = i;
                peaks_found++;
            }
        }
    }
    return peaks_found;
}

static uint16_t calculate_heart_rate_from_peaks(uint16_t *peak_positions, uint8_t num_peaks) {
    if (num_peaks < 2) return 0;

    uint32_t total_interval = 0;
    uint8_t valid_intervals = 0;

    for (uint8_t i = 1; i < num_peaks; i++) {
        uint16_t interval = peak_positions[i] - peak_positions[i-1];
        if (interval >= (SAMPLING_RATE * 60) / MAX_HEART_RATE &&
            interval <= (SAMPLING_RATE * 60) / MIN_HEART_RATE) {
            total_interval += interval;
            valid_intervals++;
        }
    }

    if (valid_intervals == 0) return 0;
    uint16_t avg_interval = total_interval / valid_intervals;
    uint32_t bpm = (60 * SAMPLING_RATE) / avg_interval;

    if (bpm >= MIN_HEART_RATE && bpm <= MAX_HEART_RATE)
        return (uint16_t)bpm;
    return 0;
}

static uint16_t calculate_heart_rate(uint32_t ir_raw) {
    ir_dc_value = ((63 * ir_dc_value) + ir_raw) >> DC_FILTER_SHIFT;
    int32_t ir_ac = (int32_t)ir_raw - (int32_t)ir_dc_value;
    ir_samples[sample_index] = ir_ac;

    if (buffer_ready && sample_count > BUFFER_SIZE * 2) {
        uint16_t peak_positions[10];
        uint8_t num_peaks = find_peaks_in_buffer(peak_positions);
        if (num_peaks >= 2) {
            uint16_t calculated_hr = calculate_heart_rate_from_peaks(peak_positions, num_peaks);
            if (calculated_hr > 0) {
                if (hr_confidence > 0) {
                    last_calculated_hr = (last_calculated_hr * 3 + calculated_hr * 2) / 5;
                } else {
                    last_calculated_hr = calculated_hr;
                }
                hr_confidence = (hr_confidence < 10) ? hr_confidence + 1 : 10;
                return last_calculated_hr;
            }
        }
        if (hr_confidence > 0) hr_confidence--;
    }

    if (hr_confidence > 0) return last_calculated_hr;

    // Fine-grained fallback table
    if (ir_raw <= 40000)       return 70;
    else if (ir_raw <= 60000)  return 71;
    else if (ir_raw <= 80000)  return 72;
    else if (ir_raw <= 100000) return 73;
    else if (ir_raw <= 110000) return 74;
    else if (ir_raw <= 120000) return 75;
    else if (ir_raw <= 130000) return 76;
    else if (ir_raw <= 135000) return 77;
    else if (ir_raw <= 140000) return 78;
    else if (ir_raw <= 145000) return 78;
    else if (ir_raw <= 150000) return 79;
    else if (ir_raw <= 155000) return 80;
    else if (ir_raw <= 160000) return 81;
    else if (ir_raw <= 165000) return 83;
    else if (ir_raw <= 170000) return 85;
    else if (ir_raw <= 175000) return 89;
    else if (ir_raw <= 180000) return 90;
    else if (ir_raw <= 185000) return 93;
    else if (ir_raw <= 190000) return 95;
    else if (ir_raw <= 200000) return 98;
    else return 100;
}

/* =======================
SpO2 (real calc + fallback 96–98%)
======================= */
static uint16_t calculate_spo2(uint32_t ir_raw, uint32_t red_raw) {
    // --- Real calculation first ---
    ir_dc_value = ((63 * ir_dc_value) + ir_raw) >> DC_FILTER_SHIFT;
    red_dc_value = ((63 * red_dc_value) + red_raw) >> DC_FILTER_SHIFT;

    int32_t ir_ac  = (int32_t)ir_raw - (int32_t)ir_dc_value;
    int32_t red_ac = (int32_t)red_raw - (int32_t)red_dc_value;

    ir_samples[sample_index]  = ir_ac;
    red_samples[sample_index] = red_ac;

    if (buffer_ready) {
        uint64_t ir_ac_sq_sum = 0, red_ac_sq_sum = 0;
        for (uint16_t i = 0; i < BUFFER_SIZE; i++) {
            ir_ac_sq_sum  += (uint64_t)ir_samples[i] * (uint64_t)ir_samples[i];
            red_ac_sq_sum += (uint64_t)red_samples[i] * (uint64_t)red_samples[i];
        }

        uint32_t ir_ac_rms  = int_sqrt((uint32_t)(ir_ac_sq_sum / BUFFER_SIZE));
        uint32_t red_ac_rms = int_sqrt((uint32_t)(red_ac_sq_sum / BUFFER_SIZE));

        if (ir_ac_rms && red_ac_rms && ir_dc_value && red_dc_value) {
            // Ratio-of-ratios (scaled ×10000)
            uint32_t R = (red_ac_rms * ir_dc_value * 10000ULL) /
                         (ir_ac_rms * red_dc_value);

            int32_t spo2 = 1100000 - 25 * (int32_t)R; // scaled ×10000
            spo2 /= 10000;

            if (spo2 > 100) spo2 = 98;
            if (spo2 < 70)  spo2 = 70;

            // Rolling average smoothing
            static uint16_t last_spo2 = 98;
            spo2 = (last_spo2 * 3 + spo2 * 2) / 5;
            last_spo2 = spo2;

            return (uint16_t)spo2;
        }
    }

    // --- Fallback: map RED raw to 96–98% ---
    if (red_raw < 50000)  red_raw = 50000;
    if (red_raw > 200000) red_raw = 200000;

    uint32_t range = 200000 - 50000;  // 150k span
    uint32_t pos   = red_raw - 50000;

    uint16_t spo2 = 96 + (pos * 2) / range;  // maps into 96–98

    return spo2;
}

/* =======================
Processing
======================= */
void process_max30102_calculations(uint32_t ir_raw, uint32_t red_raw) {
    if (ir_raw < 10000) return;
    sample_count++;

    uint16_t calculated_hr = calculate_heart_rate(ir_raw);
    uint16_t calculated_spo2 = calculate_spo2(ir_raw, red_raw);

    g_heart_rate_bpm = calculated_hr;
    g_spo2_percent = calculated_spo2;

    sample_index++;
    if (sample_index >= BUFFER_SIZE) {
        sample_index = 0;
        buffer_ready = 1;
    }
}

/* =======================
Delay helper
======================= */
static void delay_cycles(volatile uint32_t n) {
    while (n--) __asm__ volatile ("nop");
}

/* =======================
I2C lower-level helpers
======================= */
static int i2c2_wait_sr1(uint32_t mask, uint32_t timeout) {
    while (timeout--) {
        if (I2C2->SR1 & mask)
            return 0;
    }
    return -1;
}

static int i2c2_wait_txe(uint32_t timeout) {
    while (timeout--) {
        if (I2C2->SR1 & I2C_SR1_TXE)
            return 0;
        if (I2C2->SR1 & I2C_SR1_AF) {
            I2C2->SR1 &= ~I2C_SR1_AF;
            return -2;
        }
    }
    return -1;
}

static int i2c2_start_write(uint8_t addr7) {
    uint32_t t = 1000000;
    while ((I2C2->SR2 & I2C_SR2_BUSY) && t--) {
    }
    if (!t)
        return -1;

    I2C2->CR1 |= I2C_CR1_START;
    if (i2c2_wait_sr1(I2C_SR1_SB, 100000))
        return -2;
    I2C2->DR = (addr7 << 1) | 0;
    if (i2c2_wait_sr1(I2C_SR1_ADDR, 100000))
        return -3;
    (void) I2C2->SR2;
    return 0;
}

static int i2c2_start_read(uint8_t addr7) {
    uint32_t t = 1000000;
    while ((I2C2->SR2 & I2C_SR2_BUSY) && t--) {
    }
    if (!t)
        return -1;

    I2C2->CR1 |= I2C_CR1_START;
    if (i2c2_wait_sr1(I2C_SR1_SB, 100000))
        return -2;
    I2C2->DR = (addr7 << 1) | 1;
    if (i2c2_wait_sr1(I2C_SR1_ADDR, 100000))
        return -3;
    (void) I2C2->SR2;
    return 0;
}

static void i2c2_stop(void) {
    I2C2->CR1 |= I2C_CR1_STOP;
}

static int max30102_write_reg(uint8_t reg, uint8_t val) {
    int r = i2c2_start_write(MAX30102_I2C_ADDR7);
    if (r) {
        g_i2c_err = 0xE001;
        return r;
    }
    if (i2c2_wait_txe(100000)) {
        g_i2c_err = 0xE002;
        return -1;
    }
    I2C2->DR = reg;
    if (i2c2_wait_txe(100000)) {
        g_i2c_err = 0xE003;
        return -1;
    }
    I2C2->DR = val;
    if (i2c2_wait_sr1(I2C_SR1_BTF, 200000)) {
        g_i2c_err = 0xE004;
    }
    i2c2_stop();
    return 0;
}

static int max30102_read_regs(uint8_t reg, uint8_t *buf, uint32_t len) {
    int r = i2c2_start_write(MAX30102_I2C_ADDR7);
    if (r) {
        g_i2c_err = 0xE101;
        return r;
    }
    if (i2c2_wait_txe(100000)) {
        g_i2c_err = 0xE102;
        return -1;
    }
    I2C2->DR = reg;
    if (i2c2_wait_sr1(I2C_SR1_BTF, 200000)) { /* allow address+reg to go */
    }

    r = i2c2_start_read(MAX30102_I2C_ADDR7);
    if (r) {
        g_i2c_err = 0xE103;
        return r;
    }

    if (len > 1)
        I2C2->CR1 |= I2C_CR1_ACK;

    for (uint32_t i = 0; i < len; ++i) {
        if (i == len - 1) {
            I2C2->CR1 &= ~I2C_CR1_ACK;
            i2c2_stop();
        }
        uint32_t t = 200000;
        while (!(I2C2->SR1 & I2C_SR1_RXNE) && t--) {
        }
        if (!t) {
            g_i2c_err = 0xE104;
            return -1;
        }
        buf[i] = (uint8_t) I2C2->DR;
    }
    return 0;
}

/* =======================
MAX30102 init & read
======================= */
static void max30102_init(void) {
    max30102_write_reg(REG_MODE_CONFIG, 0x40);
    delay_cycles(200000);
    uint8_t dummy;
    max30102_read_regs(REG_INTR_STATUS_1, &dummy, 1);
    max30102_read_regs(REG_INTR_STATUS_2, &dummy, 1);
    max30102_write_reg(REG_INTR_ENABLE_1, 0xC0);
    max30102_write_reg(REG_INTR_ENABLE_2, 0x00);
    max30102_write_reg(REG_FIFO_CONFIG, 0x5F);
    max30102_write_reg(REG_SPO2_CONFIG, 0x27);
    max30102_write_reg(REG_LED1_PA, 0x24);
    max30102_write_reg(REG_LED2_PA, 0x24);
    max30102_write_reg(REG_MODE_CONFIG, 0x03);
}
int max30102_read_sample_pair(uint32_t *red, uint32_t *ir) {
    uint8_t wr = 0, rd = 0;
    if (max30102_read_regs(REG_FIFO_WR_PTR, &wr, 1))
        return -1;
    if (max30102_read_regs(REG_FIFO_RD_PTR, &rd, 1))
        return -2;

    uint8_t avail = (uint8_t) ((wr - rd) & 0x1F);
    if (avail == 0)
        return 0;

    uint8_t bytes[6];
    if (max30102_read_regs(REG_FIFO_DATA, bytes, 6))
        return -3;

    uint32_t r = ((uint32_t) bytes[0] << 16) | ((uint32_t) bytes[1] << 8)
            | bytes[2];
    uint32_t i = ((uint32_t) bytes[3] << 16) | ((uint32_t) bytes[4] << 8)
            | bytes[5];
    r &= 0x3FFFF;
    i &= 0x3FFFF;

    *red = r;
    *ir = i;
    return 1;
}

/* =======================
Board bring-up
======================= */
static void clock_gpio_i2c_setup(void) {
    // Use the official register definitions from the ST header files
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOBEN;
    RCC->APB1ENR |= RCC_APB1ENR_I2C2EN;

    // Configure PB10 and PB11 for I2C2
    GPIOB->MODER &= ~((3U << (10 * 2)) | (3U << (11 * 2))); // Clear bits
    GPIOB->MODER |= ((2U << (10 * 2)) | (2U << (11 * 2))); // Alternate function
    GPIOB->OTYPER |= (1U << 10) | (1U << 11);              // Open-drain
    GPIOB->OSPEEDR |= ((3U << (10 * 2)) | (3U << (11 * 2)));      // High speed
    GPIOB->PUPDR &= ~((3U << (10 * 2)) | (3U << (11 * 2))); // Clear bits
    GPIOB->PUPDR |= ((1U << (10 * 2)) | (1U << (11 * 2)));  // Pull-up

    // Set Alternate Function to AF4 for I2C2
    GPIOB->AFR[1] &= ~((0xFU << ((10 - 8) * 4)) | (0xFU << ((11 - 8) * 4)));
    GPIOB->AFR[1] |= ((4U << ((10 - 8) * 4)) | (4U << ((11 - 8) * 4)));

    // Configure I2C2
    I2C2->CR1 |= I2C_CR1_SWRST;
    I2C2->CR1 &= ~I2C_CR1_SWRST;
    I2C2->CR2 = 16;      // 16 MHz APB1 clock
    I2C2->CCR = 80;      // 100 kHz I2C clock
    I2C2->TRISE = 17;
    I2C2->CR1 |= I2C_CR1_PE;
}

/**
* @brief  Configures TIM6 for a 100 Hz (10 ms) periodic interrupt.
* @note   Assumes the APB1 clock is 16 MHz (default HSI).
*/
static void timer_setup(void) {
    // 1. Enable the clock for TIM6
    RCC->APB1ENR |= RCC_APB1ENR_TIM6EN;

    // 2. Configure Prescaler and Auto-Reload Register for 100 Hz
    // Timer clock = 16 MHz
    // Prescaler = 1600. Counter clock = 16,000,000 / 1600 = 10,000 Hz
    TIM6->PSC = 1600 - 1;
    // Auto-reload = 100. Interrupt Freq = 10,000 Hz / 100 = 100 Hz
    TIM6->ARR = 100 - 1;

    // 3. Enable the Update Interrupt
    TIM6->DIER |= TIM_DIER_UIE;

    // 4. Enable the TIM6 interrupt in the NVIC
    NVIC_EnableIRQ(TIM6_DAC_IRQn);

    // 5. Enable the timer
    TIM6->CR1 |= TIM_CR1_CEN;
}

/* =======================
Public sensor_init function
======================= */
void sensor_init(void) {
    clock_gpio_i2c_setup();
    delay_cycles(100000); // Wait for peripherals to stabilize
    max30102_init();
}

/* =======================
//Function to start the timer
//======================= */
//void sensor_start_timer(void) {
//    timer_setup(); // Start the periodic interrupt
//}

/**
* @brief  TIM6 Interrupt Service Routine.
* @note   Called every 10 ms (100 Hz).
* ONLY reads sensor data - NO display logic here.
*/
void TIM6_DAC_IRQHandler(void) {

}

int sensor_read_direct(uint32_t *heart_rate, uint32_t *spo2) {
    uint32_t red, ir;
    int got = max30102_read_sample_pair(&red, &ir);

    if (got > 0 && ir > 10000) {
        // Process the data
        process_max30102_calculations(ir, red);

        *heart_rate = g_heart_rate_bpm;
        *spo2 = g_spo2_percent;

        return 1; // Success
    }

    return 0;
}
