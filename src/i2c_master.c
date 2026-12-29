/**
 * @file i2c_master_fsm.c
 *
 * @brief I2C Master Finite State Machine (FSM)
 *
 * This module implements an I2C Master Finite State Machine (FSM) that
 * handles the I2C protocol for the Wokwi API. The FSM is responsible
 * for generating the correct SCL and SDA signals according to the
 * I2C protocol.
 *
 * The FSM is implemented as a state machine with the following states:
 * - I2C_STATE_IDLE: The I2C bus is free, waiting for a transaction
 *                request.
 * - I2C_STATE_ERROR: A transaction failed (e.g., received NACK, arbitration
 *                lost).
 * - I2C_STATE_DONE: Transaction completed successfully.
 * - I2C_STATE_START: Generating the START condition.
 * - I2C_STATE_STOP: Generating the STOP condition.
 * - I2C_STATE_SEND_ADDRESS: Sending the 7-bit slave address.
 * - I2C_STATE_SEND_RW_BIT: Sending the Read/Write bit (LSB).
 * - I2C_STATE_WAIT_ADDRESS_ACK: Waiting for the slave's ACK after the
 *                address/R/W bit.
 * - I2C_STATE_TX_DATA: Sending 8 bits of data.
 * - I2C_STATE_WAIT_TX_ACK: Waiting for the slave's ACK after sending a byte.
 * - I2C_STATE_RX_DATA: Receiving 8 bits of data from the slave.
 * - I2C_STATE_SEND_RX_ACK: Master sends ACK (to read more) or NACK (to end
 *                read).
 *
 * The state machine is implemented using a switch statement with function
 * pointers as the action for each state. The next state is determined by the
 * action function based on the transaction requirements.
 *
 * @dotgraph
 * digraph i2c_fsm {
 *   node[shape=box, style=filled];
 *   IDLE[label="I2C_STATE_IDLE"];
 *   ERROR[label="I2C_STATE_ERROR"];
 *   DONE[label="I2C_STATE_DONE"];
 *   START[label="I2C_STATE_START"];
 *   STOP[label="I2C_STATE_STOP"];
 *   SEND_ADDRESS[label="I2C_STATE_SEND_ADDRESS"];
 *   SEND_RW_BIT[label="I2C_STATE_SEND_RW_BIT"];
 *   WAIT_ADDRESS_ACK[label="I2C_STATE_WAIT_ADDRESS_ACK"];
 *   TX_DATA[label="I2C_STATE_TX_DATA"];
 *   WAIT_TX_ACK[label="I2C_STATE_WAIT_TX_ACK"];
 *   RX_DATA[label="I2C_STATE_RX_DATA"];
 *   SEND_RX_ACK[label="I2C_STATE_SEND_RX_ACK"];
 *
 *   IDLE->ERROR[label="I2C_ERROR_BUSY"];
 *   IDLE->DONE[label="I2C_DONE"];
 *   IDLE->START[label="I2C_START"];
 *   ERROR->IDLE[label="I2C_ERROR_RECOVER"];
 *   ERROR->DONE[label="I2C_ERROR_ABORT"];
 *   DONE->IDLE[label="I2C_DONE"];
 *   START->STOP[label="I2C_STOP"];
 *   START->SEND_ADDRESS[label="I2C_START_ADDRESS"];
 *   STOP->IDLE[label="I2C_STOP"];
 *   SEND_ADDRESS->WAIT_ADDRESS_ACK[label="I2C_SEND_ADDRESS_ACK"];
 *   SEND_ADDRESS->ERROR[label="I2C_ADDRESS_NAK"];
 *   SEND_RW_BIT->WAIT_ADDRESS_ACK[label="I2C_SEND_RW_BIT_ACK"];
 *   SEND_RW_BIT->ERROR[label="I2C_RW_BIT_NAK"];
 *   WAIT_ADDRESS_ACK->TX_DATA[label="I2C_WAIT_ADDRESS_ACK_ACK"];
 *   WAIT_ADDRESS_ACK->RX_DATA[label="I2C_WAIT_ADDRESS_ACK_ACK"];
 *   WAIT_ADDRESS_ACK->STOP[label="I2C_WAIT_ADDRESS_ACK_NACK"];
 *   WAIT_ADDRESS_ACK->ERROR[label="I2C_WAIT_ADDRESS_ACK_NACK"];
 *   TX_DATA->WAIT_TX_ACK[label="I2C_TX_DATA_ACK"];
 *   TX_DATA->ERROR[label="I2C_TX_DATA_NACK"];
 *   WAIT_TX_ACK->TX_DATA[label="I2C_WAIT_TX_ACK_ACK"];
 *   WAIT_TX_ACK->STOP[label="I2C_WAIT_TX_ACK_NACK"];
 *   WAIT_TX_ACK->ERROR[label="I2C_WAIT_TX_ACK_NACK"];
 *   RX_DATA->SEND_RX_ACK[label="I2C_RX_DATA_ACK"];
 *   RX_DATA->ERROR[label="I2C_RX_DATA_NACK"];
 *   SEND_RX_ACK->RX_DATA[label="I2C_SEND_RX_ACK_ACK"];
 *   SEND_RX_ACK->STOP[label="I2C_SEND_RX_ACK_NACK"];
 *   SEND_RX_ACK->ERROR[label="I2C_SEND_RX_ACK_NACK"];
 * }
 * @endotgraph
 *
 * @copyright 2025 B1200 Team
 * @license AGPLv3
 *
 */

