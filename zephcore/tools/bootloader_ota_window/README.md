# Загрузчик OTAFIX с окном BLE OTA 10 минут

Штатный OTAFIX после `start ota` ждёт прошивку по BLE без ограничения: узел выпадает из сети, пока его не прошьют
или не сбросят. `ota-window.patch` ограничивает ожидание для `0.9.2-OTAFIX2.3-BP1.4` (коммит
`a62825be4733f500271c89b5ec489fd609748e97`):

- 10 минут без подключения — загрузчик запускает установленную прошивку;
- пока телефон подключён, окно не действует; после обрыва связи отсчёт начинается заново;
- рабочей прошивки нет (заливка оборвалась) — загрузчик остаётся в BLE OTA без ограничения;
- то же окно действует, когда в OTA вошли кнопкой. USB-диск (UF2) не изменён.

Окно — время BLE-рекламы (`APP_ADV_TIMEOUT`, единицы по 10 мс, 16 бит: не больше 655 секунд).

## Сборка

Нужны `arm-none-eabi-gcc` и `adafruit-nrfutil`. `gcc15.patch` нужен только с GCC 15.

```bash
git clone --branch 0.9.2-OTAFIX2.3-BP1.4 https://github.com/oltaco/Adafruit_nRF52_Bootloader_OTAFIX.git otafix
cd otafix
git submodule update --init --depth 1
git apply /path/to/zephcore/tools/bootloader_thinknode_m8/gcc15.patch
git apply /path/to/zephcore/tools/bootloader_ota_window/ota-window.patch
make BOARD=thinknode_m6 GIT_VERSION=0.9.2-OTAFIX2.3-BP1.4-ota10m all
```

Имена `BOARD`:

| Плата | `BOARD` | SoftDevice |
|---|---|---|
| ThinkNode M1 | `thinknode_m1` | S140 6.1.1 |
| ThinkNode M3 | `thinknode_m3` | S140 6.1.1 |
| ThinkNode M6 | `thinknode_m6` | S140 6.1.1 |
| ThinkNode M8 | `thinknode_m8` (см. ниже) | S140 6.1.1 |
| LilyGo T-Echo | `lilygo_techo` | S140 6.1.1 |
| Heltec T114 | `heltec_t114` | S140 6.1.1 |
| RAK4631 | `wiscore_rak4631_board` | S140 6.1.1 |
| T1000-E | `t1000_e` | S140 7.3.0 |
| Wio Tracker L1 | `wio_tracker_l1` | S140 7.3.0 |
| XIAO nRF52840 Sense | `xiao_nrf52840_ble_sense` | S140 7.3.0 |

**ThinkNode M8:** после `ota-window.patch` наложить `wake-off-no-dfu-button.patch` и `dfu-exit.patch` и скопировать
описание платы, как в `../bootloader_thinknode_m8/README.md`.

**MeshTracker X1** не собирается: его загрузчик `2.6.3` из meshtastic/nRF52_Bootloader сам запускает рабочую прошивку
после 6 минут без активности (`DFU_INACTIVITY_TIMEOUT_MS`), и в BLE OTA, и в USB.

При смене `GIT_VERSION` нужен `make -B`: иначе в уже собранных объектах остаётся старая версия. Она должна быть не
длиннее 31 символа, иначе `get bootloader.ver` её обрежет.

Файл `update-*.uf2` подходит только к плате со своим Board-ID (`INFO_UF2.TXT`): у обычного XIAO это
`xiao_nrf52840_ble`, у Sense — `xiao_nrf52840_ble_sense`.

`GIT_VERSION` задаёт версию, которую показывает `get bootloader.ver`: `0.9.2-OTAFIX2.3-BP1.4-ota10m`.

## Прошивка поверх ZephCore

- **`update-*_nosd.uf2` может стереть ключ и настройки.** Загрузчик складывает новый образ в `0xE0000–0xEA000`, а там
  у всех плат nRF52840 лежит внутренний `/lfs` ZephCore (`0xD4000–0xF4000`). Сначала сохранить `get prv.key`, контакты
  и настройки.
- **`*_s140_*.zip` по BLE OTA `/lfs` не задевает:** образ (около 190 КБ) пишется с начала области приложения. Прошивка
  при этом стирается, загрузчик остаётся в BLE OTA и ждёт её: следом залить OTA-пакет ZephCore.

## Состояние

Собран для всех плат из таблицы 29 декабря 2026. Поставлен по BLE OTA и работает на ThinkNode M8, T1000-E,
LilyGo T-Echo 433 и ThinkNode M1 (31 декабря 2026). На остальных платах не проверен.
