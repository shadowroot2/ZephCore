# Команды CLI

Раздел Companion ниже соответствует локальному USB CLI; BLE CLI показывает команды по категориям. На WiFi companion USB `help` содержит строку `wifi (help wifi)`, а `help wifi` выводит ту же отдельную группу WiFi, что BLE CLI. Для каждой роли приведён самостоятельный список, включая общие команды.

`get/set name` означает две команды: `get name` — прочитать, `set name <значение>` — изменить. Символ `|` разделяет варианты; угловые скобки обозначают аргумент и не вводятся. Например: `set fall.sens 3`.

Списки объединяют варианты плат: GPS, буззер, дисплей, Fall, OTA, DFU и uplink доступны только при поддержке оборудования и сборки. В Companion командная строка доступна через USB и BLE; vContact служит только для уведомлений. Удалённый LoRa CLI компаньена доступен контакту с разрешением remote CLI, поддерживает категории `help` и рабочие команды ZephCore. Секретный ключ, OTA/DFU и erase остаются локальными. По USB репиттер выводит полный список команд одной командой `help`; удалённый CLI репиттера выводит категории по `help` и их содержимое по `help <group>`. Доступность команд дополнительно ограничивается правами и возможностями сборки. Секретные ключи и пароли не публикуйте.

Текст, отправленный в vContact, не выполняется как команда. Устройство отвечает
`Please use the Command Line in Settings. This chat is for notifications only.`;
повтор сообщения с тем же timestamp не ставит этот ответ в очередь второй раз.
`get/set v.contact` управляет наличием контакта уведомлений, а не возвращает в
него командный обработчик.

На XIAO nRF52840 `shutdown y` переводит плату в System OFF и не оставляет пробуждение кнопкой D0; запуск происходит при новом подключении USB VBUS (или аппаратном RESET). Если USB уже подключён, его нужно отключить и подключить снова. Падение и последующий рост напряжения солнечной панели электрически равнозначны переподключению USB.

У репитера `get prv.key` и `set freq` выполняются только локально; поэтому удалённый help их не предлагает. `stats-packets`, `stats-radio` и `stats-core` доступны и удалённому администратору.

## Companion

### BLE CLI: Companion

Полная строка групп: `Groups: id | rf | cad | mesh | quick-reply | gps | tracking | nav | geo | wifi | sos | alerts | extra | ui | light | clock | alarm | power | stat | sys`. `quick-reply` есть только на сборках с дисплеем, `nav`, `tracking` и `geo` — при GPS, `wifi` — на WiFi companion, `light` — при подсветке, `clock` — всегда (`sunset`; на часах — ещё `clock.format`, `clock.timeout`, `date.format`), `steps` — в `extra` на M8, M3, T1000-E, `alarm` — у companion с зуммером на часах или без экрана с RTC (ThinkNode M1, M3, M5, M8, Muzi Works R1 Neo, MeshTracker X1); команды группы выводятся по `help <group>`. В сборке без GPS (`nogps`) группы `nav`, `geo` и команда `tracking` отсутствуют полностью, группа `gps` сокращается до ручной позиции (`gps setloc|advert`, `get/set lat`, `get/set lon`):