#include "i2c_master.h"

// Prototypes for functions defined in hal.c
extern void i2c_set_scl_low(chip_state_t*);
extern void i2c_release_scl(chip_state_t*);
extern void i2c_set_sda(chip_state_t*, bool);
extern bool i2c_read_sda(chip_state_t*);
extern void stop_i2c_timer(chip_state_t*);
extern void start_i2c_timer(chip_state_t*);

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
const char* i2c_state_names[] = {[I2C_STATE_IDLE] = "IDLE",
                                 [I2C_STATE_ERROR] = "ERROR",
                                 [I2C_STATE_DONE] = "DONE",
                                 [I2C_STATE_START_PHASE] = "START_PHASE",
                                 [I2C_STATE_ADDRESS_PHASE] = "ADDRESS_PHASE",
                                 [I2C_STATE_TX_DATA_PHASE] = "TX_DATA_PHASE",
                                 [I2C_STATE_WAIT_ACK_PHASE] = "WAIT_ACK_PHASE",
                                 [I2C_STATE_RX_DATA_PHASE] = "RX_DATA_PHASE",
                                 [I2C_STATE_SEND_ACK_PHASE] = "SEND_ACK_PHASE",
                                 [I2C_STATE_STOP_PHASE] = "STOP_PHASE",
                                 [I2C_STATE_COUNT] = "STATE_COUNT"};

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
const char* phase_ticks[] = {[I2C_PHASE_TICK_1] = "TICK_1",
                             [I2C_PHASE_TICK_2] = "TICK_2",
                             [I2C_PHASE_TICK_3] = "TICK_3",
                             [I2C_PHASE_TICK_4] = "TICK_4",
                             [I2C_PHASE_COMPLETE] = "COMPLETED"};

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
const char* i2c_op_names[] = {[I2C_OP_WRITE] = "WRITE",
                              [I2C_OP_READ] = "READ",
                              [I2C_OP_WRITE_READ] = "WRITE_READ"};

/**
 * @brief Handle the DONE state of the I2C protocol
 *
 * This function is called when the I2C protocol execution is complete.
 * It releases SCL and SDA high so the bus returns to the idle state.
 *
 * @param user_data The I2C timer context structure
 */
void i2c_handle_done(chip_state_t* user_data) {
  i2c_release_scl(user_data);
  i2c_set_sda(user_data, 1);
}

