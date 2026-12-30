# Teaky V5 hardware test

Checks the components of the Teaky V5 board and prints the result over USB.

    . ../env.sh
    idf.py -p /dev/cu.usbmodem2101 flash monitor

Leave the monitor with Ctrl-].

The tests run once after boot. After that the LED blinks, GPS and sensor values are printed
continuously and button presses are reported.

CAN is used in listen-only mode, the termination resistor stays off.
Wi-Fi and Bluetooth are not tested.
