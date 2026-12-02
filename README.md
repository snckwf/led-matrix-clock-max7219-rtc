# LED matrix clock with Arduino, MAX7219 and RTC

> 📖 **Full article with photos, wiring and step-by-step explanations (in Italian):**  
> **[LED matrix clock with Arduino, MAX7219 and RTC – www.emgi.it](https://www.emgi.it/2026/10/09/orologio-arduino-max7219-rtc/)**
>
> More electronics, Arduino, ESP32, Home Assistant and 3D printing projects at **[www.emgi.it](https://www.emgi.it)**

![LED matrix clock with Arduino, MAX7219 and RTC in its 3D-printed case](images/cover-3d.jpg)

A desk clock built with an Arduino Nano, a 4-in-1 MAX7219 LED matrix (32×8 dots) and an RTC module that keeps the time with the power off. Two buttons on the case, **MENU** and **SET**, are all you need to change the display mode and adjust every setting.

The sketch also writes the time in English words, switches to daylight saving time by itself, dims the display at night and remembers its settings after a power cut. The case prints in three parts plus four TPU feet; the STL files are in [`case_3d`](case_3d).

## Features

- **Base**: hours and minutes in big 5×7 digits, blinking colon and a dot running along the bottom row to mark the seconds.
- **Mini**: hours, minutes and seconds in small 3×5 digits.
- **Slide**: the changing digits roll downwards, like an old flip clock.
- **Text**: an English word clock, scrolling: *"It's twenty five past six"*, *"It's a quarter to seven"*, *"It's six o'clock"*, *"Midnight"*, *"Noon"*.
- **Date**: press SET and the full date scrolls by, e.g. *"Friday 9 October 2026"*. In Base, Mini and Slide modes it also appears by itself every 5 minutes.
- **Random**: when enabled, the clock changes mode by itself every 1–4 hours.
- **Night mode**: from 22:00 to 07:00 the brightness drops to the minimum.
- **Automatic daylight saving time** following the EU rules: nothing to adjust in March and October.
- **Settings saved in EEPROM**: brightness, mode, 12/24 h format, random, night mode and DST survive a power cut.

![The display modes, drawn with the same font as the sketch](images/display-modes.png)

## What you need

| Component | Notes |
|---|---|
| Arduino Nano (ATmega328P) | An Arduino Uno works too |
| 4-in-1 LED matrix module with MAX7219 (32×8) | The common "FC-16" type; 128 × 32 mm |
| DS1307 or DS3231 RTC module | With a CR2032 cell; the DS3231 is much more accurate |
| 2 panel push buttons, Ø 16 mm | Normally open; the holes in the case are 16 mm |
| 5 V USB power supply | At least 1 A: at full brightness the matrix draws quite a lot |
| Dupont jumper wires or solid wire | For the internal connections |
| 3D-printed case | STL files in [`case_3d`](case_3d) |

## Required libraries

Install from the Arduino IDE Library Manager:

- **LedControl** (by Eberhard Fahle)
- **RTClib** (by Adafruit)

The font `FontLEDClock.h` is already in the sketch folder: no extra library is needed for it.

Board: **Arduino Nano**, processor **ATmega328P** (if the upload fails, try *ATmega328P (Old Bootloader)*). Compiled with Arduino AVR Boards 1.8.8, LedControl 1.0.6 and RTClib 2.1.4: the sketch uses about 65% of the program memory and 42% of the RAM.

## Wiring

Board: **Arduino Nano/Uno**. Pins checked against the sketch (`PIN_DIN 12`, `PIN_CLK 11`, `PIN_CS 10`, `PIN_BTN_A 2`, `PIN_BTN_B 3`, `PIN_LED 13`, RTC on the hardware I2C bus).

### MAX7219 LED matrix

| Matrix | Arduino Nano |
|---|---|
| VCC | 5V |
| GND | GND |
| DIN | D12 |
| CS (LOAD) | D10 |
| CLK | D11 |

### RTC module (DS1307 or DS3231, I2C)

| RTC | Arduino Nano |
|---|---|
| VCC | 5V |
| GND | GND |
| SDA | A4 |
| SCL | A5 |

### Buttons

| Button | One terminal | Other terminal |
|---|---|---|
| MENU | D2 | GND |
| SET | D3 | GND |

- The buttons need **no resistors**: the sketch enables the Arduino's internal pull-ups (`INPUT_PULLUP`), so a pressed button reads LOW.
- The LED on pin 13 stays on as a power indicator.
- **All grounds must be common**: matrix, RTC, buttons and Arduino share GND.
- With the matrix powered from the Arduino's 5V pin, keep the brightness medium-low (more than enough for a desk clock). To use it at full brightness, feed 5 V to the matrix directly from the power supply, keeping the grounds connected.
- With a **DS3231** set `USE_DS3231` to `1` in the sketch; the wiring is the same.
- On an Arduino **Uno** the pins are the same (A4/A5 are SDA/SCL).

## 3D-printed case

The case is a rectangular shell: the matrix slides in from the back and rests against the front frame, which leaves a 132 × 33 mm window. On the top there are the two 16 mm holes for the buttons, with the engraved labels MENU and SET. The back closes with a snap-fit cover with ventilation slots and two openings for the USB cable and the other connections. Four small TPU feet keep the clock steady on the desk.

<p>
<img src="images/case-exploded.jpg" width="32%">
<img src="images/case-back.jpg" width="32%">
<img src="images/print-layout.jpg" width="32%">
</p>

| File | Part | Size (X × Y × Z) | Est. weight | Qty |
|---|---|---|---|---|
| `max7219_clock_body.stl` | Body with front frame and button holes | 154 × 41 × 97 mm | 74 g | 1 |
| `max7219_clock_back_cover.stl` | Snap-fit back cover | 154 × 41 × 3 mm | 6 g | 1 |
| `max7219_clock_foot_tpu.stl` | Truncated-pyramid foot (20 × 20 mm at the base), **TPU** | 20 × 20 × 6 mm | 1 g | 4 |
| `max7219_clock_complete.stl` | All the parts in a single file | – | – | – |

### Print settings

- **PLA**, nozzle 200 °C (first layer 205 °C), bed 60 °C
- layer 0.2 mm, 3 perimeters, infill 20–25%
- **body standing up, with the front frame on the bed**: no supports needed and the window comes out clean
- back cover lying on its wide face, with the snap-fit lip facing up
- **4 feet in TPU**, 20 × 20 × 6 mm, glued under the body

### Assembly

1. Fit the two buttons into the 16 mm holes and tighten the nuts from the inside.
2. Slide the matrix in from the back, LEDs facing the window, until it rests against the front frame.
3. Fix the Arduino Nano and the RTC module behind the matrix (double-sided tape or a drop of hot glue), with the USB socket facing one of the cover openings.
4. Make the connections in the tables above, test the clock and only then close the back cover.
5. Glue the four TPU feet under the body.

If the cover fits too tightly, sand or file the edges: it is quicker than reprinting.

## How to use it

| Where you are | MENU | SET |
|---|---|---|
| Clock | Opens the mode menu | Scrolls the date |
| Menu | Next item | Confirms now (or wait 2.5 seconds) |
| Setting a value | Confirms and moves to the next one | +1; hold it down to run fast |

The mode menu offers **Base, Mini, Slide, Text** and **Setup**. Setup always opens on **Exit**: if you enter it by mistake and touch nothing, nothing changes.

| Setup item | What it does |
|---|---|
| Rand | Turns the automatic mode change every 1–4 hours on or off |
| 24h / 12h | Shows the current format; confirming switches to the other one |
| Night | Turns the minimum brightness from 22:00 to 07:00 on or off |
| DST | Turns the automatic daylight saving time switch on or off (on by default) |
| Date | Sets year, month, day, hours and minutes (impossible dates such as 31 February cannot be set) |
| Light | Sets the brightness from 0 to 15 |
| Exit | Back to the clock |

The **Text** mode always uses the 12-hour words of spoken English ("twenty past six", "a quarter to midnight"), whatever the 24h/12h setting.

### Setting the time

There are three ways:

1. **Automatically on the first upload**: if the RTC is stopped (new battery or module never used), the sketch sets it to the compile date and time.
2. **With the buttons**: Setup → Date.
3. **From the PC**: open the Serial Monitor at **9600 baud** with line ending **Newline** and type `T2026-10-08 18:30:00`. Send `?` and the clock replies with the current date and time.

Always enter the time as you read it on a clock at home: with automatic DST on, the sketch stores it in the RTC as standard time and adds the summer hour when needed.

## Configurable constants

The main settings are in the `CONFIGURATION` section at the top of the sketch:

| Constant | What it is for | Default |
|---|---|---|
| `USE_DS3231` | Set to 1 if you use a DS3231 RTC instead of a DS1307 | `0` |
| `STARTUP_TEXT` | The text shown at power-on (max 8 characters) | `"Hello!"` |
| `NIGHT_START` / `NIGHT_END` | Night mode hours | `22` / `7` |
| `NIGHT_LEVEL` | Brightness during the night (0–15) | `0` |
| `DATE_AUTO_MIN` | Show the date by itself every N minutes (0 = never) | `5` |
| `SECONDS_BAR` | 1 = seconds dot in Base mode, 0 = none | `1` |
| `SCROLL_DELAY` | Scrolling text speed (ms per pixel, higher = slower) | `25` |
| `SLIDE_DELAY` | Slide effect speed (ms per frame) | `25` |
| `MENU_TIMEOUT` | After how long the menu confirms the item shown | `2500` ms |
| `PIN_DIN` / `PIN_CLK` / `PIN_CS` | Matrix pins | `12` / `11` / `10` |
| `PIN_BTN_A` / `PIN_BTN_B` | MENU and SET button pins | `2` / `3` |
| `EE_MAGIC` | Change it to reset the settings saved in EEPROM | `0xA8` |

### Mirrored or reversed text?

Some 4-in-1 modules have the matrices mounted the other way round. In that case edit the `refresh()` function: for example, if the modules are in reverse order, replace `(NUM_MATRICES - 1 - addr) * 8` with `addr * 8`.

## Repository contents

| Path | Description |
|---|---|
| `MAX7219_RTC_Button_Clock/MAX7219_RTC_Button_Clock.ino` | Arduino sketch |
| `MAX7219_RTC_Button_Clock/FontLEDClock.h` | 5×7 and 3×5 fonts used by the sketch |
| `case_3d/max7219_clock_body.stl` | Case body |
| `case_3d/max7219_clock_back_cover.stl` | Back cover |
| `case_3d/max7219_clock_foot_tpu.stl` | Foot (print 4, in TPU) |
| `case_3d/max7219_clock_complete.stl` | All the parts in one file |
| `images/` | Renders of the case and of the display modes |

## License

- Code: [MIT](LICENSE)
- 3D models and images: [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/)

---

**Author:** Massimiliano Sandrin – **[eMGi.it](https://www.emgi.it)** · Questions and comments below the [article on the website](https://www.emgi.it/2026/10/09/orologio-arduino-max7219-rtc/).

*Last updated: 02/12/2026*
