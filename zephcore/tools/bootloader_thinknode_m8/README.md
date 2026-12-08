# ThinkNode M8 bootloader (OTAFIX)

Adafruit nRF52 bootloader, [OTAFIX](https://github.com/oltaco/Adafruit_nRF52_Bootloader_OTAFIX)
`0.9.2-OTAFIX2.3-BP1.4` (commit `a62825be4733f500271c89b5ec489fd609748e97`), with a board definition for the
Elecrow ThinkNode M8. ZephCore runs on it; on Elecrow's stock bootloader (`0.10.0-10-g8023c1e`) it reboots a few
seconds after start, cause not yet known. Elecrow does not publish its M8 bootloader.

| | |
|---|---|
| DFU button | E (P0.12), held at reset or power-on: BLE OTA (`TNM8_DFU`); ignored on a wake from System OFF |
| FRESET | crown push (P0.06); E + crown at reset: BLE OTA |
| LEDs | none (`LEDS_NUMBER 0`) |
| No application | BLE OTA, advertising `TNM8_DFU`; double reset gives the UF2 drive |
| Leave UF2 DFU | eject the drive, RESET once, or unplug USB and plug it back in with E held |
| USB | 239A:00DA, Board-ID `nRF52840-ThinkNode-M8-v1`, as the stock bootloader |
| SoftDevice | S140 6.1.1 |

Do not flash the ThinkNode M1, M3 or M6 OTAFIX bootloader on an M8: the M1 one takes P1.10 (the M8's e-paper
supply) for its DFU button and stays in BLE OTA with no USB.

## Build

Needs the Arm GNU toolchain (`arm-none-eabi-gcc`) and `adafruit-nrfutil`.

```bash
git clone --branch 0.9.2-OTAFIX2.3-BP1.4 https://github.com/oltaco/Adafruit_nRF52_Bootloader_OTAFIX.git otafix
cd otafix
git submodule update --init --depth 1
git apply /path/to/zephcore/tools/bootloader_thinknode_m8/gcc15.patch
git apply /path/to/zephcore/tools/bootloader_thinknode_m8/wake-off-no-dfu-button.patch
git apply /path/to/zephcore/tools/bootloader_thinknode_m8/dfu-exit.patch
mkdir -p src/boards/thinknode_m8
cp /path/to/zephcore/tools/bootloader_thinknode_m8/board/* src/boards/thinknode_m8/
make BOARD=thinknode_m8 all
```

`gcc15.patch` is only needed with GCC 15: it extends the GCC 12-14 `min-pagesize` workaround to 15 and adds the
`nonstring` attribute to `ghostfat.c`, both as upstream Adafruit did.

`wake-off-no-dfu-button.patch`: ZephCore powers the M8 on by holding E with the crown push
(`CONFIG_ZEPHCORE_POWER_ON_HOLD_MS`, `wake-key2`), and
a wake from System OFF is a reset that runs the bootloader first. Unpatched, the held keys are read as DFU (+ FRESET)
and the watch sits in BLE OTA with no timeout. Patched, a reset with `RESETREAS.OFF` set skips the buttons; a
reset-pin press or power-on still reads them.

`dfu-exit.patch`: the USB (UF2) DFU stays up with no timeout once the host has mounted it, and this release
ignores an eject, so the M8's only way out was the RESET pin. Patched, it resets into a valid application
(`GPREGRET` = `DFU_MAGIC_SKIP`, so a held E is not read again) when the drive is ejected, as the Meshtastic
bootloader 2.6 does, or when the cable is unplugged and plugged back in (VBUS off -> on) with E held. E counts
only once it has been released in this DFU: it is still down from the hold that asked for the DFU, and a cable
that drops out under that hold would otherwise read as a replug. Not in BLE OTA, where the
SoftDevice owns the POWER registers.

Output in `_build/build-thinknode_m8/`:

- `thinknode_m8_bootloader-..._s140_6.1.1.zip`: SoftDevice + bootloader, for BLE DFU (nRF Device Firmware Update,
  nRF Connect). Same layout as the OTAFIX release packages.
- `update-thinknode_m8_bootloader-..._nosd.uf2`: bootloader update from the UF2 drive.

## Flash

- From the UF2 drive (any Adafruit-style bootloader with VID/PID 239A:00DA): copy the `update-*.uf2`.
- Over BLE: the `.zip` to the device in OTA mode. If it stalls or fails, turn off "Request High MTU" and set PRN
  to 8 (or 4, 1). A transfer that stops leaves the running bootloader in place: the image is written to the
  application area and swapped in only after it is complete and checked.

Built and flashed on one ThinkNode M8 on 2026-12-07 over BLE from the M1 OTAFIX bootloader. With both patches
(2026-12-08): DFU entry by holding E on USB and every way out (eject, RESET, replug with E) checked on that M8.
