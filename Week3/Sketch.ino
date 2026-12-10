#include <Keypad.h>
#include <Servo.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <EEPROM.h>
#include <avr/wdt.h>

// ---------- Settings ----------
const byte PIN_LEN = 6;
const char DEFAULT_PIN[] = "123456";           // used only on first boot
const byte MAX_ATTEMPTS = 3;
const unsigned long RELOCK_MS = 5000;
const unsigned long BASE_LOCKOUT_MS = 30000UL; // doubles each lockout
const byte MAX_LOCKOUT_LEVEL = 4;              // 30s, 60s, 120s, 240s, 480s
const unsigned long ENTRY_TIMEOUT_MS = 10000;
const int SERVO_LOCKED = 0;
const int SERVO_UNLOCKED = 90;
const bool SHOW_DIGITS = false;                // false = show * only
const bool USE_WATCHDOG = true;

// ---------- Pins ----------
const byte SERVO_PIN = 10;
const byte RED_LED = 11;
const byte GREEN_LED = 12;
const byte BUZZER_PIN = 13;

// ---------- EEPROM layout ----------
const byte MAGIC = 0xA5;
const int ADDR_MAGIC = 0;
const int ADDR_SALT = 1;       // 4 bytes
const int ADDR_HASH = 5;       // 4 bytes
const int ADDR_ATTEMPTS = 9;
const int ADDR_LEVEL = 10;
const int ADDR_LOCKFLAG = 11;  // 1 = lockout in progress

// ---------- Keypad ----------
const byte ROWS = 4, COLS = 4;
char keys[ROWS][COLS] = {
  {'1','2','3','A'},
  {'4','5','6','B'},
  {'7','8','9','C'},
  {'*','0','#','D'}
};
byte rowPins[ROWS] = {9, 8, 7, 6};
byte colPins[COLS] = {5, 4, 3, 2};
Keypad keypad = Keypad(makeKeymap(keys), rowPins, colPins, ROWS, COLS);

Servo lockServo;
LiquidCrystal_I2C lcd(0x27, 16, 2);

// ---------- States ----------
enum State { LOCKED, ENTERING, UNLOCKED, LOCKOUT, CHG_OLD, CHG_NEW, CHG_CONFIRM };
State state = LOCKED;

String entered = "";
String newPin = "";
byte wrongAttempts = 0;
byte lockoutLevel = 0;
uint32_t pinSalt = 0;
uint32_t pinHash = 0;
unsigned long lockDuration = BASE_LOCKOUT_MS;
unsigned long stateStart = 0;
unsigned long lastKeyTime = 0;
long lastShownSec = -1;

// ---------- Helpers ----------
void showLine(byte row, String text) {
  while (text.length() < 16) text += ' ';
  lcd.setCursor(0, row);
  lcd.print(text);
}

void showEntered() {
  String s = "";
  for (unsigned int i = 0; i < entered.length(); i++) {
    s += SHOW_DIGITS ? entered[i] : '*';
  }
  showLine(1, s);
}

bool isEntryState() {
  return state == ENTERING || state == CHG_OLD || state == CHG_NEW || state == CHG_CONFIRM;
}

// FNV-1a hash of salt + PIN. Same work for every PIN, so timing doesn't leak.
uint32_t hashPin(const String &pin, uint32_t salt) {
  uint32_t h = 2166136261UL;
  for (byte i = 0; i < 4; i++) {
    h ^= (byte)(salt >> (8 * i));
    h *= 16777619UL;
  }
  for (unsigned int i = 0; i < pin.length(); i++) {
    h ^= (byte)pin[i];
    h *= 16777619UL;
  }
  return h;
}

bool pinMatches(const String &pin) {
  return (hashPin(pin, pinSalt) ^ pinHash) == 0;
}

unsigned long lockoutMs() {
  byte lvl = lockoutLevel > MAX_LOCKOUT_LEVEL ? MAX_LOCKOUT_LEVEL : lockoutLevel;
  return BASE_LOCKOUT_MS << lvl;
}

void storePin(const String &pin) {
  pinSalt = (uint32_t)random(2147483647L) ^ micros();
  pinHash = hashPin(pin, pinSalt);
  EEPROM.put(ADDR_SALT, pinSalt);
  EEPROM.put(ADDR_HASH, pinHash);
}

void loadSecurity() {
  if (EEPROM.read(ADDR_MAGIC) != MAGIC) {
    randomSeed(analogRead(A0) ^ micros());
    storePin(String(DEFAULT_PIN));
    EEPROM.update(ADDR_ATTEMPTS, 0);
    EEPROM.update(ADDR_LEVEL, 0);
    EEPROM.update(ADDR_LOCKFLAG, 0);
    EEPROM.update(ADDR_MAGIC, MAGIC);
  } else {
    EEPROM.get(ADDR_SALT, pinSalt);
    EEPROM.get(ADDR_HASH, pinHash);
  }
  wrongAttempts = EEPROM.read(ADDR_ATTEMPTS);
  lockoutLevel = EEPROM.read(ADDR_LEVEL);
  if (lockoutLevel > MAX_LOCKOUT_LEVEL) lockoutLevel = MAX_LOCKOUT_LEVEL;
}

void clearFailures() {
  wrongAttempts = 0;
  lockoutLevel = 0;
  EEPROM.update(ADDR_ATTEMPTS, 0);
  EEPROM.update(ADDR_LEVEL, 0);
  EEPROM.update(ADDR_LOCKFLAG, 0);
}

