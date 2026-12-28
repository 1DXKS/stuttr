#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

struct Settings { bool engaged; int div, feel, mode; float gate, smoothMs, repeat, mix, lowCut, highCut; unsigned steps; };

class StutterEngine {
public:
    void prepare(double rate) {
        sr = rate; size = int(sr * 10.0); // 1/2 con puntillo hasta 20 BPM
        for (auto& r : ring) r.assign(size_t(size), 0.0f);
        write = 0; gate = act = 0; freePpq = 0; step = 0;
        for (int c = 0; c < 2; ++c) { hp[c].reset(); lp[c].reset(); }
    }
    // ppq < 0: transporte detenido, se usa un reloj interno
    int process(juce::AudioBuffer<float>& io, const Settings& s, double bpm, double ppq) {
        const double quarters[] = { 2.0, 1.0, 0.5, 0.25, 0.125 };
        const double feels[] = { 1.0, 2.0 / 3.0, 1.5 };
        const double len = quarters[s.div] * feels[s.feel];       // en negras
        const double inc = juce::jlimit(20.0, 400.0, bpm) / (60.0 * sr);
        const int L = juce::jlimit(32, size - 2, int(len / inc)); // en muestras
        if (ppq >= 0) freePpq = ppq;
        const float fade = float(juce::jmax(1.0f, s.smoothMs) * 0.001 * sr);
        const float slew = 1.0f / fade;
        const float edge = juce::jmin(fade, float(L) * 0.25f);
        const float rep = s.mode == 0 ? 0.0f : s.repeat;
        const bool useHp = s.lowCut > 21.0f, useLp = s.highCut < 19900.0f;
        const int chans = juce::jmin(2, io.getNumChannels());
        for (int c = 0; c < 2; ++c) {
            hp[c].setCoefficients(juce::IIRCoefficients::makeHighPass(sr, s.lowCut));
            lp[c].setCoefficients(juce::IIRCoefficients::makeLowPass(sr, juce::jmin(sr * 0.45, double(s.highCut))));
        }
        for (int i = 0; i < io.getNumSamples(); ++i) {
            const double grid = freePpq / len;
            const double whole = std::floor(grid);
            const float phase = float(grid - whole);
            step = int(((long long) whole % 16 + 16) % 16);
            if (s.engaged && act <= 0.0f) end = write;            // congela el buffer
            const bool record = ! s.engaged && act <= 0.0f;

            const bool open = ((s.steps >> step) & 1u) && (s.gate >= 0.999f || phase < s.gate);
            gate = ramp(gate, open ? 1.0f : 0.0f, slew);
            act = ramp(act, s.engaged ? 1.0f : 0.0f, slew);

            float loopPhase = phase;
            if (s.mode == 2) {
                if (step >= 12) loopPhase = float(std::fmod(phase * 2.0, 1.0)); // acelera al final
                else if (step & 1) loopPhase = 1.0f - phase;                    // reversa
            }
            const float pos = loopPhase * float(L - 1);
            const float win = shape(juce::jlimit(0.0f, 1.0f, juce::jmin(pos, float(L - 1) - pos) / edge));

            for (int c = 0; c < chans; ++c) {
                float* d = io.getWritePointer(c);
                const float in = d[i];
                if (record) ring[c][size_t(write)] = in;
                float wet = in;
                if (act > 0.0f) {
                    double p = double(end - L) + pos; while (p < 0) p += size;
                    const int a = int(p) % size; const float f = float(p - std::floor(p));
                    const float looped = ring[c][size_t(a)] * (1 - f) + ring[c][size_t((a + 1) % size)] * f;
                    wet = in + rep * (looped * win - in);
                }
                // los filtros corren siempre para no arrancar "en frío"
                const float h = hp[c].processSingleSampleRaw(wet); if (useHp) wet = h;
                const float l = lp[c].processSingleSampleRaw(wet); if (useLp) wet = l;
                d[i] = in + shape(act) * s.mix * (wet * shape(gate) - in);
            }
            if (record) write = (write + 1) % size;
            freePpq += inc;
        }
        return step;
    }
private:
    static float ramp(float v, float target, float d) { return target > v ? juce::jmin(target, v + d) : juce::jmax(target, v - d); }
    static float shape(float x) { return x * x * (3.0f - 2.0f * x); }
    double sr = 44100, freePpq = 0;
    int size = 0, write = 0, end = 0, step = 0;
    float gate = 0, act = 0;
    std::vector<float> ring[2];
    juce::IIRFilter hp[2], lp[2];
};
