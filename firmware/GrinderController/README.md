# Grinder Controller

Touchscreen speed controller for a coffee grinder:

**ESP32-2424S012C round touchscreen → RC PWM signal → BBB Featherweight Brushed ESC v2 → brushed DC motor**, powered from a 12–24 V DC supply.

![UI preview](ui-preview.png)

*Rendered from the actual UI code in a desktop simulator. Top row: idle, grinding (pause and stop), paused, jam clear during a pause. Bottom row: back to paused afterwards, stopped, the Grind page in Manual and in Timed.*

## What it does

- **Speed dial**: drag the ring to set motor speed (0–100%).
- **Three run modes**, tap the pill at the top to switch:
  - **Manual**: runs until you press stop and shows elapsed time. A safety auto-stop (default 60 s) is built in.
  - **Timed**: grind by time. It counts down from your preset and stops itself.
  - **Pulse**: N short bursts with a gap between them.
- **Jam clear**: short reverse and forward bursts at a set power. Can be set to forward-only.
- **Soft start**: ramps up instead of slamming on. This keeps the start-up surge from tripping the supply.
- **Speed floor:** 0% is off, and 1% already starts at *Min power* (default 15%), so the motor never sits there humming without turning.
- **Reverse motor** toggle, in case your grinder needs to run the other way.
- **Settings grouped into pages** (Grind, Motor, Jam clear, Display, ESC signal, System), each with a one-line hint of what's inside.
- **Any accent colour** (picked from a colour ring) and **brightness**.
- **Hardware STOP**: the board's BOOT button always stops the motor.
- **Optional start switch**, e.g. a portafilter microswitch, set to *Toggle* or *Hold to run*.
- Settings are saved to flash and survive power cycles.

The UI is black with white text and one accent colour you choose.

---

## Parts

### You already have

| Part | Notes |
|---|---|
| ESP32-2424S012C (DIYmalls) | ESP32-C3, 1.28" 240×240 GC9A01 display, CST816D touch, USB-C |
| BBB Featherweight Brushed ESC v2 ("FeatherESC") | Up to 6S (25.2 V max), 100 A peak, centre brake, failsafe, safe-start, **5 V 3 A BEC** |
| Brushed DC motor | 775 or 550 class suits this ESC |
| 12–24 V DC supply | See sizing below |

### You'll also need

| Part | Why |
|---|---|
| **USB-C power pigtail**: a USB-C *male* plug with two bare wires, or a USB-C male breakout board | Feeds the ESC's 5 V BEC into the display board's USB-C port. No soldering on the board. |
| **4-pin JST-SH 1.0 mm pigtail** | Plugs into the board's 4-pin UART socket for the ESC signal. Check the bag first, some boards ship with one. |
| **Inline fuse holder and blade fuse** | On the supply's + lead. Rate it at about the supply's rated current, and no more than the wire can carry. |
| **Electrolytic capacitor, 1000–2200 µF, 50 V, low-ESR** | Across the ESC power input, close to the ESC, observing polarity. It soaks up spikes, including braking energy the supply can't absorb. |
| **16 AWG (1.5 mm²) silicone wire** | For supply → ESC → motor. Use 14 AWG if the motor pulls more than about 15 A. |
| **Connectors matching your ESC's power and motor leads** | Check what's fitted to yours. |
| **Mains side**: a switched, fused IEC inlet with the supply earthed, *or* a sealed 24 V "brick" adapter with a DC panel socket | The brick avoids doing any mains wiring yourself. |
| *Optional:* normally-open microswitch and a 1 kΩ resistor | External start switch, e.g. triggered by the portafilter |
| *Optional:* 220 Ω resistor | In series with the signal wire, for protection |
| Enclosure, standoffs, strain relief | Give the ESC some airflow. |

### Sizing the power supply

- **Voltage: match the motor's rated voltage.** Use 12 V for a 12 V motor and 24 V for a 24 V motor. Running a 12 V motor at 24 V roughly quadruples its power and will cook it.
- **Never above 24 V nominal.** The ESC's limit is 6S, which is 25.2 V. Many 24 V supplies have a trim pot that goes up to 28 V, so leave it at 24.0 V or below.
- **Current:** at least the motor's running current under load, plus some margin. A DC motor briefly pulls close to its stall current when starting, and the soft-start ramp keeps that surge down.