```text
help
├─ id
│  ├─ get public.key
│  ├─ get role
│  ├─ get/set ble.name
│  ├─ get/set name
│  ├─ get/set owner.info
│  ├─ get/set prv.key
│  └─ get/set pin
├─ rf
│  ├─ get/set af
│  ├─ get/set dutycycle
│  ├─ get/set extra.sf
│  ├─ get/set freq
│  ├─ get/set int.thresh
│  ├─ get/set path.hash.mode
│  ├─ get/set radio
│  ├─ get/set radio.fem.rxgain
│  ├─ get/set radio.rxgain
│  └─ get/set tx
├─ cad
│  ├─ get cad
│  ├─ get lbt.stats
│  ├─ set cad.auto
│  ├─ set cad.busycap
│  ├─ set cad.offset
│  ├─ set cad.reset
│  ├─ set probe.interval
│  └─ get/set cad.ceiling
├─ mesh
│  ├─ advert
│  ├─ advert.zerohop
│  ├─ meshtimesync [on|off]
│  ├─ get/set advert.interval
│  ├─ get/set flood.advert.interval
│  ├─ get/set flood.max
│  ├─ get/set flood.max.advert
│  └─ get/set flood.max.unscoped
├─ quick-reply                  (при дисплее)
│  ├─ reply get <n> (1..7)
│  └─ reply set <n> <text> (max 30 chars)
├─ gps
│  ├─ gps [on|off|once|sync|fix|fix_stats|setloc|advert]
│  ├─ gps period [<time>]
│  ├─ gps firstfix [<time>]
│  ├─ gps [guard|fence|ref]      (при CONFIG_ZEPHCORE_GPS_GUARD)
│  ├─ get/set advert.loc
│  ├─ get/set gps duty
│  ├─ get/set lat
│  └─ get/set lon
├─ tracking                    (при GPS)
│  ├─ tracking [on|off]
│  ├─ tracking join [<token>|y]
│  ├─ get/set tracking.group
│  ├─ get/set tracking.group.key
│  ├─ get/set tracking.interval
│  └─ get/set tracking.private
├─ nav                         (при GPS)
│  ├─ nav [start|stop]
│  ├─ nav telemetry [on|off]
│  ├─ wp [list|n|clear]
│  ├─ wp save [n [name]]
│  ├─ wp name [n] <name>
│  ├─ get/set nav.interval
│  └─ get/set nav.telemetry.interval
├─ geo                         (при GPS)
│  ├─ geo [on|off|save|log]
│  ├─ get geo.center
│  ├─ set geo.center [<lat>,<lon>]
│  └─ get/set geo.radius (метры 50..50000)
├─ wifi                         (только WiFi companion)
│  ├─ get wifi.ip
│  ├─ get wifi.status
│  ├─ set wifi.clear
│  ├─ get/set wifi.enabled 0|1
│  ├─ get/set wifi.pwd <password>
│  └─ get/set wifi.ssid <name>
├─ sos
│  ├─ sos
│  ├─ sos join [<token>|y]
│  ├─ get/set sos.group
│  ├─ get/set sos.group.key
│  └─ get/set sos.private
├─ alerts
│  ├─ alerts join [<token>|y]
│  ├─ autoshutdown.alert [on|off]
│  ├─ get/set alerts.group
│  ├─ get/set alerts.group.key
│  └─ get/set alerts.private
├─ extra
│  ├─ fall [on|off]
│  ├─ findme (при buzzer или подсветке)
│  ├─ offgrid [on|off]
│  ├─ steps [on|off] (акселерометр: M8, M3, T1000-E)
│  ├─ vibro [1-3] (при вибромоторе: MeshTracker X1, T-Impulse Plus)
│  ├─ get/set fall.sens (1-5)
│  └─ get/set v.contact
├─ ui
│  ├─ buzz [on|off] (при buzzer; с вибромотором — [on|off|vibrate|sound])
│  ├─ display.rotate [on|off] (при дисплее)
│  ├─ input.rotate [on|off] (при дисплее)
│  ├─ leds [on|off] (при LED)
│  ├─ nightmode [on|off] (при зуммере или подсветке)
│  ├─ voice [on|off] (сборка с голосом)
│  ├─ get/set leds.hb (при heartbeat LED)
│  ├─ get/set leds.radio (при LED)
│  └─ get/set night.end | night.start (при зуммере или подсветке)
├─ light (при подсветке)
│  ├─ bl [on|off]
│  ├─ bl.tap [on|off] (часы с SC7A20)
│  ├─ bl.wrist [on|off] (часы с акселерометром)
│  ├─ get/set bl.brightness (при PWM-подсветке)
│  ├─ get/set bl.charge [fade|on|off] (PWM-подсветка без светодиодов)
│  ├─ get/set bl.night (при PWM-подсветке)
│  └─ get/set bl.timeout
├─ clock
│  ├─ clock sync
│  ├─ hourbeep [on|off] (зуммер: часы, M3, T1000-E и платы с будильником)
│  ├─ sunset [on|off]
│  ├─ time <epoch>
│  ├─ tz
│  ├─ get/set clock.format [12|24] (часы: M1, M5, M8, T-Echo)
│  ├─ get/set clock.snooze (платы с будильником)
│  ├─ get/set clock.timeout (часы)
│  ├─ get/set date.format (часы)
│  └─ get/set tz.offset
├─ alarm (зуммер: часы M1, M5, M8; без экрана с RTC: M3, R1 Neo, MeshTracker X1)
│  ├─ alarm [1-5] [on|off]
│  ├─ alarm stop
│  ├─ get/set alarm.<n> (Ч:ММ)
│  ├─ get/set alarm.<n>.days
│  ├─ get/set alarm.<n>.name [текст]
│  └─ get/set alarm.<n>.melody (1-6)
├─ power
│  ├─ bat
│  ├─ autoshutdown [on|off]
│  ├─ get/set adc.multiplier
│  ├─ get/set autoshutdown.threshold
│  └─ get/set v.batteryalert
├─ stat
│  ├─ stats-packets
│  ├─ stats-radio
│  ├─ stats-core
│  ├─ clear stats
│  └─ send.heard <ts>
└─ sys
   ├─ ver
   ├─ board
   ├─ uptime
   ├─ get dc.restarts
   ├─ get bootloader.ver
   ├─ start ota (где есть OTA)
   ├─ start dfu (nRF52)
   ├─ reboot
   ├─ shutdown y
   └─ erase
```

Команды Fall во всех help показываются на платах с акселерометром (alias `accel-power` или узел `silan,sc7a20` в devicetree; сейчас T1000-E, ThinkNode M3 и M8); `buzz` — при buzzer (`CONFIG_ZEPHCORE_UI_BUZZER`), `leds [on|off]` — при heartbeat LED (`led0`/`led1` с `gpios`), `leds.hb` и `leds.radio` — при любом светодиоде платы (`led0`, `led1`, `lora-tx-led`, `lora-tx-pwm-led`, `heartbeat-pwm-led`, `low-battery-led`, `ble-status-led`; без них LED-команд нет и в USB-справке, и сами команды не принимаются); `display.rotate` и `input.rotate` добавляются в `ui` на сборках с дисплеем, `bl [on|off]` и `bl.timeout` — на платах с отдельной подсветкой (`disp_pwr_enable` в devicetree). Группа `quick-reply` (команды `reply get|set`) есть только на сборках с дисплеем и стоит в `help` сразу после `mesh`.

### Remote LoRa CLI: Companion

Ответы `help <group>` помещаются в один remote CLI frame. `sos` и
`tracking on|off` выполняются без звука: для SOS это относится ко всему сценарию
до финальной передачи, для Tracking — ко всему сеансу и удалённому выключению.
Категорийное дерево удалённого CLI:

