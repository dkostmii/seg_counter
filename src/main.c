#include <avr/io.h>
#include <util/delay.h>
#include <avr/interrupt.h>

// Define SN74HC595N pins on Port D
#define DATA_PIN    PD4 // DS (Serial Data)
#define LATCH_PIN   PD5 // RCLK (Storage Register Clock)
#define CLOCK_PIN   PD6 // SRCLK (Shift Register Clock)

// Define digit pins for 5643AS-1
#define DIG1        PB0
#define DIG2        PB1
#define DIG3        PB2
#define DIG4        PB3

#define SECONDS_IN_DAY 86400

ISR (INT0_vect);
void handle_edit_mode(uint8_t minutes, uint8_t seconds, uint8_t tick);
void handle_normal_mode(uint8_t minutes, uint8_t seconds, uint8_t tick);
void clear_digit(void);
void write_digit(uint8_t digit, uint8_t dp);
void update_output(uint8_t data);
void shift_out(uint8_t val);


volatile uint8_t dig_selected = 0;
volatile uint8_t edit_mode = 0;

int main(void) {
  // NOTE: PD2 is used for INT0 now
  // DDRD &= ~(1 << DDD2);

  // Enable internal pull-up
  // PORTD |= (1 << PORTD2);

  // // Configure INT0 trigger sense
  // // Trigger INT0 on falling edge (set ISC01 bit to 1 and ISC00 bit to 0)
  // EICRA |= (1 << ISC01);
  // EICRA &= ~(1 << ISC00);
  //
  // // Enable INT0 in the External Interrupt Mask Register
  // EIMSK = (1 << INT0);
  //
  // // Enable Global Interrupts
  // sei();

  // Set SN74HC595N pints to output
  DDRD |= (1 << DATA_PIN) | (1 << LATCH_PIN) | (1 << CLOCK_PIN);

  // Set DIG pins to output
  DDRB |= (1 << DIG1) | (1 << DIG2) | (1 << DIG3) | (1 << DIG4);

  uint8_t minutes = 0;
  uint8_t seconds = 0;
  uint8_t tick = 0;

  while (1) {
    tick ^= 0b1;

    if (edit_mode & 0b1) {
      handle_edit_mode(minutes, seconds, tick);
    } else {
      seconds++;

      if (seconds >= 60) {
        seconds = 0;
        minutes++;
      }

      if (minutes >= 60) {
        minutes = 0;
      }

      handle_normal_mode(minutes, seconds, tick);
    }
  }

  return 0;
}

ISR (INT0_vect) {
  edit_mode ^= 0b1;
}

void handle_edit_mode(uint8_t min, uint8_t sec, uint8_t tick) {
  uint8_t digits[4];
  digits[0] = min / 10;
  digits[1] = min % 10;
  digits[2] = sec / 10;
  digits[3] = sec % 10;

  // Run multiplexing for ~500ms (62 frames * 8ms ≈ 500ms)
  for (uint16_t refresh = 0; refresh < 62; refresh++) {
    for (int i = 0; i < 4; i++) {

      // BLINK LOGIC:
      // If this is the selected digit AND tick is even, skip drawing it
      if (i == dig_selected && (tick % 2 == 0)) {
        PORTB = 0xFF; // Ensure digit is off
        _delay_ms(2); // Keep timing consistent
        continue;
      }

      // 1. Send segment data
      write_digit(digits[i], 0);

      // 2. Select digit (PB0-PB3)
      PORTB = ~(1 << i);

      // 3. POV Delay
      _delay_ms(2);

      // 4. Ghosting prevention
      PORTB = 0xFF;
    }
  }
}

void handle_normal_mode(uint8_t min, uint8_t sec, uint8_t tick) {
  uint8_t digits[4];
  digits[0] = min / 10; // Tens of minutes
  digits[1] = min % 10; // Ones of minutes
  digits[2] = sec / 10; // Tens of seconds
  digits[3] = sec % 10; // Ones of seconds

  // Multiplexing cycle takes: 4 digits * 2ms delay = 8ms per frame.
  // To show this for 1 second (1000ms), repeat ~125 times.
  for (uint16_t refresh = 0; refresh < 125; refresh++) {
    for (int i = 0; i < 4; i++) {
      // 1. Send segment data
      write_digit(digits[i], tick);

      // 2. Select digit (PB0-PB3)
      PORTB = ~(1 << i);

      // 3. Small delay for brightness
      _delay_ms(2);

      // 4. Ghosting prevention
      PORTB = 0xFF;
    }
  }
}


void clear_digit(void) {
  update_output(0b00000000);
}

void write_digit(uint8_t digit, uint8_t dp) {
  if (digit > 9) {
    digit = 0;
  }

  if (dp > 0) {
    dp = 0b1;
  }

  switch (digit) {
    case 0:
      update_output(0b11111100 | dp);

      break;
    case 1:
      update_output(0b01100000 | dp);

      break;
    case 2:
      update_output(0b11011010 | dp);

      break;
    case 3:
      update_output(0b11110010 | dp);

      break;
    case 4:
      update_output(0b01100110 | dp);

      break;
    case 5:
      update_output(0b10110110 | dp);

      break;
    case 6:
      update_output(0b10111110 | dp);

      break;
    case 7:
      update_output(0b11100000 | dp);

      break;
    case 8:
      update_output(0b11111110 | dp);

      break;
    case 9:
      update_output(0b11110110 | dp);

      break;
    default:
      clear_digit();

      break;
  }
}

void update_output(uint8_t data) {
  // 1. Pull Latch Low
  PORTD &= ~(1 << LATCH_PIN);

  // 2. Shift the bits out
  shift_out(data);

  // 3. Pull Latch High to update physical outputs (Q0-Q7)
  PORTD |= (1 << LATCH_PIN);
}

void shift_out(uint8_t val) {
  for (uint8_t i = 0; i < 8; i++) {
    // Set DATA_PIN high or low based on the least significant bit (LSBFIRST)
    if (val & (1 << i)) {
      PORTD |= (1 << DATA_PIN);
    } else {
      PORTD &= ~(1 << DATA_PIN);
    }

    // Pulse the CLOCK_PIN (SRCLK)
    PORTD |= (1 << CLOCK_PIN);
    PORTD &= ~(1 << CLOCK_PIN);
  }
}