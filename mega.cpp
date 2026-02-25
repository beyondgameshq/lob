#include <FastLED.h>

//----------------------------------------------------------------------------------------
// 442 Football Park – LOB Game Controller (Arduino Mega 2560 Rev3)
// Multi-Strip WS2812B Class-Based System
//----------------------------------------------------------------------------------------
#define SERIAL_BAUD_RATE 115200
#define BRIGHTNESS 100
#define HIT_DEBOUNCE_MS 600
//----------------------------------------------------------------------------------------
// Pin and LED Configuration
//----------------------------------------------------------------------------------------
const int LED_PINS[8] = {23, 25, 27, 29, 31, 33, 35, 37};
const int SENSOR_PINS[8] = {22, 24, 26, 28, 30, 32, 34, 36};
const int NUM_LEDS[8] = {70, 48, 48, 48, 48, 48, 48, 48};
const int SCORES[8] = {10, 15, 25, 15, 25, 25, 25, 25};

#define MAX_LEDS 100
CRGB leds[8][MAX_LEDS];

// Door control
#define DOOR_PIN 21
bool doorOpen = false;
unsigned long doorOpenTime = 0;
#define DOOR_OPEN_MS 3000UL

//----------------------------------------------------------------------------------------
// Global Variables
//----------------------------------------------------------------------------------------
enum GameState { IDLE, ACTIVE, ENDING };

GameState gameState = IDLE;
bool acceptScores = false; // ← NEW: Score gate (prevents buffering race)
unsigned long lastHitTime[8] = {0};

// Animation state variables
bool animationActive = false;
unsigned long animationStart = 0;
int animationDuration = 0;
float animationCycles = 0;
CRGB animationColor = CRGB::Black;
int animationTargetIndex = -1;

// Forward declaration
void startAnimation(CRGB color, int durationMs, float cycles,
                    int targetIndex = -1);
void updateAnimation();

//----------------------------------------------------------------------------------------
// Target Class
//----------------------------------------------------------------------------------------
class Target {
public:
  int id, ledPin, numLeds, sensorPin, score;
  bool triggered;
  CRGB *leds;

  void begin(int index, int pin, int count, int sensor, int sc, CRGB *buffer) {
    id = index;
    ledPin = pin;
    numLeds = count;
    sensorPin = sensor;
    score = sc;
    triggered = false;
    leds = buffer;
    pinMode(sensorPin, INPUT_PULLUP);

    switch (index) {
    case 0:
      FastLED.addLeds<WS2812B, 23, BRG>(leds, count);
      break;
    case 1:
      FastLED.addLeds<WS2812B, 25, BRG>(leds, count);
      break;
    case 2:
      FastLED.addLeds<WS2812B, 27, BRG>(leds, count);
      break;
    case 3:
      FastLED.addLeds<WS2812B, 29, BRG>(leds, count);
      break;
    case 4:
      FastLED.addLeds<WS2812B, 31, BRG>(leds, count);
      break;
    case 5:
      FastLED.addLeds<WS2812B, 33, BRG>(leds, count);
      break;
    case 6:
      FastLED.addLeds<WS2812B, 35, BRG>(leds, count);
      break;
    case 7:
      FastLED.addLeds<WS2812B, 37, BRG>(leds, count);
      break;
    }
    FastLED.setCorrection(TypicalLEDStrip);
  }

  void setColor(CRGB color) {
    for (int i = 0; i < numLeds; i++)
      leds[i] = color;
    FastLED.show();
  }

  void update() {
    if (gameState != ACTIVE)
      return;

    bool current = (digitalRead(sensorPin) == LOW);
    if (current && !triggered) {
      triggered = true;
      handleHit();
    } else if (!current && triggered) {
      triggered = false;
    }
  }

  void handleHit() {
    // DEFENSE LAYER 1: Check acceptScores flag (prevents Serial buffer race)
    if (!acceptScores)
      return;

    // DEFENSE LAYER 2: Check game state
    if (gameState != ACTIVE)
      return;

    unsigned long now = millis();
    if (now - lastHitTime[id] < HIT_DEBOUNCE_MS)
      return;
    lastHitTime[id] = now;

    // DEFENSE LAYER 3: Re-check both flags before Serial operations
    if (!acceptScores)
      return;
    if (gameState != ACTIVE)
      return;

    // NOW safe to send score (both flags verified)
    Serial.print("SCORE:");
    Serial.println(score);

    // DEFENSE LAYER 4: Final check before animation
    if (gameState != ACTIVE)
      return;

    startAnimation(CRGB::Green, 1000, 3, id);
  }
};

//----------------------------------------------------------------------------------------
Target targets[8];
//----------------------------------------------------------------------------------------
// Led Control Functions
//----------------------------------------------------------------------------------------
void turnOnAllTargets(CRGB color) {
  for (int i = 0; i < 8; i++)
    targets[i].setColor(color);
}

void turnOffAllTargets() {
  for (int i = 0; i < 8; i++)
    targets[i].setColor(CRGB::Black);
}

//----------------------------------------------------------------------------------------
// Non-Blocking Breathing Animation
//----------------------------------------------------------------------------------------
void startAnimation(CRGB color, int durationMs, float cycles, int targetIndex) {
  if (gameState == ENDING && color != CRGB::Red)
    return;

  animationActive = true;
  animationStart = millis();
  animationDuration = durationMs;
  animationCycles = cycles;
  animationColor = color;
  animationTargetIndex = targetIndex;
}

