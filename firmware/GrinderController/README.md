# Grinder Controller

Touchscreen speed controller for a coffee grinder:

**Round touchscreen → RC PWM signal → BBB Featherweight Brushed ESC v2 → brushed DC motor**, powered from a 12–24 V DC supply.

The same firmware runs on two display boards. The board is chosen by the chip you compile for:

| Board | Chip | Screen |
|---|---|---|
| **ESP32-2424S012C** (the current prototype) | ESP32-C3 | 1.28" 240×240 round IPS LCD |
| **Waveshare ESP32-S3-Touch-AMOLED-1.75** (the same board as the coffee scale) | ESP32-S3, 8 MB PSRAM | 1.75" 466×466 round AMOLED |

The layout is designed at 240 px and scaled to the screen, so both boards look and behave the same.

![UI preview](ui-preview.png)

*Rendered from the actual UI code in a desktop simulator. Top row: the 240 px ESP32-2424S012C; bottom row: the 466 px Waveshare AMOLED (both shown at the same size). Left to right: idle, grinding, settings groups, the Motor page, the number editor and the colour picker.*

## What it does

- **Speed dial**: drag the ring to set motor speed (0–100%).
- **Two run modes**, tap the pill at the top to switch:
  - **Manual**: runs until you press stop and shows elapsed time. A safety auto-stop (default 60 s) is built in.
  - **Timed**: grind by time. It counts down from your preset and stops itself.
- **Grind profiles (experimental)**: switch on *Settings → Experimental → Profiles* to add a **Profiles** menu and a third mode, **Profile**.
  - Save up to 8 profiles. Each runs its steps in turn, a speed for a time, with up to 10 steps.
  - A new profile starts with one step; **+ Add step** adds the next.
  - Profile 1 comes set up as 30% for 10 s, 50% for 5 s, 70% for 10 s, 40% for 20 s, then 100% for 3 s.
  - **Smooth steps** makes a profile glide from one step's speed to the next instead of jumping.
- **Purge (experimental)**: a short full-power burst, forward or reverse, at the end of a timed or profile run to clear grounds left in the chute.
- **Runtime counter (experimental)**: total motor time and number of grinds, for keeping an eye on burr wear.
- **Secret feature (experimental)**: switch it on and grind.
- **Jam clear**: short reverse and forward bursts at a set power. Can be set to forward-only.
- **Soft start**: ramps up instead of slamming on. This keeps the start-up surge from tripping the supply.
- **Soft stop**: pausing, stopping and the end of a run ramp the motor out over 0.25 s instead of cutting it dead.
- **Speed floor:** 0% is off, and 1% already starts at *Min power* (default 15%), so the motor never sits there humming without turning.
- **Reverse motor** toggle, in case your grinder needs to run the other way.
- **Settings grouped into pages** (Grind, Motor, Jam clear, Display, ESC signal, Experimental, System, plus Profiles at the top when it's switched on), each with a one-line hint of what's inside.
- **Any accent colour** (picked from a colour ring) and **brightness**.
- **Hardware STOP**: the board's BOOT button (and the AMOLED board's PWR button) always stops the motor, straight away with no soft stop.
- **Optional start switch**, e.g. a portafilter microswitch, set to *Toggle* or *Hold to run*.
- Settings are saved to flash and survive power cycles.

The UI is black with white text and one accent colour you choose.

---

## Parts

### You already have

| Part | Notes |
|---|---|
| ESP32-2424S012C (DIYmalls), **or** Waveshare ESP32-S3-Touch-AMOLED-1.75 | See the boards table above |
| BBB Featherweight Brushed ESC v2 ("FeatherESC") | Up to 6S (25.2 V max), 100 A peak, centre brake, failsafe, safe-start, **5 V 3 A BEC** |
| Brushed DC motor | 775 or 550 class suits this ESC |
| 12–24 V DC supply | See sizing below |

### You'll also need

