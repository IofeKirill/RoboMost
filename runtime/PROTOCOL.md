# EV3 Studio C++ runtime protocol v1

The student writes ordinary `int main()` without includes. The IDE generates a
wrapper which includes `ev3.h`, renames the student's `main` to `ev3_user_main`,
and links the native runtime modules (`runtime.cpp`, `launcher.cpp`, `screen.cpp`, `screen_api.cpp`, `extra_api.cpp`, `device_config.cpp`, `sensor_api.cpp`). The runtime has no Qt, Python or
Node.js dependency. Windows builds link `ws2_32`; POSIX builds use `-pthread`.

## Public command semantics

Motor ports are `A`, `B`, `C`, `D`; input ports are `S1` through `S4`.
Configure the connected devices in Studio before running the model. A read
selects the sensor mode required by that command; switching modes on a real
sensor takes time. Concurrent tasks share the same physical sensor and mode.

| Command | Meaning and units |
|---|---|
| `SetMotorPower(port, percent)` | Unregulated output, signed percentage from -100 to 100 |
| `SetMotorSpeed(port, percent)` | Regulated speed, signed percentage from -100 to 100 |
| `SetMotorDegrees(port, speed, degrees, brake, wait)` | Percentage magnitude and signed encoder angle; optional braking and waiting |
| `SetMotorTime(port, speed, milliseconds, brake)` | Percentage and duration in milliseconds |
| `StopMotor(port, brake)`, `StopAllMotors(brake)` | Stop one motor or all motors; omitted braking uses the per-port brake setting (initially true) |
| `GetMotorEncoder(port)`, `ResetMotorEncoder(port)` | Read the encoder in degrees or set its logical zero |
| `IsMotorBusy(port)` | Whether an angle-controlled move is still running |
| `GetMotorSpeed(port)` | Measured encoder degrees/second (physical adapter samples two encoder readings at least 20 ms apart) |
| `GetMotorPower(port)` | Last requested power/speed percentage; this is not measured electrical power |

The compatibility conversion uses nominal 1050 degrees/second for Large and 1500 for Medium. It is not a measured guarantee for every motor, battery and load. `GetMotorSpeed` reads angular movement; `GetMotorRPM` divides measured degrees/second by six.
For compatibility, `Motor(port, power)` retains unregulated percentage output,
`MotorSpeed(port, degreesPerSecond)` retains the older regulated degrees/second
interface, and `Encoder`, `ResetEncoder`, `MotorBusy`, `MotorDegrees` and
`MotorTime` remain available. New examples use the canonical `Set...`/`Get...`
motor names. `GetMotorSpeed` and `GetMotorPower` deliberately have different
units.

### Color sensor: five public modes

| `ColorSensorMode` | Firmware mode | Read command and result |
|---|---|---|
| `Reflected` | 0 | `GetColorReflected(port)`: reflected red-light intensity, 0–100% |
| `Ambient` | 1 | `GetColorAmbient(port)`: ambient-light intensity, 0–100% |
| `Color` | 2 | `GetColor(port)`: LEGO color ID, 0–7 |
| `ReflectedRaw` | 3 | `GetColorReflectionRaw(port)`: `RawReflection {light, background}` |
| `RGBRaw` | 4 | `GetColorRGBRaw(port)`: `RGB {red, green, blue, background}` |

`SetColorSensorMode(port, mode)` selects one of these five modes;
`GetColorSensorMode(port)` reports the selected mode. Each mode-specific read
selects its own mode automatically. The factory calibration mode is not exposed
as a normal student mode.

Raw values come from the physical sensor's raw UART modes. They are not
percentages multiplied by a constant. In `RawReflection`, `light` is the
reflection difference `LED-off sample - LED-on sample`, and `background` is the
LED-off sample. These are the c4ev3 raw-reflection semantics; `light` does not
mean the untouched LED-on sample. `RGB` contains the three raw color channels
and the fourth background channel. Physical raw channels do not have a fixed
calibrated range; readings often fall around 0–400 and need black/white
calibration for the actual mounting and surface. They are not display RGB
values from 0–255. The model uses a 0–1020 color-channel scale and a separate
modeled ADC background near 600. Physical noise, illumination and calibration
are not reproduced exactly by this optical approximation.