void updateAnimation() {
  if (!animationActive)
    return;

  unsigned long elapsed = millis() - animationStart;

  if (elapsed >= (unsigned long)animationDuration) {
    animationActive = false;
    FastLED.setBrightness(BRIGHTNESS);

    if (animationTargetIndex >= 0 && gameState == ACTIVE) {
      targets[animationTargetIndex].setColor(CRGB::White);
    }
    return;
  }

  const uint8_t minBright = 40;
  const uint8_t maxBright = 255;

  float progress = (float)elapsed / animationDuration;
  float wave = (sin(progress * PI * 2 * animationCycles) + 1.0) / 2.0;
  uint8_t level = minBright + wave * (maxBright - minBright);

  if (animationTargetIndex == -1) {
    FastLED.setBrightness(level);
    for (int i = 0; i < 8; i++)
      for (int p = 0; p < NUM_LEDS[i]; p++)
        leds[i][p] = animationColor;
  } else {
    CRGB c;
    c.r = (animationColor.r * level) / 255;
    c.g = (animationColor.g * level) / 255;
    c.b = (animationColor.b * level) / 255;

    for (int p = 0; p < NUM_LEDS[animationTargetIndex]; p++)
      leds[animationTargetIndex][p] = c;
  }

  FastLED.show();
}

//----------------------------------------------------------------------------------------
// Game Control Functions
//----------------------------------------------------------------------------------------
void startGameFunction() {
  gameState = ACTIVE;
  acceptScores = true; // ← Enable score acceptance
  turnOnAllTargets(CRGB::White);
  Serial.println("Game started");
}

void stopGameFunction() {
  // CRITICAL SEQUENCE - DO NOT REORDER:

  // 1. Block all new scores IMMEDIATELY
  acceptScores = false;
  gameState = ENDING;

  // 2. Drain any already-buffered SCORE lines from TX buffer
  Serial.flush();

  // 3. Send END marker
  Serial.println("END");

  // 4. Ensure END is physically transmitted before continuing
  //    (Guarantees JS receives END after all scores, not just queued after)
  Serial.flush();

  // 5. Clean up game state
  animationActive = false;

  for (int i = 0; i < 8; i++) {
    targets[i].triggered = true; // Lock sensors
  }

  // 6. Visual feedback (red flash)
  for (int i = 0; i < 8; i++) {
    for (int p = 0; p < NUM_LEDS[i]; p++) {
      leds[i][p] = CRGB::Red;
    }
  }
  FastLED.show();
  delay(300);
  turnOffAllTargets();

  // 7. Return to IDLE
  gameState = IDLE;
}

//----------------------------------------------------------------------------------------
// Door Control
//----------------------------------------------------------------------------------------
void openDoorFor10Sec() {
  digitalWrite(DOOR_PIN, HIGH);
  doorOpen = true;
  doorOpenTime = millis();
  Serial.println("Door opened for 10 seconds");
}

//----------------------------------------------------------------------------------------
// Setup
//----------------------------------------------------------------------------------------
void setup() {
  Serial.begin(SERIAL_BAUD_RATE);
  FastLED.setBrightness(BRIGHTNESS);

  pinMode(DOOR_PIN, OUTPUT);
  digitalWrite(DOOR_PIN, LOW);

  for (int i = 0; i < 8; i++)
    targets[i].begin(i, LED_PINS[i], NUM_LEDS[i], SENSOR_PINS[i], SCORES[i],
                     leds[i]);

  turnOffAllTargets();
  Serial.println("Lob Game is Ready ");
  Serial.println("Type 'help' for commands.");
}

//----------------------------------------------------------------------------------------
// Help Command
//----------------------------------------------------------------------------------------
void help() {
  Serial.println(" --------------------------------");
  Serial.println(" Available Commands:");
  Serial.println(" START or startGame - Start the game");
  Serial.println(" END or stopGame - End the game (smooth red fade)");
  Serial.println(" RED / GREEN / WHITE / OFF - Set all LEDs or turn off");
  Serial.println(
      " BREATH_RED / BREATH_GREEN / BREATH_WHITE - Short breathing effect");
  Serial.println(" OPENDOOR   - Open door for 10 seconds");
  Serial.println(" --------------------------------");
}

//----------------------------------------------------------------------------------------
// Serial Command Handler
//----------------------------------------------------------------------------------------
void handleSerial() {
  static String input = "";

  while (Serial.available()) {
    char c = Serial.read();

    if (c == '\n') {
      input.trim();

      if (input == "END") {
        stopGameFunction();
      } else if (input == "START") {
        startGameFunction();
      } else if (input == "OPENDOOR") {
        openDoorFor10Sec();
      }

      input = "";
    } else if (c != '\r') {
      input += c;
    }
  }
}

//----------------------------------------------------------------------------------------
// Main Loop
//----------------------------------------------------------------------------------------
void loop() {
  handleSerial();
  updateAnimation();

  if (gameState == ACTIVE) {
    for (int i = 0; i < 8; i++) {
      targets[i].update();
    }
  }

  if (doorOpen && millis() - doorOpenTime >= DOOR_OPEN_MS) {
    digitalWrite(DOOR_PIN, LOW);
    doorOpen = false;
    Serial.println("Door closed");
  }
}