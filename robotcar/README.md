# Robot Car — C++ / Qt6

Проект управления роботом-машинкой на Raspberry Pi 3 с desktop-приложением на Qt6 (Mac).
Портировано с Python-кода разработчиков keyestudio в `RaspberryPi-Car/`.

## Структура

```
robotcar/
├── CMakeLists.txt          — корневой (опции BUILD_ROBOT / BUILD_DESKTOP)
├── common/                 — общие типы, интерфейсы, протокол (JSON over TCP)
│   ├── Types.h             — RobotMode, MoveDirection, LogLevel
│   ├── Interfaces.h        — IMotionController, IRangeSensor, ICameraServo, ILedIndicator
│   ├── Protocol.h/.cpp     — сериализация команд/телеметрии/логов в JSON
├── config/config.json      — все пины (BCM), пороги, порты, параметры камеры/логов
├── robot/                  — сторона Raspberry Pi
│   ├── Config.h/.cpp       — загрузка config.json
│   ├── hardware/           — pigpio-реализации железа
│   │   ├── PigpioMotorController   — 4 мотора (PWM 100 Гц, duty 0-100)
│   │   ├── HcSr04Sensor            — ультразвук (TRIG/ECHO, тайм-аут)
│   │   ├── CameraServoController   — 2 серво (pan/tilt), software PWM 50 Гц
│   │   └── LedMatrixController     — TM1637 8×16, паттерны direction/stop/smile
│   ├── camera/CameraService.h/.cpp  — OpenCV захват + адаптивный JPEG + UDP
│   ├── comm/CommServer.h/.cpp       — TCP control + heartbeat watchdog + log streaming
│   ├── core/
│   │   ├── Logger.h/.cpp            — ring buffer + файл + remote sink
│   │   └── RobotCore.h/.cpp         — конечный автомат (Idle/Manual/Emergency/ThereAndBack/Batch)
│   ├── main.cpp
│   └── CMakeLists.txt
└── desktop/                — сторона Mac (Qt6 Widgets)
    ├── comm/CommClients.h/.cpp       — CommandClient (TCP), VideoClient (UDP JPEG)
    ├── ui/
    │   ├── MainWindow.h/.cpp         — вкладки: Control / Сценарий / Запись / Logs
    │   └── BatchTab.h/.cpp           — конструктор пакетного сценария (JSON-автосохранение)
    ├── main.cpp
    └── CMakeLists.txt
```

## Зависимости

### Raspberry Pi (robot) — Qt5 (есть в apt на RPi OS Bookworm)
```bash
sudo apt update
sudo apt install -y build-essential cmake qtbase5-dev libopencv-dev pigpio libpigpio-dev
sudo systemctl enable pigpiod
```

> Если `pigpio`/`libpigpio-dev` нет в apt — ставим из исходников (см. ниже),
> **демон pigpiod при этом НЕ включаем**: приложение само вызывает
> `gpioInitialise()` (прямой режим), демон с библиотекой конфликтует.

### Восстановление после переустановки SD-карты (одна команда)
```bash
cd ~/robotcar
sudo bash scripts/pi_setup.sh
```
Скрипт: ставит пакеты (Qt6, OpenCV, pigpio из исходников + `pigpio.pc`),
проверяет камеру, собирает `build-robot`, создаёт `robotcar.service`
(автозапуск + рестарт при падении) и печатает статус.

Код на Pi заливается с Mac: `./scripts/sync.sh pi@<ip>`.

### Mac (desktop) — Qt6 (через Homebrew)
```bash
brew install qt opencv cmake
```

CMake сам выберет Qt5 или Qt6 в зависимости от того, что установлено.
Форсировать версию: `-DFORCE_QT_VERSION=5` или `=6`.

## Сборка

### Desktop (Mac)
```bash
cd robotcar
cmake -B build-desktop -DBUILD_DESKTOP=ON -DBUILD_ROBOT=OFF \
      -DCMAKE_PREFIX_PATH=$(brew --prefix qt)/lib/cmake/Qt6
cmake --build build-desktop -j
open build-desktop/desktop/robotcar_desktop.app
```

### Robot (на RPi, Qt5)
```bash
cd robotcar
cmake -B build-robot -DBUILD_DESKTOP=OFF -DBUILD_ROBOT=ON
cmake --build build-robot -j
sudo build-robot/robot/robotcar config/config.json
```
Запуск требует `sudo` (доступ к GPIO через pigpio).

## Конфигурация (`config/config.json`)

Все пины вынесены в JSON. **Если на вашей плате пины отличаются — правьте только этот файл.**

