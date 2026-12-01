#pragma once
#include "native_api.h"
#if DPDF_LITE
#include "LiteStft.h"
#else
#include "dpdfnet8_48khz_hr/generated_model.h"
#endif
#include "dpdfnet2_48khz_hr/generated_model.h"

class HopModel {
public:
    virtual ~HopModel() = default;
    virtual void reset() = 0;
    virtual void process(const float* input, int count, std::vector<float>& output) = 0;
};

#if !DPDF_LITE
class OnnxHopModel final : public HopModel {
public:
    explicit OnnxHopModel(const juce::MemoryBlock& weights)
        : engine(weights.getData(), weights.getSize()) {}
    void reset() override { engine.reset(); }
    void process(const float* input, int count, std::vector<float>& output) override {
        engine.process(input, count, output);
    }
    dpdfvst::DpdfDenoiser engine;
};

#endif

inline bool loadModelWeights(const juce::File& weights, size_t count, const char* hash, juce::MemoryBlock& data) {
    if (!weights.loadFileAsData(data) || data.getSize() != count * sizeof(float)
        || data.getSize() > std::numeric_limits<ULONG>::max()) return false;
    std::array<UCHAR,32> digest{};
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, static_cast<PUCHAR>(data.getData()),
               static_cast<ULONG>(data.getSize()), digest.data(), static_cast<ULONG>(digest.size())) < 0
        || juce::String::toHexString(digest.data(), int(digest.size()), 0) != hash) return false;
    return true;
}

// Both backends share the same analysis window, overlap-add and hop alignment.
class Int8HopModel final : public HopModel {
public:
    static std::unique_ptr<Int8HopModel> load(int variant, const juce::File& weights,
                                               const dpdfvst::DpdfMeta& metadata) {
#if DPDF_LITE
        const auto* api = dpdfnet2_48khz_hr_get_api(1);
#else
        const auto* api = variant == 0 ? dpdfnet8_48khz_hr_get_api(1) : dpdfnet2_48khz_hr_get_api(1);
#endif
        if (!api || !api->preset_supported(DPDF_PRESET_INT8_SELECTIVE)
            || api->hop_size != unsigned(metadata.hop_length)
            || api->spectrum_size != size_t(metadata.n_fft + 2)) return {};
        juce::MemoryBlock data;
        if (!loadModelWeights(weights, api->weight_count, api->weights_sha256, data)) return {};
        auto model = std::unique_ptr<Int8HopModel>(new Int8HopModel(*api, metadata));
        model->context = api->create(static_cast<const float*>(data.getData()), api->weight_count,
                                     DPDF_PRESET_INT8_SELECTIVE);
        if (!model->context) return {};
        model->reset();
        return model;
    }
    ~Int8HopModel() override { api.destroy(context); }
    void reset() override {
        stft.reset();
        api.init_state(state.data());
    }
    void process(const float* input, int count, std::vector<float>& output) override {
        stft.processBlock(input, count, [this](float* spectrum, size_t bins, float* enhanced) {
            if (api.process(context, spectrum, state.data(), enhanced, state.data()) != 0)
                std::copy_n(spectrum, bins, enhanced);
        }, output);
    }
private:
    Int8HopModel(const dpdf_native_api_v1& table, const dpdfvst::DpdfMeta& metadata)
        : api(table), stft(metadata), state(table.state_size) {}
    const dpdf_native_api_v1& api;
    dpdf_native_model* context = nullptr;
#if DPDF_LITE
    LiteStft stft;
#else
    dpdfvst::StftProcessor stft;
#endif
    std::vector<float> state;
};