`GetColorHSV(port)` returns `HSV {hue, saturation, value}` with hue in degrees
from 0 to less than 360, and saturation/value in percent from 0 to 100.
`GetColorHue`, `GetColorSaturation` and `GetColorValue` return the corresponding
components. HSV is calculated in software from raw RGB; it is not a sixth
firmware mode. Each component helper performs a read, so use one `GetColorHSV`
call when all three components must come from the same sample.

Use `SetColorCalibration(port, black, white)` with two `RGB` readings to set
per-channel black and white points. The RGB channels are normalized between
these points before the HSV conversion. The background channel is retained in
raw readings and is not a fourth HSV color component. Calibration does not
overwrite the sensor's factory calibration. `ResetColorCalibration(port)`
restores the runtime defaults: black 0 and white 1020 for each color channel.
Each white point must exceed its black point; invalid calibration raises a C++
exception. `ReadColorLight`, `ReadAmbientLight` and `ReadColor` remain compatible
names for the corresponding reads. Legacy `ReadRGB` returns the three color
channels; use `GetColorRGBRaw` when the background channel is needed.

### Other sensors

| Command | Result |
|---|---|
| `GetUltrasonicDistance(port)` | Continuous ultrasonic distance in centimetres |
| `GetUltrasonicDistanceInches(port)` | Continuous ultrasonic distance in inches |
| `GetUltrasonicSingleDistance(port)` | A new single-ping distance in centimetres |
| `GetUltrasonicSingleDistanceInches(port)` | A new single-ping distance in inches |
| `GetUltrasonicListen(port)` | Whether ultrasound from another source is detected |
| `GetTouch(port)` | Whether the touch sensor is pressed |
| `GetGyroAngle(port)`, `GetGyroRate(port)` | Angle in degrees and angular rate in degrees/second |
| `GetGyroAngleAndRate(port)` | `GyroReading {angle, rate}` from combined firmware mode 3 |
| `ResetGyro(port)` | Reset the angle zero |
| `GetIRProximity(port)` | Infrared proximity, 0–100; this is not a centimetre reading |
| `GetIRBeacon(port, channel)` | `IRBeacon {heading, distance, detected}` for channel 1–4 |
| `GetIRRemote(port, channel)` | Firmware remote-button code 0–11 for channel 1–4 |

IR beacon heading is a relative bearing; distance is an approximate beacon
proximity reading, not centimetres. When no beacon is detected,
`detected == false` and the distance sentinel is 128. IR channels default to 1.
Remote codes are: 0 none, 1 upper-left, 2 lower-left, 3 upper-right,
4 lower-right, 5 both upper, 6 upper-left + lower-right,
7 lower-left + upper-right, 8 both lower, 9 beacon, 10 both left,
11 both right. The touch hardware API provides a pressed state, not a hardware
bump counter.

The physical adapter spaces successive ultrasonic single-ping triggers by at
least 250 ms. Frequent mode changes or triggers can otherwise make the sensor
temporarily stop responding. This guard can make a physical single-shot read
block; it is not a simulation-time delay. Continuous reads are preferable for
fast control loops. Ultrasonic listening can also react to other loud acoustic
sources. In the model, listening detects another robot's ultrasonic sensor
within 2550 mm, or a configured `listen` override. Acoustic occlusion and noise
are not modeled. Physical behavior of the expanded sensor API remains unverified on a
real brick until hardware testing is completed.

Legacy `ReadUltrasonic`, `ReadTouch`, `ReadGyro`, `ReadGyroRate` and `ReadIR`
remain aliases for their corresponding basic readings.

### Text and language

C++ comments and UTF-8 string literals may contain Russian text. `Print` writes
ordinary program output, which the Studio console can display as UTF-8. The
shared screen renderer includes ASCII and Russian Cyrillic bitmap glyphs and decodes UTF-8. The same fonts and pixels are used by the model and physical framebuffer. Other unsupported Unicode characters are replaced with the renderer's fallback glyph. The legacy c4ev3 `LcdText` path itself remains ASCII-only; new `ScreenText` uses the shared renderer instead.

