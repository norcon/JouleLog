# JouleLog

CAN logger firmware for Tesla Model 3. It runs on the hardware of the
[Teaky](https://github.com/teaky-project/teaky) data logger (V5, ESP32-C6). It listens to the car's CAN bus, records the frames to an SD card
and shows decoded values on a web page. New versions can be installed over the
air from the web page.

This is a private project. It is not affiliated with or endorsed by Tesla or the Teaky project.

![Web interface with sample data](docs/screenshot.png)

*The picture shows sample data.*

## Status

Experimental. Tried on one rear wheel drive Model 3.

| Area | Status |
|---|---|
| Boot, Wi-Fi, status page, watchdog, deep sleep | tested on the board |
| Handling about 4500 frames/s | tested with synthetic load, without SD card |
| Logging to the SD card | tested in the car; full load and pulled card tested on the board |
| Formatting the card from the web page | untested |
| Home Wi-Fi | tested on the board |
| Update check against GitHub | tested on the board |
| Installing an update from GitHub | tested on the board |
| Update by file upload | untested |
| Rollback of a crashing firmware | tested on the board |
| Trips and charging sessions | only tested on the computer with made-up frames |
| Decoding of vehicle values | plausible on two drives of one rear wheel drive Model 3 |
| CAN reception in the car | tested |
| Power from the OBD connector | tested in the car, with pins 4 and 5 connected |
| Wake-up by CAN | untested |

## Safety

- The firmware **never transmits** on the CAN bus (listen-only), the termination resistor stays off.
- The car maker does not support third-party devices on the vehicle bus. Use at your own risk,
  including possible effects on the car and its warranty.
- Do not operate it while driving.
- The device may drain the 12 V battery while the bus is awake. There is no undervoltage cut-off.
- Recordings and the status page contain the GPS position. The status page can be read without a
  password from the home network, and the Wi-Fi password is stored unencrypted in flash.
- Anyone in the home network can start an update to the latest release. Updates are downloaded over
  HTTPS from this repository and are not signed separately.

## Hardware

- Assembled Teaky V5
- Adapter cable from the car's diagnostic connector (Model 3 from 2019: 26 pin) to OBD-II,
  vehicle CAN on pins 6 and 14
- The board takes +12 V from OBD pin 16 and ground from **pin 5**. Some adapter cables only wire
  ground on pin 4: then connect pins 4 and 5 at the board's OBD plug (or bridge the unpopulated `R10`),
  otherwise the board only runs on USB power
- microSD card (FAT32)

## Install

Download `joulelog-full.bin` from the [latest release](https://github.com/norcon/JouleLog/releases/latest)
and flash it once over USB with [esptool](https://docs.espressif.com/projects/esptool/) (this erases saved settings):

    esptool.py --chip esp32c6 write_flash 0x0 joulelog-full.bin

The password of the device's Wi-Fi is generated at the first start and printed on the serial console
(115200 baud). It can be changed in the Setup tab.

## Update

With home Wi-Fi set up, open the **System** tab: the device looks for a newer release on GitHub,
tap **Install**. This also works from the home network. Alternatively upload a `joulelog.bin` there,
which is only possible on the device's own Wi-Fi. A new firmware has to run for 60 s, otherwise
the previous one is started again at the next reset. This does not catch a version that runs
stably but no longer connects; reflash over USB in that case.

## Build and flash

Requires [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32c6/get-started/)
5.5 (developed with 5.5.7).

    # optional: choose the Wi-Fi password for the first start
    cp logger/main/secrets.example.h logger/main/secrets.h
    . ./env.sh
    cd logger
    idf.py -p /dev/cu.usbmodem* flash monitor

The port name depends on the operating system (Linux usually `/dev/ttyACM0`).
A sleeping board does not show up on USB: press SW1 (reset). It stays awake while connected
to a computer.

## Usage

- While awake the device opens the Wi-Fi `joulelog-xxxx`, page: http://192.168.4.1/
- Tab **Setup**: enter home Wi-Fi (WPA2 or WPA3, no enterprise login), used for updates and to
  open the page from home. This is only possible on the device's own Wi-Fi.
- Tabs **Drive** and **Battery** also list the last trips and charging sessions (20 records in
  total). They are computed from the odometer and energy counters of the car. A record is closed
  2 minutes after parking (charging: 1 minute after it ends) or when the device goes to sleep.
  Running ones are stored every 10 s and when they stop, so they survive if the car cuts the power.
- The car may switch off the diagnostic connector when you leave: the device is then off until the
  car wakes up, without web page and without recording
- Tab **System**: card usage, load, stability, firmware update, format the card (tap twice, erases
  everything)
- Hold SW3 for two seconds to pause logging (before removing the card), again to resume
- LED: short flash every 2 s = logging, fast blinking = no card

## Reading recordings

    python3 tools/jlg2log.py L0000001.JLG

Creates a `.log` (candump, for SavvyCAN and python-can) and a `.csv` with position, speed and
acceleration. File format: `logger/main/record.h`. Once GPS has the time, files on the card are
dated (UTC).

A new file starts after every wake-up and every 64 MB. Below 512 MB free (a tenth on small
cards) the oldest own logs are deleted. If other files take up the space, this affects all of
the device's logs.

## Behaviour

- Bus quiet for 60 s: deep sleep, CAN traffic wakes it up
- 15 s watchdog; after 3 crashes in a row safe mode (CAN and card only, no web page and therefore
  no updates over the air)
- Logging pauses while an update is installed
- Data is synced to the card every 0.5 s, which is about what is lost if the power is cut
- SD error: remount the card, start a new file and write the unconfirmed data again (some records can
  then be in both files)
- GPS silent for 30 s: power cycle the receiver
- Wi-Fi, GPS or sensor errors do not stop logging
- CAN RX stuck low: no wake-up by CAN, check again every 5 minutes

## Release

Set `PROJECT_VER` in `logger/CMakeLists.txt`, add `docs/releases/vX.Y.Z.md`, then push the tag
`vX.Y.Z`. GitHub Actions builds the firmware and publishes the release.

## Development

    tools/test.sh                                      # host checks
    idf.py -B build-bench -DBENCH=1 flash monitor      # full load, with card a 30 s write test
    idf.py -B build-sleep -DSLEEPTEST=1 flash monitor  # sleep with timer wake-up
    idf.py -B build-fault -DFAULT=crash flash monitor  # crashes, safe mode
    idf.py -B build-hang -DFAULT=hang flash monitor    # watchdog

Layout: `logger/` firmware, `hwtest/` component test for the board, `tools/` converter and tests.

## Sources

See [THIRD_PARTY.md](THIRD_PARTY.md). The pin assignment follows the Teaky design files
(osdyne, CC BY-SA 4.0); none of those files are included.

## License

MIT, see [LICENSE](LICENSE). For the imported CAN definitions the notes in
[THIRD_PARTY.md](THIRD_PARTY.md) apply as well.