/**
 * @brief Handle an error condition
 *
 * This function is called when an error occurs during the I2C protocol
 * execution. It releases the bus to the idle state.
 */
void i2c_handle_error(chip_state_t* user_data) {
  i2c_handle_done(user_data);
}

/**
 * @brief Sets the error flag on the I2C context
 *
 * This function sets the current state of the I2C context to
 * I2C_STATE_ERROR and sets the error flag to I2C_ERROR_BUSY.
 *
 * @note This function is intended to be called when an error occurs
 * during the I2C transfer. It will set the context to an error state
 * and set the error flag to I2C_ERROR_BUSY.
 * 
 * @param user_data The I2C timer context structure
 */
void i2c_set_error_flag(chip_state_t* user_data) {
  i2c_context_t* ctx = &user_data->i2c_master_context;
  ctx->current_state = I2C_STATE_ERROR;
  ctx->error_flag = I2C_ERROR_BUSY;
}

/**
 * @brief START PHASE (3 Ticks - Correct Timing Compliance)
 *
 * This function implements the START phase of the I2C protocol. It
 * consists of three ticks, each responsible for setting up the
 * bus free/idle state, executing the START condition, and pulling
 * SCL low. This phase must be executed correctly to ensure
 * correct timing compliance.
 */
void i2c_handle_start_phase(chip_state_t* user_data) {
  // START PHASE (3 Ticks - Correct Timing Compliance)
  i2c_context_t* ctx = &user_data->i2c_master_context;
  switch (ctx->current_phase) {
    case I2C_PHASE_TICK_1: {
      // T1: Setup Bus Free/Idle State (SCL HIGH, SDA HIGH)
      i2c_release_scl(user_data);
      i2c_set_sda(user_data, 1);
      ctx->current_phase = I2C_PHASE_TICK_2;
      break;
    }
    case I2C_PHASE_TICK_2: {
      // T2: Execute START (SDA HIGH -> LOW while SCL is HIGH)
      // This tick guarantees t_SU:STA (Setup time for Start condition)
      i2c_set_sda(user_data, 0);
      ctx->current_phase = I2C_PHASE_TICK_3;
      break;
    }
    case I2C_PHASE_TICK_3: {
      // T3: Pull SCL LOW
      // This guarantees t_HD:STA (Hold time for Start condition)
      i2c_set_scl_low(user_data);

      // T3 Complete: Transition to the next major state
      ctx->current_phase = I2C_PHASE_TICK_1;
      ctx->current_state = I2C_STATE_ADDRESS_PHASE;
      break;
    }
    default: {
      i2c_set_error_flag(user_data);
      break;
    }
  }
}

/**
 * @brief Handle the ADDRESS PHASE of the I2C protocol
 *
 * This function is responsible for executing the ADDRESS PHASE of the I2C
 * protocol. This phase consists of 8 data ticks and 3 ACK ticks. During
 * this phase, the slave address is sent to the I2C bus with the direction
 * bit (read/write) set accordingly.
 * 
 * @param user_data The I2C timer context structure
 */
