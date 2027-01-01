# scope-gui
[![CI](https://github.com/vfrank/scope-gui/actions/workflows/ci.yml/badge.svg)](https://github.com/vfrank/scope-gui/actions/workflows/ci.yml)

A native Linux oscilloscope application written in C11 using GTK 4 and Cairo, with a hardware-independent acquisition interface.

It can run entirely in software using the built-in simulator, or acquire real waveforms from a supported USB oscilloscope through the companion `libhantek` library.

![scope-gui in simulator mode, displaying two channels with voltage and time cursors and automatic measurements](docs/images/simulator.webp)

*Simulator mode: two channels, time and voltage cursors, and automatic waveform measurements.*

**Development status:** v0.1.0 (initial development release).

## Features

- Up to four physical channels, depending on the backend.
- Run, stop and single acquisition; adjustable timebase, vertical scale and probe attenuation.
- Collapsible channel settings and controls panel.
- Mouse-controlled channel positions, horizontal reference position and trigger level (where supported).
- Hardware edge triggering with selectable channel, slope and auto/normal sweep.
- Automatic waveform measurements: minimum, maximum, mean, peak-to-peak, RMS, AC RMS, frequency, period, duty cycle, pulse width and transition times.
- Time cursors and voltage cursors assigned to a selected channel.
- Software zoom and pan of stopped waveforms, without reconfiguring hardware.
- XY display, virtual math trace, FFT spectrum analysis, spectrum averaging, peak hold, markers, harmonics and THD.
- Quick and full zero calibration for supported hardware, with persistent per-device corrections and coverage status.
- Independent persistent settings profiles for each backend.

## Acquisition backends

| Backend | Description | Hardware required |
| --- | --- | --- |
| `simulator` | Built-in synthetic waveforms for development, experimentation and demonstrations | No |
| `hantek` | USB acquisition using the companion `libhantek` C library | Hantek 6254BE (verified model) |

The backend declares its available channels, ranges and trigger features. Controls are adapted to these capabilities; hardware-only functionality is not displayed for the simulator. The simulator uses a synthetic horizontal reference, not physical signal triggering.

Other devices can be supported by adding a backend without changing the waveform analysis and rendering modules. Compatibility with additional Hantek models has not been established.

## Dependencies

- A C11 compiler, CMake 3.16 or later, make and pkg-config.
- GTK 4 (4.6 or later), Cairo and GLib development libraries.
- For the optional Hantek backend: `libhantek` (0.1 series) and libusb-1.0 development files.

On Linux Mint, Ubuntu, Debian and Raspberry Pi OS:

```sh
sudo apt install build-essential cmake pkg-config \
    libgtk-4-dev libcairo2-dev libglib2.0-dev
```

For the Hantek backend, also install:

```sh
sudo apt install libusb-1.0-0-dev
```

On Fedora:

```sh
sudo dnf install gcc cmake make pkgconf-pkg-config \
    gtk4-devel cairo-devel glib2-devel
# Optional Hantek backend:
sudo dnf install libusb1-devel
```

Linux Mint has been used for GUI and hardware testing. The same build approach is intended for other Linux distributions and Raspberry Pi OS; ARM behavior and performance have not yet been verified on hardware.

## Build and run

### Simulator only (no oscilloscope or libhantek required)

From the root of this repository:

```sh
cmake -S . -B build-simulator \
    -DSCOPE_BACKEND_SIMULATOR=ON -DSCOPE_BACKEND_HANTEK=OFF
cmake --build build-simulator
ctest --test-dir build-simulator --output-on-failure
./build-simulator/scope-gui --backend=simulator
```

### Hantek and simulator

Clone the companion `libhantek` repository next to `scope-gui`, or use an existing checkout. A convenient development layout is:

```text
projects/
  libhantek/
  scope-gui/
```

From the root of the scope-gui repository, build the library first:

```sh
cmake -S ../libhantek -B ../libhantek/build
cmake --build ../libhantek/build
```

Then build scope-gui:

```sh
cmake -S . -B build \
    -DSCOPE_BACKEND_SIMULATOR=ON -DSCOPE_BACKEND_HANTEK=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

The sibling development build is detected as a convenience. It is not required: select another build with `-Dlibhantek_DIR=/path/to/libhantek/build`, or an installed package with `-DCMAKE_PREFIX_PATH=/path/to/prefix`. The application links against `libhantek::hantek` using the CMake package.

To build only the Hantek backend, set `-DSCOPE_BACKEND_SIMULATOR=OFF -DSCOPE_BACKEND_HANTEK=ON` in a separate build directory. At least one backend must be enabled.

### Launch

```sh
./build/scope-gui --list-backends
./build/scope-gui --backend=simulator
./build/scope-gui --backend=hantek
```

When no backend is requested, the simulator is selected if compiled in; otherwise the first available backend is selected.

For access to the Hantek USB device as a regular user, follow the USB permission instructions in the companion library README. Do not run the GUI as root simply to bypass USB permissions.

## Operation

| Control | Action |
| --- | --- |
| Run / Stop / Single | Start acquisition, stop acquisition or request one frame |
| Left-side channel marker | Drag vertically to change the displayed channel position |
| Top reference marker | Drag horizontally to change trigger/reference position |
| Right-side trigger marker | Drag vertically to adjust the hardware trigger level when available |
| Time cursors / channel Cursor | Enable and drag the respective cursor pair |
| Meas | Show selectable automatic measurements |
| XY / FFT | Switch analysis display |
| Scroll wheel over stopped waveform | Software zoom |
| Middle-button drag on stopped waveform | Pan the zoomed view |
| Middle-button double-click | Reset software zoom |

Use the probe multiplier matching the physical probe. A display zoom is not a change in acquired sample interval.

For zero calibration, warm up the oscilloscope, disconnect all external signals and ground all four inputs before starting. The full Hantek calibration covers 288 corrections across the supported ADC modes, ranges and bandwidth-limit states. Calibration availability and status depend on the selected backend.

## Persistent data

Settings are stored in a separate named profile for each backend:

```text
$XDG_CONFIG_HOME/scope-gui/settings.ini
$XDG_DATA_HOME/scope-gui/calibration/hantek/<serial>/runtime_zero.csv
```

The default base directories are `~/.config` and `~/.local/share`, respectively. The application imports corresponding legacy files from `hantek-gui` when the new destination file does not yet exist; it preserves the originals.

## Architecture

```text
GTK 4 / Cairo interface
           |
       Controller
           |
    Acquisition worker
           |
    Acquisition source
      /             \
 Simulator        Hantek USB
                      |
                  libhantek
```

The acquisition worker handles device I/O outside the GTK main thread. The waveform mailbox transfers completed frames to the display. Waveform measurements, cursors, math, FFT and XY processing are independent of the hardware transport. The backend registry selects the source by its stable identifier; calibration is an optional backend service.

### Source layout

```text
src/
  acquisition_*     Acquisition configuration, capabilities and worker
  backend_registry  Backend selection and lifecycle
  source_*          Simulator and hardware adapters
  waveform_*        Frame data, display, analysis and signal processing
  spectrum_*        FFT display and spectrum processing
  *_controls        GTK input controls
  app_*             Settings and persistent storage
tests/              Hardware-free and mock-based regression tests
docs/               Documentation and screenshots
```

## Testing and limitations

Run the test suite with `ctest --test-dir <build-directory> --output-on-failure`. The tests exercise acquisition and source lifecycle, configuration, mailbox handling, settings, waveform measurements, cursors, zoom, math, FFT, harmonics and XY behavior without a physical oscilloscope.

The application is in active development. Slow timebases and difficult trigger conditions can increase acquisition latency; absolute analog and timing accuracy depend on the instrument and its calibration. Hardware validation so far centers on one Hantek 6254BE. The application is not a substitute for calibrated test equipment in applications requiring certified measurements.

## License

Repository license selection is pending. This README does not establish a license.

scope-gui is an independent project and is not an official Hantek product.
