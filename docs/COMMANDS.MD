# Команды CLI

Загружать только документ нужной роли. Списки учитывают USB, BLE и remote
LoRa CLI, capability оборудования и ограничения опасных команд.

| Роль | Документ |
|---|---|
| Companion | [cli/companion.md](cli/companion.md) |
| Repeater | [cli/repeater.md](cli/repeater.md) |
| Repeater-bridge | [cli/bridge.md](cli/bridge.md) |
| Room server | [cli/room-server.md](cli/room-server.md) |
| Observer | [cli/observer.md](cli/observer.md) |
| Источники и границы | [cli/sources.md](cli/sources.md) |

После любой правки CLI обновлять обработчик, help всех затронутых транспортов
и соответствующий документ роли. BLE help должен помещаться в 172 байта
текста, tagged remote reply — в 158 байт вместе с NUL.

Сборка без GPS (`scripts/shadow_build.sh <плата> <роль> nogps`, это
`CONFIG_ZEPHCORE_NO_GPS`) убирает из прошивки всё, что связано с приёмником:
команды `gps` (статус), `gps on|off|once|sync|fix|fix_stats|period|firstfix`,
`gps diag [on|off]`, `get gps diag`, `get/set gps duty|standby`, группы
`nav` и `geo`, команды `tracking` и экраны GPS/NAV/TRACKING, а также сам драйвер
GNSS (`CONFIG_GNSS=n`), даже если плата объявляет приёмник в devicetree. Ручная позиция
остаётся — `get/set lat`, `get/set lon`, `gps setloc|advert` (приложение
задаёт координаты ими). Одинаково для companion и repeater/room server.

## Навигация companion (при GNSS)

```text
nav [start|stop]
nav telemetry [on|off]
wp [list|n|clear]
wp save [n [name]]
wp name [n] <name]
get/set nav.interval
get/set nav.telemetry.interval
```

- Удалённо доступны только статус `nav` и `wp list`; остальное — local-only
  (USB/BLE). Имена точек — до 10 символов (пробелы считаются), точка 1 всегда
  `GPS HOME`. Выбор точки (`wp n`) и `nav start` отвечают с координатами точки:
  `OK - wp 2 FREE  43.24112,76.92730`, `OK - Navigation to 1-GPS HOME  43.24112,76.92730`.
- `nav telemetry` (по умолчанию off) шлёт в группу tracking (`tracking_group`)
  отчёт `📍 1-GPS HOME` + `📏 2.34 км  СВ  ↗️` со ссылкой на текущую позицию по
  первому фиксу и далее раз в `nav.telemetry.interval` (по умолчанию 10 мин,
  минимум 5) и сообщение `🏁 Прибыл!` с точкой, временем в
  пути, пройденным расстоянием и ссылкой на Google Maps при подходе на 25 м.
  Отчёт уходит, только когда расстояние до точки изменилось на 50 м (правило
  движения tracking). При потере связи со спутниками — одно сообщение
  `🛰️ Связь со спутниками потеряна...`, отправка возобновляется по
  восстановлении фикса.
- При остановке навигации (`nav stop` или STOP на экране) уходит сообщение
  `🛑 Навигация остановлена` со строкой точки (`📍 1-GPS HOME`, при свежем
  фиксе `📏 2.34 км  СВ  ↗️`) и ссылкой на текущую позицию — в vContact и в
  группу tracking по LoRa; без фикса — без ссылки. По прибытию не дублируется.
- `nav.interval` — vContact-ритм (по умолчанию 1 мин; 0 = без уведомлений
  навигации в vContact). Подробности — в [cli/companion.md](cli/companion.md).

## Tracking companion (при GNSS)

- `tracking on|off` — периодические отчёты координат в группу `tracking.group`;
  при выключении — итог маршрута.
- `tracking join [<token>|y]` — присоединение к приватной группе по слепку
  `ZJ1…`. Без аргументов — повторно выдать слепок текущей группы (тот же ключ,
  без ротации): ответ и копия в vContact для пересылки новым участникам. Для
  публичной группы слепок безключевой — её ключ и так выводится из имени.
  Первый шаг с токеном показывает расшифрованное имя и маску ключа
  (`Join "семья" (key 0f3c…4f60)?`, для публичной — `Join "#семья" (public)?`),
  второй — `tracking join y` — создаёт группу,
  включает `tracking.private` и перезагружает узел (приложение переподключается
  и видит группу); после перезагрузки узел присылает слепок группы в vContact
  (в саму группу ничего не уходит), чтобы его переслали остальным. Маска нужна для сверки голосом; целиком ключ в vContact не
  уходит. Слепок — скрэмбл с фиксированной маской, CRC-16 и base32: утаивание
  и защита от опечаток, не криптографическое шифрование. Только локально.
