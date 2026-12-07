/*
 * Elecrow ThinkNode M8 (nRF52840 + SX1262 + SSD1681 watch).
 * Pins: Meshtastic variants/nrf52840/ELECROW-ThinkNode-M8. No LEDs on the board.
 * Names and USB IDs as the stock Elecrow bootloader (0.10.0, Board-ID
 * nRF52840-ThinkNode-M8-v1, 239A:00DA).
 */

#ifndef _THINKNODE_M8_H
#define _THINKNODE_M8_H

#define _PINNUM(port, pin)    ((port)*32 + (pin))

/*------------------------------------------------------------------*/
/* LED
 *------------------------------------------------------------------*/
#define LEDS_NUMBER       0
#define LED_STATE_ON      1

/*------------------------------------------------------------------*/
/* BUTTON
 *------------------------------------------------------------------*/
#define BUTTONS_NUMBER    2
#define BUTTON_1          _PINNUM(0, 12)  // Function button E: hold at reset -> UF2/USB DFU
#define BUTTON_2          _PINNUM(0, 6)   // Crown push: with E at reset -> BLE OTA DFU
#define BUTTON_PULL       NRF_GPIO_PIN_PULLUP

//--------------------------------------------------------------------+
// BLE OTA
//--------------------------------------------------------------------+
#define BLEDIS_MANUFACTURER  "ELECROW"
#define BLEDIS_MODEL         "ThinkNode-M8"

//--------------------------------------------------------------------+
// USB
//--------------------------------------------------------------------+
#define USB_DESC_VID           0x239A
#define USB_DESC_UF2_PID       0x00DA
#define USB_DESC_CDC_ONLY_PID  0x00DA

#define UF2_PRODUCT_NAME  "ELECROW ThinkNode-M8"
#define UF2_VOLUME_LABEL  "ThinkNodeM8"
#define UF2_BOARD_ID      "nRF52840-ThinkNode-M8-v1"
#define UF2_INDEX_URL     "https://www.elecrow.com"

#endif // _THINKNODE_M8_H
