# VESC Cockpit для CYD (ESP32‑2432S028R)

Прошивка‑«приборка» для электротранспорта на базе контроллеров **VESC**, работающая на дешёвом дисплейном модуле **CYD (Cheap Yellow Display, ESP32‑2432S028R)**.

Читает телеметрию с VESC по UART, рисует анимированную приборную панель с тач‑интерфейсом и добавляет кучу полезного сверху: рекорды, посотовый мониторинг батареи, диагностику, разгонный таймер (Dragy), Wi‑Fi веб‑дашборд, мост для VESC Tool и BLE‑пульт блокировки.

> ⚠️ Прошивка управляет транспортным средством (в т.ч. блокировкой газа). Используйте на свой страх и риск и тестируйте на подставке/без нагрузки.

---

## 📋 Содержание

- [Железо](#-железо)
- [Подключение VESC → CYD](#-подключение-vesc--cyd)
- [Питание](#-питание)
- [Среда сборки и библиотеки](#-среда-сборки-и-библиотеки)
- [Первичная настройка](#-первичная-настройка)
- [Функционал прошивки](#-функционал-прошивки)
- [Беспроводные сервисы](#-беспроводные-сервисы)
- [Структура экранов](#-структура-экранов)
- [Карта файла для редактирования](#-карта-файла-для-редактирования)
- [Карта экран → что менять](#-карта-экран--что-менять)

---

## 🔧 Железо

| Компонент | Описание |
|---|---|
| **Дисплей** | CYD — ESP32‑2432S028R, 2.8" TFT **ILI9341** 320×240 |
| **Тач** | Резистивный **XPT2046** (уже распаян на плате CYD) |
| **МК** | ESP32 (Wi‑Fi + Bluetooth/BLE на борту) |
| **Источник данных** | Любой контроллер **VESC** с UART‑портом (COMM) |
| **Опционально** | Второй VESC по **CAN** (например, второй мотор) |

---

## 🔌 Подключение VESC → CYD

Связь идёт по **UART** (аппаратный Serial1 ESP32). На стороне CYD используются выведенные на разъёмы пины:

| Сигнал CYD | GPIO | Куда на VESC | Примечание |
|---|---|---|---|
| `VESC_RX` | **GPIO 22** | → **TX** порта VESC | приём данных от VESC |
| `VESC_TX` | **GPIO 27** | → **RX** порта VESC | отправка команд в VESC |
| `GND` | `GND` | → **GND** VESC | общая земля обязательна |

```
   CYD (ESP32)                         VESC (COMM / UART)
 ┌──────────────┐                    ┌──────────────────┐
 │  GPIO22 (RX) ●──────────────────► ● TX               │
 │  GPIO27 (TX) ●◄────────────────── ● RX               │
 │        GND   ●──────────────────── ● GND             │
 └──────────────┘                    └──────────────────┘
```

> 🔁 **Главное правило: RX↔TX крест‑накрест.** RX дисплея идёт на TX контроллера и наоборот.
>
> ⚡ UART у VESC — логика **3.3 В**, ESP32 тоже 3.3 В → подключаются напрямую, без конвертера уровней.
>
> 🧩 Скорость UART фиксирована на **115200 бод** (`SERIAL_8N1`). В VESC Tool включите App → General → **UART**, baud 115200.

### Тачскрин
Пины тача (`MOSI=32, MISO=39, CLK=25, CS=33`) разведены на плате CYD и **отдельно паять не нужно** — они уже подключены к XPT2046.

### Второй VESC (опционально)
Если контроллеров два и они связаны по **CAN**, второй мотор/ESC опрашивается через VESC‑CAN‑forwarding. В прошивке задаётся **CAN ID** второго устройства (экран `CAN ID`). Подключать второй VESC к дисплею не нужно — данные идут через первый по CAN.

---

## 🔋 Питание

CYD питается **5 В** (USB‑разъём или пин `5V/VIN`). Варианты:

- от **USB** (отладка / стенд);
- от **5 В выхода VESC** (если модель его имеет) — тогда дисплей включается вместе с транспортом;
- от отдельного **DC‑DC 5 В**, запитанного от батареи.

> Не подавайте напряжение батареи напрямую на 5 В пин — только через стабилизатор.

---

## 🛠 Среда сборки и библиотеки

**Arduino IDE** (или PlatformIO), плата — **ESP32 Dev Module**.

### Partition Scheme (важно!)
Прошивка использует BLE + Wi‑Fi + OTA, поэтому нужна схема разделов с местом под OTA:

```
Tools → Partition Scheme → Minimal SPIFFS (1.9MB APP with OTA / 128KB SPIFFS)
```
Если этого не выбрать — сборка остановится с ошибкой (в коде стоит проверка `#error`).

### Библиотеки

| Библиотека | Назначение |
|---|---|
| `VescUart` | обмен с VESC по UART |
| `TFT_eSPI` | вывод на TFT ILI9341 |
| `XPT2046_Touchscreen` | резистивный тач |
| `SimpleKalmanFilter` | сглаживание телеметрии |
| `ArduinoOTA`, `ESPmDNS`, `WiFiUdp` | обновление «по воздуху» |
| `WebServer`, `DNSServer` | веб‑дашборд + captive‑портал |
| `BLEDevice` / `BLE2902` | BLE‑пульт и мост VESC Tool |
| `Preferences` | сохранение настроек в NVS |

### Настройка TFT_eSPI под CYD (обязательно!)

Библиотека `TFT_eSPI` настраивается **один раз** через файл `User_Setup.h`, который лежит в папке самой библиотеки:

```
Arduino/libraries/TFT_eSPI/User_Setup.h
```

Открой его и приведи к виду для **ESP32‑2432S028R** (закомментируй чужие драйверы и впиши это):

```cpp
#define ILI9341_2_DRIVER        // драйвер дисплея CYD (если цвета инвертированы — попробуй ILI9341_DRIVER)

#define TFT_WIDTH  240
#define TFT_HEIGHT 320

// --- SPI-пины дисплея на плате CYD ---
#define TFT_MISO 12
#define TFT_MOSI 13
#define TFT_SCLK 14
#define TFT_CS   15
#define TFT_DC    2
#define TFT_RST  -1            // RST соединён с EN платы
#define TFT_BL   21            // подсветка
#define TFT_BACKLIGHT_ON HIGH

// --- шрифты ---
#define LOAD_GLCD
#define LOAD_FONT2
#define LOAD_FONT4
#define LOAD_FONT6
#define LOAD_FONT7
#define LOAD_FONT8
#define LOAD_GFXFF
#define SMOOTH_FONT

#define SPI_FREQUENCY       55000000
#define SPI_READ_FREQUENCY  20000000
```

> 📌 **Тач здесь настраивать НЕ нужно.** Резистивный XPT2046 обслуживается отдельной библиотекой `XPT2046_Touchscreen` прямо в скетче (пины `32/39/25/33`), а не через TFT_eSPI — поэтому `TOUCH_CS` в `User_Setup.h` не задаётся.
>
> 🎨 Если после прошивки цвета инвертированы или красный/синий перепутаны — поменяй драйвер на `#define ILI9341_DRIVER` (без `_2`).

**Откуда взять эталонный конфиг и схемы пинов:** официальный community‑репозиторий CYD — [github.com/witnessmenow/ESP32-Cheap-Yellow-Display](https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display) (там готовый `User_Setup.h`, схемы пинов и примеры). Это самый надёжный источник правды по железу CYD.

---

## ⚙️ Первичная настройка

Все параметры задаются прямо на дисплее (раздел настроек) и сохраняются в энергонезависимой памяти (NVS). Значения по умолчанию:

| Параметр | По умолчанию | Диапазон | Где |
|---|---|---|---|
| Кол‑во полюсов мотора | 30 | 2–60 (чётное) | Motor config |
| Диаметр колеса, мм | 280 | 80–800 | Motor config |
| Передаточное число ×100 | 100 (=1.00) | 10–1000 | Motor config |
| Число ячеек батареи (S) | 10 | 10–24 | Settings |
| Калибровка напряжения ×1000 | 1000 (=1.00) | 800–1200 | Settings |
| CAN ID второго VESC | 1 | — / OFF | CAN ID |

> Полюса/колесо/редуктор нужны для **корректной скорости и пробега**, число ячеек — для расчёта **% заряда (SOC)**, калибровка — чтобы показания вольтажа совпадали с мультиметром.

---

## 🚀 Функционал прошивки

### Приборная панель (главный экран)
- Анимированная **дуга‑спидометр** с цветовой градацией скорости.
- Крупная цифра скорости (км/ч), индикация **рекуперации**.
- Колонки: **VOLT**, **WATT**, **TRIP KM**.
- Анимированные «жидкостные» колонки **заряда** и **мощности** (с эффектом волны и «молнии» при зарядке).
- Бейджи‑предупреждения: блокировка газа, перегрев мотора (≥85 °C), перегрев FET (≥80 °C), ошибки VESC.

### Телеметрия
- Сглаживание показаний фильтром **Калмана**.
- Поддержка **двух VESC** (основной по UART + второй по CAN): суммарная мощность, max‑температуры, статусы.
- Авто‑детект потери связи с VESC (таймаут 3 с).

### Рекорды и пробег
- Хранение **рекордов** (max скорость, мощность, ток, температуры FET/мотора) и **общего одометра** в NVS.
- Накопительный пробег и Wh, расчёт **эффективности (Wh/км)**.
- Сброс рекордов с подтверждением (PIN).

### Диагностика и батарея
- Экран **Cells** — напряжение по ячейкам и состояние пакета.
- Экран **Diag** — живые параметры VESC.
- Экран **CAN Devices** — обнаруженные по CAN контроллеры.

### Dragy — разгонный таймер
- Замер времени разгона (как Dragy/Race‑box) прямо на дисплее.

### Безопасность / блокировка
- **Блокировка курка газа** через VESC (программная, не зависит от BLE).
- **PIN‑код** на разблокировку, экранная цифровая клавиатура.
- **Авто‑блокировка** по таймеру простоя.
- **Ограничение скорости** (speed limit).
- Опция блокировки **при старте**.

### Прочее
- **Музыка** — проигрывание мелодий/сигналов.
- Несколько **тем оформления** (палитры).
- Экранная **QWERTY‑клавиатура** для ввода Wi‑Fi.

---

## 📡 Беспроводные сервисы

### 1. Веб‑дашборд (Wi‑Fi AP)
ESP32 поднимает собственную точку доступа и отдаёт веб‑страницу с телеметрией.

| Параметр | Значение |
|---|---|
| SSID | `VESC-Dash` |
| Пароль | `vesc12345` |
| Адрес | `http://192.168.4.1` |
| Captive‑портал | да (DNS на порту 53 — страница откроется сама) |

Доступны API `/api` (JSON‑телеметрия, free heap, аптайм) и `/cmd` (команды).

> 🧠 **Управление автоматическое:** веб‑дашборд **включается при входе на свой экран и выключается при выходе**. Это сделано специально — активный Wi‑Fi AP + BLE съедают RAM, из‑за чего спрайты колонок заряда/мощности на главном экране могли не отрисоваться. На время работы AP BLE‑пульт временно отключается и возвращается при выходе.

### 2. Мост для VESC Tool (BLE)
ESP32 прикидывается BLE‑адаптером VESC (Nordic UART Service), и официальное приложение **VESC Tool** может подключиться к контроллеру «через дисплей».

| Параметр | Значение |
|---|---|
| Имя устройства | `VESC-Tool` |
| Сервис (NUS) | `6e400001-b5a3-f393-e0a9-e50e24dcca9e` |

### 3. BLE‑пульт блокировки
Отдельный BLE‑сервис для удалённой блокировки/разблокировки (например, с телефона или брелока‑компаньона).

| Параметр | Значение |
|---|---|
| Имя устройства | `VESC-Lock` |
| Сервис | `a1b2c3d4-0001-4a5b-8c6d-1234567890ab` |
| Характеристика команд | `...-0002-...` (write) |
| Характеристика статуса | `...-0003-...` (read/notify) |

### 4. OTA — обновление «по воздуху»
Подключение к домашней Wi‑Fi сети (вводится на экране Wi‑Fi) и прошивка через `ArduinoOTA`. Таймаут подключения — 15 с.

> ℹ️ Wi‑Fi AP (дашборд), BLE‑мост и OTA — взаимоисключающие режимы: при включении одного остальные корректно останавливаются, чтобы хватало памяти.

---

## 🗂 Структура экранов

```
HOME ─┬─ STATS ─── (рекорды/статистика)
      ├─ SETTINGS ──┬─ Lock / PIN
      │             ├─ BT Bridge (VESC Tool)
      │             ├─ Diag
      │             ├─ Motor config
      │             ├─ Records (+ reset)
      │             ├─ Wi‑Fi / OTA
      │             ├─ SETTINGS 2 ─┬─ Cells
      │             │              ├─ Web Dash
      │             │              └─ Wi‑Fi config (keyboard)
      │             └─ SETTINGS 3 ─┬─ Dragy
      │                            ├─ Auto‑lock
      │                            ├─ Speed limit
      │                            ├─ Music
      │                            └─ CAN ID
      └─ (свайп/тач навигация)
```

---

## 🧭 Карта файла для редактирования

Если хочешь быстро изменить поведение прошивки, почти всегда начинай с этих мест в файле `/home/runner/work/vesc-cyd/vesc-cyd/vesc-cyd.ino`:

| Что нужно поменять | Где смотреть |
|---|---|
| Список всех экранов | `ScreenId` — строки **133–156** |
| Какой экран какую функцию рисует | `renderCurrentScreen()` — строки **7391–7474** |
| Переходы между экранами, тач, кнопки, действия | `handleTouchEvent()` — строки **6575–7368** |
| Главный цикл UI и live‑обновления | `loop()` — строки **7618–7641** |
| Фоновые задачи экрана (Diag / BT / Web / Cells / OTA) | `handleBackgroundTasks()` — строки **7597–7617** |
| Настройки и их сохранение в NVS | `syncRuntimeToSettingsBlob()` **3383–3401**, `applySettingsBlobToRuntime()` **3402–3422**, `loadSettingsFromPrefs()` **3423–3473**, `saveSettingsIfNeeded()` **3474–3493** |
| Получение телеметрии с VESC | `vescTask()` — строки **3826–4212** |
| OTA / Wi‑Fi STA | `startOTA()` **4280–4296**, `stopOTA()` **4337–4357** |
| BLE‑пульт блокировки | `LockBleServerCallbacks` **4374+**, `LockBleCmdCallbacks` **4389+** |
| BLE‑мост для VESC Tool | `startBtBridge()` **4625–4731**, `stopBtBridge()` **4732–4929**, `updateBtBridgeStatus()` **7522–7547** |
| Web Dash / captive portal / AP | `startWebDash()` **5014–5088**, `stopWebDash()` **5089–5101**, `handleWebServer()` **5102–5107**, `updateWebDashStatus()` **5108–5139**, `drawWebDashScreen()` **5140–5225** |
| Темы, цвета и палитра | `applyThemePalette()` — строки **6433–6477** |
| Главный экран и его графика | `drawUIStaticByTheme()` **6145–6147**, `drawMainValuesByTheme()` **6148–6244** |

### Что править в первую очередь

- **текст на экране** → функция `draw...Screen()` / `draw...Static()`
- **живые значения** → функция `update...()` или ветка экрана в `loop()`
- **кнопки и hitbox** → `handleTouchEvent()`
- **переходы между экранами** → `handleTouchEvent()` + `renderCurrentScreen()`
- **цвета и общая стилистика** → `applyThemePalette()` и вызовы `drawCockpit...`
- **сохранение новых настроек** → `SettingsData` + функции сохранения/загрузки настроек

---

## 🗺 Карта экран → что менять

Ниже — практическая карта: куда идти, если нужно поменять конкретный экран.

| Экран | Текст / layout | Кнопки / hitbox | Цвета | Логика / live | Навигация |
|---|---|---|---|---|---|
| `HOME` | `drawUIStaticByTheme()` **6145–6147**, `drawMainValuesByTheme()` **6148–6244** | `handleTouchEvent()` **6713–6720** | `applyThemePalette()` **6433–6477** + функции отрисовки home **6145–6244** | `loop()` **7627–7632**, `updateDisplaySmoothing()` **583–619** | `handleTouchEvent()` **6713–6720**, `renderCurrentScreen()` **7397–7400** |
| `STATS` | `drawStatsStatic()` **1479–1509** | `handleTouchEvent()` **6721–6728** | `drawStatsStatic()` **1479–1509**, `applyThemePalette()` **6433–6477** | `updateStatsValues()` **1510–1669** | `handleTouchEvent()` **6721–6728**, `renderCurrentScreen()` **7401–7405** |
| `SETTINGS` | `drawSettingsStatic()` **1670–1729** | `handleTouchEvent()` **6729–6803** | `drawSettingsStatic()` **1670–1729** | запуск BT/OTA и переходы в другие экраны — **6729–6803** | `handleTouchEvent()` **6729–6803**, `renderCurrentScreen()` **7406–7408** |
| `SETTINGS_2` | `drawSettingsStatic2()` **1730–1838** | `handleTouchEvent()` **6804–6882** | `drawSettingsStatic2()` **1730–1838** | toggle startup lock / смена темы — **6848–6880** | `handleTouchEvent()` **6804–6882**, `renderCurrentScreen()` **7424–7426** |
| `SETTINGS_3` | `drawSettingsStatic3()` **2018–2083** | `handleTouchEvent()` **6883–6935** | `drawSettingsStatic3()` **2018–2083** | запуск Dragy / Auto-lock / Speed limit / Music / CAN — **6883–6935** | `handleTouchEvent()` **6883–6935**, `renderCurrentScreen()` **7427–7429** |
| `LOCK_CONFIRM` | `drawPopupConfirmLock()` **3222–3240** | `handleTouchEvent()` **6976–6991** | `drawPopupConfirmLock()` **3222–3240** | блокировка и сохранение состояния — **6977–6987** | `handleTouchEvent()` **6976–6991**, `renderCurrentScreen()` **7409–7411** |
| `NUMPAD` | `drawNumpad()` **3241–3332** | `handleTouchEvent()` **6993–7090** | `drawNumpad()` **3241–3332** | PIN, reset, unlock, lockout — **6993–7090**, `updateUnlockLockoutUi()` **7548–7572** | `handleTouchEvent()` **6993–7090**, `renderCurrentScreen()` **7412–7414** |
| `OTA` | `drawPopupConfirmUpdate()` **2932–2999** | `handleTouchEvent()` — ветки `SCREEN_SETTINGS` и `SCREEN_OTA`, строки **6764–6794**, **7089–7151** | `drawPopupConfirmUpdate()` **2932–2999** | `startOTA()` **4280–4296**, `stopOTA()` **4337–4357**, `pollOtaConnect()` **4297–4336**, `updateOtaMarqueeBar()` **2880–2931** | `renderCurrentScreen()` **7415–7417**, переходы в `handleTouchEvent()` **6764–6794**, **7089–7151** |
| `RECORDS` | `drawRecordsScreen()` **6347–6355**, `drawRecordsList()` **6273–6346** | `handleTouchEvent()` **6671–6708** | `drawRecordsScreen()` / `drawRecordsList()` | scroll, reset, рекорды — `saveRecordStatsIfNeeded()` **3504–3525**, `resetRecordsAll()` **2999–3086** | `handleTouchEvent()` **6671–6708**, `renderCurrentScreen()` **7418–7423** |
| `DIAG` | `drawPopupDiagStatic()` **3087–3125** | `handleTouchEvent()` **6970–6975** | `drawPopupDiagStatic()` **3087–3125** | `updatePopupDiagValues()` **3154–3221**, `updateDiagAutoRefresh()` **7485–7512** | `handleTouchEvent()` **6970–6975**, `renderCurrentScreen()` **7433–7436** |
| `CAN ID` | `drawPopupCanId()` **2125–2153**, `drawCanIdValue()` **2115–2124** | `handleTouchEvent()` **6586–6615** | `drawPopupCanId()` **2125–2153** | нормализация / сохранение CAN ID — `normalizeCanIdSetting()` **364+**, `requestSettingsSave()` **3373–3382** | `handleTouchEvent()` **6586–6615**, `renderCurrentScreen()` **7437–7439** |
| `CELLS` | `drawPopupCells()` **2171–2221**, `drawCellsValue()` **2154–2161**, `drawVoltCalValue()` **2162–2170** | `handleTouchEvent()` **6616–6670** | `drawPopupCells()` **2171–2221** | `updateCellsLiveVoltage()` **7574–7596**, калибровка / число ячеек — **6616–6670** | `handleTouchEvent()` **6616–6670**, `renderCurrentScreen()` **7440–7442** |
| `MOTOR_CFG` | `drawMotorCfgScreen()` **2473–2492**, `drawMotorCfgValues()` **2431–2464** | `handleTouchEvent()` **7207–7263** | `drawMotorCfgScreen()` **2473–2492** | черновики и применение параметров мотора — **7207–7263** | `renderCurrentScreen()` **7443–7445**, навигация в `handleTouchEvent()` **7207–7263** |
| `WIFI_CFG` | `drawWifiCfgScreen()` **2544–2672** | `handleTouchEvent()` **7264–7292** | `drawWifiCfgScreen()` **2544–2672** | ввод SSID/password, сохранение — `saveWifiCredentialsToPrefs()` **680–686**, логика экрана **7264–7292** | `renderCurrentScreen()` **7446–7448**, навигация в `handleTouchEvent()` **7264–7292** |
| `WIFI_KEYBOARD` | `drawKeyboardScreen()` **2702–2789** | `handleTouchEvent()` **7293–7346** | `drawKeyboardScreen()` **2702–2789** | буфер клавиатуры `kbBuffer`, `kbShift`, `kbSymbols` — строки **280–284** и логика **7293–7346** | `renderCurrentScreen()` **7449–7451**, навигация в `handleTouchEvent()` **7293–7346** |
| `BT_BRIDGE` | `drawBtBridgeScreen()` **2812–2879** | `handleTouchEvent()` **7347–7354** | `drawBtBridgeScreen()` **2812–2879** | `startBtBridge()` **4625–4731**, `stopBtBridge()` **4732–4929**, `updateBtBridgeStatus()` **7522–7547** | `renderCurrentScreen()` **7452–7454**, навигация в `handleTouchEvent()` **7347–7354** |
| `WEB` | `drawWebDashScreen()` **5140–5225** | `handleTouchEvent()` **7355–7368** | `drawWebDashScreen()` **5140–5225** | `startWebDash()` **5014–5088**, `stopWebDash()` **5089–5101**, `handleWebServer()` **5102–5107**, `updateWebDashStatus()` **5108–5139** | `renderCurrentScreen()` **7455–7457**, навигация в `handleTouchEvent()` **7355–7368** |
| `DRAGY` | `drawDragyStatic()` **1992–2017** | `handleTouchEvent()` **6960–6969** | `drawDragyStatic()` **1992–2017** | `updateDragy()` **1865–1941**, `renderDragyDynamic()` **1948–1991** | `handleTouchEvent()` **6960–6969**, `renderCurrentScreen()` **7430–7432** |
| `AUTOLOCK` | `drawAutoLockScreen()` **2274–2297**, `drawAutoLockValues()` **2241–2248** | `handleTouchEvent()` **7152–7179** | `drawAutoLockScreen()` **2274–2297** | `drawAutoLockToggleBtn()` **2249–2256**, `drawAutoLockStatusLive()` **2257–2273**, live update **7605** | `renderCurrentScreen()` **7458–7460**, навигация в `handleTouchEvent()` **7152–7179** |
| `SPEEDLIMIT` | `drawSpeedLimitScreen()` **2334–2380**, `drawSpeedLimitValues()` **2303–2310** | `handleTouchEvent()` **7180–7206** | `drawSpeedLimitScreen()` **2334–2380** | `drawSpeedLimitToggleBtn()` **2311–2318**, `drawSpeedLimitStatusLive()` **2319–2333** | `renderCurrentScreen()` **7461–7463**, навигация в `handleTouchEvent()` **7180–7206** |
| `MUSIC` | `drawMusicScreen()` **7369–7390** | `handleTouchEvent()` **6936–6959** | `drawMusicScreen()` **7369–7390** | playback logic и мелодии — `MusicNote` **3757+**, `Melody` **3801+**, `melodyRequest` / `musicEnabled` в логике файла | `handleTouchEvent()` **6936–6959**, `renderCurrentScreen()` **7464–7466** |

### Самые полезные связки при редактировании

- **Добавить новый экран**  
  1. добавить элемент в `ScreenId` (**133–156**)  
  2. добавить `draw...Screen()`  
  3. подключить экран в `renderCurrentScreen()` (**7391–7474**)  
  4. добавить переходы в `handleTouchEvent()` (**6575–7368**)

- **Добавить новую настройку**  
  1. расширить `SettingsData` (**631–647**)  
  2. обновить `syncRuntimeToSettingsBlob()` / `applySettingsBlobToRuntime()` / `loadSettingsFromPrefs()`  
  3. добавить UI в один из экранов настроек  
  4. вызывать `requestSettingsSave()` / `requestSettingsSaveNow()`

- **Поменять внешний вид без изменения логики**  
  правь только `draw...` функции и, если нужно, `applyThemePalette()` — это самый безопасный вариант.

---

## 📝 Лицензия

Распространяется под лицензией **MIT** — см. файл [`LICENSE`](LICENSE).

---

<sub>Прошивка для ESP32‑2432S028R (CYD) + VESC. Собрано в Arduino IDE, схема разделов Minimal SPIFFS with OTA.</sub>