---

## Wiring

See **[wiring.svg](wiring.svg)**.

| From | To |
|---|---|
| Supply **+** → **fuse** | ESC power **+** |
| Supply **−** | ESC power **−** |
| Capacitor (+ leg to +) | Across the ESC power input |
| ESC motor outputs | Motor terminals |
| ESC servo lead **red** (BEC +5 V) | USB-C pigtail **VBUS / red** |
| ESC servo lead **black/brown** (GND) | USB-C pigtail **GND / black** |
| ESC servo lead **signal** (white/yellow/orange) | 4-pin socket **RX (GPIO20)** |
| *Optional:* 4-pin socket **TX (GPIO21)** → 1 kΩ → switch | 4-pin socket **GND** |
| 4-pin socket **3V3** | **Leave unconnected** |

Things to get right:

- **Keep the ESC's red BEC wire.** It powers the display.
- **Never connect 5 V to the 3V3 pin.**
- **Check the 4-pin socket's pin order on your board.** It carries TX, RX, 3V3 and GND, but I couldn't find a trustworthy pinout drawing. Read the silkscreen next to the socket, and confirm GND with a multimeter (continuity to the USB-C shell) before plugging anything in.
- **The ESC signal goes on RX (GPIO20) on purpose.** That pin stays quiet at boot, whereas TX sends boot messages for a moment.
- **To flash new firmware, unplug the pigtail** and plug your computer into the USB-C port, with motor power off.

---

## Software setup

Tested with **esp32 core 3.3.6, lvgl 9.2.2, LovyanGFX 1.3.1**.

### Arduino IDE 2

1. In **Boards Manager**, install **esp32 by Espressif Systems** (3.x).
2. In **Library Manager**, install **lvgl version 9.2.2** (pick that exact version) and **LovyanGFX** (1.3.x).
3. Copy `extras/lv_conf.h` into your Arduino *libraries* folder so it sits next to the `lvgl` folder:
   `~/Documents/Arduino/libraries/lv_conf.h`
   **Copy it again whenever `extras/lv_conf.h` changes.** If the installed copy is out of date, the build stops with an "Outdated lv_conf.h" error rather than producing firmware that won't start.
4. Open `GrinderController/GrinderController.ino` and set **Tools**:
   - Board: **ESP32C3 Dev Module**
   - USB CDC On Boot: **Enabled**
   - Flash Size: **4MB**
   - Partition Scheme: **Default 4MB with spiffs**
5. Upload. If it won't connect, hold **BOOT**, tap **RESET**, release BOOT, then upload again.

### arduino-cli

```bash
arduino-cli lib install "lvgl@9.2.2" "LovyanGFX@1.3.1"
```

```bash
cp extras/lv_conf.h ~/Documents/Arduino/libraries/lv_conf.h
```

```bash
arduino-cli compile -b esp32:esp32:esp32c3:CDCOnBoot=cdc .
```

```bash
arduino-cli upload -b esp32:esp32:esp32c3:CDCOnBoot=cdc -p /dev/cu.usbmodem* .
```

(Run these from inside the `GrinderController` folder.)

> Why lvgl 9.2.2 exactly? That's the version this was built and tested against. Later 9.x releases change some config options.

---

## First power-up (bench test)

1. **Display only.** Flash it with just USB connected. You should see **ARMING** for 3 seconds, then the home screen. If the colours, rotation or touch are wrong, see *Tuning* below.
2. **Motor unloaded.** Take the burrs out or disconnect the drive if you can. Wire up the ESC and motor and set the dial to about 15%. Power up, wait for ARMING to clear, then press ▶.
3. **Direction.** If the motor spins the wrong way, turn on **Settings › Motor › Reverse motor** (or swap the motor leads). Jam clear's reverse burst follows this, so it always runs opposite to normal grinding.
4. **Low speed.** Set the dial to 1% and start. If the motor doesn't turn, raise **Settings › Motor › Min power** until it reliably starts. If it creeps when stopped, nudge **Settings › ESC signal › Neutral**.
5. **Test every stop method:** the ■ button, the board's **BOOT** button, and pulling the signal wire while it runs (the ESC's failsafe should stop it). Also check that ⏸ and tapping the big number pause it, with the motor at a standstill.
6. **Jam clear reverse:** only use reverse if your burr carrier can't unscrew when run backwards. If you're unsure, set **Settings › Jam clear › Jam reverse: Off**, which uses forward kicks only.