void i2c_handle_address_phase(chip_state_t* user_data) {
  // ADDRESS PHASE (8 Data Ticks + 3 ACK Ticks)
  i2c_context_t* ctx = &user_data->i2c_master_context;

  // Prepare the byte once at the very beginning of the phase
  if (ctx->bit_counter == 0 && ctx->current_phase == I2C_PHASE_TICK_1) {
    bool is_read = (ctx->operation_type == I2C_OP_READ);
    ctx->byte_in_progress = (ctx->slave_address << 1) | (is_read ? 0x01 : 0x00);
  }

  //  Handle the 3-tick sequence for the current bit
  switch (ctx->current_phase) {
    case I2C_PHASE_TICK_1: {
      // T1: Setup Data Bit while SCL is LOW
      bool bit = (ctx->byte_in_progress >> (7 - ctx->bit_counter)) & 0x01;
      i2c_set_sda(user_data, bit);
      ctx->current_phase = I2C_PHASE_TICK_2;
      break;
    }

    case I2C_PHASE_TICK_2: {
      // T2: Release SCL to go HIGH for sampling
      i2c_release_scl(user_data);
      ctx->current_phase = I2C_PHASE_TICK_3;
      break;
    }

    case I2C_PHASE_TICK_3: {
      // T3: Pull SCL LOW to finalize the bit
      i2c_set_scl_low(user_data);
      ctx->bit_counter++;

      // Decide if we send another bit or move to ACK
      if (ctx->bit_counter < 8) {
        ctx->current_phase = I2C_PHASE_TICK_1;
      } else {
        ctx->bit_counter = 0;
        ctx->waiting_address_ack = true;
        ctx->current_phase = I2C_PHASE_TICK_1;
        ctx->current_state = I2C_STATE_WAIT_ACK_PHASE;
      }
      break;
    }

    default: {
      i2c_set_error_flag(user_data);
      break;
    }
  }
}

/**
 * @brief Handle the TX DATA PHASE of the I2C protocol
 *
 * This function is responsible for executing the TX DATA PHASE of the I2C
 * protocol. This phase consists of 8 data ticks and 3 ACK ticks. During
 * this phase, the next byte of data is sent to the I2C bus.
 *
 * The function first checks if there is more data to send; if not, it moves
 * to the STOP PHASE. If there is more data, it loads the next byte at the
 * start of a new 8-bit sequence and executes the 3-tick sequence for the
 * current bit.
 *
 * The function transitions to the WAIT ACK PHASE once the current byte has been
 * sent and there is no more data to send.
 * 
 * @param user_data The I2C timer context structure
 */
void i2c_handle_tx_data_phase(chip_state_t* user_data) {
  // TX DATA PHASE (8 Data Ticks + 3 ACK Ticks)
  i2c_context_t* ctx = &user_data->i2c_master_context;

  // Check if we have more data to send; if not, move to STOP
  if (ctx->tx_counter >= ctx->tx_length) {
    ctx->current_state = I2C_STATE_STOP_PHASE;
    return;
  }

  // Load the next byte at the start of a new 8-bit sequence
  if (ctx->bit_counter == 0 && ctx->current_phase == I2C_PHASE_TICK_1) {
    ctx->byte_in_progress = ctx->tx_buffer[ctx->tx_counter];
  }

  // Execute the 3-tick sequence for the current bit
  switch (ctx->current_phase) {
    // T1: Setup Data Bit while SCL is LOW
    case I2C_PHASE_TICK_1: {
      bool bit = (ctx->byte_in_progress >> (7 - ctx->bit_counter)) & 0x01;
      i2c_set_sda(user_data, bit);
      ctx->current_phase = I2C_PHASE_TICK_2;
      break;
    }

    // T2: Release SCL to go HIGH for sampling
    case I2C_PHASE_TICK_2: {
      i2c_release_scl(user_data);
      ctx->current_phase = I2C_PHASE_TICK_3;
      break;
    }

    // T3: Pull SCL LOW to finalize the bit
    case I2C_PHASE_TICK_3: {
      i2c_set_scl_low(user_data);
      ctx->bit_counter++;

      if (ctx->bit_counter < 8) {
        ctx->current_phase = I2C_PHASE_TICK_1;  // Send next bit
      } else {
        // Byte complete: increment buffer index and check for ACK
        ctx->bit_counter = 0;
        ctx->tx_counter++;
        ctx->waiting_address_ack = false;
        ctx->current_phase = I2C_PHASE_TICK_1;
        ctx->current_state = I2C_STATE_WAIT_ACK_PHASE;
      }
      break;
    }

    default: {
      i2c_set_error_flag(user_data);
      break;
    }
  }
}

