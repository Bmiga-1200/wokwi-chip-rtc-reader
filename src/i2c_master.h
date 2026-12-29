/**
 * @file i2c_master.h
 * @brief Header file for the I2C Master Finite State Machine
 *
 * This header file contains the definitions of the I2C operation
 * types and micro-phases within each operation.
 *
 * @author B1200 Team
 * @license AGPLv3
 */

#ifndef I2C_MASTER_H
#define I2C_MASTER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "wokwi-api.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { I2C_OP_WRITE, I2C_OP_READ, I2C_OP_WRITE_READ } i2c_op_t;

/**
 * @enum i2c_phase_t
 * @brief Micro-phases within each I2C operation
 *
 * This enumeration defines the micro-phases within each I2C operation.
 * Each phase is a single tick of the I2C protocol and is used to divide
 * the protocol into smaller, more manageable pieces.
 */
typedef enum {
  /**
   * T1: Setup Data Bit while SCL is LOW
   */
  I2C_PHASE_TICK_1 = 0,
  /**
   * T2: Release SCL to go HIGH for sampling
   */
  I2C_PHASE_TICK_2,
  /**
   * T3: Pull SCL LOW to finalize the bit
   */
  I2C_PHASE_TICK_3,
  /**
   * T4: (Optional) Additional data ticks
   */
  I2C_PHASE_TICK_4,
  /**
   * Phase complete: Transition to the next high-level state
   */
  I2C_PHASE_COMPLETE
} i2c_phase_t;

/**
 * @enum i2c_state_t
 * @brief High-Level I2C States (Protocol Operations)
 *
 * This enumeration defines the high-level states of the I2C protocol.
 * The states are used to divide the protocol into smaller, more manageable
 * pieces, such as the START condition, the address phase, and the data
 * phases.
 *
 * Each state defines a specific operation or set of operations within the
 * I2C protocol.
 */
typedef enum {
  I2C_STATE_IDLE =
      0, /**< The I2C bus is free, waiting for a transaction request. */
  I2C_STATE_ERROR, /**< A transaction failed (e.g., received NACK, arbitration
                      lost). */
  I2C_STATE_DONE,  /**< Transaction completed successfully. */

  I2C_STATE_START_PHASE,    /**< Generating the START condition. */
  I2C_STATE_ADDRESS_PHASE,  /**< Sending the 7-bit slave address. */
  I2C_STATE_TX_DATA_PHASE,  /**< Sending 8 bits of data. */
  I2C_STATE_WAIT_ACK_PHASE, /**< Waiting for the slave's ACK after sending a
                               byte. */
  I2C_STATE_RX_DATA_PHASE,  /**< Receiving 8 bits of data from the slave. */
  I2C_STATE_SEND_ACK_PHASE, /**< Master sends ACK (to read more) or NACK (to end
                               read). */
  I2C_STATE_STOP_PHASE,     /**< Generating the STOP condition. */

  I2C_STATE_COUNT /**< Number of states in the I2C state machine. */
} i2c_state_t;

/**
 * @struct i2c_context_t
 * @brief I2C Context Structure
 *
 * This structure contains the current state of the I2C master FSM.
 * It is used to keep track of the current state, phase, and operation
 * being executed.
 *
 * @var current_state The current high-level state of the I2C protocol.
 * @var current_phase The current micro-phase within the high-level state.
 * @var slave_address The address of the slave device being communicated with.
 * @var operation_type The type of operation being executed (WRITE, READ, or
 * WRITE_READ).
 * @var tx_buffer The buffer containing the data to be transmitted.
 * @var tx_length The length of the transmission buffer.
 * @var tx_counter The current index into the transmission buffer.
 * @var rx_buffer The buffer containing the data to be received.
 * @var rx_length The length of the reception buffer.
 * @var rx_counter The current index into the reception buffer.
 * @var bit_counter The current bit being transmitted or received.
 * @var byte_in_progress The current byte being transmitted or received.
 * @var waiting_address_ack True when the pending ACK belongs to an address
 * byte.
 * @var error_flag A flag indicating whether an error occurred during the
 * current operation.
 * @var scl_pin The pin number of the SCL line.
 * @var sda_pin The pin number of the SDA line.
 */
