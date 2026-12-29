/*
 * Host-side tests for the RTC Reader chip logic.
 *
 * Fake Wokwi API functions let the tests drive the I2C timer by hand and
 * check bus lines, state transitions, error flags, and time decoding.
 */

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "i2c_master.h"

#define MAX_TIMERS 8

typedef struct {
  void (*callback)(void*);
  void* user_data;
  uint32_t period_micros;
  double period_nanos;
  bool repeat;
  bool active;
} fake_timer_t;

static fake_timer_t timers[MAX_TIMERS];
static timer_t next_timer_id = 1;
static chip_state_t* g_chip;
static uint32_t pin_modes[2];
static uint32_t pin_values[2];
static const char* attr_name_seen;
static bool attr_override_enabled;
static uint32_t attr_override_value;
static bool ack_responses[8];
static int ack_count;
static int ack_index;
static uint8_t slave_data[7];

static fake_timer_t* timer_lookup(timer_t timer) {
  assert(timer >= 1 && timer <= MAX_TIMERS);
  return &timers[timer - 1];
}

/* ---- Fake Wokwi API ---- */

pin_t pin_init(const char* name, uint32_t mode) {
  (void)mode;
  if (strcmp(name, "SCL") == 0) {
    return 0;
  }
  if (strcmp(name, "SDA") == 0) {
    return 1;
  }
  assert(!"unknown pin name");
  return NO_PIN;
}

uint32_t pin_read(pin_t pin) {
  assert(pin == 1);  // The chip reads only SDA.
  assert(g_chip != NULL);
  i2c_context_t* ctx = &g_chip->i2c_master_context;

  if (ctx->current_state == I2C_STATE_WAIT_ACK_PHASE) {
    assert(ctx->current_phase == I2C_PHASE_TICK_3);
    assert(ack_index < ack_count);
    bool ack = ack_responses[ack_index++];
    return ack ? LOW : HIGH;
  }

  if (ctx->current_state == I2C_STATE_RX_DATA_PHASE) {
    assert(ctx->current_phase == I2C_PHASE_TICK_2);
    assert(ctx->rx_counter < sizeof(slave_data));
    assert(ctx->bit_counter < 8);
    uint8_t byte = slave_data[ctx->rx_counter];
    return (byte >> (7 - ctx->bit_counter)) & 0x01;
  }

  assert(!"unexpected SDA read");
  return HIGH;
}

void pin_write(pin_t pin, uint32_t value) {
  assert(pin == 0 || pin == 1);
  pin_values[pin] = (value != 0) ? HIGH : LOW;
}

void pin_mode(pin_t pin, uint32_t value) {
  assert(pin == 0 || pin == 1);
  pin_modes[pin] = value;
}

uint32_t attr_init(const char* name, uint32_t default_value) {
  attr_name_seen = name;
  return attr_override_enabled ? attr_override_value : default_value;
}

timer_t timer_init(const timer_config_t* config) {
  assert(config != NULL);
  assert(config->callback != NULL);
  timer_t id = next_timer_id++;
  assert(id <= MAX_TIMERS);
  fake_timer_t* timer = timer_lookup(id);
  timer->callback = config->callback;
  timer->user_data = config->user_data;
  return id;
}

void timer_start(const timer_t timer, uint32_t micros, bool repeat) {
  fake_timer_t* entry = timer_lookup(timer);
  entry->period_micros = micros;
  entry->repeat = repeat;
  entry->active = true;
}

void timer_start_ns_d(const timer_t timer, double nanos, bool repeat) {
  fake_timer_t* entry = timer_lookup(timer);
  entry->period_nanos = nanos;
  entry->repeat = repeat;
  entry->active = true;
}

void timer_stop(const timer_t timer) {
  timer_lookup(timer)->active = false;
}

double get_sim_nanos_d(void) {
  return 0.0;
}

/* ---- Test helpers ---- */

