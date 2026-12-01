#pragma once
struct ProcessingMonitor {
    // Negative values denote silence or unavailable processing.
    std::atomic<float> attenuationDb{-1.f};
    std::atomic<int64_t> peakUs{0};
    std::atomic<uint64_t> lateHops{0};
    std::atomic<bool> recovering{false}, clearRequested{false};
    void clear() { peakUs=0; lateHops=0; }
};

// Both networks are prepared off the callback. Only a model change runs both:
// allow the incoming network to fill its lookahead, then crossfade one hop.
class ModelStream {
public:
    using Networks=std::array<std::unique_ptr<HopModel>,4>;
    ModelStream(Networks& networks,int initial,ProcessingMonitor& stats) : models(networks),monitor(stats),active(initial) {
        result.reserve(hop); nextResult.reserve(hop);
        protectionMix.setCurrentAndTargetValue(1.f);
        monitor.recovering=false;
        monitor.attenuationDb=-1.f;
    }
    void configure(int desired,float softness,float wet,float trim,bool useAgc,bool plot) {
        if(draw!=plot) {
            inputEnergy=outputEnergy=drySquares=0.;
            completeMeterHop=(phase==0);
            monitor.attenuationDb.store(-1.f,std::memory_order_relaxed);
        }
        requested=desired; draw=plot; agc=useAgc;
        recovery.setTargetValue(softness); mix.setTargetValue(wet); outputTrim.setTargetValue(trim);
    }
    void initialise(float softness,float wet,float trim,bool removed) {
        removedMix.reset(modelRate,.015);
        removedMix.setCurrentAndTargetValue(removed ? 1.f : 0.f);
        recovery.reset(modelRate,.025); mix.reset(modelRate,.025); outputTrim.reset(modelRate,.025);
        recovery.setCurrentAndTargetValue(softness); mix.setCurrentAndTargetValue(wet); outputTrim.setCurrentAndTargetValue(trim);
    }
    void setMonitoring(bool protect,bool measure) {
        protection=protect; timing=protect || measure;
        if(monitor.clearRequested.exchange(false)) monitor.clear();
    }
    void setRemovedOutput(bool removed) { removedMix.setTargetValue(removed ? 1.f : 0.f); }
    float process(float input,SpectrumFeed& feed) {
        raw[index]=input; envelope.push(input);
        if ((phase+1)%BreathEnvelope::frame==0) {
            int start=(index+1-BreathEnvelope::frame+ringSize)%ringSize;
            for(int i=0;i<BreathEnvelope::frame;++i) weights[(start+i)%ringSize]=envelope.weight(i);
        }
        int dryIndex=(index+ringSize-alignment)%ringSize;
        float dry=raw[dryIndex], wet=wetBlock[phase];
        if (transitionHops==warmupHops)
            wet+=(alternate[phase]-wet)*float(phase+1)/hop;
        float restored=wet+(dry-wet)*weights[dryIndex]*recovery.getNextValue();
        float output=dry+(restored-dry)*mix.getNextValue()*protectionMix.getNextValue();
        const float removed=dry-output;
        sumSquares+=double(output)*output;
        if(draw) drySquares+=double(dry)*dry;
        gain+=gainStep;
        output*=float(gain);
        if(agc) output=std::clamp(output,-1.f,1.f);
        const float blend=removedMix.getNextValue();
        if(blend==1.f) output=removed;
        else if(blend>0.f) output+=(removed-output)*blend;
        output*=outputTrim.getNextValue();
        if(draw) feed.push(dry,output);
        inputBlock[phase]=input;
        if(++phase==hop) {
            if(draw && completeMeterHop) updateAttenuation();
            completeMeterHop=true;
            processHop();
            double rms=std::sqrt(sumSquares/hop);
            double target=1.;
            if(agc) target=rms<.001 ? 1. : std::clamp(.12/rms,.25,8.);
            double coeff=1.-std::exp(-.01/(target<gain?.03:.30));
            gainStep=(target-gain)*coeff/hop;
            sumSquares=0.;drySquares=0.;phase=0;
        }
        index=(index+1)%ringSize;
        return output;
    }
private:
    void updateAttenuation() {
        // Average aligned energies together. Keep a short click readable.
        inputEnergy=.8*inputEnergy+.2*drySquares/hop;
        outputEnergy=.8*outputEnergy+.2*sumSquares/hop;
        if(stage!=Stage::normal || inputEnergy<1.e-8) {
            monitor.attenuationDb.store(-1.f,std::memory_order_relaxed);
            return;
        }
        const auto db=10.*std::log10(inputEnergy/std::max(1.e-15,outputEnergy));
        monitor.attenuationDb.store(float(std::clamp(db,0.,90.)),std::memory_order_relaxed);
    }
    // One model hop consumes 10 ms of microphone input. Keep the dry delay line
    // moving throughout the pause, and prime the neural stream before fading in.
    void processHop() {
        if(stage==Stage::fadeOut && !protectionMix.isSmoothing()) {
            stage=Stage::paused; retryHops=1000; consecutiveLate=0;
        }
        bool restart=false;
        if(stage==Stage::paused) {
            if(protection && --retryHops>0) return;
            stage=Stage::priming; remainingWarmup=warmupHops;
            active=requested; transitionHops=0; restart=true;
        }
        if(!protection) consecutiveLate=0;
        if(!protection && stage==Stage::fadeOut) fadeBack();
        const auto start=timing ? InferenceClock::now() : InferenceClock::time_point{};
        if(restart) models[active]->reset();
        if(transitionHops==warmupHops) {active=incoming; transitionHops=0;}
        render(active,result,wetBlock);
        if(requested!=active) {
            if(incoming!=requested) {incoming=requested; transitionHops=0;}
            render(incoming,nextResult,alternate); ++transitionHops;
        } else transitionHops=0;
        if(timing) {
            const auto elapsed=InferenceClock::now()-start;
            const auto us=std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count();
            if(us>monitor.peakUs.load(std::memory_order_relaxed)) monitor.peakUs.store(us,std::memory_order_relaxed);
            const bool late=elapsed>std::chrono::milliseconds(10);
            if(late) monitor.lateHops.fetch_add(1,std::memory_order_relaxed);
            consecutiveLate=protection && late ? std::min(consecutiveLate+1,3) : 0;
            if(consecutiveLate==3 && stage!=Stage::fadeOut) {
                const float current=protectionMix.getCurrentValue();
                protectionMix.reset(modelRate,.03);
                protectionMix.setCurrentAndTargetValue(current); protectionMix.setTargetValue(0.f);
                stage=Stage::fadeOut; monitor.recovering=true;
            }
        }
        if(stage==Stage::priming && --remainingWarmup==0) fadeBack();
        if(stage==Stage::fadeIn && !protectionMix.isSmoothing()) {
            stage=Stage::normal; monitor.recovering=false;
        }
    }
    void fadeBack() {
        const float current=protectionMix.getCurrentValue();
        protectionMix.reset(modelRate,.1);
        protectionMix.setCurrentAndTargetValue(current);
        protectionMix.setTargetValue(1.f); stage=Stage::fadeIn;
    }
    void render(int id,std::vector<float>& buffer,std::array<float,hop>& block) {
        buffer.clear(); models[id]->process(inputBlock.data(),hop,buffer);
        if(buffer.size()==hop) std::copy_n(buffer.data(),hop,block.data());
        else block.fill(0);
    }
    static constexpr int warmupHops=12;
    Networks& models;
    ProcessingMonitor& monitor;
    enum class Stage {normal,fadeOut,paused,priming,fadeIn};
    Stage stage=Stage::normal;
    int consecutiveLate=0,retryHops=0,remainingWarmup=0;
    bool protection=false,timing=false;
    juce::SmoothedValue<float> protectionMix;
    int active,requested=0,incoming=-1,transitionHops=0,index=0,phase=0;
    bool agc=false,draw=false,completeMeterHop=true;
    double sumSquares=0.,drySquares=0.,inputEnergy=0.,outputEnergy=0.,gain=1.,gainStep=0.;
    BreathEnvelope envelope;
    juce::SmoothedValue<float> recovery,mix,outputTrim,removedMix;
    std::array<float,ringSize> raw{},weights{};
    std::array<float,hop> inputBlock{},wetBlock{},alternate{};
    std::vector<float> result,nextResult;
};