// ---------- State changes ----------
void setState(State s) {
  state = s;
  stateStart = millis();
  lastKeyTime = stateStart;
  lastShownSec = -1;

  switch (s) {
    case LOCKED:
      lockServo.write(SERVO_LOCKED);
      digitalWrite(RED_LED, HIGH);
      digitalWrite(GREEN_LED, LOW);
      entered = "";
      newPin = "";
      showLine(0, "LOCKED");
      showLine(1, "PIN then #");
      break;
    case ENTERING:
      showLine(0, "ENTER PIN");
      showEntered();
      break;
    case UNLOCKED:
      lockServo.write(SERVO_UNLOCKED);
      digitalWrite(RED_LED, LOW);
      digitalWrite(GREEN_LED, HIGH);
      entered = "";
      tone(BUZZER_PIN, 1500, 200);
      showLine(0, "UNLOCKED");
      showLine(1, "Welcome!");
      break;
    case LOCKOUT:
      lockServo.write(SERVO_LOCKED);
      digitalWrite(GREEN_LED, LOW);
      entered = "";
      newPin = "";
      lockDuration = lockoutMs();
      EEPROM.update(ADDR_LOCKFLAG, 1);   // survives power loss
      tone(BUZZER_PIN, 400, 1000);
      showLine(0, "TOO MANY TRIES");
      break;
    case CHG_OLD:
      entered = "";
      showLine(0, "OLD PIN + #");
      showLine(1, "");
      break;
    case CHG_NEW:
      entered = "";
      showLine(0, "NEW PIN + #");
      showLine(1, "");
      break;
    case CHG_CONFIRM:
      entered = "";
      showLine(0, "CONFIRM PIN + #");
      showLine(1, "");
      break;
  }
}

void registerFailure() {
  wrongAttempts++;
  EEPROM.update(ADDR_ATTEMPTS, wrongAttempts);
  tone(BUZZER_PIN, 400, 300);
  if (wrongAttempts >= MAX_ATTEMPTS) {
    setState(LOCKOUT);
  } else {
    setState(LOCKED);
    showLine(0, "WRONG PIN");
    showLine(1, String(MAX_ATTEMPTS - wrongAttempts) + " tries left");
  }
}

void submit() {
  if (state == LOCKED || state == UNLOCKED) return;

  // Wrong length is not a guess, so it does not use up an attempt.
  if (entered.length() != PIN_LEN) {
    tone(BUZZER_PIN, 400, 150);
    showLine(0, "NEED " + String(PIN_LEN) + " DIGITS");
    return;
  }

  switch (state) {
    case ENTERING:
      if (pinMatches(entered)) {
        clearFailures();
        setState(UNLOCKED);
      } else {
        registerFailure();
      }
      break;
    case CHG_OLD:
      if (pinMatches(entered)) setState(CHG_NEW);
      else registerFailure();           // guessing the old PIN counts too
      break;
    case CHG_NEW:
      newPin = entered;
      setState(CHG_CONFIRM);
      break;
    case CHG_CONFIRM:
      if (entered == newPin) {
        storePin(newPin);
        setState(LOCKED);
        tone(BUZZER_PIN, 1500, 300);
        showLine(0, "PIN CHANGED");
      } else {
        setState(LOCKED);
        tone(BUZZER_PIN, 400, 300);
        showLine(0, "PINS DIFFER");
      }
      break;
    default:
      break;
  }
}

void handleKey(char key) {
  lastKeyTime = millis();
  tone(BUZZER_PIN, 1000, 50);

  if (key == '*') {
    setState(LOCKED);
  } else if (key == '#') {
    submit();
  } else if (key == 'A' && state == LOCKED) {
    setState(CHG_OLD);
  } else if (key >= '0' && key <= '9' && entered.length() < PIN_LEN) {
    entered += key;
    if (state == LOCKED) setState(ENTERING);
    else showEntered();
  }
}

// ---------- Arduino ----------
void setup() {
  Serial.begin(9600);
  pinMode(RED_LED, OUTPUT);
  pinMode(GREEN_LED, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  lockServo.attach(SERVO_PIN);
  lcd.init();
  lcd.backlight();

  loadSecurity();

  // A lockout interrupted by power loss restarts in full.
  if (EEPROM.read(ADDR_LOCKFLAG) == 1) setState(LOCKOUT);
  else setState(LOCKED);

  if (USE_WATCHDOG) wdt_enable(WDTO_2S);
}

void loop() {
  if (USE_WATCHDOG) wdt_reset();

  unsigned long now = millis();
  char key = keypad.getKey();

  if (state == LOCKOUT) {
    digitalWrite(RED_LED, (now / 250) % 2);
    unsigned long elapsed = now - stateStart;
    if (elapsed >= lockDuration) {
      wrongAttempts = 0;
      if (lockoutLevel < MAX_LOCKOUT_LEVEL) lockoutLevel++;
      EEPROM.update(ADDR_ATTEMPTS, 0);
      EEPROM.update(ADDR_LEVEL, lockoutLevel);
      EEPROM.update(ADDR_LOCKFLAG, 0);
      setState(LOCKED);
    } else {
      long remaining = (lockDuration - elapsed) / 1000 + 1;
      if (remaining != lastShownSec) {
        lastShownSec = remaining;
        showLine(1, "Wait " + String(remaining) + "s");
      }
    }
    return;   // all keys ignored during lockout
  }

  if (state == UNLOCKED) {
    if (now - stateStart >= RELOCK_MS || key == '*') setState(LOCKED);
    return;
  }

  if (key) handleKey(key);

  if (isEntryState() && now - lastKeyTime >= ENTRY_TIMEOUT_MS) {
    setState(LOCKED);
  }
}