## Simulator transport

One TCP connection per student process, restricted to IPv4 loopback. Environment:

- `EV3STUDIO_PORT`: listening port, 1–65535;
- `EV3STUDIO_TOKEN`: opaque per-session authorization token;
- `EV3STUDIO_ROBOT`: integer robot id, defaults to 0.

Handshake: `HELLO<TAB>token<TAB>robotId<LF>` → `OK<LF>`.
Request: `operation<TAB>arg0<TAB>arg1...<LF>`.
Response: `OK<TAB>value<LF>` (empty value allowed) or
`ERR<TAB>message<LF>`. Every argument, response value and error message uses
UTF-8 with `%HH` escaping of all bytes outside `[A-Za-z0-9_.~-]`. The token and
robot id in the handshake are unescaped, and generated by the host.

All requests from C++ tasks share one mutex and connection; request-response
pairs cannot interleave. Frames are capped at 1 MiB on the client. A socket
receive timeout is 10 real seconds. EOF/network errors become C++ exceptions,
which the launcher reports on stderr. stdout remains ordinary program output.

| Operation | Arguments | Return |
|---|---|---|
| `motor` | A/B/C/D, signed power | empty |
| `motor_speed` | A/B/C/D, degrees per second | empty |
| `motor_speed_percent` | A/B/C/D, regulated signed percentage | empty |
| `motor_actual_speed` | port | measured encoder degrees/second |
| `motor_power` | port | last requested signed percentage |
| `motor_degrees` | port, power magnitude, signed angle, brake 0/1 | empty |
| `motor_stop` | port, brake 0/1 | empty |
| `motor_busy` | port | 0/1 |
| `encoder` | port | degrees |
| `encoder_reset` | port | empty |
| `color_reflected`, `color_ambient` | input 1–4 | percent 0–100 |
| `color_id` | input | LEGO color code 0–7 |
| `color_rgb` | input | legacy `red,green,blue`, raw channels (model 0–1020) |
| `color_reflection_raw` | input | `light,background` raw reflection difference and background |
| `color_rgb_raw` | input | `red,green,blue,background`, raw sensor channels |
| `color_mode_set` | input, mode0–4 | empty |
| `color_mode` | input | selected mode0–4 |
| `ultrasonic` | input | centimetres |
| `ultrasonic_inches` | input | inches |
| `ultrasonic_single` | input | new single-ping distance in centimetres |
| `ultrasonic_single_inches` | input | new single-ping distance in inches |
| `ultrasonic_listen` | input | 0/1 |
| `gyro_angle`, `gyro_rate` | input | degrees, degrees/second |
| `gyro_combined` | input | `angle,rate` in degrees and degrees/second |
| `gyro_reset` | input | empty |
| `touch` | input | 0/1 |
| `ir_proximity` | input | 0–100 |
| `ir_beacon` | input, channel1–4 | `heading,distance`; missing distance128 |
| `ir_remote` | input, channel1–4 | firmware button code0–11 |
| `time` | — | milliseconds of simulation time |
| `buttons` | — | bitmap Up1,Enter2,Down4,Right8,Left16,Back32 |
| `led` | pattern0–6 | empty |
| `tone` | Hz, duration ms, volume0–100 | empty |
| `screen_clear` | — | empty |
| `screen_text` | x,y,text | empty |
| `watch` | name, printable value | empty |
| `mail_connect` | peer robot id/name, or `*` to listen | empty |
| `mail_send` | mailbox, `text`/`number`/`bool`, value | empty |
| `mail_available` | mailbox | queue count or0/1 |
| `mail_read` | mailbox | next value, removed from queue |

`MotorTime` uses `motor`, `Wait`, then `motor_stop`. `MotorDegrees(wait=true)`
polls `motor_busy`. Negative angle means reverse, power is a magnitude.
`Wait` polls simulation time and sleeps briefly in real time to yield; pausing
and acceleration therefore apply to all tasks consistently. A CPU-only loop
which never calls the API remains a normal native CPU loop; the IDE must kill
the worker process when the user clicks Stop.

## Tasks and observability