- `get/set tracking.group <имя>` — группа отправки. Имя с `#` — публичный канал:
  ключ детерминирован именем (SHA-256), трафик читает любой, кто знает имя. Имя
  без `#` — приватная группа со своим ключом. Ответ: `tracking.group: #семья
  (public)` / `tracking.group: семья (private)`. Установка — только локально; уже заданный
  ключ группы сохраняется (перепривязка ключ не ротирует). Ключ дублируется в
  prefs.json — потерянный канал группы пересоздаётся при первой отправке трека
  или nav с тем же ключом.
- `get/set tracking.group.key <hex>` — ключ группы: 32 hex-символа = 16 байт,
  произвольное значение, главное — одинаковое у всех участников. Пока группа
  публичная — `group is public`. Заданный ключ делает группу приватной.
  **Только локально** — ключ не должен уходить в эфир.
- `get/set tracking.private 0|1` — 0: группа снова `#имя` с ключом из имени;
  1: приватная — действует заданный ключ, а если его нет, генерируется
  (случайные 16 байт) и отдаётся в ответе для инвайта участникам. Сгенерированный
  в vContact уходят два сообщения — `🔑 Трекинг-группа "имя"` и отдельно
  слепок `tracking join ZJ1…` (команда одной строкой, копируется только она) —
  их пересылают участникам; сам ключ в vContact не уходит, в группу по LoRa — тоже.
  **Только локально** (ответ на 1 содержит ключ).
- Ключ участникам кладёт приложение (companion `setChannel`: имя + 16 байт),
  узел хранит его в канал-таблице. Смена ключа = перевыпуск группы: новый
  ключ нужен всем участникам, старый остаётся у вышедших.

## Группы SOS и оповещений companion (sos, alerts)

```text
sos join [<token>|y]
get/set sos.group
get/set sos.group.key
get/set sos.private
alerts join [<token>|y]
autoshutdown.alert [on|off]
get/set alerts.group
get/set alerts.group.key
get/set alerts.private
```

- Устроены как группа tracking (`#имя` — публичная, имя без `#` с ключом —
  приватная, слепок `ZJ1…`, `join y` с перезагрузкой и слепком в vContact после неё).
- `sos.group` (по умолчанию `#sos`) — SOS, тревога падения и их отмены.
- `alerts.group` (по умолчанию `#zephcore`) — сообщение `Отключение!` перед
  автовыключением (`autoshutdown.alert`); имена команд — как `alerts.*` у
  репитеров.
- Удалённо по LoRa: `sos join …`, `alerts join …`, `get sos.group`,
  `get alerts.group`; `set`, `.private` и ключ — только локально.

## Геозона companion (geo, при GNSS)

```text
geo [on|off|save|log]
get geo.center
set geo.center [<lat>,<lon>]
get/set geo.radius
```

- `geo on|off` — тумблер геозоны вокруг одной точки; доступен во всех CLI.
  `on` держит GPS с duty 120 с, пока geo — единственный пользователь GPS;
  `off` гасит GPS и возвращает `gps duty` из памяти, если GPS не используют
  tracking, nav или sos (пользователи GPS проверяют друг друга; tracking, nav и
  sos приоритетнее geo). Тумблер переживает перезагрузку (первый фикс после
  ребута один раз сообщает состояние зоны). При уходе за радиус и возврате —
  скрытые сообщения в группу
  tracking по LoRa (`🚪 Вышел из геозоны` / `✅ Вернулся в геозону`, второй
  строкой `📐 <радиус>`),
  в исходящих не появляются; локального сигнала нет.
- `geo log` — время последних входа и выхода: `last in: 22.12.2006 17:44:22; out: 22.12.2006 17:50:03`
  (местное время по `tz.offset`; `-` пока событий не было) и статистика дня: `today: outside 2ч15м; in 3, out 3` (до часа — только минуты: `outside 8м`)
  (время вне зоны с начала местных суток, счётчики входов/выходов; всё переживает перезагрузку).
- `geo save` и `set geo.center` без аргументов — центр с текущего GPS-фикса (как `wp save`), со звуковым подтверждением; доступны и удалённо. `set geo.center 43.241117,76.927301` — задать координаты вручную (тоже со звуком), доступно и удалённо.
- `set geo.radius <m>` — радиус в метрах (50..50000, по умолчанию 200),
  local-only. Подробности — в [cli/companion.md](cli/companion.md).

## Быстрые ответы companion (reply)

```text
reply get <n>
reply set <n> <text>
```

