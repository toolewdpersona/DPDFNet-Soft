#include <juce_audio_processors/juce_audio_processors.h>
#if !DPDF_LITE
#if !DPDF_LITE
#include "DpdfDenoiser.h"
#endif
#endif
#include "BreathEnvelope.h"
#include "Spectrogram.h"
#include "SignalMeters.h"
#include <windows.h>
#include <bcrypt.h>
#include <dwmapi.h>
#include <filesystem>
#include "RateConverter.h"
#include <numeric>
#include <chrono>
#include <future>
#include "NativeModels.h"

namespace {
namespace fs = std::filesystem;
constexpr int modelRate = 48000, hop = 480;
constexpr int alignment = 2880; // samples between model input and the wet ring read
constexpr int ringSize = 8192;
constexpr float softPreset = 60.f;

// Discard invalid upstream samples before they reach the resampler, envelope or
// recurrent state. A healthy channel still carries the microphone in dual mono.
inline float microphoneSample(float left, float right) noexcept {
    if (!std::isfinite(left)) return std::isfinite(right) ? right : 0.f;
    if (!std::isfinite(right)) return left;
    return .5f * left + .5f * right;
}

struct FactoryPreset {
    const char* name;
    std::array<float,7> values; // detail, strength, family, AGC, trim, protection, INT8
};
constexpr std::array<FactoryPreset,3> factoryPresets{{
    {"Чистая речь",       {0.f,100.f,1.f,0.f,0.f,0.f,1.f}},
    {"Естественная речь", {softPreset,100.f,1.f,0.f,0.f,0.f,1.f}},
    {"Баланс речи",       {20.f,100.f,1.f,0.f,0.f,0.f,1.f}}
}};

struct Runtime {
    HMODULE library = nullptr;
    fs::path resources;
    bool ready = false;
    Runtime() {
        HMODULE module = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                reinterpret_cast<LPCWSTR>(&instance), &module)) return;
        std::wstring path(32768, L'\0');
        const DWORD n = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
        if (!n || n >= path.size()) return;
        path.resize(n);
        resources = fs::path(path).parent_path().parent_path() / L"Resources";
#if !DPDF_LITE
#if !DPDF_LITE
        library = LoadLibraryExW((resources/L"onnxruntime.dll").c_str(), nullptr,
                                 LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!library) return;
        const auto getBase = reinterpret_cast<decltype(&OrtGetApiBase)>(GetProcAddress(library,"OrtGetApiBase"));
        const auto* api = getBase ? getBase()->GetApi(ORT_API_VERSION) : nullptr;
        if (api) { Ort::InitApi(api); ready = true; }
#endif
#endif
    }
    ~Runtime() { if (library) FreeLibrary(library); }
    static Runtime& instance() { static Runtime runtime; return runtime; }
};

using InferenceClock=std::chrono::steady_clock;
#include "ModelStream.h"