```text
help
├─ id
│  ├─ get public.key
│  ├─ get role
│  ├─ get ble.name
│  ├─ get/set name
│  └─ get/set owner.info
├─ rf
│  ├─ get freq
│  ├─ get radio
│  ├─ get tx
│  ├─ get/set af
│  ├─ get/set dutycycle
│  └─ get/set path.hash.mode
├─ rf.adv
│  ├─ get/set extra.sf
│  ├─ get/set int.thresh
│  ├─ get/set radio.fem.rxgain
│  └─ get/set radio.rxgain
├─ cad
│  ├─ get cad
│  └─ set cad.auto | cad.busycap | cad.offset | cad.reset | probe.interval
├─ advert
│  ├─ advert
│  ├─ advert.zerohop
│  └─ get/set advert.interval
├─ flood
│  ├─ get/set flood.advert.interval
│  ├─ get/set flood.max
│  ├─ get/set flood.max.advert
│  └─ get/set flood.max.unscoped
├─ gps
│  ├─ gps [on|off|once|sync|fix|fix_stats|setloc|advert]
│  ├─ gps period
│  ├─ gps firstfix
│  ├─ get advert.loc
│  ├─ get/set gps duty
│  ├─ get/set lat
│  └─ get/set lon
├─ nav                         (при GPS)
│  └─ nav | wp list
├─ tracking                    (при GPS)
│  ├─ tracking [on|off]
│  ├─ tracking join [<token>|y]
│  ├─ get tracking.group
│  └─ get tracking.interval
├─ wifi
│  └─ get wifi.status | wifi.ip | wifi.enabled
├─ sos
│  ├─ sos
│  ├─ sos join [<token>|y]
│  └─ get sos.group
├─ alerts
│  ├─ alerts join [<token>|y]
│  ├─ autoshutdown.alert
│  └─ get alerts.group
├─ extra
│  ├─ fall [on|off]
│  ├─ findme (при buzzer или подсветке)
│  ├─ steps [on|off] (акселерометр: M8, M3, T1000-E)
│  ├─ vibro [1-3] (при вибромоторе: MeshTracker X1, T-Impulse Plus)
│  └─ get/set fall.sens (1-5)
├─ ui
│  ├─ buzz [on|off] (при buzzer; с вибромотором — [on|off|vibrate|sound]) | leds [on|off] (при LED)
│  ├─ nightmode [on|off] (при зуммере или подсветке)
│  ├─ voice [on|off] (сборка с голосом)
│  ├─ get/set leds.hb (при heartbeat LED) | leds.radio (при LED)
│  └─ get/set night.end | night.start (при зуммере или подсветке)
├─ light (при подсветке)
│  ├─ bl [on|off]
│  ├─ get/set bl.brightness (при PWM-подсветке)
│  ├─ get/set bl.charge [fade|on|off] (PWM-подсветка без светодиодов)
│  ├─ get/set bl.night (при PWM-подсветке)
│  └─ get/set bl.timeout
├─ clock
│  ├─ sunset [on|off]
│  ├─ hourbeep [on|off] (зуммер: часы, M3, T1000-E и платы с будильником)
│  ├─ get/set clock.format [12|24] (часы-заставка)
│  ├─ get/set clock.snooze (платы с будильником)
│  ├─ get/set date.format [dd.mm.yyyy|yyyy-mm-dd] (часы-заставка)
│  └─ get/set clock.timeout (часы-заставка)
├─ power
│  ├─ bat | autoshutdown
│  ├─ get adc.multiplier
│  └─ get autoshutdown.threshold
├─ stat
│  ├─ stats-packets | stats-radio | stats-core
│  └─ get dc.restarts
└─ sys
   ├─ ver | board | uptime | tz
   ├─ meshtimesync [on|off]
   ├─ reboot
   └─ shutdown y
```

`wifi`, Fall и display/input rotation показываются только при наличии соответствующей возможности сборки. Удалённо не выполняются `get bootloader.ver`, `autoshutdown.alert on|off`, `display.rotate [on|off]`, `input.rotate [on|off]`, `get/set v.contact`, `set wifi.enabled`, `clock sync`, `time <epoch>`, `get/set tz.offset`, `set tracking.interval`, `get/set v.batteryalert`, `get/set prv.key`, `get/set pin`, `get/set wifi.pwd`, `get/set wifi.ssid`, `set wifi.clear`, `set freq`, `set radio`, `set tx`, `set adc.multiplier`, `set autoshutdown`, `set tracking.group`, `set tracking.private`, `get/set tracking.group.key`, `offgrid on|off`, `clear stats`, `shutdown` без `y`, `poweroff`, OTA/DFU и `erase`. `shutdown y` удалённо выполняется.

M3-MAMA (`CONFIG_ZEPHCORE_REMOTE_FULL_CLI`) принимает по LoRa все команды, кроме `start dfu`, `erase`, `get/set prv.key`, `set ble.name`, `set freq`, `set radio`, `tempradio`, `offgrid on|off` и `set repeat` (тот же офгрид); удалённый `help` показывает то же. После `start ota` загрузчик ждёт телефон без ограничения времени: пока прошивка не залита или плату не сбросили, узла нет в сети, поэтому запускайте, когда рядом с ним есть телефон с пакетом `-OTA-<commit>.zip`.

### Команды и описание

