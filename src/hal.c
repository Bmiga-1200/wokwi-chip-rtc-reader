/**
 * @file hal.c
 * @brief Hardware Abstraction Layer (HAL) for the I2C Master FSM
 *
 * This file contains the low-level hardware interface functions for the
 * I2C Master Finite State Machine (FSM). The functions implemented here
 * are responsible for driving the SCL and SDA lines according to the
 * I2C protocol.
 *
 * @copyright 2025 B1200 Team
 * @license AGPLv3
 */

#include "i2c_master.h"

/**
 * @brief Drives the SCL line LOW (Master pulls clock low).
 *
 * Used by the I2C master FSM to enforce the correct timing for
 * the I2C protocol. The pin mode is set to OUTPUT and the pin
 * value is set to LOW.
 */
void i2c_set_scl_low(chip_state_t* user_data) {
  const i2c_context_t* ctx = &user_data->i2c_master_context;
  pin_mode(ctx->scl_pin, OUTPUT);
  pin_write(ctx->scl_pin, LOW);
}

/**
 * @brief Releases the SCL line HIGH (Master releases clock high).
 *
 * Used by the I2C master FSM to enforce the correct timing for
 * the I2C protocol. The pin value is set to HIGH, and the pin
 * mode is set to INPUT_PULLUP. This allows the slave to pull
 * the SCL line LOW if necessary.
 *
 * @param user_data The I2C timer context structure
 */
void i2c_release_scl(chip_state_t* user_data) {
  const i2c_context_t* ctx = &user_data->i2c_master_context;
  pin_write(ctx->scl_pin, HIGH);
  pin_mode(ctx->scl_pin, INPUT_PULLUP);
}

/**
 * @brief Sets the SDA line level (Master drives data or releases it).
 *
 * @param user_data The I2C timer context structure
 * @param level: 0 to pull LOW, 1 to release HIGH (let internal pull-up take
 * over).
 */
void i2c_set_sda(chip_state_t* user_data, bool level) {
  const i2c_context_t* ctx = &user_data->i2c_master_context;
  if (level) {
    // Release SDA (Set to INPUT_PULLUP)
    pin_mode(ctx->sda_pin, INPUT_PULLUP);
  } else {
    // Drive SDA LOW (Set to OUTPUT + LOW)
    pin_mode(ctx->sda_pin, OUTPUT);
  }
  pin_write(ctx->sda_pin, level);
}

/**
 * @brief Reads the current state of the SDA line.
 *
 * This function should only be called when the SDA pin is set to INPUT_PULLUP
 * from a prior call to i2c_set_sda(1). The function returns the current logic
 * level of the SDA line.
 *
 * @param user_data The I2C timer context structure
 *
 * @return true if the SDA line is HIGH, false if the SDA line is LOW
 */
bool i2c_read_sda(chip_state_t* user_data) {
  const i2c_context_t* ctx = &user_data->i2c_master_context;
  // The pin should be INPUT_PULLUP from a prior call to i2c_set_sda(1)
  return pin_read(ctx->sda_pin);
}

/**
 * @brief Stops the I2C timer context
 *
 * This function stops the I2C timer context from generating periodic
 * interrupts. It is used to pause timer for the I2C master FSM states.
 *
 * @param user_data The I2C timer context structure
 */
void stop_i2c_timer(chip_state_t* user_data) {
  timer_stop(user_data->i2c_period_timer);
}

/**
 * @brief Starts the I2C timer context
 *
 * This function starts the I2C timer context, which will generate periodic
 * interrupts according to the tick period in nanoseconds stored in the
 * user_data structure. The interrupts drive the I2C master FSM.
 *
 * @param user_data The I2C timer context structure
 */
void start_i2c_timer(chip_state_t* user_data) {
  timer_start_ns(user_data->i2c_period_timer, user_data->period_nanos, true);
}
