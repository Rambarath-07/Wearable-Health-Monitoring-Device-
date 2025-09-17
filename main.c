#include "stm32f405xx.h"
#include "keypad.h"
#include "lcd.h"
#include "temperature.h"
#include "step.h"
#include "sensor.h" // Include the heart rate sensor header
#include <string.h>

// Flags that control which sensor to show
volatile uint8_t showHeartSpO2 = 0;
volatile uint8_t showSteps = 0;
volatile uint8_t showTemperature = 0;

/* ==============================
 * Flash Storage Config
 * ============================== */
#define FLASH_SECTOR_NUM    11
#define FLASH_SECTOR_ADDR   ((uint32_t)0x080E0000)
#define PASSWORD_MAX_LEN    16

/* ==============================
 * Threshold and Timing Config
 * ============================== */
#define STEP_THRESHOLD      3
#define TEMP_NORMAL_MIN     26.0f
#define TEMP_NORMAL_MAX     27.0f
#define MESSAGE_DISPLAY_TIME 3000000  // Cycles for message display delay

/* ==============================
 * Buffers and Variables
 * ============================== */
volatile char g_keyBuffer[PASSWORD_MAX_LEN];
volatile int g_keyIndex = 0;
char savedPassword[PASSWORD_MAX_LEN];

/* ==============================
 * States
 * ============================== */
typedef enum {
	STATE_WELCOME,
	STATE_MENU,
	STATE_SET_PASSWORD,
	STATE_LOGIN,
	STATE_FAILURE,
	STATE_TEMPERATURE,
	STATE_STEP_COUNT,
	STATE_HEART_SPO2
} SystemState;

SystemState currentState = STATE_WELCOME;

/* ==============================
 * Flash Functions
 * ============================== */
void Flash_Unlock(void) {
	if (FLASH->CR & FLASH_CR_LOCK) {
		FLASH->KEYR = 0x45670123;
		FLASH->KEYR = 0xCDEF89AB;
	}
}

void Flash_Lock(void) {
	FLASH->CR |= FLASH_CR_LOCK;
}

void Flash_EraseSector(uint8_t sector) {
	while (FLASH->SR & FLASH_SR_BSY)
		;
	FLASH->CR &= ~(FLASH_CR_SNB_Msk);
	FLASH->CR |= FLASH_CR_SER | (sector << FLASH_CR_SNB_Pos);
	FLASH->CR |= FLASH_CR_STRT;
	while (FLASH->SR & FLASH_SR_BSY)
		;
	FLASH->CR &= ~FLASH_CR_SER;
}

void Flash_WritePassword(const char *pwd) {
	Flash_Unlock();
	Flash_EraseSector(FLASH_SECTOR_NUM);

	const uint8_t *src = (const uint8_t*) pwd;
	volatile uint8_t *dst = (volatile uint8_t*) FLASH_SECTOR_ADDR;

	FLASH->CR &= ~FLASH_CR_PSIZE_Msk; // Set PSIZE to x8

	for (int i = 0; i < PASSWORD_MAX_LEN; i++) {
		while (FLASH->SR & FLASH_SR_BSY)
			;
		FLASH->CR |= FLASH_CR_PG;
		*dst++ = *src++;
		while (FLASH->SR & FLASH_SR_BSY)
			;
		FLASH->CR &= ~FLASH_CR_PG;
	}
	Flash_Lock();
}

void Flash_ReadPassword(char *buf) {
	const char *src = (const char*) FLASH_SECTOR_ADDR;
	if ((uint8_t) src[0] == 0xFF) { // 0xFF means flash is erased
		strcpy(buf, "1234");
	} else {
		strncpy(buf, src, PASSWORD_MAX_LEN);
		buf[PASSWORD_MAX_LEN - 1] = '\0';
	}
}

/* ==============================
 * Helper Functions
 * ============================== */
static void delay_cycles(volatile uint32_t n) {
	while (n--)
		__asm__ volatile ("nop");
}

void resetBuffer(void) {
	g_keyIndex = 0;
	for (int i = 0; i < PASSWORD_MAX_LEN; i++)
		g_keyBuffer[i] = '\0';
}

void printMasked(void) {
	char mask[PASSWORD_MAX_LEN];
	for (int i = 0; i < g_keyIndex; i++)
		mask[i] = '*';
	mask[g_keyIndex] = '\0';
	lprint(0xC0, mask);
}

void float_to_string(float value, char *buffer) {
	int int_part = (int) value;
	int frac_part = (int) ((value - int_part) * 100);

	if (frac_part < 0)
		frac_part = -frac_part;
	if (int_part < 0) {
		*buffer++ = '-';
		int_part = -int_part;
	}

	buffer[0] = (int_part / 10) + '0';
	buffer[1] = (int_part % 10) + '0';
	buffer[2] = '.';
	buffer[3] = (frac_part / 10) + '0';
	buffer[4] = (frac_part % 10) + '0';
	buffer[5] = '\0';
}