`StartTask` starts a real thread (std::thread on the desktop, pthread on the
brick). The stock-compatible c4ev3 GCC8 toolchain does not provide
libstdc++ std::thread, so the internal platform adapter uses its pthread API. `StopTask` requests cooperative
cancellation; API calls and `Wait` test it. `WaitTask` waits and rethrows task
errors. User loops may test `TaskShouldStop`. `SharedValue<T>` wraps `std::atomic`
for elementary shared values; compound data needs the ordinary C++ mutex tools.
Returning from `main` requests cancellation, stops motors, waits up to100ms for
tasks, then permits the worker process to exit. The IDE's Stop button must kill
the process and clear its modeled motor state even if user code is stuck.

`Watch("name", value)` publishes a variable explicitly. This runtime does not
claim automatic debugger inspection of arbitrary locals, objects or classes.

## Physical EV3 target

Compile `runtime/brick` with a compatible ARM/Linux C/C++17 toolchain for the
stock EV3 kernel and runtime. CMake builds the vendored c4ev3 C API as C99, the
Studio bridge and student sources as C++17. Output: `program.elf`. The host
compiler used for the Windows IDE is a separate toolchain.

Physical commands access the stock `/dev/lms_*` drivers through c4ev3. No
`ev3dev` sysfs interface and no SD-card boot are used. Hardware and ARM binary
validation require a real EV3. A successful host syntax/link check does not
prove runtime compatibility with a brick.

Bluetooth between Studio programs uses c4ev3's RFCOMM channel2, distinct from
the firmware UI channel1. Pair the bricks in the EV3 UI beforehand. Receiver:
`WaitForRobot()`; sender: `ConnectRobot("name or AA:BB:CC:DD:EE:FF")`. Messages
use newline-terminated percent-escaped mailbox/type/value frames and are queued
by a receiver thread. This is Studio-to-Studio messaging, not wire-compatible
with LEGO EV3-G mailbox programs. The PC can remain connected over USB;
simultaneous PC Bluetooth/robot Bluetooth topology needs hardware tests.

The regulated `SetMotorSpeed` adapter uses the stock driver's speed percentage.
Compatibility `MotorSpeed` converts degrees/second using the configured motor profile. `GetMotorSpeed` samples encoder movement over a short interval. `GetMotorPower` reports the
requested percentage, not motor current or measured electrical power.

