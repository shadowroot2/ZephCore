## Repeater

Команды работы с приёмником GPS отображаются в help только при наличии GNSS в конфигурации платы. `gps advert` и ручные координаты доступны без GNSS. В сборке без GPS (`nogps`) приёмникозависимые команды уходят, а `gps advert`, `gps setloc` и `get/set lat|lon` остаются.

### Remote CLI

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
│  ├─ get/set leds.radio (при radio LED)
│  ├─ get/set tz.offset (при дисплее)
│  └─ help light (при подсветке)
├─ light (при подсветке; ссылка — последняя строка ui)
│  ├─ nightmode [on|off]
│  ├─ get/set bl.brightness (1-100 %, при PWM-подсветке)
│  ├─ get/set bl.night (1-100 %, при PWM-подсветке)
│  ├─ get/set bl.night_end (Ч:ММ)
│  ├─ get/set bl.night_start (Ч:ММ)
│  └─ get/set bl.timeout (сек; 0 = off)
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

Команды батареи вынесены в отдельную группу `help bat`; настройки `flood.*` — в группу `help flood`. `bl [on|off]` работает удалённо, но в `help ui` не перечислен; `gps diag` вынесен в `help gps.diag`, на него указывает последняя строка `help gps`. При ESP-NOW `help bridge`
показывает только `bridge [on|off|ping]`, чтение и настройку моста;
`bridge logs`, `bridge bonds` и `bridge unpair` доступны только при BLE.
Группа `log` показывается только при `CONFIG_LOG`; `log erase` не указан,
поскольку файл журнала в репиттере не реализован.
Группа `cad` и настройка `rxduty` скрыты на SX127x, где драйвер не имеет CAD
и приёмного duty cycle.
Группа `sensor` скрыта без GNSS: единственная настройка этого интерфейса — `gps`.

`get prv.key`, `set freq`, `get acl` и `erase` остаются только в полном локальном USB help.