| Part | Why |
|---|---|
| *ESP32-2424S012C only:* **USB-C power pigtail**: a USB-C *male* plug with two bare wires, or a USB-C male breakout board | Feeds the ESC's 5 V BEC into the display board's USB-C port. No soldering on the board. |
| *ESP32-2424S012C only:* **4-pin JST-SH 1.0 mm pigtail** | Plugs into the board's 4-pin UART socket for the ESC signal. Check the bag first, some boards ship with one. |
| *AMOLED board only:* **Schottky diode** (1N5819, SS14 or similar, 1 A) and a 2.54 mm header lead | The diode goes in the ESC's 5 V line to header pin 1 (see Wiring). The servo lead plugs onto the header with Dupont-style connectors. |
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

The motor side is the same for both boards. **[wiring.svg](wiring.svg)** shows the ESP32-2424S012C; the AMOLED board's connections are in the second table below.

### ESP32-2424S012C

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

### Waveshare ESP32-S3-Touch-AMOLED-1.75

Everything goes to the board's 8-pin 2.54 mm header (H2). No USB-C pigtail is needed, and USB-C stays free for flashing.

| From | To |
|---|---|
| ESC servo lead **red** (BEC +5 V) → **Schottky diode** (e.g. 1N5819 or SS14; stripe towards the board) | Header **pin 1 (VBUS)** |
| ESC servo lead **black/brown** (GND) | Header **pin 2 (GND)** |
| ESC servo lead **signal** | Header **pin 6 (GPIO16)** |
| *Optional:* header **pin 7 (GPIO17)** → 1 kΩ → switch | Header **pin 2 (GND)** |
| Header pins 3 (3V3), 4 (GPIO43), 5 (GPIO44) and 8 (GPIO18) | **Leave unconnected** |

Things to get right:

