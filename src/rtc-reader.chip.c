/*
 * Copyright (C) 2026 B1200 Team
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include <stdio.h>
#include <stdlib.h>
#include "i2c_master.h"
#include "wokwi-api.h"
#define BCD2DEC(val) (((val) >> 4) * 10 + ((val) & 0x0F))

#define RTC_I2C_ADDRESS 0x68  // DS3231 RTC I2C Address
#define I2C_FREQ_DEFAULT_KHZ 400U
#define I2C_FREQ_MIN_KHZ 1U
#define I2C_FREQ_MAX_KHZ 400U
#define I2C_TICKS_PER_BIT 3ULL

uint8_t rtc_reg_address = 0x00;  // Start reading at register 0x00 (Seconds)

void loop(void*);

/**
 * @brief Initializes the chip state and starts the I2C timer
 *
 * This function allocates memory for the chip state, initializes the I2C
 * context, and starts the I2C timer with a tick period derived from the
 * selected I2C frequency.
 *
 * It also reads the current time from the RTC chip and initializes a timer to
 * call the loop function every 5 seconds to print the current time.
 */
void chip_init(void) {
  printf("RTC Reader @ 0x%02X Reader initialized.\n",
         (unsigned)RTC_I2C_ADDRESS);
  chip_state_t* chip = (chip_state_t*)calloc(1, sizeof(chip_state_t));
  if (!chip) {
    fprintf(stderr, "Failed to allocate memory for chip_state_t.\n");
    return;
  }
  chip->i2c_master_context.scl_pin = pin_init("SCL", INPUT);
  chip->i2c_master_context.sda_pin = pin_init("SDA", INPUT);
  chip->i2c_frequency = attr_init("i2c_freq", I2C_FREQ_DEFAULT_KHZ);
  if (chip->i2c_frequency < I2C_FREQ_MIN_KHZ) {
    chip->i2c_frequency = I2C_FREQ_MIN_KHZ;
  } else if (chip->i2c_frequency > I2C_FREQ_MAX_KHZ) {
    chip->i2c_frequency = I2C_FREQ_MAX_KHZ;
  }
  // One I2C bit takes three timer ticks (pins change once per tick).
  chip->period_nanos = 1000000000ULL /
      (I2C_TICKS_PER_BIT * chip->i2c_frequency * 1000ULL);
  i2c_timer_init(chip);

  // read the current time from the RTC
  i2c_start_transfer(
      chip,                 // User data
      RTC_I2C_ADDRESS,      // RTC Slave Address
      I2C_OP_WRITE_READ,    // Operation: Write Address, then Read Data
      &rtc_reg_address, 1,  // TX Buffer: Register 0x00
      (uint8_t*)&chip->current_time,
      sizeof(rtc_time_t)  // RX Buffer: 7 bytes into time struct
  );

  // Initialize a timer to call loop() and print the current time
  const timer_config_t loop_timer_config = {
      .callback = loop,
      .user_data = chip,
  };
  timer_t loop_timer = timer_init(&loop_timer_config);
  timer_start(loop_timer, 5000000, true);
}

/**
 * @brief Convert an RTC hours register value to decimal hours (0-23).
 *
 * Handles both 24-hour mode and 12-hour mode. In 12-hour mode bit 6 selects
 * 12-hour mode, bit 5 is the PM flag, and bits 4-0 hold the BCD hour.
 */
uint8_t rtc_decode_hours(uint8_t raw_hours) {
  if (raw_hours & 0x40) {
    uint8_t hour = BCD2DEC(raw_hours & 0x1F);
    if (hour == 12) {
      hour = 0;
    }
    if (raw_hours & 0x20) {
      hour += 12;
    }
    return hour;
  }
  return BCD2DEC(raw_hours & 0x3F);
}

/**
 * @brief Main loop function called by the timer
 *
 * This function is called by a timer at regular intervals to
 * update the current time stored in the RTC chip and print it to
 * the console.
 *
 * The function checks the current state of the I2C context and
 * performs the appropriate action based on the state.
 *
 * @param user_data A pointer to a chip_state_t structure containing the
 * current state of the I2C context and the current time stored in the
 * RTC chip.
 */
void loop(void* user_data) {
  // Use a pointer so reads/writes affect the stored state in user_data
  rtc_time_t* current_time = &((chip_state_t*)user_data)->current_time;
  i2c_context_t* ctx = &((chip_state_t*)user_data)->i2c_master_context;

  switch (ctx->current_state) {
    case I2C_STATE_DONE: {
      // if transfer is done, print the time
      uint8_t sec = current_time->seconds & 0x7F;
      uint8_t min = current_time->minutes & 0x7F;
      uint8_t hr = rtc_decode_hours(current_time->hours);
      uint8_t date = current_time->day_of_month & 0x3F;
      uint8_t mon = current_time->month & 0x1F;  // Mask out Century bit
      uint8_t yr = current_time->year;
      printf("20%02d-%02d-%02d %02d:%02d:%02d\n",
             BCD2DEC(yr),   /* year  (e.g., 23 -> 2023) */
             BCD2DEC(mon),  /* month */
             BCD2DEC(date), /* day   */
             hr,            /* hour (24-hour format) */
             BCD2DEC(min),  /* minute */
             BCD2DEC(sec)); /* second */
      ctx->current_state = I2C_STATE_IDLE;
      break;
    }

    case I2C_STATE_ERROR: {
      // Report the error and retry on the next poll interval.
      printf("I2C Error: 0x%02X\n", (unsigned)ctx->error_flag);
      ctx->current_state = I2C_STATE_IDLE;
      break;
    }

    default:  // Ignore other states
      break;
  }

  // Start a new transfer after a successful read or an error.
  if (ctx->current_state == I2C_STATE_IDLE) {
    i2c_start_transfer(
        user_data,            // User data
        RTC_I2C_ADDRESS,      // RTC Slave Address
        I2C_OP_WRITE_READ,    // Operation: Write Address, then Read Data
        &rtc_reg_address, 1,  // TX Buffer: Register 0x00
        (uint8_t*)current_time,
        sizeof(rtc_time_t)  // RX Buffer: 7 bytes into time struct
    );
  }
}