/**
 * @brief Handle the WAIT ACK PHASE of the I2C protocol
 *
 * This function is responsible for executing the WAIT ACK PHASE of the I2C
 * protocol. It consists of three ticks, each responsible for releasing SDA
 * and SCL, waiting for the slave to drive SDA, and reading the slave's
 * response.
 *
 * The function transitions to the STOP PHASE if a NACK is received. If an ACK
 * is received, it transitions to the TX DATA PHASE or RX DATA PHASE depending
 * on the current operation type.
 * 
 * @param user_data The I2C timer context structure
 */
void i2c_handle_wait_ack_phase(chip_state_t* user_data) {
  // WAIT ACK PHASE (3 Ticks)
  i2c_context_t* ctx = &user_data->i2c_master_context;

  switch (ctx->current_phase) {
    // T1: Release SDA and SCL HIGH (SCL LOW is guaranteed from previous
    // state)
    case I2C_PHASE_TICK_1: {
      i2c_set_sda(user_data, 1);   // Master releases SDA (INPUT_PULLUP)
      i2c_release_scl(user_data);  // SCL goes HIGH
      ctx->current_phase = I2C_PHASE_TICK_2;
      break;
    }

    // T2: SCL HIGH Wait (Slave drives SDA)
    case I2C_PHASE_TICK_2: {
      ctx->current_phase = I2C_PHASE_TICK_3;
      break;
    }

    // T3: Read SDA, Pull SCL LOW, Transition
    case I2C_PHASE_TICK_3: {
      bool nack = i2c_read_sda(user_data);
      i2c_set_scl_low(user_data);  // Pull SCL low

      if (nack) {  // NACK Received
        ctx->error_flag = ctx->waiting_address_ack
                              ? I2C_ERROR_NACK_ADDRESS
                              : I2C_ERROR_NACK_DATA;
        // Start the STOP sequence from its first phase.
        ctx->current_phase = I2C_PHASE_TICK_1;
        ctx->current_state = I2C_STATE_STOP_PHASE;
        break;
      }

      // ACK Received
      switch (ctx->operation_type) {
        case I2C_OP_WRITE_READ:
        case I2C_OP_WRITE: {
          if (ctx->tx_counter < ctx->tx_length) {
            ctx->current_state = I2C_STATE_TX_DATA_PHASE;  // More data to write
          } else if (ctx->operation_type == I2C_OP_WRITE_READ) {
            // Start reading after address ACK or final write ACK
            ctx->current_state = I2C_STATE_START_PHASE;
            ctx->operation_type = I2C_OP_READ;
          }
          break;
        }
        case I2C_OP_READ: {
          if (ctx->rx_length > 0) {
            // Start reading after address ACK or final write ACK
            ctx->current_state = I2C_STATE_RX_DATA_PHASE;
          }
          break;
        }

        default:
          ctx->current_state = I2C_STATE_STOP_PHASE;  // Write complete
          break;
      }

      ctx->current_phase = I2C_PHASE_TICK_1;  // Reset phase counter
      break;
    }
    default: {
      i2c_set_error_flag(user_data);
      break;
    }
  }
}

/**
 * @brief Handle the RX DATA PHASE of the I2C protocol
 *
 * This function is responsible for executing the RX DATA PHASE of the I2C
 * protocol. This phase consists of 8 data ticks and 3 ACK ticks. During
 * this phase, the I2C slave sends the next byte of data to the I2C bus
 * in response to the address and read request from the master.
 *
 * The function first sets up the byte reception by clearing the byte in
 * progress counter. It then executes the 3-tick sequence for the current bit
 * by setting up the read bit (SCL LOW, SDA HIGH), releasing SCL high, reading
 * the data bit (SCL HIGH, SDA high), and pulling SCL low. The function
 * increments the bit counter and decides if the byte reception is complete.
 *
 * If the byte reception is complete, the function starts the Master ACK/NACK
 * phase to acknowledge the received byte.
 * 
 * @param user_data The I2C timer context structure
 */
