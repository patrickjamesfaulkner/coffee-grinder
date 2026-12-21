# Coffee grinder

A touchscreen speed controller for a coffee grinder: a round ESP32 touch display drives a brushed DC motor through an RC motor controller.

![Grinder controller screens](firmware/GrinderController/ui-preview.png)

**Hardware:** ESP32-2424S012C (1.28" round touchscreen, ESP32-C3) → Bristol Bot Builders Featherweight Brushed ESC v2 → brushed DC motor, from a 12–24 V supply. See the [wiring diagram](firmware/GrinderController/wiring.svg).

**What it does**
- **Speed dial:** 0% is off, and 1–100% runs from *Min power* up to *Max power*, with soft start.
- **Modes:** Manual (with auto-stop), Timed and Pulse. Tap the pill to switch.
- **Pause and resume**, with timers that freeze while paused.
- **Jam clear button:** tap for one sequence, or hold to keep clearing. Mid-grind it pauses the grind first.
- **Settings in grouped pages**, opened with ⚙ or a swipe up.
- **Any accent colour** from a colour ring, on a black and white UI.
- **Safety:** the motor never starts at power-on, the BOOT button stops it, a watchdog resets a hung chip, and the ESC's failsafe stops the motor if the signal is lost.

**Firmware:** an Arduino sketch in [`firmware/GrinderController`](firmware/GrinderController). The [full README](firmware/GrinderController/README.md) covers parts, wiring, building, the first power-up checklist and every setting.

**Tests:** a desktop touch-test suite (`make -C firmware/GrinderController/tests`) runs the real UI and motor code under simulated touches: 72 scripted tests plus randomised runs.

Status: v1.2.2, running on hardware with a 12 V motor.