Только сборки с дисплеем (`CONFIG_ZEPHCORE_UI_DISPLAY`): без экрана нет
ни ленты, ни слотов, ни команд `reply`. В BLE/app CLI они в группе
`quick-reply` (`help quick-reply`), сразу после `mesh`.

- Семь готовых фраз для отправки с экрана ленты сообщений; слоты `1..7`
  (`qr0..qr6` в prefs.json), лимит — 30 символов, пробелы считаются.
- `reply set <n> <text>` — текст до конца строки, ответ `OK - reply 3: Иду`;
  пустой текст очищает слот (`OK - reply 3: cleared`), пустой слот ничего
  не отправляет. Локально (USB/BLE), сохраняется в prefs.json.
- `reply get <n>` — `> Иду`; пустой слот — `> `.

## Bluetooth companion (pin, ble.name)

```text
get/set pin
get/set ble.name
```

- `get/set ble.name` — своё BLE-имя вместо `MeshCore-<name>`, применяется после
  перезагрузки (авторская команда 1.18.3). Удалённо по LoRa — только `get ble.name`.

- `get/set pin` — BLE passkey паринга (6 цифр), local-only (USB/BLE).
  `set pin 0` возвращает дефолт 123456 (`CONFIG_ZEPHCORE_BLE_PASSKEY`),
  иначе 100000-999999. Применяется к следующему парингу, bond'ы не
  трогаются, значение переживает перезагрузку. Удалённо не выполняется
  (в remote allowlist семья отсутствует). При `CONFIG_BT`.

## Удалённый CLI репиттера