- `ver` — выводит версию прошивки.
- `board` — выводит модель платы.
- `battery (mV, %, uptime, alert settings)` — выводит напряжение, процент заряда, uptime и настройки уведомлений; на репитере с `chargewait` в конце ещё состояние режима ожидания заряда (`chargewait: on, 3400 mV, waiting until 25%`); вводить battery.
- `uptime` — выводит время работы после загрузки.
- `advert` — отправляет объявление узла с распространением по сети.
- `advert.zerohop` — отправляет объявление только ближайшим узлам, без ретрансляции.
- `clock sync` — синхронизирует часы по метке времени отправителя команды; более раннее время принимается и применяется плавно: часы идут на 11/12 скорости, пока не сравняются (ADR 0013). Время раньше даты сборки прошивки отклоняется.
- `time <epoch>` — задаёт время Unix в секундах (UTC); более раннее время принимается с плавной подстройкой часов назад (ADR 0013), время раньше даты сборки прошивки отклоняется.
- `gps` — статус в форме MeshCore 1.18: `> on, waiting, 7 sats 3m ago, periodic (300s)`; ответы `OK` / `Error, ...`.
- `gps on|off|setloc|advert` — включает/выключает GPS; setloc сохраняет текущие координаты; advert none|share|prefs выбирает координаты в объявлении (без координат / текущие / сохранённые).
- `gps once` — один поиск фикса: включает GPS на окно холодного старта и выключает после фикса; ничего не сохраняет.
- `gps sync` — запрашивает свежий фикс; фикс выставляет часы.
- `gps fix` / `gps fix_stats` — последний фикс и статистика времени до фикса.
- `gps period [<time>]` — интервал поиска, имя MeshCore для `set gps duty` (`30m`, `1h`); значение включает GPS.
- `gps firstfix [<time>]` — сколько искать первый фикс после выключения (по умолчанию 5 мин, `0` — до фикса).
- `gps guard [on|off|accept]`, `gps fence [<m>]`, `gps ref` — защита от подмены GPS; только в сборках с `CONFIG_ZEPHCORE_GPS_GUARD` (в релизах выключена).
- `password <value>` — задаёт пароль административного доступа.
- `neighbors` — выводит список соседних узлов.
- `neighbor.remove <pubkey>` — удаляет соседа по открытому ключу.
- `discover.neighbors` — запускает поиск соседей.
- `region def|get|put|remove|list|load|save` — управляет регионами: определение, чтение, изменение, удаление, список, загрузка и сохранение.
- `region allowf|denyf|home|default` — управляет разрешением flood-пересылки и выбором домашнего/основного региона.
- `tempradio <freq> <bw> <sf> <cr> <minutes>` — временно меняет радиопараметры на заданное число минут.
- `setperm <permissions> <pubkey>` — задаёт права доступа узлу по открытому ключу.
- `stats-packets` — выводит статистику пакетов.
- `stats-radio` — выводит статистику радио.
- `stats-core` — выводит системную статистику.
- `stats-charge` — выводит накопленную за сегодня статистику заряда (включается `bat.stats on`): по строке на 4-часовое окно, `[00-04] 3.98V -> 3.94V`.
- `clear stats` — сбрасывает статистику.
- `get role` — выводит фактическую роль устройства.
- `get public.key` — выводит открытый ключ.
- `gps diag [on|off]` — без аргумента диагностика GPS из MeshCore; `on` включает отчёт о настройке модуля (не сохраняется), после `gps off` / `gps on` его читает `get gps diag`.
- `get gps diag` — выводит диагностику GPS и результат настройки модуля.
- `get dc.restarts` — выводит число перезапусков при тайм-ауте RX duty cycle.
- `get cad` — выводит параметры и статистику определения занятости эфира (CAD).
- `get bootloader.ver` — выводит версию загрузчика, если поддерживается платой.
- `get lbt.stats` — статистика listen-before-talk; `clear stats` её сбрасывает.
- `get uplink.status` — выводит состояние Wi-Fi/MQTT uplink; только сборки с uplink.
- `set cad.auto` — включает/выключает автоматическую настройку CAD: on|off|default.
- `set cad.offset` — задаёт смещение порога CAD: -8..12 или default.
- `set probe.interval` — задаёт интервал измерений радио в секундах: 10..255; 0 отключает периодические пробы.
- `set cad.busycap` — задаёт порог доли проб с обнаруженным слабым сигналом: 10..90%; 0 отключает этот предел.
- `set cad.reset` — сбрасывает статистику проб и возвращает смещение CAD к значению по умолчанию.
- `set uplink.mqtt.password <password>` — задаёт пароль MQTT uplink.
- `set uplink.wifi.psk <password>` — задаёт пароль Wi-Fi uplink.
- `get/set adc.multiplier` — читает/задаёт коэффициент измерения батареи; 0 выбирает штатную калибровку платы.
- `get/set advert.interval` — читает/задаёт интервал локальных объявлений в минутах (шаг хранения — 2 минуты).
- `get/set af` — читает/задаёт коэффициент паузы после передачи; связан с dutycycle формулой 100/(af+1).
- `get/set advert.loc` — имя MeshCore для `gps advert`: none|share|prefs.
- `bat.alert [on|off] (default on)` — без аргумента показывает состояние; `on`/`off` включает/выключает уведомления о низком заряде; по умолчанию on.
- `get/set bat.alert.interval <hours> (1..168, default 12)` — задаёт интервал повторных уведомлений в часах; по умолчанию 12.
- `get/set bat.alert.threshold <mV> (2800..4200, default battery empty +10%)` — задаёт порог низкого заряда в мВ, от 2800 до 4200. По умолчанию — напряжение разряженного аккумулятора (0% кривой разряда платы) плюс 10%: 3410 мВ на общей кривой. Выключить уведомления — `bat.alert off`; сохранённый раньше порог 0 при загрузке превращается в `bat.alert off`.
- `bat.stats [on|off] (default off)` — без аргумента показывает состояние; `on`/`off` включает ежедневную статистику заряда: напряжение в начале и конце каждых 4 часов местного дня, в случайный момент в первые 5 минут после 00:00 одним сообщением уходит в `alerts.group` (разброс, чтобы узлы не выходили в эфир разом).
- `display.rotate [on|off]` — без аргумента выводит, развёрнут ли дисплей на 180°; `on|off` задаёт разворот; только поддерживаемые дисплеи.
- `get/set bl.brightness` — читает/задаёт яркость PWM-подсветки, пока она горит, 1..100 % (по умолчанию 100); принимает и `40%`. Применяется сразу. На странице BACKLIGHT таких плат нажатие перебирает Выкл → 10 → 20 … 100 % → Выкл. Только платы с `disp_backlight_pwm` в devicetree (ThinkNode M8).
- `nightmode [on|off]` — ночной режим (по умолчанию выключен): ночью подсветка горит на яркости `bl.night`, вспышки приёма/передачи, мигание о сообщении, индикация зарядки и звук выключены (вибрация остаётся).
- `get/set bl.night_start`, `get/set bl.night_end` — начало и конец ночи по местному времени, формат `Ч:ММ` или `ЧЧ:ММ` (`23:00`, `8:00`); ответ `> 23:00`. По умолчанию `23:00`…`8:00`; начало равно концу — ночи нет. Пока время не установлено, ночи нет.
- `get/set bl.night` — яркость PWM-подсветки ночью, 1-100 % (по умолчанию 10).
- `get/set bl.charge fade|on|off` — индикация зарядки подсветкой при подключённом питании и погашенном экране: `fade` — «дышит», `on` — горит, `off` — темно; не при `bl off` и не ночью (`nightmode`). Сохраняется (`chg_light`), по умолчанию `fade`. Только платы с PWM-подсветкой без светодиодов (`CONFIG_ZEPHCORE_UI_CHARGE_BREATH`, ThinkNode M8); `help light`.
- `get/set bl.timeout` — читает/задаёт окно авто-гашения подсветки после последнего нажатия, секунды (0..3600); `0` — подсветка не включается вовсе. По умолчанию 10 с. Только платы с отдельной подсветкой (e-paper frontlight); экран BACKLIGHT перед LEDS переключает on/off (со звуковым подтверждением, как LEDS) и при включении возвращает последнее выбранное окно.
- `leds [on|off]` — без аргумента выводит `> on` / `> off`; `on|off` включает или выключает все светодиоды узла сразу и сохраняет выбор. Локально (USB) и удалённо (`help ui`).
- `bl [on|off]` — без аргумента выводит состояние подсветки с окном в секундах (`> on (5 sec)` / `> off (5 sec)`; при `off` — окно, которое вернёт `bl on`), как `leds`; `off` выключает подсветку, как экран BACKLIGHT: сохраняет текущее окно и ставит `bl.timeout` в 0; `on` возвращает последнее выбранное окно (если его нет — штатное окно платы, 10 с) и сразу зажигает подсветку. Ответ `OK - bl on (5 sec)` / `OK - bl off (5 sec)`, состояние переживает перезагрузку. Пока подсветка выключена, уведомления миганием подсветки не зажигают её. Доступно локально (USB) и удалённо (`help ui`). Только платы с отдельной подсветкой.
- `get/set dutycycle` — читает/задаёт ограничение доли времени передачи: 1..100%.
- `get/set extra.sf` — читает/задаёт дополнительные SF для одновременного приёма на LR2021; не для SX1262.
- `get/set flood.advert.interval` — читает/задаёт интервал сетевых объявлений в часах.
- `get/set flood.max` — читает/задаёт предел числа переходов для flood-пакетов.
- `get/set flood.max.advert` — читает/задаёт предел переходов для объявлений.
- `get/set flood.max.unscoped` — читает/задаёт предел переходов для flood-пакетов без региона.
- `get/set freq` — читает/задаёт частоту LoRa.
- `get/set gps duty` — читает/задаёт интервал GPS в секундах; 0 — постоянная работа.
- `get/set guest.password` — читает/задаёт пароль гостевого доступа; пустой пароль допускает открытый гостевой вход.
- `input.rotate [on|off]` — без аргумента выводит инверсию направлений джойстика/кнопок навигации; `on|off` задаёт её.
- `get/set int.thresh` — читает/задаёт порог обработки помех; set не поддерживается на companion, хотя присутствует в его help.
- `get/set lat` — читает/задаёт сохранённую широту в десятичных градусах.
- `get/set leds.hb` — читает/задаёт режим heartbeat: all|hb|unread|off.
- `get/set leds.radio` — читает/задаёт режим индикатора радио: tx|rx|all|off.
- `get/set lon` — читает/задаёт сохранённую долготу в десятичных градусах.
- `get/set loop.detect` — читает/задаёт проверку петель: 0 — off, 1 — minimal, 2 — moderate, 3 — strict.
- `meshtimesync [on|off]` — без аргумента: состояние и пробный расчёт согласования времени; on|off включает/выключает синхронизацию времени по mesh.
- `get/set autoshutdown.threshold <mV> (2500..4200)` — порог автоотключения; у репитеров, бриджей и рум-серверов от 2500 мВ при любом профиле батареи (у компаньона — от минимума платы: 2800, с LiPo-профилем 3200). По умолчанию 2800 мВ (3200 с LiPo-профилем).
- `shutdown.alert [on|off]` — отправлять ли «Отключение!» в `alerts.group` перед автоотключением (по умолчанию on); без аргумента показывает состояние. При `off` узел при автоотключении сразу выключается, без сообщения. Только в сборках с `autoshutdown`; локально и удалённо.
- `get/set alerts.group <name> (default #repeaters)` — группа для уведомлений о заряде и суточной статистики. `get` показывает вид: `alerts.group: #repeaters (public)` / `alerts.group: свои (private)`. Открытая группа — `#имя`, её ключ получается из имени; закрытая хранит имя без `#` и свой 16-байтный ключ. Смена имени закрытой группы создаёт новый ключ и выводит его.
- `get/set alerts.private 0|1` — `1` делает текущую группу закрытой и создаёт случайный ключ (ответ выводит его), `0` возвращает открытую `#имя`. Работает по USB и по LoRa (`help access`).
- `get/set alerts.group.key <32-hex>` — читает/задаёт ключ закрытой группы (32 hex-символа; задание ключа делает группу закрытой). `alerts.group.key: group is public`, пока группа открытая. Работает по USB и по LoRa: ответ по LoRa идёт внутри зашифрованной админ-сессии, как и токен `alerts join`.
- `alerts join [<token>|y]` — без аргумента выводит токен `alerts join ZJ1…` текущей группы (тот же формат, что у `tracking join`; у закрытой в нём ключ). С токеном показывает имя и маску ключа (`0f3c…4f60`), `alerts join y` подтверждает и сразу переключает группу, без перезагрузки. Работает локально и удалённо. После любой смены группы (`set alerts.group`, `alerts.private`, `alerts.group.key`, `alerts join y`) узел сам отправляет в новую группу сообщение `<имя>: alerts join ZJ1…` — его можно скопировать и выполнить на остальных узлах.
- `get/set multi.acks` — читает/задаёт параметр повторных ACK.
- `get/set name` — читает/задаёт имя узла.
- `get/set output.power 22|28|default (nominal dBm)` — выбирает номинальную выходную мощность Heltec V4.3: 22 → SX1262 10 dBm, 28 → SX1262 22 dBm. Это не измеренная мощность; default возвращает штатный TX.
- `get/set owner.info` — читает/задаёт текстовую информацию о владельце.
- `get/set path.hash.mode` — читает/задаёт формат хешей узлов в маршруте: 0..2.
- `get/set prv.key` — читает/задаёт секретный ключ identity. Не публикуйте ответ; изменение меняет идентичность узла.
- `get/set radio` — читает/задаёт параметры LoRa: частоту, полосу, SF и CR.
- `get/set radio.fem.rxgain` — читает/задаёт усиление внешнего приёмного усилителя; нужен поддерживаемый FEM.
- `get/set radio.rxgain` — читает/задаёт усиленный приём: 0|1.
- `get/set repeat` — читает/включает или выключает ретрансляцию пакетов: on|off.
- `get/set rxduty` — читает/задаёт экономичный циклический приём: 0|1; требуется перезагрузка.
- `get/set tx` — читает/задаёт мощность самого радиочипа в dBm, в пределах платы.
- `get/set tz.offset (hours)` — читает/задаёт часовой пояс экрана: часы −12..+14 с шагом 0.25 (например 5.5 или 5.75); не меняет UTC и сетевые метки.
- `get/set uplink.enable` — читает/включает или выключает uplink (при наличии в сборке).
- `get/set uplink.mqtt.host` — читает/задаёт адрес MQTT-брокера uplink.
- `get/set uplink.mqtt.iata` — читает/задаёт код местоположения uplink.
- `get/set uplink.mqtt.port` — читает/задаёт порт MQTT uplink.
- `get/set uplink.mqtt.tls` — читает/включает или выключает TLS для MQTT uplink.
- `get/set uplink.mqtt.user` — читает/задаёт имя пользователя MQTT uplink.
- `get/set uplink.wifi.ssid` — читает/задаёт SSID uplink.
- `start dfu` — переводит устройство в режим обновления загрузчика (DFU); способ подключения зависит от платы.
- `start ota` — nRF52: перезагрузка в BLE DFU загрузчика Adafruit (`OK - rebooting to BLE OTA DFU`); дальше nRF Connect / nRF DFU на телефоне заливает `<плата>-repeater-OTA-<commit>.zip`. Bluetooth в прошивке репитера нет совсем (`CONFIG_BT=n`, ни стека, ни службы DFU): до `start ota` радио nRF52 выключено и не потребляет; BLE включает только загрузчик на время обновления. ESP32 со сборкой WiFi OTA: точка доступа и `http://192.168.100.1/update`. Работает по USB и по LoRa. Внимание: не проверено, возвращается ли загрузчик в прошивку сам, если к нему никто не подключился; до проверки на железе удалённо по LoRa используйте осторожно.
- `stop ota` — ESP32: останавливает WiFi OTA; на nRF52 не нужна (`Not supported`).
- `reboot` — перезагружает устройство.
- `get/set cad.ceiling` — через сколько секунд пакет, задержанный занятым каналом, уходит всё равно: 5..59, по умолчанию 15.
- `chargewait [on|off]` — режим ожидания заряда (по умолчанию off); без аргумента показывает состояние. Когда батарея три замера подряд (раз в 30 с) ниже `chargewait.threshold` и узел не на внешнем питании, репитер выключает ретрансляцию (`repeat off`), GPS (при наличии), светодиоды (зарядная индикация при USB остаётся) и buzzer (при наличии) и включает `meshtimesync`. Когда заряд три замера подряд на 5 % выше заряда порога, всё возвращается как было до входа в режим. `chargewait` без аргумента показывает порог и, если режим идёт, при каком заряде он закончится. Пока режим идёт, эти пять настроек менять нельзя: `set repeat`, `set leds`, `leds on|off`, `gps on|off|once`, `gps period <t>` и `meshtimesync on|off` отвечают `Error: chargewait active`, кнопки и переключатель GPS и светодиодов игнорируются. `chargewait off` во время режима сразу всё возвращает. При входе в режим репитер пишет в `alerts.group` `<имя>: Ожидание заряда!`, при выходе (по заряду или по `chargewait off`) — `<имя>: Заряд восстановлен!`, оба с зарядом, напряжением, температурой и аптаймом, как уведомление autoshutdown, при выходе ещё строкой `💤 <длительность>` — сколько длился режим (по часам узла от момента входа, перезагрузки внутри учитываются; если часы при входе не были выставлены, строки нет), и состояниями после перехода, каждое отдельной строкой: `🗣️ ON|OFF` (ретрансляция), `💡 ON|OFF` (светодиоды), на плате с GPS ещё `🛰️ ON|OFF`. Есть там же, где `autoshutdown` (по умолчанию на nRF52).
- `get/set chargewait.threshold <mV>` — порог режима ожидания заряда: 2800..4200 мВ (с профилем LiPo, `CONFIG_ZEPHCORE_BATTERY_LIPO` — от 3200, `CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MIN_MILLIVOLTS`), по умолчанию 3400; на ThinkNode M6 — 3600 (по его кривой 3400 мВ — почти пустая батарея).
- `get/set twin.guard` — не ретранслировать повреждённые копии уже переданного flood-пакета (по умолчанию on); `get` показывает, сколько копий задержано.
- `shutdown` — сразу выключает устройство при поддержке платой, без подтверждения (то же, что `poweroff`).
- `erase` — стирает файловое хранилище и перезагружает устройство. Опасная команда: удаляет сохранённые данные; доступна локально.
- `help` — выводит список доступных команд.

### Вид `help mesh` на устройстве

```text
advert[.zerohop]
meshtimesync [on|off]
get/set advert.interval
get/set loop.detect
get/set multi.acks
get/set repeat
get/set twin.guard
```

Сначала команды, затем у каждой настройки своя строка `get/set` по алфавиту; настройки `flood.*` — в `help flood`.
Ответ занимает 136 байт с NUL при пределе 158.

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