---

## Using it

### Home screen

| Element | Action |
|---|---|
| Outer ring | Tap or drag to set speed. 0% is off; 1–100% runs from *Min power* up to *Max power*. Dragging can't jump across the gap at the bottom. |
| Pill (MANUAL / TIMED / PULSE) | Tap to switch modes; the touch area is generous. It also shows ARMING, PAUSED, JAM CLEAR, DONE, STOPPED and AUTO-STOP. |
| Big number | **Manual**: elapsed time, or the last run's time. **Timed**: countdown or preset. **Pulse**: pulse count. Tap it while idle to edit that mode's main value. **Tap it while grinding to pause.** |
| Middle button | ▶ start → ⏸ pause while grinding → ▶ resume. A paused grind stops its timer, so its run time and auto-stop only count time spent grinding. |
| Right button | ⚙ settings while idle; ■ **stop** while grinding, paused or clearing a jam. |
| Swipe up | Opens settings too, from anywhere on the home screen. It does nothing while a grind is running or paused, or when you're dragging the speed ring. |
| Left button ⟳ | **Jam clear.** **Tap** runs the jam-clear sequence (tap again to cancel). **Hold** keeps clearing until you let go, with a 30 s safety limit. Mid-grind it pauses the grind, waits half a second at neutral, clears, then leaves the grind paused for ▶ resume or ■ stop. |

### Settings

⚙ (or swiping up on the home screen) opens a list of groups, each with a hint of what's inside. Tap a group to open its page. A tap only counts if you lift your finger on the thing you pressed. Slide off a button to cancel. Scroll a page and tap a row to edit it. In the editor, drag the ring or use − / + (hold to go faster), then tap ✓ to save. **Swipe right** to cancel or go back.

**Accent colour:** drag around the outer colour ring to pick the hue. Drag along the inner arc to go from white (left) to full colour (right). Tap the centre ✓ to keep it, or swipe right across the middle to cancel. Icons on accent buttons switch between black and white automatically so they stay readable.

