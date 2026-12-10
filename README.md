# 🔐 Arduino Keypad Door Lock: Security Features

A secure PIN door lock built with an **Arduino Uno**, simulated in [Wokwi](https://wokwi.com/projects/483016805208629249). This README explains the security features in `sketch.ino` and the circuit in `diagram.json`.

> Author: **Mounika**

▶️ **[Try it live in Wokwi](https://wokwi.com/projects/483016805208629249)**

## Files

| File | Purpose |
|---|---|
| `sketch.ino` | Lock logic, state machine and all security features |
| `diagram.json` | Wokwi circuit: Uno, keypad, LCD, servo, LEDs, buzzer |
| `libraries.txt` | Libraries for Wokwi: Keypad, LiquidCrystal I2C, Servo |

## Security features

| Feature | What it does | Where in `sketch.ino` |
|---|---|---|
| 6-digit PIN | 1,000,000 possible codes instead of 10,000 | `PIN_LEN` |
| Hashed PIN | Stored in EEPROM as a salted hash, never plain text | `hashPin()`, `storePin()` |
| Constant-time check | Every PIN takes the same time to verify, so timing leaks nothing | `pinMatches()` |
| Attempt limit | 3 wrong PINs trigger a lockout | `MAX_ATTEMPTS`, `registerFailure()` |
| Escalating lockouts | 30 s, 60 s, 120 s, 240 s, 480 s; resets after a correct PIN | `lockoutMs()`, `MAX_LOCKOUT_LEVEL` |
| Lockout survives power loss | Attempts, level and an active-lockout flag are saved in EEPROM | `ADDR_ATTEMPTS`, `ADDR_LEVEL`, `ADDR_LOCKFLAG` |
| Masked entry | LCD shows `*` instead of digits | `SHOW_DIGITS = false` |
| Change-PIN mode | Press `A`, enter old PIN, then new PIN twice | `CHG_OLD`, `CHG_NEW`, `CHG_CONFIRM` |
| Old-PIN check counts | A wrong old PIN in change mode uses up an attempt | `submit()` |
| Input checks | `#` before 6 digits doesn't use an attempt | `submit()` |
| Keys ignored in lockout | No input is accepted until the timer ends | `loop()` |
| Timeouts | Returns to locked after 10 s idle; re-locks 5 s after unlock | `ENTRY_TIMEOUT_MS`, `RELOCK_MS` |
| Watchdog timer | Resets the board if the code freezes; it restarts locked | `USE_WATCHDOG`, `wdt_enable()` |

## How it works

```
LOCKED ──digit──▶ ENTERING ──correct PIN──▶ UNLOCKED ──5 s or *──▶ LOCKED
   │                  │                                              ▲
   │                  └── 3 wrong PINs ──▶ LOCKOUT ──timer ends──────┘
   │
   └── A ──▶ CHG_OLD ──▶ CHG_NEW ──▶ CHG_CONFIRM ──▶ LOCKED (PIN changed)
```

## EEPROM data

The Uno's EEPROM keeps these values when power is off:

| Address | Data |
|---|---|
| 0 | First-boot marker |
| 1-4 | PIN salt |
| 5-8 | PIN hash |
| 9 | Wrong attempts |
| 10 | Lockout level |
| 11 | Lockout-in-progress flag |

`EEPROM.update()` only writes when a value changes, which reduces wear.

## Circuit (from `diagram.json`)

| Part | Pin | Arduino |
|---|---|---|
| Keypad rows R1-R4 | | D9, D8, D7, D6 |
| Keypad columns C1-C4 | | D5, D4, D3, D2 |
| LCD (I2C) | SDA / SCL | A4 / A5 |
| LCD | VCC / GND | 5V / GND |
| Servo | PWM | D10 |
| Servo | V+ / GND | 5V / GND |
| Red LED (via 220 Ω) | anode | D11 |
| Green LED (via 220 Ω) | anode | D12 |
| Buzzer | + | D13 |
| LEDs and buzzer | cathode / − | GND |

## Setup

### Wokwi

1. Open the [live project](https://wokwi.com/projects/483016805208629249) and press **Start Simulation**.
2. To use your own copy, create an Arduino Uno project and paste in `sketch.ino` and `diagram.json`.
3. Put these in `libraries.txt`:

```
Keypad
LiquidCrystal I2C
Servo
```

`Wire`, `EEPROM` and `avr/wdt.h` are built in to the Uno core, so don't add them.

### Real hardware

1. Wire the circuit as shown above.
2. Install `Keypad` and `LiquidCrystal I2C` in the Arduino IDE Library Manager.
3. Select **Tools → Board → Arduino Uno**, then upload `sketch.ino`.

## Usage

| Action | Result |
|---|---|
| Type 6 digits, then `#` | Checks the PIN |
| `*` | Clears the entry, or re-locks when unlocked |
| Correct PIN (default `123456`) | Servo unlocks, green LED on |
| Wrong PIN | Buzzer sounds; LCD shows tries left |
| 3 wrong PINs | Lockout with countdown on the LCD |
| `A` while locked | Starts change-PIN mode |

**Change the default PIN on first use.** `123456` is public in this repo.

## Configuration

```cpp
const byte PIN_LEN = 6;
const char DEFAULT_PIN[] = "123456";
const byte MAX_ATTEMPTS = 3;
const unsigned long RELOCK_MS = 5000;
const unsigned long BASE_LOCKOUT_MS = 30000UL;
const byte MAX_LOCKOUT_LEVEL = 4;
const unsigned long ENTRY_TIMEOUT_MS = 10000;
const bool SHOW_DIGITS = false;
const bool USE_WATCHDOG = true;
```

## Limitations

- The hash (FNV-1a) is not cryptographically strong, so the lockouts are the main protection.
- Anyone with physical access to the wires or servo can bypass the lock. A real build needs a proper bolt and the electronics on the secure side.
- In Wokwi, EEPROM may reset between simulation runs. On a real Uno it persists.
- With a real servo, use a separate 5V supply with a shared GND.

## Future ideas

- Force a PIN change on first boot
- Tamper alarm with a tilt or vibration sensor
- Door-closed switch for auto re-lock
- Access log stored in EEPROM
- RFID card as a second factor

## License

Released under the [MIT License](LICENSE).
