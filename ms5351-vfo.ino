/*
Parts used:
  - Black Pill STM32F411CE
  - MS5351M I2C
  - OLED SSD1306 128x64 I2C
  - Encoder with push button:
      S1  -> PB12
      S2  -> PB13
      KEY -> PB14

  I2C:
      SCL -> PB6
      SDA -> PB7

Libraries:
- Etherkit SI5351
- Adafruit SSD1306
*/

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <si5351.h>

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
Si5351 si5351;

#define SI5351_XTAL_CORRECTION 13900

#define ENC_A PB12
#define ENC_B PB13
#define ENC_KEY PB14

volatile int8_t encoderDelta = 0;

uint32_t frequency = 10000000UL;
const uint32_t MIN_FREQ = 1000000UL;
const uint32_t MAX_FREQ = 30000000UL;

// Frequency steps: 1Hz,10Hz,100Hz,1k,10k,100k,1M
const uint32_t steps[] = {
  1UL,
  10UL,
  100UL,
  1000UL,
  10000UL,
  100000UL,
  1000000UL
};

uint8_t cursorPos = 5; // Set cursor on hundreds kHz

bool lastButtonState = HIGH;
uint32_t lastButtonTime = 0;

void encoderISR() {
  static uint8_t lastState = 0;
  static int8_t encSteps = 0;

  uint8_t a = digitalRead(ENC_A);
  uint8_t b = digitalRead(ENC_B);

  uint8_t currentState = (a << 1) | b;
  uint8_t transition = (lastState << 2) | currentState;

  switch (transition) {
    // CW
    case 0b0001:
    case 0b0111:
    case 0b1110:
    case 0b1000:
      encSteps--;
      break;

    // CCW
    case 0b0010:
    case 0b0100:
    case 0b1101:
    case 0b1011:
      encSteps++;
      break;
  }

  if (encSteps >= 4) {
    encoderDelta++;
    encSteps = 0;
  }
  else if (encSteps <= -4) {
    encoderDelta--;
    encSteps = 0;
  }

  lastState = currentState;
}

void setFrequency(uint32_t freq) {
  uint64_t freq_hz_x100 = (uint64_t)freq * 100ULL;

  si5351.set_freq(freq_hz_x100, SI5351_CLK1);
}

String formatFrequency(uint32_t freq) {
  char buf[16];

  uint32_t mhz = freq / 1000000UL;
  uint32_t khz = (freq / 1000UL) % 1000UL;
  uint32_t hz  = freq % 1000UL;

  sprintf(buf, "%2lu.%03lu.%03lu", mhz, khz, hz);

  return String(buf);
}

void drawDisplay() {
  display.clearDisplay();
  String freqStr = formatFrequency(frequency);
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(2);

  int16_t x1, y1;
  uint16_t w, h;

  display.getTextBounds(freqStr, 0, 0, &x1, &y1, &w, &h);

  int x = (SCREEN_WIDTH - w) / 2;
  int y = 18;

  display.setCursor(x, y);
  display.print(freqStr);

  // Digit index in string
  // "MM.KKK.HHH"
  //
  // 0 1 2 3 4 5 6 7 8 9

  int charIndex;

  switch (cursorPos) {
    case 0: charIndex = 9; break; // 1 Hz
    case 1: charIndex = 8;  break; // 10 Hz
    case 2: charIndex = 7;  break; // 100 Hz

    case 3: charIndex = 5;  break; // 1 kHz
    case 4: charIndex = 4;  break; // 10 kHz
    case 5: charIndex = 3;  break; // 100 kHz

    case 6: charIndex = 1;  break; // 1 MHz
    case 7: charIndex = 0;  break; // 10 MHz

    default: charIndex = 9; break;
  }

  String leftPart = freqStr.substring(0, charIndex);

  int16_t tx, ty;
  uint16_t tw, th;

  display.getTextBounds(leftPart, 0, 0, &tx, &ty, &tw, &th);
  String digitStr = freqStr.substring(charIndex, charIndex + 1);

  uint16_t dw, dh;

  display.getTextBounds(digitStr, 0, 0, &tx, &ty, &dw, &dh);

  int cursorX = x + tw;

  display.fillRect(cursorX, y + 20, dw, 3, SSD1306_WHITE);

  display.display();
}

void setup() {
  Wire.setSCL(PB6);
  Wire.setSDA(PB7);
  Wire.begin();

  display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  display.clearDisplay();
  display.display();

  pinMode(ENC_A, INPUT_PULLUP);
  pinMode(ENC_B, INPUT_PULLUP);
  pinMode(ENC_KEY, INPUT_PULLUP);

  attachInterrupt(digitalPinToInterrupt(ENC_A), encoderISR, CHANGE);
  attachInterrupt(digitalPinToInterrupt(ENC_B), encoderISR, CHANGE);

  si5351.init(SI5351_CRYSTAL_LOAD_8PF, 0, 0);
  si5351.output_enable(SI5351_CLK0, 0);
  si5351.output_enable(SI5351_CLK2, 0);
  si5351.set_correction(SI5351_XTAL_CORRECTION, SI5351_PLL_INPUT_XO); // Set frequency correction
  si5351.drive_strength(SI5351_CLK1, SI5351_DRIVE_8MA);

  setFrequency(frequency);

  drawDisplay();
}

void loop() {
  noInterrupts();
  int8_t delta = encoderDelta;
  encoderDelta = 0;
  interrupts();

  if (delta != 0) {
    uint32_t step = steps[cursorPos];

    if (delta > 0) {
      if (frequency + step <= MAX_FREQ)
        frequency += step;
    } else {
      if (frequency >= MIN_FREQ + step)
        frequency -= step;
    }

    setFrequency(frequency);
    drawDisplay();
  }

  bool btn = digitalRead(ENC_KEY);

  if (btn == LOW && lastButtonState == HIGH) {
    if (millis() - lastButtonTime > 200) {
      lastButtonTime = millis();
      if (cursorPos < 6){
        cursorPos++;
      } else {
        cursorPos = 0;
      }
      drawDisplay();
    }
  }

  lastButtonState = btn;
}