| Page | Setting | Range | Default |
|---|---|---|---|
| **Grind** (shows only the selected mode's settings) | Mode | Manual / Timed / Pulse | Manual |
| | Run time (Timed) | 0.5–60 s | 10.0 s |
| | Pulse on / Pulse off | 0.1–5 s | 0.5 s |
| | Pulses | 1–20 | 5 |
| **Motor** | Reverse motor | On / Off | Off |
| | Min power (output at 1% on the dial) | 0–50% | 15% |
| | Max power (output at 100% on the dial) | 10–100% | 100% |
| | Soft start (time to reach full speed) | 0–3 s | 0.5 s |
| | Auto-stop (Manual mode) | 10–600 s | 60 s |
| | Start switch | Off / Toggle / Hold | Off |
| **Jam clear** | Clear jam now | runs the sequence | |
| | Jam power | 10–100% | 100% |
| | Jam reverse | On / Off | On |
| | Reverse time / Forward time | 0.1–3 s | 0.2 s |
| | Jam cycles | 1–10 | 5 |
| **Display** | Accent | Any hue, white to full colour | Cyan |
| | Brightness | 5–100% | 80% |
| **ESC signal** | Min pulse / Neutral / Max pulse | µs | 1000 / 1500 / 2000 |
| | Deadband | 0–100 µs | 25 µs |
| **System** | Reset settings | | |

### Speed vs power

The ESC is open-loop: the dial sets the share of supply voltage sent to the motor, so the actual speed drops a little under load.

The dial is scaled between two settings. **Min power** is what 1% gives, and is enough to get the motor turning. **Max power** is what 100% gives, and is also a cap on everything, jam clear included. When starting, the output jumps straight to Min power and then soft-starts up to your speed, so it never creeps through the range where the motor would stall.

If you want true constant-RPM control or a watts readout, it needs a sensor. That could be a hall sensor and magnet on the shaft, soldered to GPIO8 (the "S1" pad), or an INA228 current sensor soldered onto the touch I2C bus (GPIO4/5). This firmware doesn't support either yet.

---

## Safety design

- At power-up the firmware sends neutral for 3 s. The ESC's safe-start needs that before it will arm, so **the motor never starts by itself at power-on.**
- **Stop sends neutral immediately**, and the ESC brakes.
- A **watchdog** resets the chip if the firmware ever stalls for 3 s. With no signal, the ESC's failsafe stops the motor.
- Speeding up is ramped, and direction changes always pass through neutral with a pause.
- **Still fit a physical power switch within reach.** It's the real emergency stop.
- **Mains:** if you use an open-frame supply, earth it and any metal chassis, and use a fused, switched inlet. If you're not confident wiring mains, use a sealed power brick instead.

---

## Testing

`tests/` holds a desktop test suite that runs the real UI, motor and settings code against LVGL, with simulated touches and time. No hardware is needed. It is built with AddressSanitizer and UndefinedBehaviorSanitizer, so memory errors fail loudly.

```bash
make -C tests
```

It needs lvgl 9.2.2 in `~/Documents/Arduino/libraries/lvgl`. If yours is somewhere else, pass `LVGL_DIR=/path/to/lvgl`.

- **Scripted tests (72):** each one checks the screen shown, the saved settings and the actual ESC pulse afterwards. They cover:
  - arming lock-out and start/stop
  - sliding a finger off buttons
  - taps in blank areas and outside the round glass
  - swipes on every screen
  - the dial's bottom gap, the Min power floor and Max power
  - editor limits, cancel and the brightness preview
  - the colour wheel's wrap-around and over-drag
  - double-taps and tapping to stop a flicked list
  - races during screen changes
  - the motor starting from the external switch while a finger is on the screen
  - pause and resume (frozen timers, auto-stop, soft restart) and the jam button (tap, hold, slide off, 30 s cap, mid-grind)
- **Monkey test:** thousands of random taps, drags, long presses, double-taps and start-switch events across all screens. Every 5 ms it checks that:
  - the motor never reverses without passing neutral
  - output never exceeds Max power
  - LVGL's memory use stays under 75% of its pool
  - soft start is respected
  - the ESC pulse stays in range
  - nothing runs while the ESC is arming
  - a running motor is always shown on the home screen
  - settings stay within their ranges
  - the UI can always get back home

  For a longer soak, run `make -C tests monkey` (40 seeds × 2000 actions).

---

## Tuning (`config.h`)

| Setting | When to change |
|---|---|
| `LCD_SPI_HZ` | Speckles or glitches on screen: drop to `40000000` |
| `LCD_INVERT` | Colours look like a photo negative |
| `LCD_RGB_ORDER` | Red and blue swapped |
| `LCD_ROTATION` | Picture rotated or mirrored (0–7) |
| `TOUCH_ROTATION` | Touches land in the wrong place (0–7) |
| `ESC_ARM_MS` | ESC needs longer at neutral to arm |
| `PIN_ESC_SIGNAL`, `PIN_EXT_SWITCH` | Using different pins |

## Files

| File | Contents |
|---|---|
| `GrinderController.ino` | Setup, main loop, BOOT button, start switch, watchdog |
| `config.h` | Pins, display options, ESC timing |
| `motor.cpp/.h` | ESC signal and the run, pulse and jam sequences |
| `ui.cpp/.h` | All screens (LVGL) |
| `display.cpp/.h` | Display and touch driver (LovyanGFX) and LVGL glue |
| `settings.cpp/.h` | Settings, ranges, defaults, saving |
| `extras/lv_conf.h` | LVGL config (copy to your libraries folder) |
| `wiring.svg` | Wiring diagram |
| `tests/` | Desktop touch tests (`make -C tests`) |