static void reset_fakes(void) {
  memset(timers, 0, sizeof(timers));
  next_timer_id = 1;
  g_chip = NULL;
  pin_modes[0] = pin_modes[1] = INPUT;
  pin_values[0] = pin_values[1] = LOW;
  attr_name_seen = NULL;
  attr_override_enabled = false;
  attr_override_value = 0;
  memset(ack_responses, 0, sizeof(ack_responses));
  ack_count = 0;
  ack_index = 0;
  memset(slave_data, 0, sizeof(slave_data));
}

static void start_chip(void) {
  chip_init();
  assert(timers[0].callback != NULL);
  assert(timers[1].callback != NULL);
  g_chip = (chip_state_t*)timers[0].user_data;
  assert(g_chip != NULL);
  assert(g_chip == (chip_state_t*)timers[1].user_data);
}

static void set_acks(const bool* values, int count) {
  assert(count > 0);
  assert(count <= (int)(sizeof(ack_responses) / sizeof(ack_responses[0])));
  memcpy(ack_responses, values, sizeof(bool) * (size_t)count);
  ack_count = count;
  ack_index = 0;
}

static int line_level(int pin) {
  assert(pin == 0 || pin == 1);
  if (pin_modes[pin] == INPUT || pin_modes[pin] == INPUT_PULLUP) {
    return HIGH;
  }
  if (pin_modes[pin] == OUTPUT) {
    return pin_values[pin] == HIGH ? HIGH : LOW;
  }
  assert(!"unexpected pin mode");
  return HIGH;
}

static void run_until_state(i2c_state_t target, int max_ticks) {
  for (int i = 0; i < max_ticks; i++) {
    if (g_chip->i2c_master_context.current_state == target) {
      return;
    }
    timers[0].callback(timers[0].user_data);
  }
  assert(!"target state not reached");
}

static uint64_t expected_period_nanos(uint32_t freq_khz) {
  return 1000000000ULL / (3ULL * freq_khz * 1000ULL);
}

/* ---- Tests ---- */

static void test_frequency_attribute(void) {
  reset_fakes();
  start_chip();
  assert(attr_name_seen != NULL);
  assert(strcmp(attr_name_seen, "i2c_freq") == 0);
  assert(g_chip->i2c_frequency == 400);
  assert(g_chip->period_nanos == expected_period_nanos(400));
  assert(timers[0].period_nanos == (double)g_chip->period_nanos);
  assert(timers[0].repeat);
  assert(timers[1].period_micros == 5000000U);
  assert(timers[1].repeat);

  reset_fakes();
  attr_override_enabled = true;
  attr_override_value = 201;
  start_chip();
  assert(g_chip->i2c_frequency == 201);
  assert(g_chip->period_nanos == expected_period_nanos(201));
  assert(timers[0].period_nanos == (double)g_chip->period_nanos);

  reset_fakes();
  attr_override_enabled = true;
  attr_override_value = 1;
  start_chip();
  assert(g_chip->i2c_frequency == 1);
  assert(g_chip->period_nanos == expected_period_nanos(1));

  reset_fakes();
  attr_override_enabled = true;
  attr_override_value = 0;
  start_chip();
  assert(g_chip->i2c_frequency == 1);
  assert(g_chip->period_nanos == expected_period_nanos(1));

  reset_fakes();
  attr_override_enabled = true;
  attr_override_value = 5000;
  start_chip();
  assert(g_chip->i2c_frequency == 400);
  assert(g_chip->period_nanos == expected_period_nanos(400));
}

static void assert_stop_and_error(uint8_t expected_error) {
  i2c_context_t* ctx = &g_chip->i2c_master_context;

  assert(ctx->current_state == I2C_STATE_STOP_PHASE);
  assert(ctx->current_phase == I2C_PHASE_TICK_1);
  assert(ctx->error_flag == expected_error);
  assert(line_level(0) == LOW && line_level(1) == HIGH);

  timers[0].callback(timers[0].user_data);  // STOP T1: SDA low, SCL low.
  assert(ctx->current_phase == I2C_PHASE_TICK_2);
  assert(line_level(0) == LOW && line_level(1) == LOW);

  timers[0].callback(timers[0].user_data);  // STOP T2: release SCL high.
  assert(ctx->current_phase == I2C_PHASE_TICK_3);
  assert(line_level(0) == HIGH && line_level(1) == LOW);

  timers[0].callback(timers[0].user_data);  // STOP T3: release SDA high.
  assert(ctx->current_state == I2C_STATE_ERROR);
  assert(ctx->current_phase == I2C_PHASE_TICK_1);
  assert(line_level(0) == HIGH && line_level(1) == HIGH);

  timers[0].callback(timers[0].user_data);  // ERROR handler keeps bus idle.
  assert(line_level(0) == HIGH && line_level(1) == HIGH);
}