```text
help
├─ id
│  ├─ get public.key
│  ├─ get role
│  ├─ get/set name
│  ├─ get/set owner.info
│  └─ set prv.key
├─ access
│  ├─ alerts join [<token>|y]
│  ├─ password <value>
│  ├─ setperm <permissions> <pubkey>
│  ├─ get/set alerts.group.key
│  ├─ get/set alerts.private
│  └─ get/set guest.password
├─ alerts
│  ├─ bat.alert [on|off]
│  ├─ bat.stats [on|off]
│  ├─ shutdown.alert [on|off] (при проверке батареи)
│  ├─ get/set alerts.group
│  ├─ get/set bat.alert.interval
│  └─ get/set bat.alert.threshold
├─ rf
│  ├─ get freq
│  ├─ get freqerr (LR2021)
│  ├─ get/set af
│  ├─ get/set dutycycle
│  ├─ get/set path.hash.mode
│  ├─ get/set radio
│  ├─ get/set tx
│  ├─ tempradio <freq> <bw> <sf> <cr> <minutes>
│  └─ help rf.adv
├─ rf.adv (из последней строки help rf, в списке групп нет)
│  ├─ get/set extra.sf (LR2021)
│  ├─ get/set int.thresh
│  ├─ get/set radio.fem.rxgain (при lna-bypass-gpios)
│  ├─ get/set radio.rxgain (кроме SX127x)
│  └─ get/set rxduty (кроме SX127x)
├─ region
│  ├─ region
│  ├─ region [def|get|put|remove|list|load|save]
│  └─ region [allowf|denyf|home|default]
├─ cad
│  ├─ get cad (кроме SX127x)
│  ├─ get cad.stats (кроме SX127x)
│  ├─ get txdelay (кроме SX127x)
│  ├─ set cad.reset (кроме SX127x)
│  ├─ get/set cad.auto (кроме SX127x)
│  ├─ get/set cad.busycap (кроме SX127x)
│  ├─ get/set cad.ceiling
│  ├─ get/set cad.offset (кроме SX127x)
│  └─ get/set probe.interval (кроме SX127x)
├─ mesh
│  ├─ advert
│  ├─ advert.zerohop
│  ├─ meshtimesync [on|off]
│  ├─ get/set advert.interval
│  ├─ get/set loop.detect
│  ├─ get/set multi.acks
│  ├─ get/set repeat
│  └─ get/set twin.guard
├─ flood
│  ├─ get/set flood.advert.interval
│  ├─ get/set flood.max
│  ├─ get/set flood.max.advert
│  └─ get/set flood.max.unscoped
├─ find
│  ├─ discover.neighbors
│  ├─ neighbors
│  └─ neighbor.remove <pubkey>
├─ gps
│  ├─ gps [on|off|once|sync|fix|fix_stats|period|firstfix|setloc|advert] (при GNSS)
│  ├─ gps advert (без GNSS)
│  ├─ get/set gps duty (при GNSS)
│  ├─ get/set gps standby (при GNSS)
│  ├─ get/set lat
│  ├─ get/set lon
│  └─ help gps.diag (при GNSS)
├─ gps.diag (при GNSS; в списке групп нет, ссылка — последняя строка gps)
│  ├─ gps diag [on|off]
│  └─ get gps diag
├─ ui (при светодиодах или дисплее)
│  ├─ display.rotate [on|off] (при поддержке поворота панели)
│  ├─ input.rotate [on|off] (при дисплее)
│  ├─ leds [on|off] (при светодиодах)
│  ├─ get/set leds.brightness (при светодиодах)
│  ├─ get/set leds.hb (при heartbeat LED)
│  ├─ get/set leds.radio (при radio LED; на ThinkNode M8 — вспышка подсветки)
│  ├─ get/set tz.offset (при дисплее)
│  └─ help light (при подсветке)
├─ light (при подсветке; в списке групп нет, ссылка — последняя строка ui)
│  ├─ get/set bl.brightness (1-100 %, при PWM-подсветке)
│  └─ get/set bl.timeout (сек, e-paper frontlight; 0 = off)
├─ power
│  ├─ power
│  ├─ powersaving [on|off] (при ESP32 light sleep)
│  ├─ get pwrmgt.support
│  ├─ get pwrmgt.source (при поддержке)
│  ├─ get pwrmgt.bootreason
│  └─ get pwrmgt.bootmv (при поддержке)
├─ bat
│  ├─ bat
│  ├─ chargewait [on|off] (repeater, при проверке батареи)
│  ├─ autoshutdown [on|off] (при проверке батареи)
│  ├─ get/set adc.multiplier (при battery ADC)
│  ├─ get/set autoshutdown.threshold (при проверке батареи)
│  └─ get/set chargewait.threshold (repeater, при проверке батареи)
├─ sensor (при GNSS)
│  ├─ sensor get <key>
│  ├─ sensor set <key> <value>
│  └─ sensor list <start>
├─ bridge (только repeater-bridge)
│  ├─ bridge [on|off|ping|unpair|bonds]
│  ├─ bridge logs [N|clear]
│  ├─ get bridge.delay
│  └─ get bridge.mac
├─ bridge.cfg (только repeater-bridge)
│  ├─ set bridge.key <32-hex>
│  ├─ get/set bridge.peer
│  ├─ get/set bridge.priority
│  └─ get/set bridge.type
├─ uplink (только Wi-Fi/MQTT uplink)
│  ├─ get uplink.status
│  ├─ get/set uplink.enable
│  ├─ set uplink.wifi.psk
│  ├─ get/set uplink.mqtt.host|port|tls|user|iata
│  ├─ set uplink.mqtt.password
│  └─ get/set uplink.wifi.ssid
├─ stat
│  ├─ stats-packets
│  ├─ stats-radio
│  ├─ stats-core
│  ├─ stats-charge
│  ├─ clear stats
│  ├─ get lbt.stats
│  ├─ get pm (при ESP32 light sleep)
│  ├─ get mem [<n>]
│  ├─ get pwr [<n>]
│  └─ get loop.wakes
├─ log
│  ├─ log start
│  └─ log stop
└─ sys
   ├─ ver
   ├─ board
   ├─ uptime
   ├─ clock
   ├─ clock sync
   ├─ time <epoch>
   ├─ get dc.restarts (кроме SX127x)
   ├─ get bootloader.ver
   ├─ start dfu (при поддержке)
   ├─ start ota (nRF52, ESP32 с WiFi OTA)
   ├─ stop ota (ESP32 с WiFi OTA)
   ├─ reboot
   └─ shutdown (при CONFIG_POWEROFF)
```

Показано полное дерево всех вариантов сборки. На устройстве остаются только
поддерживаемые строки:

- `bridge` — только роль repeater-bridge. При ESP-NOW скрыты `bridge logs`,
  `bridge logs N|clear`, `bridge unpair` и `bridge bonds`.
- `uplink` — только при включённых repeater uplink и MQTT.
- GNSS-команды и группа `sensor` — при наличии GNSS в devicetree.
  Без GNSS в `gps` остаются `gps advert`, `get/set lat` и `get/set lon`.
- `adc.multiplier` — при батарейном ADC; `radio.fem.rxgain` — при
  `lna-bypass-gpios` у радио.
