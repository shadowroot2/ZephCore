# Загрузчик ThinkNode M8 (OTAFIX)

Загрузчик Adafruit nRF52 [OTAFIX](https://github.com/oltaco/Adafruit_nRF52_Bootloader_OTAFIX)
`0.9.2-OTAFIX2.3-BP1.4` (коммит `a62825be4733f500271c89b5ec489fd609748e97`) с описанием платы
Elecrow ThinkNode M8. ZephCore на нём работает; на штатном загрузчике Elecrow (`0.10.0-10-g8023c1e`) прошивка
перезагружается через несколько секунд после старта, причина пока неизвестна. Elecrow свой загрузчик M8 не публикует.

| | |
|---|---|
| Кнопка DFU | E (P0.12), зажатая при сбросе или включении: BLE OTA (`TNM8_DFU`); при пробуждении из System OFF не читается |
| FRESET | нажатие коронки (P0.06); E + коронка при сбросе: BLE OTA |
| Светодиоды | нет (`LEDS_NUMBER 0`) |
| Нет приложения | BLE OTA, реклама `TNM8_DFU`; двойной сброс открывает диск UF2 |
| Выход из UF2 DFU | извлечь диск, один раз RESET или отключить USB и подключить снова с зажатой E |
| USB | 239A:00DA, Board-ID `nRF52840-ThinkNode-M8-v1`, как у штатного загрузчика |
| SoftDevice | S140 6.1.1 |

Не прошивайте на M8 загрузчик OTAFIX от ThinkNode M1, M3 или M6: загрузчик M1 берёт P1.10 (питание e-paper
у M8) под кнопку DFU и остаётся в BLE OTA без USB.

## Сборка

Нужны тулчейн Arm GNU (`arm-none-eabi-gcc`) и `adafruit-nrfutil`.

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

`gcc15.patch` нужен только с GCC 15: он распространяет обход `min-pagesize` для GCC 12–14 на 15 и добавляет
атрибут `nonstring` в `ghostfat.c` — оба изменения так же, как сделал апстрим Adafruit.

`wake-off-no-dfu-button.patch`: ZephCore включает M8 удержанием E вместе с нажатием коронки
(`CONFIG_ZEPHCORE_POWER_ON_HOLD_MS`, `wake-key2`), а пробуждение из System OFF — это сброс, при котором сначала
запускается загрузчик. Без патча зажатые кнопки читаются как DFU (+ FRESET), и часы висят в BLE OTA без таймаута.
С патчем сброс с установленным `RESETREAS.OFF` кнопки пропускает; нажатие пина сброса или включение питания
по-прежнему их читает.

`dfu-exit.patch`: USB-DFU (UF2) после того, как хост смонтировал диск, работает без таймаута, а этот релиз
игнорирует извлечение диска, так что выйти с M8 можно было только пином RESET. С патчем загрузчик сбрасывается
в рабочее приложение (`GPREGRET` = `DFU_MAGIC_SKIP`, чтобы зажатая E не прочиталась снова), когда диск извлечён,
как в загрузчике Meshtastic 2.6, или когда кабель отключили и подключили снова (VBUS off -> on) с зажатой E.
E учитывается только после того, как её отпустили в этом DFU: она ещё зажата с того удержания, которым DFU
запросили, и иначе пропадание кабеля под этим удержанием читалось бы как переподключение. В BLE OTA этого нет:
там регистрами POWER владеет SoftDevice.

Результат в `_build/build-thinknode_m8/`:

- `thinknode_m8_bootloader-..._s140_6.1.1.zip`: SoftDevice + загрузчик, для BLE DFU (nRF Device Firmware Update,
  nRF Connect). Та же структура, что у релизных пакетов OTAFIX.
- `update-thinknode_m8_bootloader-..._nosd.uf2`: обновление загрузчика с диска UF2.

## Прошивка

- С диска UF2 (любой загрузчик в стиле Adafruit с VID/PID 239A:00DA): скопировать `update-*.uf2`.
- По BLE: `.zip` на устройство в режиме OTA. Если передача зависает или обрывается, выключите «Request High MTU»
  и поставьте PRN 8 (или 4, 1). Оборванная передача оставляет работающий загрузчик на месте: образ пишется
  в область приложения и подменяет загрузчик только после того, как записан целиком и проверен.

Собран и прошит на одном ThinkNode M8 7 декабря 2026 по BLE с загрузчика OTAFIX от M1. С обоими патчами
(8 декабря 2026): вход в DFU удержанием E на USB и все способы выхода (извлечение диска, RESET, переподключение
с E) проверены на этом M8.
