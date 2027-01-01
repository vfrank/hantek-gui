# Changelog

## Unreleased

## 0.1.0

Initial development release of the hardware-independent GTK 4 oscilloscope application.

### Added

- Simulator and Hantek USB backends, independently selectable at build time and at application startup.
- Backend registry and capability-driven channel, vertical range, timebase, trigger and optional calibration controls.
- Threaded acquisition worker, waveform mailbox, run/stop/single controls and hardware edge triggering where supported.
- Interactive timebase, channel position, probe multiplier and trigger controls, with collapsible channel and control panels.
- Time and voltage cursors, stopped-waveform zoom and pan, and channel-colored automatic waveform measurements.
- Virtual math trace, XY display, FFT, spectrum averaging, peak hold, markers, harmonic measurements and THD.
- Quick and full zero calibration for supported hardware, persistent per-device corrections and calibration coverage display.
- Separate settings profiles for each backend and migration of legacy hantek-gui settings and calibration files.
- CMake integration with libhantek 0.1 packages and a simulator-only build without libhantek.
- Hardware-free regression tests and CI covering simulator-only, Hantek-only and combined builds on Ubuntu 22.04, plus combined builds on Ubuntu 24.04.

### Validation and limitations

- Linux Mint GUI and Hantek 6254BE hardware operation have been tested.
- Hantek backend requires libhantek 0.1; the simulator requires no instrument.
- Raspberry Pi hardware performance and support for other oscilloscope models remain unverified.
- This is a pre-1.0 release; configuration and backend interfaces may evolve.
