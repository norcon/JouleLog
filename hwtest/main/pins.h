#pragma once

// Teaky V5, from schematic and netlist
#define PIN_IMU_INT1     0
#define PIN_CAN_TERM_EN  1   // high = termination resistor on
#define PIN_CAN_TX       2
#define PIN_CAN_RX       3
#define PIN_GNSS_TO_MCU  4
#define PIN_MCU_TO_GNSS  5
#define PIN_I2C_SDA      6
#define PIN_I2C_SCL      7
#define PIN_STATUS_LED   8   // low = on, shared with button SW3
#define PIN_BOOT         9   // button SW2
#define PIN_CAN_SHDN     14  // high = transceiver off
#define PIN_GNSS_ON      15  // low = powered
#define PIN_CAN_STB      16  // high = Standby
#define PIN_GNSS_RESET   17  // left unconnected
#define PIN_SD_ON        18  // low = powered
#define PIN_SD_CMD       19
#define PIN_SD_CLK       20
#define PIN_SD_DATA0     21
#define PIN_BUZZER       22  // low = current through the buzzer
#define PIN_SD_DATA3     23