Sensor modes and raw formats were checked against the vendored c4ev3 sources,
the [LEGO firmware developer kit](https://www.lego.com/cdn/cs/set/assets/blt77bd61c3ac436ea3/LEGO_MINDSTORMS_EV3_Firmware_Developer_Kit.pdf),
and the [ev3dev sensor-driver mode tables](https://docs.ev3dev.org/projects/lego-linux-drivers/en/ev3dev-buster/sensor_data.html).
The latter documents the physical sensor protocol; the Studio physical adapter
still uses stock firmware drivers rather than booting ev3dev.

The vendored c4ev3 source is GPL-2.0-or-later; preserve its license and notices.
See `vendor/c4ev3/LICENSE`, `UPSTREAM_COMMIT` and the upstream source URL:
https://github.com/c4ev3/EV3-API .


## Version 0.3 extensions

### Device configuration and aliases

The IDE injects a generated C++ header with validated aliases, for example `constexpr SensorPort COLOR_LEFT = S1;`. Aliases do not rename physical ports. Runtime settings are UTF-8 `key=value` records in `studio-config.txt`, selected by `EV3STUDIO_CONFIG` on the desktop. Keys include `motor.B.type`, `.reverse`, `.brake`, `sensor.1.type`, `.mode`, and flattened settings such as `.channel`, `.black`, `.white`, `.i2cAddress7bit`, `.i2cRegister`, `.i2cReadLength`, `.i2cFormat`, `.i2cWrite`. Numeric arrays are comma-separated; booleans are `0`/`1`. Windows paths and environment values are converted through wide Win32 APIs; physical ARM builds do not require filesystem libraries.

`GetSensorValues` reads all channels of the configured mode, `GetSensorValue(port,index)` selects one channel, and `SetSensorMode`/`GetSensorMode` use the stable mode keys in `SensorCatalog`. Type/mode mismatches and disconnected ports report errors. Mode-specific reads still select the necessary sensor mode. Each gyro has its own zero/offset. Project black/white RGB calibration initializes the HSV normalizer; runtime `SetColorCalibration` can replace it.

Touch Bump counts complete, debounced contact/release cycles. Model input is sampled during physics steps; the physical backend polls configured touch ports and brick buttons every 10 ms independently of longer I²C transactions. The configured `debounceMs` defaults to 20 ms. `GetTouchBumps` and `ResetTouchBumps` expose the counter; Bump is software counting rather than a second physical touch channel.

The generic adapter includes EV3 modes, raw channel-1 IR Advanced, Energy Meter, NXT color/light/sound/ultrasonic and configurable I²C. Energy channels are input V/A, output V/A, joules, input watts, output watts. NXT color uses raw ADC channels 0–4095. I²C uses a seven-bit address, register, up to 32 bytes, optional write bytes, and an explicit byte order/number format. External sensor simulation uses the test values configured by the user, not fictitious spatial measurements. Hardware execution still requires a compatible connected device.

### Motors, buttons and sound

`SetMotorTarget` is absolute relative to encoder zero; existing `SetMotorDegrees` is relative. Motor reversal and brake mode persist for the running program. Explicit brake arguments override the stored mode. Absolute target coordinates are raw encoder coordinates; reversal affects continuous and relative motion. `SetMotorSync`, `SetMotorSyncTime`, and `SetMotorSyncEncoder` use turn ratios -100…100: zero is straight, ±50 holds one wheel, ±100 turns the wheels oppositely. The hardware adapter converts this range to the driver's ±200 range and preserves caller port order.

Button counters record press/release edges. Waiting is cooperative and cancellable; generated button events affect the program's input state, not the firmware's global UI. The ten LED patterns include the three pulse patterns.

Tone frequencies are zero (silence) or 250–10000 Hz, durations 0–60000 ms, and volume 0–100. Every public duration is in milliseconds. Zero duration stops sound and never requests an endless hardware tone. `QueueTone` serializes tones through a cancellable task; stopping clears the queue. `SetSoundVolume` changes the default volume used by `PlayTone` when its argument is omitted. `PlaySoundFile`, `StopSound`, and `IsSoundPlaying` handle file playback. The desktop receives sound events from World; hardware streams validated PCM without unsafe concurrent closure of the vendor file player. Normalized `.ev3.wav` sidecars are preferred; supported native files are mono PCM 8/16-bit at 8000 Hz and raw RSF. Compressed ADPCM RSF is not accepted by the physical adapter.

### Screen framebuffer

`screen_frame` takes exactly 5888 hexadecimal characters: 2944 packed bytes, 23 bytes per row ×128 rows; pixel X is bit `X%8`, least significant first. Snapshot `screenFrame` contains the same HEX representation. All drawing is performed by the shared native monochrome buffer before transmission. The display bridge copies the packed data into the stock LCD framebuffer. Legacy `screen_clear`/`screen_text` remain readable; they clear a previous `screenFrame` so old clients are not masked by stale graphics.

### Files and power

`RuntimeResourcePath` resolves project resources through `EV3STUDIO_ASSET_DIR` and then the current directory. `FileDataPath` resolves a relative data name beneath `EV3STUDIO_DATA_DIR` or `data/`; write helpers create parent directories. The brick launcher changes into its deployed program directory. Text helpers preserve UTF-8 contents; ordinary C++ binary/text streams remain available.

`GetBatteryVoltage` returns volts and `GetBatteryCurrent` amperes. The physical bridge reads `/dev/lms_analog` using the official production-hardware ADC calibration; prototype EV3 hardware needs a different calibration. The model uses explicit configured battery values. The model can store a power-down timer for exercises. Live stock-firmware sleep policy resides in private VM state and is not changed by writing its saved settings file; the physical timer operation reports unsupported rather than pretending to modify the live firmware timer.

Physical `WaitForRobot` accepts RFCOMM channel2 in 50ms polling steps with cooperative cancellation; connection waiting and mailbox sends release the common hardware-operation mutex so other tasks can continue controlling motors.