void i2c_handle_rx_data_phase(chip_state_t* user_data) {
  // RX DATA PHASE (3 Ticks per bit)
  i2c_context_t* ctx = &user_data->i2c_master_context;

  switch (ctx->current_phase) {
    // T1: Setup Read Bit (SCL LOW)
    case I2C_PHASE_TICK_1: {
      if (ctx->bit_counter == 0) {
        ctx->byte_in_progress = 0x00;
      }
      i2c_set_sda(user_data, 1);  // Release SDA for Slave to drive

      ctx->current_phase = I2C_PHASE_TICK_2;
      break;
    }
    // T2: Clock HIGH Wait and Read
    case I2C_PHASE_TICK_2: {
      i2c_release_scl(user_data);  // SCL goes HIGH

      // Read the data bit (SCL is HIGH)
      bool received_bit = i2c_read_sda(user_data);
      ctx->byte_in_progress = (ctx->byte_in_progress << 1) | received_bit;

      ctx->current_phase = I2C_PHASE_TICK_3;
      break;
    }
    // T3: Pull SCL LOW, Increment Counter
    case I2C_PHASE_TICK_3: {
      i2c_set_scl_low(user_data);
      ctx->bit_counter++;

      if (ctx->bit_counter >= 8) {
        // Byte reception complete
        ctx->bit_counter = 0;
        ctx->rx_buffer[ctx->rx_counter] = ctx->byte_in_progress;
        ctx->rx_counter++;

        ctx->current_state =
            I2C_STATE_SEND_ACK_PHASE;  // Start Master ACK/NACK phase
      }

      ctx->current_phase = I2C_PHASE_TICK_1;  // Loop for next bit
      break;
    }
    default: {
      i2c_set_error_flag(user_data);
      break;
    }
  }
}

/**
 * @brief Handle the SEND ACK PHASE of the I2C protocol
 *
 * This function is responsible for executing the SEND ACK PHASE of the I2C
 * protocol. This phase consists of 3 ticks, and is used to send an ACK
 * or NACK in response to a byte received from the I2C slave. The function
 * first sets up the ACK/NACK bit by deciding whether to send an ACK (0)
 * or NACK (1) based on whether more bytes are expected. It then executes the
 * 3-tick sequence for the current bit by setting up the read bit (SCL LOW,
 * SDA HIGH), releasing SCL high, reading the data bit (SCL HIGH, SDA high),
 * and pulling SCL low. The function increments the bit counter and decides if
 * the byte reception is complete.
 *
 * If the byte reception is complete, the function starts the next major state.
 * 
 * @param user_data The I2C timer context structure
 */
void i2c_handle_send_ack_phase(chip_state_t* user_data) {
  // SEND ACK PHASE (3 Ticks)
  i2c_context_t* ctx = &user_data->i2c_master_context;

  switch (ctx->current_phase) {
    // T1: Setup ACK/NACK Bit (SCL LOW)
    case I2C_PHASE_TICK_1: {
      // Send ACK (0) if more bytes are expected. Send NACK (1) otherwise.
      bool ack_nack_bit = (ctx->rx_counter < ctx->rx_length) ? 0 : 1;
      i2c_set_sda(user_data, ack_nack_bit);

      ctx->current_phase = I2C_PHASE_TICK_2;
      break;
    }
    // T2: Clock HIGH Wait
    case I2C_PHASE_TICK_2: {
      i2c_release_scl(user_data);  // SCL goes HIGH
      ctx->current_phase = I2C_PHASE_TICK_3;
      break;
    }
    // T3: Pull SCL LOW, Transition
    case I2C_PHASE_TICK_3: {
      i2c_set_scl_low(user_data);

      if (ctx->rx_counter < ctx->rx_length) {
        ctx->current_state =
            I2C_STATE_RX_DATA_PHASE;  // Sent ACK: more data expected
      } else {
        ctx->current_state = I2C_STATE_STOP_PHASE;  // Sent NACK: terminate read
      }
      ctx->current_phase = I2C_PHASE_TICK_1;  // Reset phase counter
      break;
    }

    default: {
      i2c_set_error_flag(user_data);
      break;
    }
  }
}

