#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>

// One audio writer and one UI reader. Keep peaks between repaints, including short transients.
class LevelFeed {
public:
    struct Reading { std::array<float,2> channel{}, rms{}; };
    void capture(const juce::AudioBuffer<float>& buffer) noexcept {
        for (int ch=0;ch<std::min(2,buffer.getNumChannels());++ch) {
            const float* samples=buffer.getReadPointer(ch);
            float peak=0;
            double energy=0;
            const int count=buffer.getNumSamples();
            if(count==0) return;
            for (int i=0;i<count;++i) {
                const float sample=samples[i];
                if (!std::isfinite(sample)) continue;
                peak=std::max(peak,std::abs(sample));
                energy+=double(sample)*sample;
            }
            const float rms=float(std::sqrt(energy/count));
            publish(ch,peak,rms);
            if (buffer.getNumChannels()==1) publish(1,peak,rms);
        }
    }
    Reading take() noexcept {
        Reading result;
        for(size_t ch=0;ch<2;++ch) {
            result.channel[ch]=peaks[ch].exchange(-1.f,std::memory_order_relaxed);
            result.rms[ch]=levels[ch].load(std::memory_order_relaxed);
        }
        return result;
    }
private:
    static_assert(std::atomic<float>::is_always_lock_free);
    // Negative means no audio callback. A callback carrying silence publishes zero.
    std::array<std::atomic<float>,2> peaks{{-1.f,-1.f}};
    std::array<std::atomic<float>,2> levels{};
    void publish(int ch,float value,float rms) noexcept {
        levels[size_t(ch)].store(rms,std::memory_order_relaxed);
        auto& target=peaks[size_t(ch)];
        float old=target.load(std::memory_order_relaxed);
        while (value>old && !target.compare_exchange_weak(old,value,std::memory_order_relaxed)) {}
    }
};

class OutputMeter final : public juce::Component, public juce::SettableTooltipClient {
public:
    static constexpr int height=52;
    explicit OutputMeter(juce::Colour secondary) : muted(secondary) {}
    void clear() {
        bars.fill(-60.f); heldDb.fill(-60.f); rmsDb.fill(-60.f); lastSignal.fill(0); heldSince.fill(0); lastUpdate=0; repaint();
    }
    void advance(LevelFeed::Reading output) {
        const double now=juce::Time::getMillisecondCounterHiRes();
        const double elapsed=lastUpdate>0 ? std::max(0.,now-lastUpdate) : 0.;
        const float release=float(1.-std::exp(-elapsed/130.));
        const float integration=float(std::min(1.,.99*elapsed/300.));
        lastUpdate=now;
        bool dirty=false;
        for(size_t ch=0;ch<2;++ch) {
            float target=juce::jlimit(-60.f,0.f,juce::Decibels::gainToDecibels(output.channel[ch],-60.f));
            float& db=bars[ch];
            const auto next=target>=db || db-target<.05f ? target : db+(target-db)*release;
            dirty |= db!=next;
            db=next;
            const float previous=heldDb[ch];
            if(output.channel[ch]>=0.f) {
                lastSignal[ch]=now;
                if(target>=previous || now-heldSince[ch]>20000.) {
                    heldDb[ch]=target;
                    heldSince[ch]=now;
                }
            } else if(now-lastSignal[ch]>500.) {
                heldDb[ch]=-60.f;
            }
            dirty |= heldDb[ch]!=previous;
            const float rmsTarget=now-lastSignal[ch]>150. ? -60.f :
                juce::jlimit(-60.f,0.f,juce::Decibels::gainToDecibels(output.rms[ch],-60.f));
            const float smoothed=now-lastSignal[ch]>500. || std::abs(rmsTarget-rmsDb[ch])<.05f
                ? rmsTarget : rmsDb[ch]+(rmsTarget-rmsDb[ch])*integration;
            dirty |= rmsDb[ch]!=smoothed;
            rmsDb[ch]=smoothed;
        }
        if(dirty) repaint();
    }
    void paint(juce::Graphics& g) override {
        constexpr int x=14;
        const int width=getWidth()-2*x;
        auto pos=[&](float db){return x+(db+60.f)*width/60.f;};
        for(size_t ch=0;ch<bars.size();++ch) {
            const float top=5.f+float(ch)*12.f;
            for(const auto& band:bands) {
                const float left=pos(band.low), right=pos(band.high);
                const juce::Colour colour{band.rgb};
                g.setColour(colour.withAlpha(.26f));
                g.fillRect(left,top,right-left,9.f);
                const float end=pos(juce::jlimit(band.low,band.high,bars[ch]));
                g.setColour(colour);
                if(end>left) g.fillRect(left,top,end-left,9.f);
            }
            if(heldDb[ch]>-60.f) {
                const auto& band=heldDb[ch]>=bands[2].low ? bands[2] : heldDb[ch]>=bands[1].low ? bands[1] : bands[0];
                g.setColour(juce::Colour{band.rgb});
                g.fillRect(std::max(float(x),pos(heldDb[ch])-3.f),top,3.f,9.f);
            }
            if(rmsDb[ch]>-60.f) {
                g.setColour(juce::Colour{0xff151515});
                g.fillRect(std::max(float(x),pos(rmsDb[ch])-3.f),top+1.f,3.f,7.f);
            }
        }
        g.setColour(muted); g.setFont(14.f);
        for(int tick=-60;tick<=0;tick+=6) {
            const int px=juce::roundToInt(pos(float(tick)));
            g.drawVerticalLine(px,28.f,32.f);
            g.drawText(juce::String(tick),px-14,32,28,16,juce::Justification::centred);
        }
    }
private:
    struct Band { float low, high; juce::uint32 rgb; };
    static constexpr std::array<Band,3> bands{{
        {-60.f,-20.f,0xff4cd26b},{-20.f,-9.f,0xfff3ce48},{-9.f,0.f,0xfff06460}}};
    juce::Colour muted;
    std::array<float,2> bars{-60.f,-60.f};
    std::array<float,2> heldDb{-60.f,-60.f};
    std::array<float,2> rmsDb{-60.f,-60.f};
    std::array<double,2> lastSignal{}, heldSince{};
    double lastUpdate=0;
};