class SoftProcessor final : public juce::AudioProcessor {
public:
    SoftProcessor() : AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true)
                                                      .withOutput("Output",juce::AudioChannelSet::stereo(),true)) {
        localSettings.add(softness = new juce::AudioParameterFloat(juce::ParameterID("softness",1),
            "Softness",juce::NormalisableRange<float>(0.f,100.f,1.f),0.f));
        localSettings.add(strength=new juce::AudioParameterFloat(juce::ParameterID("strength",1),"Strength",{0.f,100.f},100.f));
        localSettings.add(network=new juce::AudioParameterChoice(juce::ParameterID("model",1),"Model",{"DPDFNet8 HR","DPDFNet2 HR"},1));
        localSettings.add(autoGain=new juce::AudioParameterBool(juce::ParameterID("agc",1),"Auto gain",false));
        localSettings.add(outputGain=new juce::AudioParameterFloat(juce::ParameterID("outputGain",1),
            "Output Gain",{-24.f,24.f,.1f},0.f));
        localSettings.add(protect=new juce::AudioParameterBool(juce::ParameterID("overloadProtection",1),"Overload protection",false));
        localSettings.add(int8=new juce::AudioParameterBool(juce::ParameterID("int8",1),"INT8",true));
        localSettings.add(route=new juce::AudioParameterChoice(juce::ParameterID("outputRoute",1),"Output signal",{"Clean voice","Removed sound"},0));
        addParameter(bypass=new juce::AudioParameterBool(juce::ParameterID("bypass",1),"Bypass",false));
    }
    void prepareToPlay(double sampleRate, int blockSize) override {

#if DPDF_LITE
        if (!models[3]) {
            const auto weights = Runtime::instance().resources / L"dpdfnet2_48khz_hr.weights.f32";
            models[3] = Int8HopModel::load(1, juce::File(weights.c_str()), dpdfvst::DpdfMeta{});
        }
        available = models[3] != nullptr;
#else
#if DPDF_LITE
        if (!models[3]) {
            const auto weights = Runtime::instance().resources / L"dpdfnet2_48khz_hr.weights.f32";
            models[3] = Int8HopModel::load(1, juce::File(weights.c_str()), dpdfvst::DpdfMeta{});
        }
        available = models[3] != nullptr;
#else
        if (Runtime::instance().ready) {
            if (!models[0] && !models[1]) {
                // Both model families own separate ONNX sessions and recurrent state.
                auto first = std::async(std::launch::async | std::launch::deferred,
                                        [this] { loadFamily(0); });
                loadFamily(1);
                first.get();
            } else {
                loadFamily(0);
                loadFamily(1);
            }
        }
        available=models[0]!=nullptr || models[1]!=nullptr;
        bothModels=models[0]!=nullptr && models[1]!=nullptr;
#endif
#endif
        unsigned mask=0;
        for(size_t i=0;i<models.size();++i) if(models[i]) mask|=1u<<i;
        modelMask.store(mask);
        convert = sampleRate != modelRate;
        int delay = alignment;
        if (convert) {
            const double ratio = sampleRate / modelRate;
            toModel.prepare(sampleRate, modelRate);
            fromModel.prepare(modelRate, sampleRate);
            reserve = int(std::ceil(ratio)) + 1;
            queue.resize(2 * reserve + 2);
            delay = juce::roundToInt(toModel.delay() + (alignment + fromModel.delay()) * ratio) + reserve;
        }

        dry.setSize(2, delay);
        setLatencySamples(delay);
        wet.reset(sampleRate, .005);
        reset();
    }
    void reset() override {
        if (available) {
            for(auto& model: models) if(model) model->reset();
            stream=std::make_unique<ModelStream>(models,selectedModel(),monitor);
            stream->initialise(softness->get()/softPreset,strength->get()*.01f,juce::Decibels::decibelsToGain(outputGain->get()),route->getIndex()==1);
        }
        resetConverters();
        dry.clear();
        dryPos = 0;
        asleep = bypass->get();
        prime = 0;
        wet.setCurrentAndTargetValue(asleep ? 0.f : 1.f);
    }
    void releaseResources() override { stream.reset(); available=false; monitor.attenuationDb=-1.f; }
    bool isBusesLayoutSupported(const BusesLayout& b) const override {
        const auto layout=b.getMainInputChannelSet();
        return layout==b.getMainOutputChannelSet() && (layout==juce::AudioChannelSet::mono() || layout==juce::AudioChannelSet::stereo());
    }
    void processBlock(juce::AudioBuffer<float>& audio,juce::MidiBuffer&) override { render(audio,bypass->get()); }
    void processBlockBypassed(juce::AudioBuffer<float>& audio,juce::MidiBuffer&) override { render(audio,true); }
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypass; }
    int requestedModel() const { return network->getIndex()+(int8->get()?2:0); }
    int selectedModel() const {
        if constexpr (DPDF_LITE) return 3;
        if constexpr (DPDF_LITE) return 3;
        int id=requestedModel(), family=id%2;
        if(models[id]) return id;
        return models[family] ? family : 1-family;
    }
    std::array<juce::RangedAudioParameter*,7> controls() const {
        return {softness,strength,network,autoGain,outputGain,protect,int8};
    }
    void applyValues(std::array<float,7> values) {
        if constexpr (DPDF_LITE) { values[2]=1.f; values[6]=1.f; }
        auto params=controls();
        for(size_t i=0;i<params.size();++i)
            params[i]->setValueNotifyingHost(params[i]->convertTo0to1(values[i]));
    }
    juce::String selectedUser() const { const juce::ScopedLock guard(selectionLock); return selectedId; }
    void selectUser(juce::String id) {
        const juce::ScopedLock guard(selectionLock); selectedId=std::move(id);
    }
    std::array<float,7> currentValues() const {
        std::array<float,7> values{};auto params=controls();
        for(size_t i=0;i<values.size();++i) values[i]=params[i]->convertFrom0to1(params[i]->getValue());
        return values;
    }
    int presetId() const {
        const auto values=currentValues();
        for(size_t i=0;i<factoryPresets.size();++i) {
            const auto& preset=factoryPresets[i];
            if(values==preset.values) return int(i)+1;
        }
        return 0;
    }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void applyFactoryPreset(int i) {
        if(i<0 || i>=int(factoryPresets.size())) return;
        selectUser({});
        const auto& preset=factoryPresets[size_t(i)];
        applyValues(preset.values);
    }
    juce::String factoryName(int i) const {
        return i>=0 && i<int(factoryPresets.size()) ? juce::String::fromUTF8(factoryPresets[size_t(i)].name) : juce::String();
    }
    void changeProgramName(int,const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& state) override {
        juce::MemoryOutputStream out(state,false); out.writeInt(11);
        for(auto* p:controls()) out.writeFloat(p->convertFrom0to1(p->getValue()));
        out.writeBool(route->getIndex()==1);
        out.writeBool(bypass->get());
        out.writeString(selectedUser());
    }
    void setStateInformation(const void* data,int bytes) override {
        if(bytes==5) {
            juce::MemoryInputStream legacy(data,5,false);
            if(legacy.readInt()==0x44504631) bypass->setValueNotifyingHost(legacy.readBool()?1.f:0.f);
            return;
        }
        if(bytes<8) return;
        juce::MemoryInputStream in(data,size_t(bytes),false);
        int version=in.readInt();
        std::array<float,7> values{in.readFloat(),100.f,0.f,0.f,0.f,0.f,0.f};
        if(version>=2 && version<=11) {
            if(bytes<(version==11 ? 35 : version==10 ? 38 : version==9 ? 34 : version==8 ? 33 : version==7 ? 38 : version==6 ? 34 : (version==3 ? 21 : 25))) return;
            values[1]=in.readFloat();
            if(version==2) {
                // The old dry floor and strength jointly determined the wet mix.
                const float limitDb=in.readFloat();
                if(!std::isfinite(limitDb)) return;
                if(limitDb<61.f) values[1]*=1.f-juce::Decibels::decibelsToGain(-std::max(limitDb,0.f));
            }
            values[2]=in.readFloat();
            values[3]=in.readFloat();
            if(version>=4) values[4]=in.readFloat();
            if(version>=6) values[5]=in.readFloat();
            if(version==6 || version==7) in.readFloat(); // Former timing switch.
            if(version>=7) values[6]=in.readFloat();
            if(version==10) {
                // Version 1.6.14 stored an extra backend flag after the INT8 flag.
                const float legacyBackend=in.readFloat();
                if(!std::isfinite(legacyBackend)) return;
                if(legacyBackend>=.5f) values[6]=1.f;
            }
        } else if(version!=1) return;
        for(float value:values) if(!std::isfinite(value)) return;
        const bool removed=version>=9 && in.readBool();
        const bool off=version==11 && in.readBool();
        if(version>=2 && version<=7) in.readBool(); // Former spectrum visibility.
        juce::String user;
        if(version>=5) {
            // The writer stores an empty string or a 32-digit UUID, terminated by NUL.
            const auto remaining=in.getNumBytesRemaining();
            if(remaining!=1 && remaining!=33) return;
            const auto* id=static_cast<const char*>(data)+in.getPosition();
            if(id[remaining-1]!=0) return;
            for(int i=0;i<remaining-1;++i)
                if(!((id[i]>='0' && id[i]<='9') || (id[i]>='a' && id[i]<='f'))) return;
            user=in.readString();
        }
        applyValues(values);
        bypass->setValueNotifyingHost(off?1.f:0.f);
        route->setValueNotifyingHost(removed ? 1.f : 0.f);
        selectUser(std::move(user));
    }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return .12; }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    juce::AudioParameterFloat* softness=nullptr;
    juce::AudioParameterFloat *strength=nullptr,*outputGain=nullptr;
    juce::AudioParameterChoice *network=nullptr,*route=nullptr;
    juce::AudioParameterBool *autoGain=nullptr,*protect=nullptr,*int8=nullptr,*bypass=nullptr;
    std::atomic<unsigned> modelMask{0};
    ProcessingMonitor monitor;
    SpectrumFeed spectra;
    LevelFeed outputLevel;
    std::atomic<bool> available=false,bothModels=false;