| Блок | Что настраивается |
|---|---|
| `motors` | 12 пинов (4× IN1/IN2/PWM), PWM-частота, дефолт duty, время поворота 90°, калибровка см/сек |
| `ultrasonic` | TRIG/ECHO пины, частота опроса (`pollMs`, не быстрее 60 мс — предел HC-SR04), порог препятствия (`obstacleCm`), `timeoutUs` (50 мс — покрывает 38-мс импульс «нет эха»), `logReadings` — подробный лог замеров |
| `cameraServo` | pan/tilt пины, диапазоны углов (H: 30-150, V: 40-140 — чтобы не натягивать шлейф), шаг |
| `ledMatrix` | SCLK/DIO пины |
| `oled` | I²C адрес |
| `network` | TCP/UDP порты, таймаут heartbeat (3 сек) |
| `camera` | разрешение, FPS, 3 уровня JPEG-качества и масштаба для адаптивности |
| `logging` | размер ring buffer, путь файла, интервал flush, стрим на Mac |
| `recording` | папка `recordings`, FPS/JPEG-качество записи, лимит файла и числа записей |
| `behavior` | `linkLossReverseMs` — отъезд назад при потере связи, `thereBackMaxForwardMs` — лимит «туда-и-обратно» |

## Протокол связи

- **Управление + телеметрия + логи**: TCP, построчный JSON (каждая строка — JSON-объект).
- **Видео**: UDP, raw JPEG (поиск маркеров FFD8/FFD9 на приёмнике).
- **Heartbeat**: Mac шлёт `{"t":"hb"}` каждые 500 мс; RPi при отсутствии >3 сек → потеря связи (отъезд назад + запись видео на SD).

### Команды (Mac → RPi)
| JSON | Действие |
|---|---|
| `{"t":"move","dir":"F\|B\|L\|R\|S","speed":80}` | Движение |
| `{"t":"cam","axis":"pan\|tilt","d":20}` | Поворот камеры (deltaDeg, `-999` = center) |
| `{"t":"mode","mode":0\|1\|4\|5}` | Idle / Manual / Emergency / ThereAndBack |
| `{"t":"estop"}` | Аварийный стоп |
| `{"t":"unlock","on":true}` | Разрешить/запретить движение вблизи препятствия (Manual) |
| `{"t":"thereback"}` | Туда-и-обратно: вперёд до стены → разворот 180° → назад |
| `{"t":"batch","steps":["F","R","F"]}` | Пакетный сценарий: `F` — вперёд до стены, `L`/`R` — поворот на 90°; выполняется автономно на роботе |
| `{"t":"reclist"}` | Список записей видео на SD → событие `rec_list` |
| `{"t":"recfetch","name":"...","off":0,"len":32768}` | Кусок файла записи → событие `rec_chunk` |
| `{"t":"turn90","left":true}` | Калибровочный поворот на 90° |
| `{"t":"turntime","left":true,"ms":1200}` | Время поворота на 90° (калибровка) |
| `{"t":"trim","pct":10,"back":-5}` | Трим прямого/заднего хода, % |
| `{"t":"reqlogs"}` | Запросить дамп логов |
| `{"t":"hb","ts":"..."}` | Heartbeat |
| `{"t":"net","rtt":120,"loss":5}` | Метрики сети (для адаптивного видео) |

### События (RPi → Mac)
| event | Что значит |
|---|---|
| `obstacle` | Препятствие близко (человек/стена) |
| `lost_link` | Связь потеряна — робот отъезжает назад и пишет видео на SD |
| `arrived` | «Туда-и-обратно»: вернулся в исходную точку |
| `rec_list` | Список файлов записей `[files:{name,size}]`, `recording` — идёт запись |
| `rec_chunk` | Кусок записи: `name,off,total,eof,data` (base64) |
| `rec_error` | Ошибка чтения записи (`msg`) |
| `batch_step` | Начался шаг сценария: `index` (0-based), `total`, `step` (`F`/`L`/`R`) |
| `batch_done` | Сценарий завершён/прерван: `ok`, `reason` (`done`/`estop`/`manual`/`aborted`) |
| `log` | Строка лога в реальном времени |

## Режимы работы

