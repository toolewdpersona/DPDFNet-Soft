#pragma once
#include "DpdfMeta.h"
#include "rfft.h"

// The released DPDFNet2 HR weights use a 960-point Vorbis window with 50% overlap.
// ModelStream delivers exactly one hop. Keep the same overlap and startup delay
// as Outsidepro Arts' StftProcessor without constructing its ONNX MemoryInfo.
class LiteStft {
public:
    explicit LiteStft(const dpdfvst::DpdfMeta& meta) {
        jassert(meta.n_fft == frame && meta.hop_length == hop && meta.window_type == "vorbis");
        const float pi = juce::MathConstants<float>::pi;
        for (int i = 0; i < frame; ++i) {
            const float s = std::sin(0.5f * pi * (i + 0.5f) / hop);
            window[i] = std::sin(0.5f * pi * s * s);
        }
    }

    void reset() {
        previous.fill(0.f);
        overlap.fill(0.f);
        started = false;
    }

    template<typename Process>
    void processBlock(const float* input, int count, Process process, std::vector<float>& output) {
        jassert(count == hop);
        if (count != hop) return;
        for (int i = 0; i < hop; ++i) {
            time[i] = previous[i] * window[i];
            time[i + hop] = input[i] * window[i + hop];
        }
        std::copy_n(input, hop, previous.begin());
        fft.Forward(time.data(), spectrum.data());
        process(spectrum.data(), spectrum.size(), enhanced.data());
        fft.Inverse(enhanced.data(), time.data());
        for (int i = 0; i < hop; ++i) {
            if (started) output.push_back(overlap[i] + time[i] * window[i]);
            overlap[i] = time[i + hop] * window[i + hop];
        }
        started = true;
    }

private:
    static constexpr int hop = 480, frame = 2 * hop;
    sherpa_onnx::Rfft fft{frame};
    std::array<float, frame> time{}, window{};
    std::array<float, frame + 2> spectrum{}, enhanced{};
    std::array<float, hop> previous{}, overlap{};
    bool started = false;
};