private:
    juce::CriticalSection selectionLock;
    juce::String selectedId;
    juce::OwnedArray<juce::RangedAudioParameter> localSettings;
    ModelStream::Networks models;
    std::unique_ptr<ModelStream> stream;
    RateConverter toModel, fromModel;
    juce::SmoothedValue<float> wet;
    juce::AudioBuffer<float> dry;
    std::vector<float> queue;
    int reserve{}, read{}, write{}, dryPos{}, prime{};
    bool convert{}, asleep{};
#if !DPDF_LITE
#if !DPDF_LITE
    void loadFamily(int i) {
        if (models[i] && models[i+2]) return;
        auto name=i==0 ? L"dpdfnet8_48khz_hr.onnx" : L"dpdfnet2_48khz_hr.onnx";
        juce::File file((Runtime::instance().resources/name).c_str());
        if(!models[i]) {
            juce::MemoryBlock data;
            if(file.loadFileAsData(data)) {
                auto loaded=std::make_unique<OnnxHopModel>(data);
                if(loaded->engine.isReady()) models[i]=std::move(loaded);
            }
        }
        if(models[i] && !models[i+2]) {
            const auto* meta=static_cast<OnnxHopModel&>(*models[i]).engine.meta();
            models[i+2]=Int8HopModel::load(i,file.withFileExtension(".weights.f32"),*meta);
        }
    }