typedef struct {
  volatile i2c_state_t current_state;
  volatile i2c_phase_t current_phase;

  uint8_t slave_address;
  i2c_op_t operation_type;

  const uint8_t* tx_buffer;
  size_t tx_length;
  volatile size_t tx_counter;

  uint8_t* rx_buffer;
  size_t rx_length;
  volatile size_t rx_counter;

  volatile uint8_t bit_counter;
  uint8_t byte_in_progress;
  bool waiting_address_ack;
  volatile uint8_t error_flag;

  uint8_t scl_pin;
  uint8_t sda_pin;
} i2c_context_t;

/**
 * @struct rtc_time_t
 * @brief Time stored in the RTC chip
 *
 * This structure contains the current time stored in the RTC chip.
 *
 * @var seconds The current seconds stored in the RTC chip.
 * @var minutes The current minutes stored in the RTC chip.
 * @var hours The current hours stored in the RTC chip.
 * @var day_of_week The current day of the week stored in the RTC chip.
 * @var day_of_month The current day of the month stored in the RTC chip.
 * @var month The current month stored in the RTC chip.
 * @var year The current year stored in the RTC chip.
 */
typedef struct __attribute__((packed)) {
  uint8_t seconds;
  uint8_t minutes;
  uint8_t hours;
  uint8_t day_of_week;
  uint8_t day_of_month;
  uint8_t month;
  uint8_t year;
} rtc_time_t;

/**
 * @brief Convert an RTC hours register value to decimal hours (0-23).
 *
 * Supports both 24-hour mode and 12-hour mode with the AM/PM flag.
 */
uint8_t rtc_decode_hours(uint8_t raw_hours);

/**
 * @struct chip_state_t
 * @brief State of the Chip
 *
 * This structure contains the current state of the chip.
 *
 * @var current_time The current time stored in the RTC chip.
 * @var i2c_frequency The current frequency of the I2C bus in kHz.
 * @var period_nanos The I2C timer tick period in nanoseconds.
 * @var i2c_master_context This variable holds the global instance of the I2C
 * context structure. It is used by the I2C master FSM to keep track of the
 * current state of the I2C protocol execution.
 */
typedef struct {
  rtc_time_t current_time;
  i2c_context_t i2c_master_context;
  uint32_t i2c_frequency;
  uint64_t period_nanos;
  timer_t i2c_period_timer;
} chip_state_t;

// I2C Error Codes
#define I2C_ERROR_NACK_ADDRESS 0x01
#define I2C_ERROR_NACK_DATA 0x02
#define I2C_ERROR_BUSY 0xFF

// FSM Handler Prototypes
void i2c_master_tick(void*);
void i2c_timer_init(chip_state_t*);
int i2c_start_transfer(chip_state_t*,
                       uint8_t,
                       i2c_op_t,
                       const uint8_t*,
                       size_t,
                       uint8_t*,
                       size_t);

/**
 * @brief String representations of the I2C operation types
 *
 * This array of string pointers contains a string representation of each of the
 * I2C operation types. The indices of the array correspond to the enum
 * values of i2c_operation_t.
 *
 * @note The last element of the array is a sentinel value, which is not a
 * valid operation.
 */
extern const char* i2c_op_names[];

/**
 * @brief String representations of the micro-phases within each high-level I2C
 * state
 *
 * This array of string pointers contains a string representation of each of the
 * micro-phases within each high-level I2C state. The indices of the array
 * correspond to the enum values of i2c_phase_t.
 *
 * @note The last element of the array is a sentinel value, which is not a valid
 * phase.
 */
extern const char* phase_ticks[];

/**
 * @brief String representations of the high-level I2C states
 *
 * This array of string pointers contains a string representation of each of the
 * high-level I2C states. The indices of the array correspond to the enum
 * values of i2c_state_t.
 *
 * @note The last element of the array is a sentinel value, which is not a
 * valid state.
 */
extern const char* i2c_state_names[];

#ifdef __cplusplus
}
#endif
#endif  // I2C_MASTER_H