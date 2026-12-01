# DPDFNet Soft 1.0.0 — сторонние компоненты

Собственный код плагина распространяется под AGPL-3.0-only. Ниже перечислены компоненты Windows x64 и условия, выбранные для этой сборки. Обозначение VST является товарным знаком Steinberg Media Technologies GmbH.

| Компонент | Использование | Лицензия |
| --- | --- | --- |
| [Ceva DPDFNet](https://github.com/ceva-ip/DPDFNet/tree/6a5dbd3ea5dbea88c30a2be8e7c689b5eb26b533/native_inference) и [карточка моделей](https://huggingface.co/Ceva-IP/DPDFNet) | Модели DPDFNet2 HR и DPDFNet8 HR, ONNX, упакованные веса, нативный C-код | Apache-2.0 |
| [Outsidepro Arts DPDFNet v1.0.0](https://github.com/outsidepro-arts/DPDFNet/tree/v1.0.0) | Спектральная обработка и DSP для ONNX | MIT, Copyright (c) 2026 Outsidepro Arts. RFFT и LinearResample из sherpa-onnx обозначены авторами отдельно как Apache-2.0. |
| [HushMic v0.10.2](https://github.com/Fovty/HushMic/tree/v0.10.2) и [dpdf-voice](https://github.com/heast13/dpdf-voice) | Происхождение нативной реализации и адаптации для MSVC | Для вкладов под MIT OR Apache-2.0 используется MIT. Для ядра Ceva сохраняется Apache-2.0. Локальная модификация DPDFNet Soft добавляет путь AVX-512 VNNI в `native/runtime/int8.c`. |
| [Microsoft ONNX Runtime 1.23.2](https://github.com/microsoft/onnxruntime/tree/v1.23.2) | Загружаемая CPU-библиотека для режима ONNX | MIT и уведомления из пакета Microsoft.ML.OnnxRuntime 1.23.2 |
| [JUCE 8.0.10](https://github.com/juce-framework/JUCE/tree/8.0.10) | Интерфейс, обработка параметров, взаимодействие с хостом | Для этой сборки выбран открытый вариант AGPLv3. Вложенные библиотеки сохраняют собственные условия. |
| [Steinberg VST3 SDK в JUCE 8.0.10](https://github.com/juce-framework/JUCE/tree/8.0.10/modules/juce_audio_processors/format_types/VST3_SDK) | Интерфейс VST3 | Для этой копии SDK 3.7.x выбран GPLv3. Совместное распространение с AGPLv3 предусмотрено §13 этих лицензий. |

Код ресемплинга содержит следующие уведомления: Copyright 2013 Pegah Ghahremani, 2014 IMSL, PKU-HKUST (Wei Shi), 2014 Yanqing Sun, Junjie Wang, 2014 Johns Hopkins University (Daniel Povey), 2023 Xiaomi Corporation (Fangjun Kuang). Он происходит из Kaldi через sherpa-onnx.

В комплекте VST3 тексты находятся в `Contents/Resources` и `Contents/Resources/licenses`. Среди зависимостей JUCE указаны HarfBuzz (Old MIT), SheenBidi (Apache-2.0), libpng (PNG Reference Library License), zlib (zlib), Independent JPEG Group (IJG), FLAC и Ogg/Vorbis (BSD). Документ `NOTICE-dpdf-voice.md` сохранён как уведомление исходного проекта. Его перечень Rust-крейтов и VST2 относится к сборке dpdf-voice.

## Издание Lite

В Lite включены один файл весов Ceva DPDFNet2 HR, нативный INT8-движок, RFFT из DSP-зависимости и собственная реализация оконной обработки. ONNX Runtime, ONNX-модели и DPDFNet8 в бинарный комплект Lite не входят. Остальные применимые уведомления находятся в папке Resources плагина.

Исходники и зависимости для автономной сборки Lite доступны в [общем релизе 1.0.0](https://github.com/toolewdpersona/DPDFNet-Soft/releases/tag/v1.0.0). Для сборки распакуйте общий архив `DPDFNet-Soft-1.0.0-Source.zip` в отдельную папку и выполните из его корня:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DDPDF_LITE=ON "-DJUCE_DIR=$PWD/deps/JUCE" "-DDPDF_DIR=$PWD/deps/DPDFNet"
cmake --build build --config Release --target DpdfNetSoft_VST3
```

## Соответствующие исходники полной версии

На [странице релиза v1.0.0](https://github.com/toolewdpersona/DPDFNet-Soft/releases/tag/v1.0.0) размещён архив `DPDFNet-Soft-1.0.0-Source.zip` с кодом плагина, исходниками JUCE и используемого DSP, заголовками и DLL ONNX Runtime, файлами моделей и инструкциями по сборке. Исходники отдельной библиотеки ONNX Runtime доступны по ссылке на версию Microsoft в таблице.