#endif
#endif
    void resetConverters() {
        if (convert) {
            toModel.reset(); fromModel.reset();
            std::fill(queue.begin(), queue.end(), 0.f);
            read = 0; write = reserve;
        }
    }
    float clean(float input) {
        if (!convert) return stream->process(input,spectra);
        toModel.push(input, [this](float x) {
            fromModel.push(stream->process(x,spectra), [this](float y) {
                queue[write] = y;
                if (++write == int(queue.size())) write = 0;
            });
        });
        jassert(read != write);
        const float output = queue[read];
        if (++read == int(queue.size())) read = 0;
        return output;
    }
    void render(juce::AudioBuffer<float>& audio, bool off) {
        if (dry.getNumSamples() == 0 || !audio.getNumChannels()) return;
        juce::ScopedNoDenormals guard;
        const bool ready = stream && available;
        const bool show=spectra.visible.load(std::memory_order_relaxed);
        if(ready) {
            stream->setMonitoring(protect->get() && !isNonRealtime(),true);
            stream->setRemovedOutput(route->getIndex()==1);
            stream->configure(selectedModel(),softness->get()/softPreset,strength->get()*.01f,
                juce::Decibels::decibelsToGain(outputGain->get()), autoGain->get(), show);
        }
        off = off || !ready;
        if (!off && asleep) {
            resetConverters();
            prime = getLatencySamples();
            asleep = false;
        }
        wet.setTargetValue(off || prime > 0 ? 0.f : 1.f);
        if(off) monitor.attenuationDb=-1.f;
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getNumChannels() == 2 ? audio.getWritePointer(1) : left;
        auto* dl = dry.getWritePointer(0);
        auto* dr = dry.getWritePointer(1);
        if (off && asleep) {
            // Exchange contiguous spans with the dry delay ring. In steady bypass
            // there is no mono mix, gain ramp, resampling, or neural processing.
            for (int start = 0; start < audio.getNumSamples();) {
                const int count = std::min(audio.getNumSamples()-start, dry.getNumSamples()-dryPos);
                for (int ch = 0; ch < audio.getNumChannels(); ++ch) {
                    auto* samples = audio.getWritePointer(ch, start);
                    auto* delayed = dry.getWritePointer(ch, dryPos);
                    for (int j = 0; j < count; ++j) {
                        const float input = samples[j];
                        samples[j] = delayed[j];
                        delayed[j] = std::isfinite(input) ? input : 0.f;
                    }
                }
                dryPos += count;
                if (dryPos == dry.getNumSamples()) dryPos = 0;
                start += count;
            }
            if (show) outputLevel.capture(audio);
            return;
        }
        for (int i = 0; i < audio.getNumSamples(); ++i) {
            const float l = left[i], r = right[i];
            const float mono = std::isfinite(l) && std::isfinite(r) ? .5f*l + .5f*r
                             : std::isfinite(l) ? l : std::isfinite(r) ? r : 0.f;
            const float y = !asleep && ready ? clean(mono) : 0.f;
            if (!off && prime > 0 && --prime == 0) wet.setTargetValue(1.f);
            const float mix = wet.getNextValue();
            if (off && mix == 0.f) asleep = true;
            const float a = dl[dryPos], b = dr[dryPos];
            dl[dryPos] = std::isfinite(l) ? l : 0.f;
            dr[dryPos] = std::isfinite(r) ? r : 0.f;
            left[i] = a * (1.f - mix) + y * mix;
            right[i] = b * (1.f - mix) + y * mix;
            if (++dryPos == dry.getNumSamples()) dryPos = 0;
        }
        if(show) outputLevel.capture(audio);
    }

};
#include "Editor.h"
juce::AudioProcessorEditor* SoftProcessor::createEditor(){ return new SoftEditor(*this); }
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){ return new SoftProcessor(); }
