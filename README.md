# Coffee grinder

A touchscreen speed controller for a coffee grinder: a round ESP32 touch display drives a brushed DC motor through an RC motor controller.

![Grinder controller screens](firmware/GrinderController/ui-preview.png)

**Hardware:** a round ESP32 touchscreen → Bristol Bot Builders Featherweight Brushed ESC v2 → brushed DC motor, from a 12–24 V supply. Two displays are supported, picked by the chip you compile for:
- **ESP32-2424S012C**: 1.28" LCD, ESP32-C3. See the [wiring diagram](firmware/GrinderController/wiring.svg).
- **Waveshare ESP32-S3-Touch-AMOLED-1.75**: 1.75" AMOLED, ESP32-S3, the same board as the coffee scale. Its wiring is in the [full README](firmware/GrinderController/README.md).

**What it does**
- **Speed dial:** 0% is off, and 1–100% runs from *Min power* up to *Max power*, with soft start.
- **Soft stop:** pausing, stopping and the end of a run ramp the motor out over 0.25 s. The BOOT and PWR buttons still stop it instantly.
- **Modes:** Manual (with auto-stop) and Timed. Tap the pill to switch.
- **Experimental features**, each switched on in *Settings → Experimental*:
  - **Grind profiles:** a Profiles menu and a Profile mode. Save up to 8 profiles of up to 10 steps, each a speed for a time, e.g. 30% for 10 s, 50% for 5 s, 70% for 10 s, 40% for 20 s, then 100% for 3 s. **Smooth steps** glides from one step's speed to the next.
  - **Purge:** a short full-power burst, forward or reverse, at the end of a timed or profile run to clear the chute.
  - **Runtime counter:** total motor time and number of grinds.
  - **Secret feature.**
- **Pause and resume**, with timers that freeze while paused.
- **Jam clear button:** tap for one sequence, or hold to keep clearing. Mid-grind it pauses the grind first.
- **Settings in grouped pages**, opened with ⚙ or a swipe up.
- **Any accent colour** from a colour ring, on a black and white UI.
- **Screen saving:** dims after a minute untouched and switches off after 10 minutes, but never while the motor is running.
- **Safety:** the motor never starts at power-on, the BOOT button (and the AMOLED's PWR button) stops it at once, a watchdog resets a hung chip, and the ESC's failsafe stops the motor if the signal is lost.

**Firmware:** an Arduino sketch in [`firmware/GrinderController`](firmware/GrinderController). The [full README](firmware/GrinderController/README.md) covers parts, wiring, building for each board, the first power-up checklist and every setting.

**Tests:** a desktop touch-test suite (`make -C firmware/GrinderController/tests`) runs the real UI and motor code under simulated touches on both screen sizes: 118 scripted tests per board plus randomised runs.

Status: v1.6.0. Both boards are running v1.4.1 with a 12 V motor; v1.5.0 and v1.6.0 haven't been flashed yet. Changes since v1.2.2:
- v1.3.0 added the AMOLED board.
- v1.4.0 added grind profiles and removed Pulse mode.
- v1.4.1 added the soft stop.
- v1.5.0 made profiles a menu of saved profiles, with steps added one at a time.
- v1.6.0 added purge, smooth steps, the runtime counter and the secret feature, and builds each settings page only while it's open to save memory.