- SX127x не показывает `cad`, `radio.rxgain`, `rxduty` и `dc.restarts`.
- LED-команды — при соответствующих светодиодах; `ui` скрыта без LED и дисплея.
  `display.rotate` требует поддержки поворота панели; ночного режима (`nightmode`, `night.*`, `bl.night`)
  у серверных ролей нет, он только у компаньона; `bl [on|off]`, `bl.timeout` и группа `light` — отдельной подсветки
  (`disp_pwr_enable` или `disp_backlight_pwm` в devicetree), `bl.brightness` — PWM-подсветки
  (`disp_backlight_pwm`);
  настройки часов (`clock.*`, `date.format`) — только у компаньона-часов (`UI_WATCH`, ThinkNode M1, M5, M8, LilyGo T-Echo),
  группа `help clock`; у репитера и комнатного сервера их нет, заставка там работает с сохранёнными значениями.
- DFU и запросы источника питания/напряжения при загрузке — по
  Kconfig-возможностям платформы. `shutdown` — при `CONFIG_POWEROFF`, выключает сразу, без подтверждения.
- `powersaving` и `get pm` — при ESP32 light sleep; на nRF и остальных
  платах команды `powersaving` нет; `get mem`, `get pwr`, `get loop.wakes` —
  при соответствующих диагностических опциях.
- `log` — при `CONFIG_LOG`. Файла журнала у репиттера нет, поэтому `log erase`
  и выгрузка `log` в help отсутствуют.

`set repeat` на платах с off-grid режимом тоже выполняется удалённо и сразу переводит узел на off-grid частоту. `bl [on|off]` работает удалённо, но в `help ui` не перечислен.

Максимальный размер группы: 158 байт с NUL. `rf` LR2021 — 135/158, `rf.adv` — 97/158,
`mesh` — 136/158, `cad` — 147/158 (SX127x — 20/158), `stat` — 126/158, список групп — 158/158 (подсказка в конце — `help <grp>`), `flood` — 100/158, `gps` — 142/158, `gps.diag` — 31/158, `ui` — 148/158, `bat` — 129/158, `alerts` — 138/158, `access` — 143/158, `bridge` BLE — 88/158, ESP-NOW — 53/158, `bridge.cfg` — 88/158.

### Вид `help mesh` и `help flood` на устройстве

```text
advert[.zerohop]
meshtimesync [on|off]
get/set advert.interval
get/set loop.detect
get/set multi.acks
get/set repeat
get/set twin.guard
```

```text
get/set flood.advert.interval
get/set flood.max
get/set flood.max.advert
get/set flood.max.unscoped
```

У каждой настройки своя строка `get/set`. Одной группой `mesh` с такими строками было бы больше 158 байт, поэтому настройки `flood.*` вынесены в `help flood`.

### Вид `help ui` на устройстве — максимальная конфигурация

```text
display.rotate [on|off]
input.rotate [on|off]
leds [on|off]
get/set leds.brightness
get/set leds.hb
get/set leds.radio
get/set tz.offset
help light
```

Ответ занимает 145 байт с NUL при пределе 158. Настроек часов (`clock.*`) у серверных ролей нет: они только у компаньона-часов. Настройки подсветки вынесены в `help light` (до 83 байт), потому что вместе с ними `ui` не помещалась в 158 байт, а в списке групп нет места для новой.

### help rf и help rf.adv — максимальная конфигурация

У каждой настройки своя строка `get/set`, как в help компаньона. Целиком группа не
помещается в 158 байт, поэтому разделена на `rf` и `rf.adv`; `rf.adv` в списке групп
нет (он занят до 156/158), на него указывает последняя строка `help rf`.

```text
get freq
get freqerr
get/set af
get/set dutycycle
get/set path.hash.mode
get/set radio
get/set tx
tempradio f bw sf cr min
help rf.adv
```

```text
get/set extra.sf
get/set int.thresh
get/set radio.fem.rxgain
get/set radio.rxgain
get/set rxduty
```

Размер с NUL: `rf` — 135/158, `rf.adv` — 97/158 байт.

### help bridge и help bridge.cfg

Группы есть только в роли repeater-bridge: `help bridge` — команды и `get`, `help bridge.cfg` — `set bridge.key` и настройки `get/set`.
Одной группой с отдельной строкой `get/set` у каждой настройки BLE-вариант был бы 176 байт при пределе 158.

```text
[help bridge — BLE, 88/158]
bridge [on|off|ping|unpair|bonds]
bridge logs [N|clear]
get bridge.delay
get bridge.mac

[help bridge — ESP-NOW, 53/158]
bridge [on|off|ping]
get bridge.delay
get bridge.mac

[help bridge.cfg — оба транспорта, 88/158]
set bridge.key <32-hex>
get/set bridge.peer
get/set bridge.priority
get/set bridge.type
```

`get/set tz.offset`: −12..+14 часов с шагом 0.25; `get` сохраняет точность
четверти часа. Это только экранный offset, UTC и сетевые метки не меняются.