/**
 * @brief Handle the STOP PHASE of the I2C protocol
 *
 * This function is responsible for executing the STOP PHASE of the I2C
 * protocol. This phase consists of 3 ticks, each responsible for releasing
 * SDA and SCL, waiting for SCL to rise, and executing the STOP condition.
 *
 * The function transitions to the DONE state once the STOP PHASE has been
 * completed.
 *
 * @param user_data The I2C timer context structure
 */
void i2c_handle_stop_phase(chip_state_t* user_data) {
  // STOP PHASE (3 Ticks)
  i2c_context_t* ctx = &user_data->i2c_master_context;
  switch (ctx->current_phase) {
    // T1: Setup SDA LOW while SCL is LOW (Guarantees stability for the next
    // SCL rise). SCL is already LOW from the previous state.
    case I2C_PHASE_TICK_1: {
      i2c_set_sda(user_data, 0);
      ctx->current_phase = I2C_PHASE_TICK_2;
      break;
    }

    // T2: Release SCL HIGH.
    case I2C_PHASE_TICK_2: {
      // SDA is stable LOW for this entire 5ms tick, satisfying t_SU:STO (Setup
      // time for Stop).
      i2c_release_scl(user_data);
      ctx->current_phase = I2C_PHASE_TICK_3;
      break;
    }

    // T3: Execute STOP (SDA LOW -> HIGH while SCL is HIGH).
    case I2C_PHASE_TICK_3: {
      i2c_set_sda(user_data, 1);

      // T3 Complete: report any pending NACK after the STOP condition.
      ctx->current_phase = I2C_PHASE_TICK_1;
      ctx->current_state =
          (ctx->error_flag != 0) ? I2C_STATE_ERROR : I2C_STATE_DONE;
      break;
    }

    default: {
      i2c_set_error_flag(user_data);
      break;
    }
  }
}

// *********************************************************
// * MAIN FSM HANDLER AND API IMPLEMENTATIONS       *
// *********************************************************

/**
 * @brief Main FSM handler and API implementations
 *
 * This function is the core of the I2C master FSM implementation. It
 * is responsible for transitioning between the different high-level states
 * of the I2C protocol. The function implements the state machine switch
 * driven by the current state of the I2C context.
 *
 * The function transitions between the different states based on the current
 * state of the context and executes the necessary actions for each state.
 * If an error occurs during state transition, the function sets the error
 * flag and transitions to the error state.
 *
 * @note This function is intended to be called periodically in a timer
 * interrupt or task context to ensure correct timing compliance with the
 * I2C protocol. The function does not block or wait for any condition, it
 * simply executes the current state and transitions to the next state if
 * necessary.
 *
 * @param user_data The I2C timer context structure
 */
void i2c_master_tick(void* user_data) {
  // Stop the timer to prevent re-entrancy and race conditions
  stop_i2c_timer(user_data);

  i2c_context_t* ctx = &((chip_state_t*)user_data)->i2c_master_context;

  // The core FSM switch driven by the high-level state
  switch (ctx->current_state) {
    case I2C_STATE_IDLE:
      break;
    case I2C_STATE_DONE:
      i2c_handle_done(user_data);
      break;
    case I2C_STATE_ERROR:
      i2c_handle_error(user_data);
      break;
    case I2C_STATE_START_PHASE:
      i2c_handle_start_phase(user_data);
      break;
    case I2C_STATE_ADDRESS_PHASE:
      i2c_handle_address_phase(user_data);
      break;
    case I2C_STATE_TX_DATA_PHASE:
      i2c_handle_tx_data_phase(user_data);
      break;
    case I2C_STATE_WAIT_ACK_PHASE:
      i2c_handle_wait_ack_phase(user_data);
      break;
    case I2C_STATE_RX_DATA_PHASE:
      i2c_handle_rx_data_phase(user_data);
      break;
    case I2C_STATE_SEND_ACK_PHASE:
      i2c_handle_send_ack_phase(user_data);
      break;
    case I2C_STATE_STOP_PHASE:
      i2c_handle_stop_phase(user_data);
      break;
    default:
      i2c_set_error_flag(user_data);
      break;
  }
  // Restart the timer for the next tick
  start_i2c_timer(user_data);
}

