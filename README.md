# JouleLog

CAN logger firmware for Tesla Model 3. It runs on the hardware of the
[Teaky](https://github.com/teaky-project/teaky) data logger (V5, ESP32-C6). It listens to the car's CAN bus, records the frames to an SD card
and shows decoded values on a web page and in Home Assistant.

This is a private project. It is not affiliated with or endorsed by Tesla or the Teaky project.

![Web interface with sample data](docs/screenshot.png)

*The picture shows sample data.*

## Status

Experimental. **Not yet tried in a car.**

| Area | Status |
|---|---|
| Boot, Wi-Fi, status page, watchdog, deep sleep | tested on the board |
| Handling about 4500 frames/s | tested with synthetic load, without SD card |
| Decoding of vehicle values | only checked against DBC files |
| SD card logging and formatting | untested |
| Home Wi-Fi and MQTT | untested |
| CAN reception and wake-up in the car | untested |

## Safety

- The firmware **never transmits** on the CAN bus (listen-only), the termination resistor stays off.
- The car maker does not support third-party devices on the vehicle bus. Use at your own risk,
  including possible effects on the car and its warranty.
- Do not operate it while driving.
- The device may drain the 12 V battery while the bus is awake. There is no undervoltage cut-off.
- Recordings, the status page and MQTT contain the GPS position. The status page can be read
  without a password from the home network, MQTT runs without TLS, and credentials are stored
  unencrypted in flash.

## Hardware

- Assembled Teaky V5
- Adapter cable from the car's diagnostic connector (Model 3 from 2019: 26 pin) to OBD-II,
  vehicle CAN on pins 6 and 14
- microSD card (FAT32)

## Build and flash

Requires [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32c6/get-started/)
5.5 (developed with 5.5.7).

    cp logger/main/secrets.example.h logger/main/secrets.h
    # set a Wi-Fi password in secrets.h
    . ./env.sh
    cd logger
    idf.py -p /dev/cu.usbmodem* flash monitor

The port name depends on the operating system (Linux usually `/dev/ttyACM0`).
A sleeping board does not show up on USB: press SW1 (reset). It stays awake while connected
to a computer.

## Usage

- While awake the device opens the Wi-Fi `joulelog-xxxx`, page: http://192.168.4.1/
- Tab **Setup**: enter home Wi-Fi (WPA2 or WPA3, no enterprise login) and MQTT broker. This is
  only possible on the device's own Wi-Fi. The sensors appear in Home Assistant through MQTT
  discovery.
- Tab **System**: card usage, load, stability, format the card (tap twice, erases everything)
- Hold SW3 for two seconds to pause logging (before removing the card), again to resume
- LED: short flash every 2 s = logging, fast blinking = no card

## Reading recordings

    python3 tools/jlg2log.py L0000001.JLG

Creates a `.log` (candump, for SavvyCAN and python-can) and a `.csv` with position, speed and
acceleration. File format: `logger/main/record.h`.

A new file starts after every wake-up and every 64 MB. Below 512 MB free (a tenth on small
cards) the oldest own logs are deleted. If other files take up the space, this affects all of
the device's logs.

## Behaviour

- Bus quiet for 60 s: deep sleep, CAN traffic wakes it up
- 15 s watchdog; after 3 crashes in a row safe mode (CAN and card only)
- SD error: remount the card, start a new file
- GPS silent for 30 s: power cycle the receiver
- Wi-Fi, GPS or sensor errors do not stop logging
- CAN RX stuck low: no wake-up by CAN, check again every 5 minutes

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
