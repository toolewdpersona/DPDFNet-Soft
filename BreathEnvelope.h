#pragma once
#include <algorithm>
#include <array>
#include <cmath>

// All time constants and the band-pass refer to the model clock (48 kHz).
class BreathEnvelope {
public:
    static constexpr int frame = 240;
    void push(float x) {
        double y = x;
        for (size_t i = 0; i < filters.size(); ++i) {
            const auto& c = filters[i];
            auto& s = filterState[i];
            const double out = c[0] * y + s[0];
            s[0] = c[1] * y - c[3] * out + s[1];
            s[1] = c[2] * y - c[4] * out;
            y = out;
        }
        bandEnergy += y*y;
        energy += double(x)*x;
        peak = std::max(peak, std::abs(double(x)));
        if (++count != frame) return;
        history[next] = {bandEnergy/frame, energy/frame, peak};
        next = (next+1)%history.size();
        filled = std::min(filled+1,history.size());
        previous = current;
        if (filled == history.size()) {
            std::array<double,12> band {};
            double total=0, sumBand=0, maxPeak=0;
            for (size_t i=0; i<history.size(); ++i) {
                band[i]=history[i].band;
                sumBand+=band[i];
                total+=history[i].power;
                maxPeak=std::max(maxPeak,history[i].peak);
            }
            std::sort(band.begin(),band.end());
            // Linear 25th percentile of twelve values (index 2.75).
            const double stationary=db((.25*band[2]+.75*band[3]+eps)/(band.back()+eps));
            const double crest=db((maxPeak*maxPeak+eps)/(total/filled+eps));
            const double target=ramp(stationary,-17,-7)*ramp(-crest,-21,-12)*ramp(db(sumBand/filled+eps),-65,-49);
            current+=(target-current)*(target>current ? .30 : .75);
        }
        count=0; bandEnergy=energy=peak=0;
    }
    float weight(int offset) const { return float(.45*(previous+(current-previous)*offset/frame)); }
private:
    static constexpr double eps=1.e-15;
    static double db(double power) { return 10*std::log10(power); }
    static double ramp(double value,double lo,double hi) { return std::clamp((value-lo)/(hi-lo),0.,1.); }
    // Fourth order Butterworth band-pass, 3 to 11 kHz, second order sections.
    static constexpr std::array<std::array<double,5>,4> filters {{
        {.026077721701092287,.05215544340218457,.026077721701092287,-.5263828100715268,.2321343032750908},
        {1,2,1,-1.269989751683012,.4783758510547275},
        {1,-2,1,-.257108399102898,.609608895336749},
        {1,-2,1,-1.6767289343618401,.8237459248958051}
    }};
    struct Summary { double band=0,power=0,peak=0; };
    std::array<std::array<double,2>,4> filterState {};
    std::array<Summary,12> history {};
    size_t next=0,filled=0;
    int count=0;
    double bandEnergy=0,energy=0,peak=0,current=0,previous=0;
};
