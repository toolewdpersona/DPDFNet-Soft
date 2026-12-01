# DPDFNet Soft

Русский · [English](README.en.md)

VST3-плагин шумоподавления речи для **Windows x64**. Версия **1.0.0**. Обработка выполняется локально на CPU.

![Окно DPDFNet Soft 1.0.0 с пресетом «Чистая речь», шкалой уровня и спектрограммами входа и очищенного голоса](docs/screenshots/editor.png)

## Установка

Для загрузки плагина требуется [Microsoft Visual C++ Redistributable x64](https://aka.ms/vc14/vc_redist.x64.exe). Если пакет отсутствует, установите его перед запуском VST3-хоста.

Скачайте [полную версию для Windows x64](https://github.com/toolewdpersona/DPDFNet-Soft/releases/download/v1.0.0/DPDFNet-Soft-1.0.0-Windows-x64.zip). Закройте хост, распакуйте каталог `DPDFNet Soft.vst3` целиком в `%LOCALAPPDATA%\Programs\Common\VST3` и обновите список плагинов.

Выберите **Русский** или **English** рядом с **Bypass**. Обе версии запоминают последний выбранный язык при повторном открытии редактора.

### DPDFNet Soft Lite 1.0.0

[Скачать Lite для Windows x64](https://github.com/toolewdpersona/DPDFNet-Soft/releases/download/v1.0.0/DPDFNet-Soft-Lite-1.0.0-Windows-x64.zip) · [Скриншот](docs/screenshots/lite.png)

Lite использует одну модель **DPDFNet2 HR · INT8** и требует CPU с AVX2 и FMA. Установите папку `DPDFNet Soft Lite.vst3` тем же способом. Хост покажет отдельный эффект. Пресеты Lite хранятся отдельно, в `%APPDATA%\DPDFNet Soft Lite\Presets`. Обработка голоса, мониторинг и режим удалённого звука доступны как в полной версии.

Для сборки Lite укажите новый каталог сборки и добавьте `-DDPDF_LITE=ON` к команде конфигурации CMake. Достаточно JUCE и DPDFNet из раздела «Сборка». Пакет ONNX Runtime и параметр `ORT_DIR` требуются только полной версии.

## Сигнальный тракт

Моно или стерео → моносигнал (для стерео — полусумма L и R) → ресемплинг до 48 кГц → DPDFNet → ресемплинг до частоты хоста. При стереовыходе результат дублируется в оба канала. Шаг модели — 480 отсчётов (10 мс). На 48 кГц плагин сообщает хосту задержку **2880 отсчётов (60 мс)**.

| Функция | Реализация |
| --- | --- |
| Модель | DPDFNet2 HR и DPDFNet8 HR. Для каждой доступны ONNX Runtime (FP32) и нативный INT8. INT8 использует выборочную квантизацию матричных операций, накопление в INT32 и рекуррентное состояние в FP32. На совместимых CPU доступен AVX-512 VNNI. |
| Сила и детали голоса | Сила (0–100%) задаёт долю обработанного сигнала. Детали (0–100%) возвращают часть исходного сигнала на участках с признаками дыхания и шипящих. |
| Уровень и маршрутизация | AGC выравнивает уровень очищенного голоса. На выход можно направить очищенный голос либо разность между входом и результатом очистки. Выходное усиление от −24 до +24 дБ применяется к выбранному сигналу. |
| Bypass | Плавный переход к исходным каналам с компенсацией задержки и приостановкой вычислений модели. Единственный параметр автоматизации хоста. |
| Защита от перегрузки | Три последовательных шага модели длительностью более 10 мс запускают плавный переход к исходному сигналу. Через 10 с плагин пробует возобновить обработку. |
| Пресеты | «Чистая речь», «Баланс речи» и «Естественная речь» используют DPDFNet2 HR · INT8 с деталями 0%, 20% и 60% соответственно. Меню **•••** управляет пользовательскими пресетами в `%APPDATA%\DPDFNet Soft\Presets`. Bypass и маршрут выхода сохраняются в состоянии экземпляра у хоста. |
| Мониторинг | Выходной пик и RMS по каналам, удержание пика до 20 с, спектрограммы входа и выхода, ослабление до AGC и усиления. Счётчики показывают максимальное время шага модели и число превышений 10 мс. |

В режиме **«Удалённый звук»** нижняя спектрограмма показывает, что шумодав вычел из входного сигнала.

![Мониторинг в режиме «Удалённый звук» при обработке синтезированной речи с фоновым шумом](docs/screenshots/removed-sound.png)

## Производительность

**AMD Ryzen 9 7900X** (12 ядер / 24 потока), Windows 11 Pro x64, Pedalboard 0.9.26. Вход — 3 с синтетического стереосигнала (тоны и шум), 48 кГц, блок 256 отсчётов. Сила 100%, детали 20%, усиление 0 дБ, AGC и защита выключены. Медиана шести прогонов после прогрева.

| Модель | Режим | Время обработки | RTF |
| --- | --- | ---: | ---: |
| DPDFNet2 HR | INT8 | 206,4 мс | 0,069 |
| DPDFNet2 HR | ONNX FP32 | 636,3 мс | 0,212 |
| DPDFNet8 HR | INT8 | 489,6 мс | 0,163 |
| DPDFNet8 HR | ONNX FP32 | 1582,3 мс | 0,527 |

RTF = время обработки / длительность входа. На этом стенде INT8 сократил время вычислений в 3,08 раза для DPDFNet2 HR и в 3,23 раза для DPDFNet8 HR. Замер характеризует пропускную способность. Качество речи и сквозная задержка аудиоустройств отдельно не измерялись.

## Сборка

Нужны Visual Studio 2022 с компонентами C++ x64 и Windows SDK, CMake 3.22+, Git и PowerShell. Команды выполняются из корня репозитория.

```powershell
git clone --depth 1 --branch 8.0.10 https://github.com/juce-framework/JUCE.git deps/JUCE
git clone --depth 1 --branch v1.0.0 https://github.com/outsidepro-arts/DPDFNet.git deps/DPDFNet
Invoke-WebRequest https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime/1.23.2/microsoft.ml.onnxruntime.1.23.2.nupkg -OutFile deps/ort.zip
if ((Get-FileHash deps/ort.zip).Hash -ne '25FE172F7FCDF34F2B5B02C8B997F6B88ABC282956849D4AF4335AF23D0C4E4A') { throw 'Пакет ONNX Runtime не прошёл проверку' }
Expand-Archive deps/ort.zip deps/ort
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 "-DJUCE_DIR=$PWD/deps/JUCE" "-DDPDF_DIR=$PWD/deps/DPDFNet" "-DORT_DIR=$PWD/deps/ort"
cmake --build build --config Release --target DpdfNetSoft_VST3
```

CMake загрузит четыре файла моделей и проверит SHA-256. Готовый плагин появится в `build/DpdfNetSoft_artefacts/Release/VST3/`.

## Тесты

- `tests/regression.py` загружает VST3 и проверяет 12 частот от 8 до 192 кГц, моно/стерео, Bypass, четыре варианта модели, маршрутизацию, усиление и восстановление состояния. Входные отсчёты генерируются программно.
- `tests/int8_dot.c` сравнивает целочисленные результаты AVX2 и, при поддержке CPU, AVX-512 VNNI со скалярным эталоном при четырёх размерах входа.

```powershell
py -3.12 -m venv .venv
.\.venv\Scripts\python -m pip install numpy pedalboard
.\.venv\Scripts\python tests/regression.py "build/DpdfNetSoft_artefacts/Release/VST3/DPDFNet Soft.vst3/Contents/x86_64-win/DPDFNet Soft.vst3"
```

Из x64 Native Tools Command Prompt:

```bat
cl /nologo /O2 /Gy /arch:AVX2 /std:c11 /DDPDF_X86_DISPATCH tests/int8_dot.c /Fe:build/int8_dot.exe /Fo:build/int8_dot.obj /link /OPT:REF
build\int8_dot.exe
```

## Лицензия и исходники

Собственный код DPDFNet Soft распространяется под [GNU AGPL версии 3](LICENSE) (AGPL-3.0-only). Модели Ceva, код DSP, ONNX Runtime и библиотеки интерфейса сохраняют свои лицензии. Версии, правообладатели и условия для Windows-сборки перечислены в [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

В [релизе v1.0.0](https://github.com/toolewdpersona/DPDFNet-Soft/releases/tag/v1.0.0) доступны готовый VST3 и архив соответствующих исходников с зависимостями. Для автономной сборки распакуйте архив исходников и выполните две команды CMake из раздела «Сборка». Каталоги `deps` и `build/models` уже заполнены.