/* ==============================
 * Threshold Check Functions
 * ============================== */
void checkStepThreshold(void) {
	static uint8_t stepTargetAchieved = 0;

	if (!stepTargetAchieved && step_count >= STEP_THRESHOLD) {
		lprint(0x80, "Target Achieved!");
		lprint(0xC0, "                ");
		delay_cycles(MESSAGE_DISPLAY_TIME);
		lprint(0x80, "Steps:          ");
		lprint(0xC0, "2.Next 0.Back   ");
		stepTargetAchieved = 1;
	}
}

void checkTemperatureThreshold(float temperature) {
	static uint8_t lastTempState = 0; // 0=unknown, 1=normal, 2=alert
	uint8_t currentTempState;
	uint8_t showAlert = 0;
	uint8_t alertType = 0; // 2 for normal, 3 for alert

	if (temperature >= TEMP_NORMAL_MIN && temperature <= TEMP_NORMAL_MAX) {
		currentTempState = 1; // Normal
		if (lastTempState != 1) {
			showAlert = 1;
			alertType = 2;
		}
	} else if (temperature > TEMP_NORMAL_MAX) {
		currentTempState = 2; // Alert
		if (lastTempState != 2) {
			showAlert = 1;
			alertType = 3;
		}
	} else {
		currentTempState = 0; // Below normal range
	}

	if (showAlert) {
		if (alertType == 2) {
			lprint(0x80, "You're Normal   ");
		} else { // alertType == 3
			lprint(0x80, "TempHigh Alert..!");
		}
		lprint(0xC0, "                ");
		delay_cycles(MESSAGE_DISPLAY_TIME);
		lprint(0x80, "Temp:           ");
		lprint(0xC0, "2.Next 0.Back   ");
	}
	lastTempState = currentTempState;
}
int main(void) {
	float temperature = 0.0f;
	char temp_str[10];
	static uint8_t sensor_initialized = 0;

	// Initialize hardware
	Keypad_Init();
	GPIO_Config();
	DS18B20_SetResolution_9bit();
	LcdInit();
	Flash_ReadPassword(savedPassword);
	Step_Init();

	// Variables to track display state for Heart/SpO2 - NO FLICKER
	static uint8_t last_finger_state = 2; // 0=off, 1=on, 2=uninitialized

	lprint(0x80, "  Welcome User  ");
	lprint(0xC0, "Press * to Menu");

	while (1) {
		// This function continuously updates the internal step_count variable
		Step_Task();

		// --- Live Data Display Logic ---
		if (currentState == STATE_TEMPERATURE && showTemperature) {
			temperature = DS18B20_ReadTemperature();
			checkTemperatureThreshold(temperature);
			float_to_string(temperature, temp_str);
			lprint(0x86, temp_str);
			lprint(0x8C, "C ");
		} else if (currentState == STATE_STEP_COUNT && showSteps) {
			checkStepThreshold();
			lprint_num(0x86, step_count); // Continuously update the step number
		}

		// ===================================================================
		// SIMPLE Heart Rate & SpO2 Display Logic - NO TIMER, DIRECT READ
		// ===================================================================
		if (currentState == STATE_HEART_SPO2 && showHeartSpO2) {
			// Read sensor data directly (no timer interrupt)
			uint32_t red, ir;
			int got = max30102_read_sample_pair(&red, &ir);

			if (got > 0 && ir > 10000) {
				// Finger detected - process and display data
				finger_on_sensor = 1;

				// Simple processing - just use the raw values for basic calculation
				process_max30102_calculations(ir, red);

				// Display template if state changed
				if (last_finger_state != 1) {
					lprint(0x80, "HR:     bpm     ");
					lprint(0xC0, "SpO2:     %     ");
					last_finger_state = 1;
				}

				// Update values continuously
				lprint_num(0x84, g_heart_rate_bpm);
				lprint_num(0xC6, g_spo2_percent);

			} else {
				// No finger or no data
				finger_on_sensor = 0;

				if (last_finger_state != 0) {
					lprint(0x80, "Place Finger    ");
					lprint(0xC0, "  On Sensor     ");
					last_finger_state = 0;
				}
			}
		}

		// --- Keypad Reading Logic (Event-Driven) ---
		char k = Keypad_GetKey();
		if (k == '\0') {
			continue;
		}

		// The switch statement handles state changes and one-time screen setups
		switch (currentState) {
		case STATE_WELCOME:
			if (k == '*') {
				lprint(0x80, "1.Login         ");
				lprint(0xC0, "2.Set Password  ");
				currentState = STATE_MENU;
			}
			break;

		case STATE_MENU:
			if (k == '1') {
				lprint(0x80, "Enter Password:");
				lprint(0xC0, "                ");
				resetBuffer();
				currentState = STATE_LOGIN;
			} else if (k == '2') {
				lprint(0x80, "Set Password:   ");
				lprint(0xC0, "                ");
				resetBuffer();
				currentState = STATE_SET_PASSWORD;
			}
			break;

		case STATE_SET_PASSWORD:
			if (k == '*') {
				Flash_WritePassword((const char*) g_keyBuffer);
				Flash_ReadPassword(savedPassword);
				lprint(0x80, "Password Saved! ");
				lprint(0xC0, "Press * to Menu");
				resetBuffer();
				currentState = STATE_WELCOME;
			} else {
				if (g_keyIndex < (PASSWORD_MAX_LEN - 1)) {
					g_keyBuffer[g_keyIndex++] = k;
					g_keyBuffer[g_keyIndex] = '\0';
					printMasked();
				}
			}
			break;

		case STATE_LOGIN:
			if (k == '*') {
				if (strcmp(savedPassword, (const char*) g_keyBuffer) == 0) {
					lprint(0x80, " Success...      ");
					lprint(0xC0, "Unlocked...!    ");
					delay_cycles(2000000);

					// First screen after login is Temperature
					lprint(0x80, "1.Temperature   ");
					lprint(0xC0, "2.Next 0.Back   ");
					currentState = STATE_TEMPERATURE;
				} else {
					lprint(0x80, " Wrong Pass!     ");
					lprint(0xC0, "Try Again       ");
					currentState = STATE_FAILURE;
				}
				resetBuffer();
			} else {
				if (g_keyIndex < (PASSWORD_MAX_LEN - 1)) {
					g_keyBuffer[g_keyIndex++] = k;
					g_keyBuffer[g_keyIndex] = '\0';
					printMasked();
				}
			}
			break;

		case STATE_FAILURE:
			if (k == '*') {
				lprint(0x80, "1.Login         ");
				lprint(0xC0, "2.Set Password  ");
				currentState = STATE_MENU;
			}
			break;

		case STATE_TEMPERATURE:
			if (k == '1') {
				lprint(0x80, "Temp:           ");
				lprint(0xC0, "2.Next 0.Back   ");
				showTemperature = 1;
			} else if (k == '2') { // Go to Step Count
				lprint(0x80, "1.Step Count    ");
				lprint(0xC0, "2.Next 0.Back   ");
				currentState = STATE_STEP_COUNT;
				showTemperature = 0;
			} else if (k == '0') { // Go back to Heart/SpO2 (looping)
				lprint(0x80, "1.HR & SpO2     ");
				lprint(0xC0, "2.Next 0.Back   ");
				currentState = STATE_HEART_SPO2;
				showTemperature = 0;
				last_finger_state = 2;
			}
			break;

		case STATE_STEP_COUNT:
			if (k == '1') {
				lprint(0x80, "Steps:          ");
				lprint(0xC0, "2.Next 0.Back   ");
				showSteps = 1;
			} else if (k == '2') { // Go to Heart/SpO2
				lprint(0x80, "1.HR & SpO2     ");
				lprint(0xC0, "2.Next 0.Back   ");
				currentState = STATE_HEART_SPO2;
				showSteps = 0;
				last_finger_state = 2;
			} else if (k == '0') { // Go back to Temperature
				lprint(0x80, "1.Temperature   ");
				lprint(0xC0, "2.Next 0.Back   ");
				currentState = STATE_TEMPERATURE;
				showSteps = 0;
			}
			break;

		case STATE_HEART_SPO2:
			if (k == '1') {
				// SIMPLE INITIALIZATION - NO TIMER
				if (!sensor_initialized) {
					lprint(0x80, "Init Sensor...  ");
					lprint(0xC0, "                ");
					sensor_init();  // Only initialize I2C and sensor
					delay_cycles(500000);
					sensor_initialized = 1;
				}

				// Set display and start reading
				lprint(0x80, "HR:     bpm     ");
				lprint(0xC0, "SpO2:     %     ");
				showHeartSpO2 = 1;
				last_finger_state = 2;

			} else if (k == '2') { // Go to Temperature (looping)
				showHeartSpO2 = 0;
				lprint(0x80, "1.Temperature   ");
				lprint(0xC0, "2.Next 0.Back   ");
				currentState = STATE_TEMPERATURE;
				last_finger_state = 2;
			} else if (k == '0') { // Go back to Step Count
				showHeartSpO2 = 0;
				lprint(0x80, "1.Step Count    ");
				lprint(0xC0, "2.Next 0.Back   ");
				currentState = STATE_STEP_COUNT;
				last_finger_state = 2;
			}
			break;
		}
	}
}
