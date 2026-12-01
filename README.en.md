# DPDFNet Soft

English · [Русский](README.md)

DPDFNet Soft is a real-time speech denoiser for **Windows x64 VST3 hosts**. It runs locally on the CPU. Choose DPDFNet2 HR or DPDFNet8 HR, adjust how much breath and sibilance to keep, and switch the output to hear what the plugin removes.

![DPDFNet Soft 1.0.0 with the Clean Speech preset, output level meter, and input and cleaned-voice spectrograms](docs/screenshots/editor-en.png)

## Install v1.0.0

The plugin requires the [Microsoft Visual C++ Redistributable for x64](https://aka.ms/vc14/vc_redist.x64.exe). If the runtime is missing, install it before opening your VST3 host.

1. Download the [Windows x64 plugin](https://github.com/toolewdpersona/DPDFNet-Soft/releases/download/v1.0.0/DPDFNet-Soft-1.0.0-Windows-x64.zip) and close your VST3 host.
2. Extract the entire `DPDFNet Soft.vst3` folder into `%LOCALAPPDATA%\Programs\Common\VST3`.
3. Reopen the host, rescan plugins, and add **DPDFNet Soft** to your microphone or voice track.

Use the language selector beside **Bypass** to switch between English and Russian. Both editions remember the last choice when you reopen the editor.

### DPDFNet Soft Lite 1.0.0

[Download Lite for Windows x64](https://github.com/toolewdpersona/DPDFNet-Soft/releases/download/v1.0.0/DPDFNet-Soft-Lite-1.0.0-Windows-x64.zip) · [Screenshot](docs/screenshots/lite-en.png)

Lite runs one model, **DPDFNet2 HR · INT8**, and requires a CPU with AVX2 and FMA. Install the entire `DPDFNet Soft Lite.vst3` folder in the same VST3 directory. The host lists Lite as a separate effect. It stores user presets in `%APPDATA%\DPDFNet Soft Lite\Presets` and includes the same voice controls, monitoring, and removed-sound output as the full edition.

To build Lite, use a separate build directory and add `-DDPDF_LITE=ON` to the CMake configure command. Fetch JUCE and DPDFNet as described below. Only the full edition requires the ONNX Runtime package and `ORT_DIR`.

## Signal path

The plugin accepts mono or stereo input. It averages the left and right channels of a stereo input, resamples the signal to 48 kHz, applies the model, and resamples back to the host rate. With stereo output, it sends the same processed signal to both channels. Each model step processes 480 samples (10 ms). At 48 kHz the plugin reports **2,880 samples (60 ms)** of latency to the host.

| Control | Behavior |
| --- | --- |
| Model | DPDFNet2 HR and DPDFNet8 HR each support ONNX Runtime (FP32) and native INT8 inference. The INT8 path quantizes selected matrix operations, accumulates in INT32, and keeps recurrent state in FP32. It can use AVX-512 VNNI on compatible CPUs. |
| Strength and voice detail | Strength (0–100%) sets the processed signal mix. Voice detail (0–100%) blends some input back in where the signal has characteristics of breaths or sibilants. |
| Level and output | Automatic gain control (AGC) levels the cleaned voice. Choose the cleaned signal or the removed signal (input minus cleaned signal). Output gain applies to the selected signal and ranges from −24 to +24 dB. |
| Bypass | Crossfades to the latency-compensated original channels and suspends model processing. Bypass is the only host-automatable parameter. |
| Overload protection | If three consecutive model steps each take longer than 10 ms, the plugin crossfades to the input. It retries denoising after 10 seconds. |
| Presets | The three factory presets use DPDFNet2 HR in INT8 mode. In menu order, their voice detail settings are 0%, 20%, and 60%. Use the **•••** menu to manage user presets in `%APPDATA%\DPDFNet Soft\Presets`. The host saves bypass and output routing with each plugin instance. |
| Monitoring | Per-channel output peak and RMS, peak hold up to 20 seconds, input and output spectrograms, and attenuation measured before AGC and output gain. Timing counters show the slowest model step and how many exceeded 10 ms. |

Select **Removed sound** to see and hear what the denoiser subtracts from the input. The lower spectrogram shows that signal.

![Monitoring panel in removed-sound mode while processing synthesized speech with background noise](docs/screenshots/removed-sound-en.png)

## CPU benchmark

Measured on an **AMD Ryzen 9 7900X** (12 cores, 24 threads) with Windows 11 Pro x64 and Pedalboard 0.9.26. Each run processed three seconds of synthetic stereo tones and noise at 48 kHz in 256-sample blocks. Strength was 100%, voice detail 20%, and output gain 0 dB. AGC and overload protection were off. Values are medians of six runs after warm-up.

| Model | Engine | Processing time | Real-time factor |
| --- | --- | ---: | ---: |
| DPDFNet2 HR | INT8 | 206.4 ms | 0.069 |
| DPDFNet2 HR | ONNX FP32 | 636.3 ms | 0.212 |
| DPDFNet8 HR | INT8 | 489.6 ms | 0.163 |
| DPDFNet8 HR | ONNX FP32 | 1,582.3 ms | 0.527 |

The real-time factor is processing time divided by input duration. On this CPU the INT8 runs were 3.08× faster for DPDFNet2 HR and 3.23× faster for DPDFNet8 HR. This benchmark measures throughput. Speech quality and microphone-to-output latency require separate measurements.

## Build on Windows

Install Visual Studio 2022 with the x64 C++ tools and Windows SDK, and CMake 3.22 or later. Run the commands below in PowerShell from the project root.

**From the [source bundle](https://github.com/toolewdpersona/DPDFNet-Soft/releases/download/v1.0.0/DPDFNet-Soft-1.0.0-Source.zip)**, go straight to the two CMake commands below. The bundle includes the dependencies in `deps` and all four model files in `build/models`.

**From a Git checkout**, first fetch the dependencies with Git and PowerShell.

```powershell
git clone --depth 1 --branch 8.0.10 https://github.com/juce-framework/JUCE.git deps/JUCE
git clone --depth 1 --branch v1.0.0 https://github.com/outsidepro-arts/DPDFNet.git deps/DPDFNet
Invoke-WebRequest https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime/1.23.2/microsoft.ml.onnxruntime.1.23.2.nupkg -OutFile deps/ort.zip
if ((Get-FileHash deps/ort.zip).Hash -ne '25FE172F7FCDF34F2B5B02C8B997F6B88ABC282956849D4AF4335AF23D0C4E4A') { throw 'ONNX Runtime package checksum mismatch' }
Expand-Archive deps/ort.zip deps/ort
```

Configure and build the plugin. CMake downloads any missing models and verifies their SHA-256 hashes.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 "-DJUCE_DIR=$PWD/deps/JUCE" "-DDPDF_DIR=$PWD/deps/DPDFNet" "-DORT_DIR=$PWD/deps/ort"
cmake --build build --config Release --target DpdfNetSoft_VST3
```

The VST3 bundle is written to `build/DpdfNetSoft_artefacts/Release/VST3/`.

## Tests

The host regression test loads the built VST3 and supplies synthetic audio. It covers 12 sample rates from 8 to 192 kHz, mono and stereo input, bypass, all four model and engine combinations, routing, gain, and state restoration.

```powershell
py -3.12 -m venv .venv
.\.venv\Scripts\python -m pip install numpy pedalboard
.\.venv\Scripts\python tests/regression.py "build/DpdfNetSoft_artefacts/Release/VST3/DPDFNet Soft.vst3/Contents/x86_64-win/DPDFNet Soft.vst3"
```

The INT8 test compares AVX2 and, where supported, AVX-512 VNNI integer results against a scalar reference for four input sizes. Run it from an x64 Native Tools Command Prompt.

```bat
cl /nologo /O2 /Gy /arch:AVX2 /std:c11 /DDPDF_X86_DISPATCH tests/int8_dot.c /Fe:build/int8_dot.exe /Fo:build/int8_dot.obj /link /OPT:REF
build\int8_dot.exe
```

## License

DPDFNet Soft's own code is licensed under the [GNU Affero General Public License, version 3 only](LICENSE) (`AGPL-3.0-only`). The Ceva models, DSP code, ONNX Runtime, and UI libraries retain their respective licenses. See the [third-party notices](THIRD_PARTY_NOTICES.md) for component versions and attribution.