/**
 * @brief Initializes the I2C timer context with the SCL and SDA pin numbers
 *
 * This function initializes the I2C timer context with the given SCL and
 * SDA pin numbers. It also sets the initial state of the I2C context to
 * I2C_STATE_IDLE.
 *
 * It must be called once during the chip initialization.
 *
 * @param user_data The I2C timer context structure to initialize
 */
void i2c_timer_init(chip_state_t* user_data) {
  i2c_context_t* ctx = &user_data->i2c_master_context;
  i2c_release_scl(user_data);
  i2c_set_sda(user_data, 1);
  ctx->current_state = I2C_STATE_IDLE;
  const timer_config_t update_timer_config = {
      .callback = i2c_master_tick,
      .user_data = user_data,
  };
  if (user_data->period_nanos == 0) {
    user_data->period_nanos = 833;  // Default 400 kHz (3 ticks per bit)
  }
  user_data->i2c_period_timer = timer_init(&update_timer_config);
  start_i2c_timer(user_data);
}

/**
 * @brief Start an I2C transfer
 *
 * This function starts an I2C transfer to/from a slave device. It takes
 * the slave address, operation type (read/write/combined), transmit buffer,
 * transmit length, receive buffer, and receive length as parameters.
 *
 * It first checks if the I2C bus is busy or not. If the bus is busy, it
 * returns -1. If the bus is idle, it configures the I2C context with the
 * given parameters, resets the finite state machine (FSM) counters, and
 * initiates the FSM.
 *
 * @param user_data The I2C timer context structure
 * @param slave_addr The 7-bit address of the target slave
 * @param op_type The type of operation to perform (read/write/combined)
 * @param tx_buf The buffer containing the data to be transmitted
 * @param tx_len The number of bytes to be transmitted
 * @param rx_buf The buffer where received data will be stored
 * @param rx_len The number of bytes expected to receive
 *
 * @return 0 on success, -1 if the bus is busy
 */
int i2c_start_transfer(chip_state_t* user_data,
                       uint8_t slave_addr,
                       i2c_op_t op_type,
                       const uint8_t* tx_buf,
                       size_t tx_len,
                       uint8_t* rx_buf,
                       size_t rx_len) {
  i2c_context_t* ctx = &user_data->i2c_master_context;

  // let's check if the i2c is busy or not before we start a new transfer
  stop_i2c_timer(user_data);
  if (ctx->current_state != I2C_STATE_IDLE &&
      ctx->current_state != I2C_STATE_DONE &&
      ctx->current_state != I2C_STATE_ERROR) {
    start_i2c_timer(user_data);
    return -1;
  }
  // Configure Context
  ctx->slave_address = slave_addr;
  ctx->operation_type = op_type;
  ctx->tx_buffer = tx_buf;
  ctx->tx_length = tx_len;
  ctx->rx_buffer = rx_buf;
  ctx->rx_length = rx_len;

  // Reset FSM/Counters
  ctx->tx_counter = 0;
  ctx->rx_counter = 0;
  ctx->bit_counter = 0;
  ctx->byte_in_progress = 0;
  ctx->waiting_address_ack = false;
  ctx->error_flag = 0;

  // Initiate the FSM
  ctx->current_phase = I2C_PHASE_TICK_1;
  ctx->current_state = I2C_STATE_START_PHASE;
  start_i2c_timer(user_data);

  return 0;
}