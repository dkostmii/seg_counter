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

void handle_edit_mode(uint8_t blink_on);
void handle_normal_mode(uint8_t hr, uint8_t min, uint8_t tick);
void clear_digit(void);
void write_digit(uint8_t digit, uint8_t dp);
void update_output(uint8_t data);
void shift_out(uint8_t val);

volatile uint32_t system_millis = 0;
volatile uint32_t last_tick_time = 0;
volatile uint8_t edit_mode = 0;
volatile uint8_t dig_selected = 0;
volatile uint8_t digits[4] = {0, 0, 0, 0};
volatile uint8_t hours = 0;
volatile uint8_t minutes = 0;
volatile uint8_t seconds = 0;

uint32_t get_millis(void) {
  uint32_t ms;
  uint8_t sreg = SREG;
  cli();
  ms = system_millis;
  SREG = sreg;
  return ms;
}

int main(void) {
  // Configure PD2 (INT0) and PD3 (INT1) as inputs
  DDRD &= ~((1 << DDD2) | (1 << DDD3));

  // Enable internal pull-ups for PD2 and PD3
  PORTD |= (1 << PORTD2) | (1 << PORTD3);

  // Configure INT0 and INT1 trigger sense to "Any logical change"
  EICRA &= ~((1 << ISC01) | (1 << ISC11));
  EICRA |= (1 << ISC00) | (1 << ISC10);

  // Enable INT0 and INT1 in the External Interrupt Mask Register
  EIMSK |= (1 << INT0) | (1 << INT1);

  // Configure Timer0 in CTC mode for 1ms system tick
  TCCR0A = (1 << WGM01); // CTC mode
  TCCR0B = (1 << CS01) | (1 << CS00); // Prescaler 64
  OCR0A = 249; // 1ms tick limit (16MHz / 64 / 1000 - 1)
  TIMSK0 |= (1 << OCIE0A); // Enable compare match interrupt

  // Enable Global Interrupts
  sei();

  // Set SN74HC595N pins to output
  DDRD |= (1 << DATA_PIN) | (1 << LATCH_PIN) | (1 << CLOCK_PIN);

  // Set DIG pins to output
  DDRB |= (1 << DIG1) | (1 << DIG2) | (1 << DIG3) | (1 << DIG4);

  uint8_t tick = 0;

  while (1) {
    if (edit_mode & 0b1) {
      uint32_t now = get_millis();
      uint8_t blink_on = (now / 250) % 2;
      handle_edit_mode(blink_on);
    } else {
      uint32_t now = get_millis();
      if (now - last_tick_time >= 1000) {
        last_tick_time += 1000;
        tick ^= 1;

        seconds++;
        if (seconds >= 60) {
          seconds = 0;
          minutes++;
          if (minutes >= 60) {
            minutes = 0;
            hours++;
            if (hours >= 24) {
              hours = 0;
            }
          }
        }
      }
      handle_normal_mode(hours, minutes, tick);
    }
  }

  return 0;
}

ISR(TIMER0_COMPA_vect) {
  system_millis++;
}

volatile uint32_t int0_press_start = 0;

ISR(INT0_vect) {
  if (!(PIND & (1 << PIND2))) {
    // Falling edge: Button pressed
    int0_press_start = system_millis;
  } else {
    // Rising edge: Button released
    uint32_t duration = system_millis - int0_press_start;
    if (duration >= 50) { // Debounce check
      if (duration >= 600) {
        // Long Press: Toggle edit mode
        if (edit_mode) {
          // Exit edit mode: sync digits back to minutes/seconds
          hours = digits[0] * 10 + digits[1];
          minutes = digits[2] * 10 + digits[3];
          edit_mode = 0;
          last_tick_time = system_millis; // Prevent catch-up jump in clock time
        } else {
          // Enter edit mode: copy current time to digits
          digits[0] = hours / 10;
          digits[1] = hours % 10;
          digits[2] = minutes / 10;
          digits[3] = minutes % 10;
          dig_selected = 0;
          edit_mode = 1;
        }
      } else {
        // Short Press: Increment digit if in edit mode
        if (edit_mode) {
          digits[dig_selected]++;
          if (dig_selected == 0) { // Tens of hours
            if (digits[0] == 2 && digits[1] >= 4) digits[0] = 0;
            if (digits[0] >= 3) digits[0] = 0;
          } else if (dig_selected == 1) { // Ones of hours
            if (digits[0] == 2 && digits[1] >= 4) digits[1] = 0;
            if (digits[1] >= 10) digits[1] = 0;
          } else if (dig_selected == 2) { // Tens of minutes
            if (digits[2] >= 6) digits[2] = 0;
          } else if (dig_selected == 3) { // Ones of minutes
            if (digits[3] >= 10) digits[3] = 0;
          }
        }
      }
    }
  }
}

volatile uint32_t int1_press_start = 0;

ISR(INT1_vect) {
  if (!(PIND & (1 << PIND3))) {
    // Falling edge: Button pressed
    int1_press_start = system_millis;
  } else {
    // Rising edge: Button released
    uint32_t duration = system_millis - int1_press_start;
    if (duration >= 50) { // Debounce
      if (edit_mode) {
        // Cycle active digit: 0 -> 1 -> 2 -> 3 -> 0
        dig_selected = (dig_selected + 1) % 4;
      }
    }
  }
}

void handle_edit_mode(uint8_t blink_on) {
  for (int i = 0; i < 4; i++) {
    // BLINK LOGIC:
    // If this is the selected digit AND blink is OFF, skip drawing it
    if (i == dig_selected && !blink_on) {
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

void handle_normal_mode(uint8_t hr, uint8_t min, uint8_t tick) {
  uint8_t digits_to_show[4];
  digits_to_show[0] = hr / 10;
  digits_to_show[1] = hr % 10;
  digits_to_show[2] = min / 10;
  digits_to_show[3] = min % 10;

  for (int i = 0; i < 4; i++) {
    // 1. Send segment data
    write_digit(digits_to_show[i], tick);

    // 2. Select digit (PB0-PB3)
    PORTB = ~(1 << i);

    // 3. POV Delay
    _delay_ms(2);

    // 4. Ghosting prevention
    PORTB = 0xFF;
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