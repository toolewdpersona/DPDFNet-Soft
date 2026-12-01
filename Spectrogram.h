#pragma once
#include <juce_dsp/juce_dsp.h>
#include <array>

// The callback only copies samples. FFTs, colour mapping and scrolling run on the UI thread.
class SpectrumFeed {
public:
    static constexpr int length = 1024;
    struct Frame { std::array<float,length> before{}, after{}; };
    void push(float before,float after) {
        scratch.before[offset]=before; scratch.after[offset]=after;
        if (++offset!=length) return;
        offset=0;
        if (auto slot=fifo.write(1); slot.blockSize1) frames[slot.startIndex1]=scratch;
    }
    bool pop(Frame& frame) {
        auto slot=fifo.read(1);
        if (!slot.blockSize1) return false;
        frame=frames[slot.startIndex1]; return true;
    }
    std::atomic<bool> visible{false};
private:
    std::array<Frame,16> frames{};
    Frame scratch{};
    int offset=0;
    juce::AbstractFifo fifo{16};
};

class SpectrumView final : public juce::Component, public juce::SettableTooltipClient {
public:
    SpectrumView(juce::Colour background,juce::Colour border,juce::Colour ink,
                 juce::Colour muted,juce::Colour accent) : frameColour(border),textColour(ink),axisColour(muted) {
        for(int i=0;i<=rows;++i)
            bandEdges[i]=juce::jlimit(1,511,juce::roundToInt(100.*std::pow(160.,double(i)/rows)*1024/48000));
        const std::array stops{background,background.interpolatedWith(accent,.32f),
                               accent,accent.interpolatedWith(juce::Colours::white,.62f),juce::Colours::white};
        for(size_t i=0;i<palette.size();++i) {
            const float step=4.f*float(i)/float(palette.size()-1);
            const int j=std::min(3,int(step));
            palette[i]=stops[j].interpolatedWith(stops[j+1],step-j);
        }
        for(auto* image:{&top,&bottom}) image->clear(image->getBounds(),background);
    }
    void setEnglish(bool value) {english=value; repaint();}
    void advance(SpectrumFeed& feed) {
        SpectrumFeed::Frame samples;
        int count=0;
        while(count++<15 && feed.pop(samples)) {
            column(samples.before,top); column(samples.after,bottom);
            cursor=(cursor+1)%columns;
        }
        if(count>1) repaint();
    }
    void paint(juce::Graphics& g) override {
        auto area=getLocalBounds(); const int h=(getHeight()-8)/2;
        draw(g,area.removeFromTop(h),top,juce::String::fromUTF8(english ? "Input" : "Вход"));
        area.removeFromTop(8); draw(g,area,bottom,juce::String::fromUTF8(english ? "Output" : "Выход"));
    }
private:
    bool english=false;
    static constexpr int columns=280, rows=58;
    const juce::Colour frameColour,textColour,axisColour;
    std::array<juce::Colour,256> palette;
    std::array<int,rows+1> bandEdges{};
    void column(const std::array<float,1024>& data,juce::Image& image) {
        std::array<float,2048> spectrum{};
        std::copy(data.begin(),data.end(),spectrum.begin());
        window.multiplyWithWindowingTable(spectrum.data(),1024);
        fft.performFrequencyOnlyForwardTransform(spectrum.data(),true);
        juce::Image::BitmapData pixels(image,juce::Image::BitmapData::readWrite);
        for(int row=0;row<rows;++row) {
            const int first=bandEdges[row],last=bandEdges[row+1];
            float magnitude=*std::max_element(spectrum.begin()+first,spectrum.begin()+last+1)/512.f;
            // A common, fixed scale keeps quiet input visible without making muted output look loud.
            const auto db=juce::Decibels::gainToDecibels(magnitude,-106.f);
            const float v=juce::jlimit(0.f,1.f,(db+106.f)/88.f);
            pixels.setPixelColour(cursor,rows-1-row,palette[size_t(juce::roundToInt(v*255.f))]);
        }
    }
    void draw(juce::Graphics& g,juce::Rectangle<int> rect,const juce::Image& img,const juce::String& name) {
        g.setColour(textColour); g.setFont(13.f);
        g.drawText(name,rect.removeFromLeft(46),juce::Justification::centredLeft);
        auto axis=rect.removeFromRight(49).withTrimmedLeft(6);
        g.setColour(axisColour); g.setFont(11.f);
        g.drawText(juce::String::fromUTF8(english ? "16 kHz" : "16 кГц"),axis,juce::Justification::topLeft);
        g.drawText(juce::String::fromUTF8(english ? "100 Hz" : "100 Гц"),axis,juce::Justification::bottomLeft);
        const auto bounds=rect.toFloat().reduced(.5f);
        const float midY=rect.getBottom()-rect.getHeight()*float(std::log(10.)/std::log(160.));
        {
            juce::Graphics::ScopedSaveState state(g);
            juce::Path cutout;cutout.addRoundedRectangle(bounds,5.f);
            g.reduceClipRegion(cutout);
            const int seam=rect.getX()+juce::roundToInt(rect.getWidth()*(columns-cursor)/float(columns));
            g.setColour(juce::Colours::white);
            g.drawImage(img,rect.getX(),rect.getY(),seam-rect.getX(),rect.getHeight(),cursor,0,columns-cursor,rows);
            if(cursor) g.drawImage(img,seam,rect.getY(),rect.getRight()-seam,rect.getHeight(),0,0,cursor,rows);
            g.setColour(axisColour.withAlpha(.12f));
            g.drawHorizontalLine(juce::roundToInt(midY),float(rect.getX()),float(rect.getRight()));
        }
        g.setColour(frameColour.withAlpha(.72f));g.drawRoundedRectangle(bounds,5.f,1.f);
        g.setColour(axisColour);
        g.drawText(juce::String::fromUTF8(english ? "1 kHz" : "1 кГц"),axis.withY(juce::roundToInt(midY)-7).withHeight(14),juce::Justification::centredLeft);
    }
    int cursor=0;
    juce::dsp::FFT fft{10};
    juce::dsp::WindowingFunction<float> window{1024,juce::dsp::WindowingFunction<float>::hann};
    juce::Image top{juce::Image::RGB,columns,rows,true}, bottom{juce::Image::RGB,columns,rows,true};
};