- `ver` — выводит версию прошивки.
- `board` — выводит модель платы.
- `uptime` — выводит время работы после загрузки.
- `tz` — выводит текущий часовой пояс экрана в формате `GMT+5`, `GMT+5:30`, `GMT-3:30` или `GMT+0`; доступна через USB CLI, BLE/app CLI и удалённый LoRa CLI.
- `advert` — отправляет объявление узла с распространением по сети.
- `advert.zerohop` — отправляет объявление только ближайшим узлам, без ретрансляции.
- `clock sync` — синхронизирует часы по метке времени отправителя команды; более раннее время принимается и применяется плавно: часы идут на 11/12 скорости, пока не сравняются (ADR 0013). Время раньше даты сборки прошивки отклоняется.
- `time <epoch>` — задаёт время Unix в секундах (UTC); более раннее время принимается с плавной подстройкой часов назад (ADR 0013), время раньше даты сборки прошивки отклоняется.
- `findme` — запускает звуковой поиск устройства: тема Super Mario Bros. (вступление, фраза A дважды и фраза B, 22 с), звучит даже при buzzer off. Ответ `OK - findme melody (22 s)`. На плате без буззера, но с отдельной подсветкой (T-Echo, T114) мигает без звука те же 22 с, ответ `OK - findme light (22 s)`; без буззера и подсветки — `ERROR: no buzzer on this board`, и в help команды нет. Пока играет мелодия, вибромотор бьёт в такт нотам, тоже при `buzz off`; в такт мигает и светодиод (RGB — новым цветом на каждую ноту, два светодиода, как на M1, — по очереди) и подсветка экрана, если она есть, даже при `leds off`, `bl off` и ночью. Любая кнопка останавливает мелодию, и больше это нажатие ничего не делает.
- `sos` — запускает SOS; при ожидании GPS отправляет предварительные сообщения, затем основное. При buzzer off SOS беззвучный. Запуск через удалённый LoRa CLI всегда беззвучный, включая подтверждение, промежуточные и финальную отправки. На T-1000E и M3 одно короткое нажатие во время ожидания SOS отменяет сценарий, воспроизводит сигнал отмены Fall, восстанавливает состояние GPS и отправляет в `#sos` сообщение `❌ SOS отменён`.
- `reply get <n>` — выводит быстрый ответ `n` (1..7) в формате `> <text>`; пустой слот — `> `. Локально (USB/BLE).
- `reply set <n> <text>` — записывает быстрый ответ `n` (1..7): текст до конца строки, до 30 символов (пробелы считаются); пустой текст очищает слот. Отвечает `OK - reply 3: Иду` или `OK - reply 3: cleared`. Локально (USB/BLE), сохраняется в prefs.json (`qr0..qr6`), переживает перезагрузку. Только сборки с дисплеем — без экрана нет ни ленты, ни слотов.
- `gps [on|off|setloc|advert]` — без аргумента выводит статус GPS в форме MeshCore 1.18: `> on, waiting, 7 sats 3m ago, periodic (300s)`; ответы `OK` / `Error, ...`; on|off включает/выключает GPS; setloc сохраняет текущие координаты; advert none|share|prefs выбирает координаты в объявлении.
- `gps once`, `gps sync`, `gps fix`, `gps fix_stats`, `gps period [<time>]`, `gps firstfix [<time>]` — команды GPS из MeshCore 1.18; описание в [repeater.md](repeater.md). По LoRa доступны без аргументов (только чтение), `gps once` и `gps sync`.
- `get/set advert.loc` — имя MeshCore для `gps advert`. По LoRa — только `get`.
- `get/set ble.name` — своё BLE-имя вместо `MeshCore-<name>`, после перезагрузки. По LoRa — только `get`.
- `get/set cad.ceiling` — через сколько секунд пакет, задержанный занятым каналом, уходит всё равно: 5..59, по умолчанию 15.
- `get lbt.stats` — статистика listen-before-talk; `clear stats` её сбрасывает.
- `get wifi.status` — выводит состояние подключения WiFi: `connected` или `disconnected`.
- `get wifi.ip` — выводит текущий IPv4-адрес или сообщает, что подключения нет.
- `get wifi.ssid` — выводит сохранённый SSID.
- `set wifi.ssid <name>` — сохраняет SSID; применяется после перезагрузки.
- `get wifi.pwd` — выводит сохранённый пароль WiFi; не публикуйте этот ответ.
- `set wifi.pwd <password>` — сохраняет пароль WiFi; применяется после перезагрузки.
- `get wifi.enabled` — выводит сохранённое состояние WiFi: `0` или `1`.
- `set wifi.enabled 0|1` — сохраняет выключенное/включённое состояние WiFi; применяется после перезагрузки.
- `set wifi.clear` — удаляет сохранённые SSID и пароль; применяется после перезагрузки.
- `wp list` — список точек с выбранной (`*1:GPS HOME`); единственная wp-команда, доступная удалённо.
- `wp clear` — сбрасывает точки 2–10 на базовые: имя `FREE`, координаты по умолчанию. Точку 1 (`GPS HOME`) не трогает никогда: её имя неизменяемо, координаты не сбрасываются. Доступно только локально (USB/BLE).
- `wp [n]` — без аргумента список из 10 точек с выбранной (`*1:GPS HOME`); `wp <n>` выбирает точку для экрана GPS HOME и отвечает с её координатами (`OK - wp 2 FREE  43.24112,76.92730`). Точка 1 всегда `GPS HOME`, по умолчанию выбрана она; после перезагрузки возврат к точке 1.
- `wp save [n [name]]` — сохраняет текущий GPS-фикс в выбранную точку или в точку `n` (и выбирает её). Необязательное имя (до 10 символов, пробелы считаются) применяется сразу, координаты пишутся по свежему фиксу как на экране (`Waiting GPS FIX...`, тайм-аут 5 минут); без имени `FREE` становится `SAVED` при сохранении, чужие имена не трогаются — пересохранение координат заданное имя никогда не перезаписывает. Слот фиксируется в момент запроса: переключение точек (`wp <n>`, двойное нажатие) во время ожидания фикса не уводит сохранение в другую точку. Имя в `wp save 1 ...` отклоняется — точка 1 всегда `GPS HOME`. Локально (USB/BLE), на M3-MAMA (`CONFIG_ZEPHCORE_REMOTE_FULL_CLI`) ещё и удалённо; при активной навигации запрещено.
- `wp name [n] <name>` — меняет имя выбранной точки или точки `n`, не трогая координаты; имя применяется сразу, те же ограничения (10 символов, точка 1 не переименовывается). Локально (USB/BLE).
- `nav [start|stop]` — без аргумента отдаёт состояние навигации с выбранной точкой; при `start` — ещё расстояние и направление (`nav: on  1-GPS HOME  2.34 km  NE`, без свежего фикса `nav: on  1-GPS HOME  ?? km  ?`), при `stop` — `nav: off  1-GPS HOME`. `nav start` отвечает `OK - Navigation to 1-GPS HOME  43.24112,76.92730` (только локально, удалённо доступен лишь статус): GPS и `gps duty 0`, обновление расстояния и направления раз в 5 секунд. `nav stop` и прибытие выключают GPS и возвращают `gps duty` из памяти, если GPS не используют tracking, geo или sos (остаётся один geo — duty снова 120 с). Тик навигации работает на всех GNSS-платах, включая headless: неверный маршрут (рост расстояния на 30/60/90 м без подхода) шлёт в vContact `⚠️ Вы движетесь в неверном направлении!` со строкой точки и `📏 2.34 км  СВ  ↗️` и пищит, прибытие на дистанции 25 м — `🏁 Вы прибыли в точку назначения!` с точкой, временем в пути, пройденным расстоянием и ссылкой на Google Maps, мелодия «Ta-Da!» и авто-STOP. Ещё в vContact идёт отчёт `📍 1-GPS HOME` + `📏 2.34 км  СВ  ↗️` сразу после первого фикса и затем по интервалу.
- `get/set nav.interval <min>` — интервал этих vContact-отчётов в минутах (`nav.interval: 1 min`), по умолчанию 1, можно 0–1440. `0` (`nav.interval: off`) выключает все уведомления о навигации в vContact — отчёт, неверный маршрут и прибытие; писк и авто-STOP при прибытии остаются. Локально (USB/BLE).
- `nav telemetry [on|off]` — LoRa-телеметрия навигации в группу tracking (`tracking_group`, по умолчанию `#tracks`), по умолчанию выключена. При активной навигации шлёт в группу отчёт `📍 1-GPS HOME` + `📏 2.34 км  СВ  ↗️` со ссылкой на текущую позицию по первому фиксу и далее раз в `nav.telemetry.interval`, и сообщение о прибытии (`🏁 Прибыл!` с точкой, временем в пути, пройденным расстоянием и ссылкой на Google Maps) при подходе на 25 м. Отчёт уходит, только когда расстояние до точки изменилось на 50 м (правило движения tracking); при потере фикса — одно сообщение `🛰️ Связь со спутниками потеряна...`, отправка возобновляется по его восстановлении. Неверный маршрут и сохранение точки по LoRa не отправляются. Локально (USB/BLE).
- `get/set nav.telemetry.interval <min>` — интервал LoRa-телеметрии в минутах (`nav.telemetry.interval: 10 min`), по умолчанию 10, минимум 5 — как у `tracking.interval`. Локально (USB/BLE).
- `geo on|off` — геозона вокруг одной точки (тумблер, доступен во всех CLI; на плате с баззером переключение звучит 6 писками с хвостом вверх/вниз, кроме тихих удалённых команд, как у tracking). `on` держит GPS включённым с duty 120 с, пока geo — единственный пользователь GPS, и проверяет расстояние до точки по каждому свежему фиксу; `off` возвращает GPS к настройке `gps on|off` и `gps duty` из памяти, если GPS не используют tracking, nav или sos. Пользователи GPS (tracking, nav, geo, sos) проверяют друг друга перед выключением; tracking, nav и sos приоритетнее geo — при них `geo on|off` не трогает GPS и duty. Тумблер переживает перезагрузку: при `on` в prefs после ребута duty снова пинится, а первый фикс один раз сообщает состояние зоны — `✅ Вернулся в геозону` внутри или `🚪 Вышел из геозоны` за радиусом. При уходе за радиус (с первого фикса) и возврате (ниже радиуса − 50 м) в группу tracking уходит по LoRa и скрытно (не в исходящих, без vContact): `🚪 Вышел из геозоны` / `✅ Вернулся в геозону` с `📐 <радиус>`, `📏 <расстояние>` и ссылкой на Google Maps. Локального сигнала нет.
- `geo save` и `set geo.center` без аргументов — одно и то же: сохраняют текущий GPS-фикс как центр геозоны, со звуковым подтверждением (тот же конвейер, что у `wp save`: ожидание фикса, тайм-аут 5 минут). Доступны и удалённо; запрещено при навигации, сохранении и активном tracking. `geo log` отдаёт время последних входа и выхода: `last in: 22.12.2006 17:44:22; out: 22.12.2006 17:50:03` (местное время по `tz.offset`; `-` пока событий не было) и статистику дня — `today: outside 2ч15м; in 3, out 3` (до часа — только минуты: `outside 8м`; время вне зоны с начала местных суток и счётчики входов/выходов; стартовый отчёт после перезагрузки не считается). Всё переживает перезагрузку.
- `get geo.center`, `set geo.center <lat>,<lon>` — читает/пишет центр геозоны вручную (`geo.center: 43.24112,76.92730 (saved)` или `(default)`), также со звуком. Пример: `set geo.center 43.241117,76.927301`. Единственная правка координат, доступная из удалённого CLI.
- `get/set geo.radius <m>` — радиус зоны **в метрах**, одно глобальное значение (`geo.radius: 200 m (50..50000)`), по умолчанию 200, диапазон 50–50000. Смена радиуса пере-армит проверку. Локально (USB/BLE).
- `tracking join [<token>|y]` — присоединение к приватной группе по слепку `ZJ1…` (имя+ключ). Без аргументов — повторно выдать слепок текущей группы (тот же ключ, без ротации) в ответ и в vContact; для публичной группы слепок безключевой. С токеном первый шаг показывает имя группы и маску ключа (для публичной — `Join "#семья" (public)?`) (`Join "семья" (key 0f3c…4f60)? To confirm use tracking join y`), подтверждение `tracking join y` создаёт группу и перезагружает узел — приложение переподключается и видит её; после перезагрузки узел присылает слепок новой группы в vContact (в саму группу ничего не уходит), чтобы его можно было переслать остальным (так же у `sos join y` и `alerts join y`). Слепок — скрэмбл с фиксированной маской + CRC-16 + base32: утаивание и контроль опечаток, не шифрование; целиком ключ в vContact не уходит. Работает и удалённо по LoRa — от контакта с правом remote CLI (ответ без аргументов содержит слепок с ключом приватной группы).
- `tracking [on|off]` — без аргумента отдаёт текущее состояние и группу (`tracking: on (5 min), group #tracks (public)`); on|off включает/выключает периодическую отправку координат. Замер раз в интервал: сдвиг ≥ 25 м за интервал (замер к замеру) — отчёт движения, меньше — дрейф GPS (только расстояние, скорость не участвует). На стоянке на третий интервал после последнего движения и далее каждый третий уходит `🅿️ 30м` с координатами (сколько не двигаюсь). Короткая стоянка без хартбита открывает следующий отчёт движения префиксом `🅿️ 20м` — длительность простоя; после хартбита — без префикса. Хартбит в отложенные не попадает (не отправился — пропущен); потеря фикса сохраняет состояние (стоял — простой продолжается, шёл — движение) и шлёт одно сообщение `🛰️ Связь со спутниками потеряна...` на каждый случай. При включении через удалённый LoRa CLI запуск, остановка и все периодические отправки выполняются без звука. При выключении в группу tracking отправляется итог маршрута (путь, время в движении и на стоянках, число остановок, средняя и максимальная скорость, точка финиша).
- `fall [on|off]` — без аргумента: состояние и чувствительность; on|off включает/выключает детекцию падения и мониторинг акселерометра (M3, T-1000E); по умолчанию off, значение сохраняется. Падение звучит даже при buzzer off.
- `leds [on|off]` — без аргумента выводит текущий статус индикации; on|off включает/выключает программную LED-индикацию; зарядная индикация зависит от платы.
- `buzz [on|off]` — без аргумента выводит текущий режим буззера; on|off включает/выключает обычные звуковые уведомления; исключение — тревога падения.
- `voice [on|off]` — только сборка с голосом (`CONFIG_ZEPHCORE_UI_VOICE`: T1000-E, M3, M3-MAMA; на M8 — только `hourbeep` голосом): без аргумента состояние; `on` (по умолчанию) — одно нажатие говорит время (у MAMA — два нажатия вместо advert, одно остаётся трекингом), переключения кнопкой озвучиваются словами, при подключении зарядки и через 3 секунды после отключения называется заряд в процентах, `hourbeep` называет час; `off` — как в обычной прошивке: сигналы, а одно нажатие отправляет advert. Применяется сразу, сохраняется; локально и удалённо.
- `offgrid [on|off]` — без аргумента: состояние; on|off включает/выключает пересылку пакетов компаньеном.
- `sunset [on|off]` — без аргумента: состояние и сегодняшние рассвет и закат по координатам узла (`> on, rise 08:58, set 15:57`); on|off включает/выключает уведомления в vContact: `🌅 Рассвет 08:58, закат в 15:57` и `🌇 Закат 15:57`. По умолчанию on, на всех компаньонах; нужны время и координаты (GPS или `set lat`/`set lon`). После загрузки или смены времени уже прошедшее событие не присылается. Работает и удалённо по LoRa.
- `stats-packets` — выводит статистику пакетов.
- `stats-radio` — выводит статистику радио.
- `stats-core` — выводит системную статистику.
- `clear stats` — сбрасывает статистику.
- `get role` — выводит роль устройства.
- `get public.key` — выводит открытый ключ узла.
- `get dc.restarts` — выводит число перезапусков при тайм-ауте RX duty cycle.
- `get cad` — выводит параметры и статистику определения занятости эфира (CAD).
- `get txdelay` — выводит состояние адаптивной задержки передачи и текущую оценку занятости.
- `get pwr [<n>]` — выводит строку диагностики питания; только сборки с `CONFIG_ZEPHCORE_POWER_DIAG`.
- `get bootloader.ver` — выводит версию загрузчика, если поддерживается платой.
- `set cad.auto` — включает/выключает автоматическую настройку CAD: on|off|default.
- `set cad.offset` — задаёт смещение порога CAD: -8..12 или default.
- `set probe.interval` — задаёт интервал измерений радио в секундах: 10..255; 0 отключает периодические пробы.
- `set cad.busycap` — задаёт порог доли проб с обнаруженным слабым сигналом: 10..90%; 0 отключает этот предел.
- `set cad.reset` — сбрасывает статистику проб и возвращает смещение CAD к значению по умолчанию.
- `get/set adc.multiplier` — читает/задаёт коэффициент измерения батареи; 0 выбирает штатную калибровку платы.
- `set adc.multiplier target <mV>` — калибрует коэффициент по измеренному мультиметром напряжению 3000–4400 мВ.
- `set adc.multiplier full` — калибрует коэффициент по верхней точке батарейной кривой; применять только при полном заряде.
- `get/set advert.interval` — читает/задаёт интервал локальных объявлений в минутах (шаг хранения — 2 минуты).
- `get/set af` — читает/задаёт коэффициент паузы после передачи; связан с dutycycle формулой 100/(af+1).
- `autoshutdown [on|off]` — без аргумента показывает, включено ли автоматическое выключение, порог, сообщение перед выключением и его группу (`autoshutdown: on, 3200 mV, alert on, group #zephcore (public)`); `on`/`off` включает и выключает его.
- `get/set autoshutdown.threshold <mV>` — порог автоматического выключения, 2800..4200 мВ (MeshTracker X1 — от 3000; с профилем LiPo, `CONFIG_ZEPHCORE_BATTERY_LIPO` (ThinkNode M1, M3, M8, T1000-E, LilyGo T-Echo) — по умолчанию 3300, от 3200: минимум платы, `CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MIN_MILLIVOLTS`; сохранённый порог ниже него при загрузке поднимается до него); при включённом автовыключении действует сразу. Только сборки с поддержкой автовыключения.
- `autoshutdown.alert [on|off]` — без аргумента показывает, отправляется ли сообщение `Отключение!` перед автоматическим выключением и в какую группу (`autoshutdown.alert: on, group #zephcore (public)`, группа — `alerts.group`); `on`/`off` включает и выключает его (само автовыключение не трогает). Удалённо — только чтение.
- `buzz [on|off]` — без аргумента показывает режим уведомлений (выключено, звук и вибрация, только вибрация, только звук), с аргументом включает или выключает звук и вибрацию. На плате с вибромотором (MeshTracker X1) есть и `buzz vibrate` (только вибрация), и `buzz sound` (только звук). `get buzzer` и `set buzzer` отвечают `Error: use buzz [on|off]`.
- `vibro [1-3]` — сила вибрации (только с вибромотором: MeshTracker X1, T-Impulse Plus): 1 — слабая (по умолчанию), 2 — средняя, 3 — полная. Без аргумента показывает текущую. При вводе на устройстве или в приложении сразу вибрирует секунду для пробы, удалённо по LoRa — нет.
- `display.rotate [on|off]` — без аргумента выводит, развёрнут ли дисплей на 180°; `on|off` задаёт разворот; только поддерживаемые дисплеи.
- `get/set bl.brightness` — читает/задаёт яркость PWM-подсветки, пока она горит, 1..100 % (по умолчанию 100); принимает и `40%`. Применяется сразу. На странице BACKLIGHT таких плат нажатие перебирает Выкл → 10 → 20 … 100 % → Выкл. Только платы с `disp_backlight_pwm` в devicetree (ThinkNode M8).
- `nightmode [on|off]` — ночной режим (по умолчанию выключен; платы с зуммером или подсветкой, T1000-E тоже): ночью подсветка горит на яркости `bl.night`, вспышки приёма/передачи, мигание о сообщении, индикация зарядки и звук, включая сигнал каждый час, выключены (вибрация остаётся). Без аргумента и на `nightmode on|off` отвечает состоянием и окном ночи: `> on, 23:00-08:00`.
- `get/set night.start`, `get/set night.end` (до 2026-12-28 — `bl.night_start`, `bl.night_end`) — начало и конец ночи по местному времени, формат `Ч:ММ` или `ЧЧ:ММ` (`23:00`, `8:00`); ответ `> 23:00`. По умолчанию `23:00`…`8:00`; начало равно концу — ночи нет. Пока время не установлено, ночи нет.
- `get/set bl.night` — яркость PWM-подсветки ночью, 1-100 % (по умолчанию 10).
- `get/set bl.timeout` — читает/задаёт окно авто-гашения подсветки после последнего нажатия, секунды (0..3600); `0` — подсветка не включается вовсе. По умолчанию 10 с. Только платы с отдельной подсветкой (e-paper frontlight); экран BACKLIGHT перед LEDS переключает on/off (со звуковым подтверждением, как LEDS) и при включении возвращает последнее выбранное окно.
- `get/set clock.snooze` — на сколько минут откладывать будильник, любое целое 5..60 (по умолчанию 5). На часах тот же параметр меняет пункт Часы → Повтор будильника, шагом 5 минут. Действует со следующего откладывания. Сохраняется (`snooze`). Платы с будильником: ThinkNode M1, M3, M5, M8, Muzi Works R1 Neo, MeshTracker X1.
- `get/set clock.timeout` — читает/задаёт, через сколько секунд без нажатий на экране появляются часы-заставка (`off` или `0` — заставки нет, это значение по умолчанию; иначе 5..300 с). Заставка — крупное местное время `ЧЧ:ММ`, дата `ДД.ММ.ГГГГ` и заряд батареи; перерисовывается при смене минуты, на e-paper — и при погасшем экране, без подсветки. Первое нажатие при погасшем экране только зажигает подсветку, следующее (пока она горит) убирает заставку и показывает меню. Тот же параметр меняет пункт Watchface → Timeout на странице CLOCK (ВЫКЛ, 5, 10, 15, 20, 30, 45, 60, 120, 300 с). Только companion на часах (`CONFIG_ZEPHCORE_WATCH`: ThinkNode M1, M5, M8, LilyGo T-Echo).
- `get/set clock.format 12|24` — формат времени на заставке: `24` — `ЧЧ:ММ`, `12` — `Ч:ММ` (полдень и полночь — 12:00) и `AM`/`PM` строкой выше у правого края цифр. Только заставка: верхняя строка и остальные экраны остаются 24-часовыми. Тот же параметр меняет пункт Format → Time на странице CLOCK. Сохраняется (`clock_12h`), по умолчанию `24`. Только платы с `CONFIG_ZEPHCORE_UI_CLOCK_FACE` (ThinkNode M8).
- `get/set date.format dd.mm.yyyy|yyyy-mm-dd` — формат даты на заставке: `ДД.ММ.ГГГГ` или `ГГГГ-ММ-ДД`; регистр не важен. Тот же параметр меняет пункт Format → Date на странице CLOCK. Сохраняется (`date_iso`), по умолчанию `dd.mm.yyyy`. Только платы с `CONFIG_ZEPHCORE_UI_CLOCK_FACE` (ThinkNode M8). В справке приложения и удалённой CLI группа `clock` идёт без диапазонов значений (иначе не помещается в 158 байт), в USB-справке — с ними.
- `get/set bl.charge fade|on|off` — индикация зарядки подсветкой при погашенном экране и подключённом питании: `fade` — «дышит», `on` — горит, `off` — темно; не при `bl off` и не ночью (`nightmode`). Регистр не важен. Тот же параметр меняют пункт Charge на странице CLOCK и кнопка E при зарядке. Сохраняется (`chg_light`). Только платы с `CONFIG_ZEPHCORE_UI_CHARGE_BREATH` — по умолчанию включено при PWM-подсветке и отсутствии светодиодов (ThinkNode M8); в любой роли, группа `help light`.
- `bl [on|off]` — без аргумента выводит состояние подсветки с окном в секундах (`> on (5 sec)` / `> off (5 sec)`; при `off` — окно, которое вернёт `bl on`), как `leds`; `off` выключает подсветку, как экран BACKLIGHT: сохраняет текущее окно и ставит `bl.timeout` в 0; `on` возвращает последнее выбранное окно (если его нет — штатное окно платы, 10 с) и сразу зажигает подсветку. Ответ `OK - bl on (5 sec)` / `OK - bl off (5 sec)`, состояние переживает перезагрузку. Пока подсветка выключена, уведомления миганием подсветки не зажигают её. Доступно локально (USB/BLE) и удалённо. Только платы с отдельной подсветкой.
- `get/set dutycycle` — читает/задаёт ограничение доли времени передачи: 1..100%.
- `get/set extra.sf` — читает/задаёт дополнительные SF для одновременного приёма на LR2021; не для SX1262.
- `get/set fall.sens (1-5)` — читает/задаёт чувствительность падения: 1 — максимальная, 3 — обычная, 5 — минимальная (M3, T-1000E).
- `get/set flood.advert.interval` — читает/задаёт интервал сетевых объявлений в часах.
- `get/set flood.max` — читает/задаёт предел числа переходов для flood-пакетов.
- `get/set flood.max.advert` — читает/задаёт предел переходов для объявлений.
- `get/set flood.max.unscoped` — читает/задаёт предел переходов для flood-пакетов без региона.
- `get/set freq` — читает/задаёт частоту LoRa.
- `get/set gps duty` — читает/задаёт интервал GPS в секундах; 0 — постоянная работа.
- `input.rotate [on|off]` — без аргумента выводит инверсию направлений джойстика/кнопок навигации; `on|off` задаёт её; только устройства с дисплеем.
- `get/set int.thresh` — читает/задаёт порог обработки помех; set не поддерживается на companion, хотя присутствует в его help.
- `get/set lat` — читает/задаёт сохранённую широту в десятичных градусах.
- `get/set leds.hb` — читает/задаёт режим heartbeat: all|hb|unread|off.
- `get/set leds.radio` — читает/задаёт режим индикатора радио: tx|rx|all|off.
- `get/set lon` — читает/задаёт сохранённую долготу в десятичных градусах.
- `meshtimesync [on|off]` — без аргумента: состояние и пробный расчёт согласования времени; on|off включает/выключает синхронизацию времени по mesh.
- `get/set name` — читает/задаёт имя узла.
- `get/set output.power 22|28|default (nominal dBm)` — выбирает номинальную выходную мощность Heltec V4.3: 22 → SX1262 10 dBm, 28 → SX1262 22 dBm. Это не измеренная мощность; default возвращает штатный TX.
- `get/set owner.info` — читает/задаёт текстовую информацию о владельце.
- `get/set path.hash.mode` — читает/задаёт формат хешей узлов в маршруте: 0..2.
- `get/set pin` — читает/задаёт BLE passkey паринга: 6 цифр (100000-999999), `set pin 0` возвращает дефолт 123456. Применяется к следующему парингу, bond'ы не трогаются; значение переживает перезагрузку. Local-only, при `CONFIG_BT`.
- `get/set prv.key` — читает/задаёт секретный ключ identity. Не публикуйте ответ; изменение меняет идентичность узла.
- `get/set radio` — читает/задаёт параметры LoRa: частоту, полосу, SF и CR.
- `get/set radio.fem.rxgain` — читает/задаёт усиление внешнего приёмного усилителя; нужен поддерживаемый FEM.
- `get/set radio.rxgain` — читает/задаёт усиленный приём: 0|1.
- `get/set tracking.group` — читает/задаёт группу для отправки координат; имя с `#` — публичный канал (ключ детерминирован именем), без `#` — приватная группа со своим ключом. Ответ показывает форму: `tracking.group: #семья (public)`. Уже заданный ключ группы сохраняется — перепривязка ключ не ротирует. Ключ дублируется в prefs.json: потерянный канал группы пересоздаётся при первой отправке трека или nav с тем же ключом.
- `get/set tracking.group.key` — читает/задаёт ключ группы (32 hex-символа); `group is public`, пока группа публичная. Заданный ключ делает группу приватной. Только локально.
- `sos` в ответе называет и группу, куда уходит SOS: `SOS: GPS search restarted (max 5 min), group #sos (public)`.
- `sos join [<token>|y]`, `get/set sos.group`, `get/set sos.group.key`, `get/set sos.private` — группа, куда уходят SOS и тревоги падения (по умолчанию `#sos`), устроена как группа tracking: `#имя` — публичная, имя без `#` с ключом — приватная; `set sos.private 1` создаёт ключ и присылает слепок в vContact. Удалённо доступны `sos join …` и `get sos.group`, ключевые команды — только локально. Группа help `sos`.
- `alerts join [<token>|y]`, `get/set alerts.group`, `get/set alerts.group.key`, `get/set alerts.private` — группа оповещений, куда уходит сообщение `Отключение!` перед автовыключением (`autoshutdown.alert`; по умолчанию `#zephcore`), — так же, как `alerts.*` у репитера. Удалённо — `alerts join …` и `get alerts.group`. Группа help `alerts`.
- `get/set tracking.private` — 0 = публичная группа `#имя` (ключ из имени), 1 = приватная: ключом служит заданный или сгенерированный (случайные 16 байт, отдаётся в ответе для инвайта). В vContact уходят два сообщения — `🔑 Трекинг-группа "имя"` и отдельно слепок `tracking join ZJ1…` (команда одной строкой, чтобы копировать только её) — их пересылают участникам; сам ключ в vContact не уходит, в группу по LoRa — тоже. Только локально.
- `get/set tracking.interval` — читает/задаёт интервал отправки координат в минутах.
- `get/set tx` — читает/задаёт мощность самого радиочипа в dBm, в пределах платы.
- `get/set tz.offset (hours)` — читает/задаёт часовой пояс экрана: часы −12..+14 с шагом 0.25 (например 5.5 или 5.75); не меняет UTC и сетевые метки.
- `get/set v.batteryalert` — читает/задаёт порог уведомления о низком заряде в vContact, в мВ; 0 отключает, default возвращает штатный порог.
- `get/set v.contact` — читает/задаёт доступность виртуального контакта уведомлений; обработчика команд в этом чате нет.
- `start ota` — nRF52: перезагрузка в BLE OTA DFU. ESP32-S3/C с BLE OTA (сборки `--sysbuild`, не Heltec V3/Tracker/C6): открывает окно BLE OTA на 600 с, загрузка `<board>-update.bin` через nRF Connect Device Manager. ESP32 repeater: WiFi AP + HTTP OTA. Иная сборка: `Err: no OTA in this build`.
- `start dfu` — переводит устройство в режим обновления загрузчика (DFU); способ подключения зависит от платы.
- `stop ota` — закрывает WiFi OTA сервер или окно BLE OTA; `Not supported` без активного OTA.
- `reboot` — перезагружает устройство.
- `shutdown y` — выключает устройство при поддержке платой; y подтверждает действие.
- `erase` — стирает файловое хранилище и перезагружает устройство. Опасная команда: удаляет сохранённые данные; доступна локально.
- `help` — выводит список доступных команд; ? — синоним в общем CLI.