static void test_address_nack(void) {
  reset_fakes();
  const bool acks[] = {false};
  set_acks(acks, 1);
  start_chip();
  run_until_state(I2C_STATE_STOP_PHASE, 200);
  assert(ack_index == 1);
  assert_stop_and_error(I2C_ERROR_NACK_ADDRESS);
}

static void test_data_nack(void) {
  reset_fakes();
  const bool acks[] = {true, false};
  set_acks(acks, 2);
  start_chip();
  run_until_state(I2C_STATE_STOP_PHASE, 200);
  assert(ack_index == 2);
  assert_stop_and_error(I2C_ERROR_NACK_DATA);
}

static void test_successful_read(void) {
  reset_fakes();
  const bool acks[] = {true, true, true};
  const uint8_t time_bytes[7] = {0x09, 0x42, 0x15, 0x05,
                                 0x24, 0x11, 0x23};
  assert(sizeof(rtc_time_t) == sizeof(time_bytes));
  set_acks(acks, 3);
  memcpy(slave_data, time_bytes, sizeof(slave_data));
  start_chip();
  run_until_state(I2C_STATE_DONE, 400);

  i2c_context_t* ctx = &g_chip->i2c_master_context;
  assert(ack_index == 3);
  assert(ctx->error_flag == 0);
  assert(memcmp(&g_chip->current_time, time_bytes, sizeof(time_bytes)) == 0);
  assert(line_level(0) == HIGH && line_level(1) == HIGH);

  // Advance one tick so the DONE handler runs and must keep the bus idle.
  timers[0].callback(timers[0].user_data);
  assert(line_level(0) == HIGH && line_level(1) == HIGH);

  // The poll timer prints the decoded time and starts the next transfer.
  timers[1].callback(timers[1].user_data);
  assert(ctx->current_state == I2C_STATE_START_PHASE);
}

static void test_decode_hours(void) {
  assert(rtc_decode_hours(0x00) == 0);
  assert(rtc_decode_hours(0x09) == 9);
  assert(rtc_decode_hours(0x15) == 15);
  assert(rtc_decode_hours(0x23) == 23);
  assert(rtc_decode_hours(0x49) == 9);   // 12-hour mode, 9 AM.
  assert(rtc_decode_hours(0x69) == 21);  // 12-hour mode, 9 PM.
  assert(rtc_decode_hours(0x52) == 0);   // 12-hour mode, 12 AM.
  assert(rtc_decode_hours(0x72) == 12);  // 12-hour mode, 12 PM.
  assert(rtc_decode_hours(0x51) == 11);  // 12-hour mode, 11 AM.
  assert(rtc_decode_hours(0x71) == 23);  // 12-hour mode, 11 PM.
}

static void test_error_recovery(void) {
  reset_fakes();
  start_chip();
  i2c_context_t* ctx = &g_chip->i2c_master_context;
  ctx->current_state = I2C_STATE_ERROR;
  ctx->error_flag = I2C_ERROR_NACK_ADDRESS;

  // The poll timer prints the error and starts a new transfer.
  timers[1].callback(timers[1].user_data);
  assert(ctx->current_state == I2C_STATE_START_PHASE);
  assert(ctx->error_flag == 0);
}

int main(void) {
  test_frequency_attribute();
  test_address_nack();
  test_data_nack();
  test_successful_read();
  test_decode_hours();
  test_error_recovery();
  printf("host tests passed\n");
  return 0;
}