| Режим | Поведение |
|---|---|
| **Idle** | Стоит, LED=smile |
| **Manual** | WASD — движение, стрелки — камера. Если препятствие <60 см — стоп, кнопка «Разблокировать» снимает блокировку; снятие — после 2 чистых замеров дальше 78 см (защита от пропусков эха) |
| **ThereAndBack** | Вперёд до стены (или лимита) → два поворота на 90° = 180° → **вперёд** столько же мс (курс уже смотрит на старт) → `arrived`. Новое препятствие на обратном пути → стоп и отмена команды |
| **Batch** | Пакетный сценарий из шагов «вперёд до стены» и поворотов 90°; выполняется до конца, переживает обрыв связи. Новое препятствие во время манёвра → стоп и отмена (`batch_done reason=obstacle`) |
| **Emergency** | Полный стоп, выход только через Idle |

### Диагностика ультразвука

При `ultrasonic.logReadings=true` робот пишет в `/var/log/robotcar.log` строки
`[DBG][us] raw=... status=... dist=... near=...` (изменения — сразу, без
изменений — раз в секунду):

- `valid` — нормальный эхо-импульс, `raw` = измеренная дистанция;
- `no-rise` / `no-fall` — эхо не началось/не закончилось: нет отражения,
  провод ECHO отвалился или датчик «залип»;
- `too-far` — импульс длиннее `maxValidCm` (в т.ч. 38-мс импульс «нет эха»);
- `too-near` — меньше 1 см (помеха/слепая зона);
- `far-held` — резкий скачок вдаль, удержано прошлое значение;
- `streak` — сколько замеров подряд были невалидными.

HC-SR04 не опрашивать чаще 60 мс: при 25 мс ECHO не успевает опуститься, и
датчик залипает (`pre-high`/`no-fall`). В Manual блокировка снимается только
по **валидным** дальним замерам; `no-rise`/`no-fall`/`too-far` её удерживают,
поэтому краткая потеря эха у наклонной стены больше не разблокирует робота.
Один фиксированный датчик смотрит строго вперёд; стену сбоку под острым углом
он физически не видит.

## Горячие клавиши (desktop)

| Клавиша | Действие |
|---|---|
| `W` `A` `S` `D` | Движение (переключает робота в Manual автоматически) |
| `←` `→` `↑` `↓` | Поворот камеры на ±5° |
| `Space` | Аварийный стоп (повторное нажатие — сброс в Idle) |

Интерфейс: только видео, движение (WASD), скорость, калибровка поворота/trim,
разблокировка у стены, «Туда и обратно», E-STOP, LED-паттерны,
вкладки «Сценарий», «Запись» и «Logs». Переключателя режимов и кнопки камеры нет.

Вкладка «Сценарий»: список шагов (вперёд до стены / поворот налево / направо),
перестановка и удаление, «Запустить»/«Стоп», прогресс по шагам. Сценарий
автосохраняется в `batch.json` (`QStandardPaths::AppDataLocation`).

## Потеря связи

При обрыве TCP (в т.ч. по нажатию Disconnect) или heartbeat >3 сек:
1. Запускается запись видео на SD (`camera/RecordingStore`, папка `recordings/`) — камера при этом продолжает стримить
2. Робот отъезжает назад на `linkLossReverseMs` (2 сек) и останавливается
3. Исключение — режим «Туда и обратно»: манёвр доводится до конца (разворот и возврат в стартовую точку)
4. Событие `lost_link`; повторных запусков нет, пока снова не будет клиента
5. При восстановлении связи запись останавливается, файл можно скачать во вкладке «Запись»

Desktop сам переподключается каждые 2 сек, если связь оборвалась не по кнопке
«Disconnect» (watchdog: нет данных >4 сек → сокет сбрасывается). Причина обрыва
пишется в log-вкладку с тегом `[client]`, на роботе — в `/var/log/robotcar.log`.

## Адаптивное видео

`CameraService` на RPi измеряет метрики сети (через `CmdNetMetrics` от Mac):
- RTT > 150 мс или loss > 10% → понижение tier (High → Mid → Low)
- 6 хороших семплов подряд → повышение tier
- Low: JPEG q=50, масштаб 0.5× (160×120)
- Mid:  JPEG q=70, масштаб 0.75× (240×180)
- High: JPEG q=95, масштаб 1.0× (320×240)

## Известные ограничения / TODO

1. **LED-матрица TM1637**: используется software bit-bang через pigpio (как в Python). Для `pigpio` можно перейти на `gpioWaveAddPulses` для большей точности.
2. **OLED**: SSD1306 I²C драйвер не реализован в C++ (в Python был Adafruit). Нужно добавить `i2c-dev` запись напрямую или библиотеку.
3. **Калибровка поворота 90°**: `turn90Ms` зависит от поверхности и батареи — нужно измерить на реальном роботе.
4. **Позиция (dead reckoning)**: точность ограничена калибровкой `cmPerSecondAt80`. При наличии энкодеров стоит добавить.
