# Локальная матрица сборок ShadoW

Единая точка запуска — `scripts/shadow_build.sh`. nRF52-сборки кладут рядом с `.uf2`
пакет BLE DFU `<профиль>-<роль>-OTA-<commit>.zip` (для `start ota`, если найден
`adafruit-nrfutil`). ESP32-сборки дают `-merged.bin` (USB) и `-update.bin` — последний только
если в прошивке есть OTA (`CONFIG_ZEPHCORE_BLE_OTA` или `CONFIG_ZEPHCORE_WIFI_OTA`); у Heltec V3 companion
его нет. Флаги варианта: `433|868`, `nogps` (суффикс `-nogps`), `nowifi` (`boards/common/no_wifi.conf`,
суффикс `-nowifi`; Heltec V3 companion с GPS собирается только так — с WiFi не влезает в DRAM). Без `--run` скрипт только
показывает точную команду и ожидаемый артефакт. После подтверждения пользователя
повторить ту же команду с `--run`.

## Профили

| Профиль | Цель west | Роли профиля | Артефакт |
|---|---|---|---|
| `thinknode_m1` | `thinknode_m1` | companion | UF2 |
| `thinknode_m3` | `thinknode_m3` | companion | UF2 |
| `thinknode_m3_mama` | `thinknode_m3` + `mama.conf` | companion | UF2 |
| `thinknode_m5` | `thinknode_m5/esp32s3/procpu` | companion | merged/update BIN |
| `thinknode_m6` | `thinknode_m6` | repeater, room-server, bridge | UF2 |
| `t1000_e` | `t1000_e` | companion | UF2 |
| `lilygo_techo` | `lilygo_techo` | companion 433 | UF2 |
| `heltec_t114` | `heltec_t114` | companion | UF2 |
| `rak4631` | `rak4631` | repeater, room-server | UF2 |
| `xiao_nrf52840` | `xiao_nrf52840` | repeater, room-server | UF2 |
| `wio_tracker_l1` | `wio_tracker_l1` (Wio Tracker L1 Pro) | room-server | UF2 |
| `rpi_pico` | `rpi_pico/rp2040/w` (Pico W) | room-server | UF2 |
| `heltec_v3` | `heltec_wifi_lora32_v3/esp32s3/procpu` | companion, repeater, bridge | merged/update BIN |

## Постоянный состав

При обновлении авторской базы и сборке общего набора ShadoW обязательно
включать **T-ECHO 433 companion** (`lilygo_techo companion 433`).
Это постоянное требование пользователя от 2026-10-31.

## Варианты

- `lilygo_techo companion 433` добавляет
  `boards/nrf52840/lilygo_techo/lilygo_techo_433.conf`.
- `thinknode_m6 bridge 868` собирается как репитер с конфигурацией моста nRF BLE.
- `heltec_v3 bridge 433|868` собирается как репитер с конфигурацией моста ESP-NOW/BLE
  и соответствующим частотным профилем.
- `companion` без варианта собирается с настройками платы по умолчанию.

## Примеры

```sh
scripts/shadow_build.sh thinknode_m1 companion
scripts/shadow_build.sh thinknode_m3_mama companion
scripts/shadow_build.sh lilygo_techo companion 433
scripts/shadow_build.sh thinknode_m6 bridge 868
scripts/shadow_build.sh heltec_v3 companion
scripts/shadow_build.sh heltec_v3 bridge 433
```

После подтверждения:

```sh
scripts/shadow_build.sh thinknode_m1 companion --run
```

Каталоги сборки всегда находятся в `builds/<profile>-<role>[-variant]`. Упаковку
после успешной сборки выполняет `scripts/package_firmware.sh`.
