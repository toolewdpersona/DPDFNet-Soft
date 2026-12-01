#pragma once
#include <juce_core/juce_core.h>

// Streaming band-limited conversion. The clock stays relative to the newest
// input sample and also supports fractional host rates.
class RateConverter {
public:
    void prepare(double from, double to) {
        const double ratio = from / to;
        if (!table.empty() && ratio == step) {
            reset();
            return;
        }
        step = ratio;
        const double cutoff = .96 * std::min(1.0, to / from);
        radius = int(std::ceil(12.0 / cutoff));
        taps = radius * 2 + 2;
        history.resize(taps);
        table.resize((phases + 1) * taps);
        for (int p = 0; p <= phases; ++p) {
            double total = 0;
            auto* row = table.data() + p * taps;
            for (int j = 0; j < taps; ++j) {
                const double x = j - radius - double(p) / phases;
                const double angle = juce::MathConstants<double>::pi * x;
                const double win = std::abs(x) < radius ? .5 + .5 * std::cos(angle / radius) : 0.;
                row[j] = float(win * (x == 0 ? cutoff : std::sin(angle * cutoff) / angle));
                total += row[j];
            }
            for (int j = 0; j < taps; ++j) row[j] = float(row[j] / total);
        }
        reset();
    }
    void reset() { std::fill(history.begin(), history.end(), 0.f); head = 0; next = 0.; }
    int delay() const { return radius; }
    template<class Emit> void push(float sample, Emit emit) {
        if (--head < 0) head = taps - 1;
        history[head] = sample;
        while (next <= 0.) {
            const int phase = std::clamp(int(std::lround(-next * phases)), 0, phases);
            const auto* row = table.data() + phase * taps;
            float y = 0;
            const int split = taps - head;
            for (int j = 0; j < split; ++j) y += row[j] * history[head + j];
            for (int j = split; j < taps; ++j) y += row[j] * history[j - split];
            emit(y);
            next += step;
        }
        next -= 1.;
    }
private:
    static constexpr int phases = 256;
    int radius{}, taps{}, head{};
    double step{}, next{};
    std::vector<float> history, table;
};