- **The diode matters.** Header pin 1 is wired straight to the USB-C socket's 5 V and the power chip's VBUS input (checked on Waveshare's schematic). The diode stops the ESC's 5 V and a computer's USB 5 V from fighting if both are connected, so flashing with the ESC connected is safe.
- **GPIO16 is quiet at power-up** and isn't one of the chip's boot-mode pins. GPIO43 is avoided because it prints boot messages.
- **No battery is needed.** The board runs from the ESC's 5 V.
- **BOOT stops the motor**, as on the other board, and so does a short press of the **PWR** button. Holding PWR for several seconds switches the board off, and the ESC's failsafe then stops the motor.
- **Size:** the board is 46 mm across (49 mm including the cover glass) and about 10.4 mm deep, with three M2 mounting holes.

---

## Software setup

Tested with **esp32 core 3.3.6, lvgl 9.2.2, LovyanGFX 1.3.1**, plus **SensorLib 0.3.1** for the AMOLED board's touch controller.

### Arduino IDE 2

1. In **Boards Manager**, install **esp32 by Espressif Systems** (3.x).
2. In **Library Manager**, install **lvgl version 9.2.2** (pick that exact version) and **LovyanGFX** (1.3.x). For the AMOLED board, also install **SensorLib** (0.3.1).
3. Copy `extras/lv_conf.h` into your Arduino *libraries* folder so it sits next to the `lvgl` folder:
   `~/Documents/Arduino/libraries/lv_conf.h`
   **Copy it again whenever `extras/lv_conf.h` changes.** If the installed copy is out of date, the build stops with an "Outdated lv_conf.h" error rather than producing firmware that won't start.
4. Open `GrinderController/GrinderController.ino` and set **Tools** for your board:

   | | ESP32-2424S012C | Waveshare AMOLED 1.75 |
   |---|---|---|
   | Board | **ESP32C3 Dev Module** | **ESP32S3 Dev Module** |
   | USB CDC On Boot | **Enabled** | **Enabled** |
   | Flash Size | **4MB** | **16MB** |
   | Partition Scheme | **Default 4MB with spiffs** | **16M Flash (3MB APP/9.9MB FATFS)** |
   | PSRAM | n/a | **OPI PSRAM** |
5. Upload. If it won't connect, hold **BOOT**, tap **RESET**, release BOOT, then upload again.

### arduino-cli

```bash
arduino-cli lib install "lvgl@9.2.2" "LovyanGFX@1.3.1" "SensorLib@0.3.1"
```

```bash
cp extras/lv_conf.h ~/Documents/Arduino/libraries/lv_conf.h
```

ESP32-2424S012C:

```bash
arduino-cli compile --upload -b esp32:esp32:esp32c3:CDCOnBoot=cdc -p /dev/cu.usbmodem* .
```

Waveshare AMOLED 1.75:

```bash
arduino-cli compile --upload -b "esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi" -p /dev/cu.usbmodem* .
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
| Outer ring | Tap or drag to set speed. 0% is off; 1–100% runs from *Min power* up to *Max power*. Dragging can't jump across the gap at the bottom. In Profile mode the ring shows the current step's speed instead and can't be dragged. |
| Pill (MANUAL / TIMED, plus the profile in use, e.g. PROFILE 2, when profiles are on) | Tap to switch modes; the touch area is generous. It also shows ARMING, PAUSED, JAM CLEAR, DONE, STOPPED and AUTO-STOP. |
| Big number | **Manual**: elapsed time, or the last run's time. **Timed**: countdown or preset. **Profile**: the profile's total time, then a countdown, with the step underneath (e.g. STEP 2/5). Tap it while idle to edit that mode's main value (in Profile mode, the profile in use). **Tap it while grinding to pause.** |
| Middle button | ▶ start → ⏸ pause while grinding → ▶ resume. A paused grind stops its timer, so its run time and auto-stop only count time spent grinding. |
| Right button | ⚙ settings while idle; ■ **stop** while grinding, paused or clearing a jam. |
| Swipe up | Opens settings too, from anywhere on the home screen. It does nothing while a grind is running or paused, or when you're dragging the speed ring. |
| Left button ⟳ | **Jam clear.** **Tap** runs the jam-clear sequence (tap again to cancel). **Hold** keeps clearing until you let go, with a 30 s safety limit. Mid-grind it pauses the grind, waits half a second at neutral, clears, then leaves the grind paused for ▶ resume or ■ stop. |

### Settings

⚙ (or swiping up on the home screen) opens a list of groups, each with a hint of what's inside. Tap a group to open its page. A tap only counts if you lift your finger on the thing you pressed. Slide off a button to cancel. Scroll a page and tap a row to edit it. In the editor, drag the ring or use − / + (hold to go faster), then tap ✓ to save. **Swipe right** to cancel or go back.

**Accent colour:** drag around the outer colour ring to pick the hue. Drag along the inner arc to go from white (left) to full colour (right). Tap the centre ✓ to keep it, or swipe right across the middle to cancel. Icons on accent buttons switch between black and white automatically so they stay readable.

**Grind profiles (experimental):** open *Experimental* and tap **Profiles** to switch them on. A **Profiles** group appears at the top of Settings, and **Profile** joins the modes on the pill and in *Grind → Mode*.
- **Profiles** lists your profiles with their total time. The tick marks the one Profile mode runs. **+ New profile** makes another, starting with one step (50% for 10 s).
- Tap a profile to open it:
  - **Use this profile** picks it and goes back to the home screen, ready to grind.
  - Each step shows its speed and time, e.g. *Step 1  30% 10.0 s*. Tap a step to set its speed, tap → to go on to its time, then ✓.
  - Setting a step's time to 0 removes it, and the steps after it move up. A profile always keeps at least one step.
  - **+ Add step** adds a step after the last one, starting as a copy of it. It only joins the profile once you've set its time; swipe right to cancel.
  - **Delete profile** asks first. There's always at least one profile.
- A step at 0% rests the motor for that step's time.
- Speeds use the same scale as the dial (Min power to Max power), and the soft start smooths each step up.
- New profiles are named Profile 1, Profile 2 and so on, taking the lowest free number.
- **Reset settings** switches profiles off but keeps them.
- **Smooth steps** (Experimental, shown while profiles are on): each step starts at its own speed and glides to the next step's speed over its time; the last step holds its speed. With the default profile the speed sweeps 30% → 50% over 10 s, 50% → 70% over 5 s, and so on. A 0% step then becomes part of the glide rather than a rest.

**Purge (experimental):** set *Purge* to Forward or Reverse. When a timed or profile run reaches its end, the motor gives a burst at full power (Max power caps it) for the *Purge time*, then ramps out as usual. The pill shows PURGE, and ■ stops it.
- Forward goes straight up from the grind's speed.
- Reverse ramps out to neutral, pauses, then reverses, so the direction never flips under power.
- It doesn't run when you stop a grind early, after a Manual grind, or after jam clearing.

**Runtime counter (experimental):** it always counts, from when v1.6.0 is installed. *Runtime* only shows it.
- **Motor time** is the time the motor has actually been driven, jam clearing and purges included.
- **Grinds** is the number of grinds started.
- It's saved each time the motor stops, and **Reset counter** (it asks first) is the only thing that clears it. *Reset settings* doesn't.

![Grind profile screens](profile-preview.png)

*Left to right: the Profiles switch, Profiles at the top of Settings, the profile list, a profile's page, a step's speed editor, and home with Profile 2 in use. Top row: ESP32-2424S012C; bottom row: AMOLED.*

| Page | Setting | Range | Default |
|---|---|---|---|
| **Profiles** (only while profiles are on) | Profile 1 … Profile 8 | Opens the profile: Use this profile, its steps, + Add step, Delete profile | Profile 1 |
| | + New profile | Up to 8 profiles | |
| | Step (on a profile's page) | 0–100%, then 0.1–60 s (0 removes the step); up to 10 steps | new profiles: 50% 10 s |
| **Grind** (shows only the selected mode's settings) | Mode | Manual / Timed (+ Profile when profiles are on) | Manual |
| | Run time (Timed) | 0.5–60 s | 10.0 s |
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
| **Experimental** | Profiles | On / Off. Off hides the Profiles group and the Profile mode (it goes back to Manual) but keeps your profiles. | Off |
| | Smooth steps (while profiles are on) | On / Off | Off |
| | Purge | Off / Forward / Reverse | Off |
| | Purge time (while purge is on) | 0.1–3 s | 0.5 s |
| | Runtime | On / Off: shows Motor time, Grinds and Reset counter | Off |
| | Secret feature | On / Off | Off |
| **System** | Reset settings (profiles are kept) | | |

### Speed vs power

The ESC is open-loop: the dial sets the share of supply voltage sent to the motor, so the actual speed drops a little under load.

The dial is scaled between two settings. **Min power** is what 1% gives, and is enough to get the motor turning. **Max power** is what 100% gives, and is also a cap on everything, jam clear included. When starting, the output jumps straight to Min power and then soft-starts up to your speed, so it never creeps through the range where the motor would stall.

If you want true constant-RPM control or a watts readout, it needs a sensor. That could be a hall sensor and magnet on the shaft, soldered to GPIO8 (the "S1" pad), or an INA228 current sensor soldered onto the touch I2C bus (GPIO4/5). This firmware doesn't support either yet.

---

## Safety design

- At power-up the firmware sends neutral for 3 s. The ESC's safe-start needs that before it will arm, so **the motor never starts by itself at power-on.**
- **Stopping:** stop, pause and the end of a timed, profile or auto-stopped run ramp the output down to neutral over 0.25 s (`SOFT_STOP_MS`), then the ESC brakes.
  - The BOOT and PWR buttons are emergency stops: they send neutral immediately.
  - Jam clearing stops sharply too, and starting a jam clear mid-grind lets go at once rather than pushing on into the jam.
- A **watchdog** resets the chip if the firmware ever stalls for 3 s. With no signal, the ESC's failsafe stops the motor.
- Speeding up is ramped, and direction changes always pass through neutral with a pause.
- **Screen saving:** AMOLED screens can burn in if a static picture is left on for hours.
  - The screen dims after 1 minute untouched and switches off after 10 minutes. Both times are set in `config.h`.
  - It never dims while the motor is running or paused.
  - A touch, the start switch or a button wakes it. The touch that wakes a switched-off screen doesn't press anything, because you couldn't see what you were pressing.
  - This works the same on both boards.
- **Still fit a physical power switch within reach.** It's the real emergency stop.
- **Mains:** if you use an open-frame supply, earth it and any metal chassis, and use a fused, switched inlet. If you're not confident wiring mains, use a sealed power brick instead.

---

## Testing

`tests/` holds a desktop test suite that runs the real UI, motor and settings code against LVGL, with simulated touches and time. No hardware is needed. It is built with AddressSanitizer and UndefinedBehaviorSanitizer, so memory errors fail loudly. **It runs twice, once per board** (240 px and 466 px), so every scaled layout and touch area is checked on both.

```bash
make -C tests
```

It needs lvgl 9.2.2 in `~/Documents/Arduino/libraries/lvgl`. If yours is somewhere else, pass `LVGL_DIR=/path/to/lvgl`.

- **Scripted tests (77, on each board):** each one checks the screen shown, the saved settings and the actual ESC pulse afterwards. They cover:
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
  - soft stop: stop, pause, and the end of timed and profile runs ramp out; BOOT/PWR and jam clearing cut straight to neutral; resuming or restarting part-way through a ramp-out carries on smoothly
  - grind profiles: hidden until switched on, the Profiles group at the top, new profiles, adding, cancelling and removing steps, the 8-profile and 10-step limits, Use and Delete, numbering, each step's speed and timing, 0% steps, pause and jam mid-profile, surviving a restart and a reset, and moving settings saved by older firmware
  - purge forward and reverse (full power, length, passing neutral, the PURGE pill, stop), and no purge after an early stop or a Manual grind
  - smooth steps' glide, the runtime counter (counting, saving, surviving a reset, Reset counter) and the secret feature
  - LVGL memory with every profile full of steps (the worst case on the board without PSRAM). Settings pages are built when opened and freed after, so only one takes up memory at a time.
  - screen saving (dim, switch off, a waking touch doesn't press anything, never while running)
- **Monkey test:** thousands of random taps, drags, long presses, double-taps and start-switch events across all screens. Every 5 ms it checks that:
  - the motor never reverses without passing neutral
  - output never exceeds Max power
  - LVGL's memory use stays under 75% of its pool (on the board without PSRAM)
  - soft start is respected
  - after a pause or stop the output only ramps down, and reaches neutral within the soft stop time
  - the ESC pulse stays in range
  - nothing runs while the ESC is arming
  - a running motor is always shown on the home screen
  - settings and profiles stay within their ranges
  - the UI can always get back home

  For a longer soak, run `make -C tests monkey` (40 seeds × 2000 actions per board).

---

## Tuning (`config.h`)

Each board has its own section in `config.h`.

| Setting | When to change |
|---|---|
| `LCD_SPI_HZ` (ESP32-2424S012C) | Speckles or glitches on screen: drop to `40000000` |
| `LCD_INVERT`, `LCD_RGB_ORDER` (ESP32-2424S012C) | Colours look like a photo negative, or red and blue are swapped |
| `LCD_ROTATION` | Picture rotated (0–3; 4–7 also mirror on the ESP32-2424S012C) |
| `TOUCH_ROTATION` (ESP32-2424S012C), `TOUCH_MIRROR_X/Y` (AMOLED) | Touches land in the wrong place |
| `LCD_QSPI_HZ` (AMOLED) | Try `80000000` for faster full-screen redraws |
| `DIM_AFTER_MS`, `DIM_BRIGHTNESS`, `SCREEN_OFF_AFTER_MS` | Screen saving timings |
| `ESC_ARM_MS` | ESC needs longer at neutral to arm |
| `SOFT_STOP_MS` | Length of the ramp-out when a grind pauses, stops or finishes (default 250 ms; 0 cuts straight to neutral) |
| `PIN_ESC_SIGNAL`, `PIN_EXT_SWITCH` | Using different pins |

## Files

| File | Contents |
|---|---|
| `GrinderController.ino` | Setup, main loop, BOOT button, start switch, watchdog |
| `config.h` | Board selection, pins, display options, screen saving, ESC timing |
| `motor.cpp/.h` | ESC signal and the run, profile and jam sequences |
| `ui.cpp/.h` | All screens (LVGL) |
| `display.h` | Display interface shared by both boards |
| `display_2424.cpp` | ESP32-2424S012C: LCD and touch (LovyanGFX), PWM backlight |
| `display_amoled.cpp` | Waveshare AMOLED: CO5300 panel (LovyanGFX), CST9217 touch (SensorLib), PWR button |
| `font_montserrat.c` | Embedded TrueType font for the AMOLED board's big readouts (only built for that board) |
| `settings.cpp/.h` | Settings, ranges, defaults, saving |
| `extras/lv_conf.h` | LVGL config (copy to your libraries folder) |
| `wiring.svg` | Wiring diagram |
| `ui-preview.png`, `profile-preview.png` | Screens rendered from the UI code |
| `tests/` | Desktop touch tests (`make -C tests`) |
