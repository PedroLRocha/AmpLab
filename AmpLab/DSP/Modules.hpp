// AmpLab processing modules. Original implementations based on general,
// publicly documented guitar-electronics and audio DSP techniques.
#pragma once
#include "DSPUtil.hpp"
#include <cstring>
#include <memory>
#if defined(__APPLE__)
#include <Accelerate/Accelerate.h>
#endif

namespace amp {
using namespace dsp;

enum ModuleType { kGate = 0, kComp, kOverdrive, kDistortion, kFuzz, kBoost, kAmp, kPower, kCab, kEQ, kChorus, kDelay, kReverb, kTremolo, kNumTypes };

struct Module {
    int type = 0, id = 0;
    float sr = 48000.f;
    std::atomic<float> params[16];
    std::atomic<bool> bypass{false};
    float mix = 1.f;          // bypass crossfade state (audio thread)
    float cache[16];

    Module() { for (auto &p : params) p.store(0.5f); for (auto &c : cache) c = -1.f; }
    virtual ~Module() {}
    virtual int numParams() const = 0;
    virtual void allocate() {}
    virtual void reset() {}
    virtual void update() {}
    virtual void run(float *b, int n) = 0;

    void prepare(float sampleRate) {
        sr = sampleRate;
        allocate();
        for (auto &c : cache) c = -1.f;
        reset();
    }
    void process(float *b, int n) {
        bool changed = false;
        for (int i = 0; i < numParams(); ++i) {
            float v = params[i].load(std::memory_order_relaxed);
            if (v != cache[i]) { cache[i] = v; changed = true; }
        }
        if (changed) update();
        run(b, n);
    }
    float P(int i) const { return cache[i]; }
    int step(int i, int n) const {
        int s = (int)std::lround(cache[i] * (n - 1));
        return std::min(std::max(s, 0), n - 1);
    }
    void setDefault(int i, float v) { params[i].store(v); }
};

// ---------------------------------------------------------------- Noise gate
struct Gate : Module {
    float env = 0, g = 0, thrOpen = 0, thrClose = 0, aEA = 0, aER = 0, aGA = 0, aGR = 0;
    bool open = false;
    Gate() { type = kGate; setDefault(0, 0.35f); setDefault(1, 0.3f); }
    int numParams() const override { return 2; }
    void reset() override { env = 0; g = 0; open = false; }
    void update() override {
        float thrDb = lerp(-80.f, -30.f, P(0));
        thrOpen = dbToGain(thrDb); thrClose = dbToGain(thrDb - 6.f);
        aEA = std::exp(-1.f / (sr * 0.0005f)); aER = std::exp(-1.f / (sr * 0.05f));
        aGA = std::exp(-1.f / (sr * 0.001f));
        aGR = std::exp(-1.f / (sr * expMap(P(1), 20.f, 500.f) * 0.001f));
    }
    void run(float *b, int n) override {
        for (int i = 0; i < n; ++i) {
            float a = std::fabs(b[i]);
            env = a > env ? a + aEA * (env - a) : a + aER * (env - a);
            if (!open && env > thrOpen) open = true; else if (open && env < thrClose) open = false;
            float t = open ? 1.f : 0.f, c = t > g ? aGA : aGR;
            g = t + c * (g - t);
            b[i] *= g;
        }
    }
};

// ---------------------------------------------------------------- Compressor
struct Comp : Module {
    float env = 0, thrDb = -20, ratio = 4, aA = 0, aR = 0, makeup = 1;
    Comp() { type = kComp; setDefault(0, 0.5f); setDefault(1, 0.3f); setDefault(2, 0.4f); }
    int numParams() const override { return 3; }
    void reset() override { env = 0; }
    void update() override {
        thrDb = lerp(-10.f, -45.f, P(0));
        aA = std::exp(-1.f / (sr * expMap(P(1), 1.f, 50.f) * 0.001f));
        aR = std::exp(-1.f / (sr * 0.15f));
        makeup = dbToGain(lerp(-6.f, 18.f, P(2)) + (-thrDb) * (1.f - 1.f / ratio) * 0.5f);
    }
    void run(float *b, int n) override {
        for (int i = 0; i < n; ++i) {
            float a = std::fabs(b[i]);
            env = a > env ? a + aA * (env - a) : a + aR * (env - a);
            float over = 20.f * std::log10(env + 1e-9f) - thrDb;
            float gr = over > 0 ? over * (1.f - 1.f / ratio) : 0.f;
            b[i] *= dbToGain(-gr) * makeup;
        }
    }
};

// ---------------------------------------------------------------- Overdrive (mid-hump, clean blend)
struct Overdrive : Module {
    Biquad inHP; OnePoleHP clipHP; OnePoleLP tone, tone2; ADAA<TanhShape> clip;
    Smoother dS, lS; float drive = 1, level = 1;
    Overdrive() { type = kOverdrive; setDefault(0, 0.5f); setDefault(1, 0.5f); setDefault(2, 0.5f); }
    int numParams() const override { return 3; }
    void reset() override { inHP.reset(); clipHP.reset(); tone.reset(); tone2.reset(); clip.reset(); dS.setTime(sr, 20); lS.setTime(sr, 20); dS.reset(0); lS.reset(0); }
    void update() override {
        inHP.highpass(sr, 80, 0.707f); clipHP.set(sr, 720);
        float f = expMap(P(1), 700.f, 6000.f); tone.set(sr, f); tone2.set(sr, f * 1.5f);
        drive = expMap(P(0), 2.f, 150.f); level = dbToGain(lerp(-30.f, 6.f, P(2)));
    }
    void run(float *b, int n) override {
        for (int i = 0; i < n; ++i) {
            float x = inHP.process(b[i]);
            float h = clipHP.process(x);
            float y = 0.5f * x + 0.6f * clip.process(h * dS.next(drive));
            y = tone2.process(tone.process(y));
            b[i] = y * lS.next(level) * 2.2f;
        }
    }
};

// ---------------------------------------------------------------- Distortion (bass / treble / dist / level)
struct Distortion : Module {
    Biquad inHP, preLP, postLP, lowS, highS, midDip; ADAA<AsymShape> trans; ADAA<HardShape> diode;
    Smoother dS, lS; float dist = 1, level = 1;
    Distortion() { type = kDistortion; for (int i = 0; i < 4; ++i) setDefault(i, 0.5f); trans.s.k = 1.6; }
    int numParams() const override { return 4; }
    void reset() override {
        inHP.reset(); preLP.reset(); postLP.reset(); lowS.reset(); highS.reset(); midDip.reset();
        trans.reset(); diode.reset(); dS.setTime(sr, 20); lS.setTime(sr, 20); dS.reset(0); lS.reset(0);
    }
    void update() override {
        inHP.highpass(sr, 40, 0.707f); preLP.lowpass(sr, 7000, 0.707f); postLP.lowpass(sr, 6500, 0.707f);
        lowS.lowShelf(sr, 120, lerp(-12.f, 12.f, P(0)));
        highS.highShelf(sr, 2500, lerp(-12.f, 12.f, P(1)));
        midDip.peak(sr, 500, 0.8f, -3.f);
        dist = expMap(P(2), 3.f, 300.f); level = dbToGain(lerp(-30.f, 6.f, P(3)));
    }
    void run(float *b, int n) override {
        for (int i = 0; i < n; ++i) {
            float x = inHP.process(b[i]);
            x = trans.process(x * 4.f) * 0.5f;
            x = preLP.process(x * dS.next(dist));
            x = diode.process(x);
            x = postLP.process(x);
            x = highS.process(lowS.process(midDip.process(x)));
            b[i] = x * 0.5f * lS.next(level);
        }
    }
};

// ---------------------------------------------------------------- Fuzz
struct Fuzz : Module {
    Biquad inHP, lp, hp; ADAA<AsymShape> clip; OnePoleHP dc; Smoother fS, lS; float fuzz = 10, tone = 0.5f, level = 1;
    Fuzz() { type = kFuzz; for (int i = 0; i < 3; ++i) setDefault(i, 0.5f); clip.s.k = 3.0; }
    int numParams() const override { return 3; }
    void reset() override { inHP.reset(); lp.reset(); hp.reset(); clip.reset(); dc.reset(); fS.setTime(sr, 20); lS.setTime(sr, 20); fS.reset(0); lS.reset(0); }
    void update() override {
        inHP.highpass(sr, 100, 0.707f); lp.lowpass(sr, 450, 0.707f); hp.highpass(sr, 1100, 0.707f); dc.set(sr, 15);
        fuzz = expMap(P(0), 10.f, 1000.f); tone = P(1); level = dbToGain(lerp(-30.f, 6.f, P(2)));
    }
    void run(float *b, int n) override {
        for (int i = 0; i < n; ++i) {
            float x = clip.process(inHP.process(b[i]) * fS.next(fuzz));
            x = dc.process(x);
            float l = lp.process(x), h = hp.process(x);
            b[i] = (l + (h - l) * tone) * 1.2f * lS.next(level);
        }
    }
};

// ---------------------------------------------------------------- Clean boost
struct Boost : Module {
    Biquad lowS, highS; ADAA<TanhShape> sat; Smoother gS; float gain = 1;
    Boost() { type = kBoost; setDefault(0, 0.4f); setDefault(1, 0.5f); }
    int numParams() const override { return 2; }
    void reset() override { lowS.reset(); highS.reset(); sat.reset(); gS.setTime(sr, 20); gS.reset(0); }
    void update() override {
        gain = dbToGain(lerp(0.f, 20.f, P(0)));
        float tilt = lerp(-6.f, 6.f, P(1));
        lowS.lowShelf(sr, 300, -tilt * 0.5f); highS.highShelf(sr, 1500, tilt);
    }
    void run(float *b, int n) override {
        for (int i = 0; i < n; ++i) {
            float x = highS.process(lowS.process(b[i])) * gS.next(gain);
            b[i] = sat.process(x * 0.7f) / 0.7f;
        }
    }
};

// ---------------------------------------------------------------- Preamp (3 voices + passive tone stack)
struct Amp : Module {
    Biquad inHP, bright, lp1, lp2, lp3, hp12, hp23; ADAA<TanhShape> st1, st2, st3; ToneStack ts;
    Smoother g1S, g2S, g3S, vS; float g1 = 1, g2 = 1, g3 = 1, vol = 1, makeup = 1; int voice = 1;
    Amp() {
        type = kAmp;
        for (int i = 0; i < 5; ++i) setDefault(i, 0.5f);
        setDefault(5, 0.5f); setDefault(6, 0.f);
        st1.s.setBias(0.25); st2.s.setBias(-0.2); st3.s.setBias(0.15);
    }
    int numParams() const override { return 7; }
    void reset() override {
        inHP.reset(); bright.reset(); lp1.reset(); lp2.reset(); lp3.reset(); hp12.reset(); hp23.reset();
        st1.reset(); st2.reset(); st3.reset(); ts.reset();
        for (Smoother *s : {&g1S, &g2S, &g3S, &vS}) { s->setTime(sr, 20); s->reset(0); }
    }
    void update() override {
        voice = step(5, 3);
        float t = P(0);
        const float Gmin[3] = {1.5f, 4.f, 10.f}, Gmax[3] = {40.f, 250.f, 900.f};
        float G = expMap(t, Gmin[voice], Gmax[voice]);
        if (voice < 2) { g1 = std::sqrt(G); g2 = std::sqrt(G); g3 = 0; }
        else { float c = std::cbrt(G); g1 = c * 1.2f; g2 = c; g3 = c; }
        inHP.highpass(sr, voice == 0 ? 30.f : (voice == 1 ? 60.f : 110.f), 0.707f);
        bright.highShelf(sr, 2200, P(6) > 0.5f ? 9.f * (1.f - 0.7f * t) : 0.f);
        lp1.lowpass(sr, 12000, 0.707f); lp2.lowpass(sr, voice == 2 ? 8000.f : 10000.f, 0.707f); lp3.lowpass(sr, 6500, 0.707f);
        hp12.highpass(sr, 25, 0.707f); hp23.highpass(sr, 160, 0.707f);
        ts.setKind(voice == 0 ? 0 : 1);
        ts.update(sr, P(3), P(2), P(1));
        vol = dbToGain(lerp(-24.f, 6.f, P(4)));
        makeup = dbToGain(voice == 0 ? 14.f : 12.f);
    }
    void run(float *b, int n) override {
        for (int i = 0; i < n; ++i) {
            float x = bright.process(inHP.process(b[i]));
            x = lp1.process(st1.process(x * g1S.next(g1)));
            x = hp12.process(x);
            x = lp2.process(st2.process(x * g2S.next(g2)));
            float gg3 = g3S.next(g3);
            if (voice == 2) x = lp3.process(st3.process(hp23.process(x) * gg3));
            b[i] = ts.process(x) * makeup * vS.next(vol);
        }
    }
};

// ---------------------------------------------------------------- Power amp (5 topologies)
struct Power : Module {
    Biquad pre, depthF, presF; ADAA<TanhShape> tube; ADAA<HardShape> ss; OnePoleHP dc;
    Smoother dS, lS; float env = 0, drive = 1, sag = 0, level = 1, comp = 1, aA = 0, aR = 0, headroom = 1; int kind = 1;
    Power() { type = kPower; setDefault(0, 0.25f); setDefault(1, 0.5f); setDefault(2, 0.3f); setDefault(3, 0.4f); setDefault(4, 0.4f); setDefault(5, 0.5f); }
    int numParams() const override { return 6; }
    void reset() override { pre.reset(); depthF.reset(); presF.reset(); tube.reset(); ss.reset(); dc.reset(); env = 0; dS.setTime(sr, 30); lS.setTime(sr, 20); dS.reset(0); lS.reset(0); }
    void update() override {
        kind = step(0, 5);
        switch (kind) {
            case 0: pre.lowpass(sr, 6500, 0.6f); tube.s.setBias(0.35); headroom = 0.9f; break;   // single-ended
            case 1: pre.lowShelf(sr, 150, 1.5f); tube.s.setBias(0.0); headroom = 1.2f; break;    // push-pull, big bottles
            case 2: pre.peak(sr, 800, 0.7f, 2.5f); tube.s.setBias(0.0); headroom = 0.9f; break;  // push-pull, mid-forward
            case 3: pre.highShelf(sr, 2000, 3.f); tube.s.setBias(0.05); headroom = 0.7f; break;  // push-pull, small bottles
            default: pre.peak(sr, 1000, 0.7f, 0.f); headroom = 1.0f; break;                      // solid state
        }
        tube.F1 = tube.s.F(tube.x1);
        depthF.peak(sr, 90, 0.8f, P(4) * 10.f);
        presF.highShelf(sr, 2500, lerp(-3.f, 9.f, P(3)));
        drive = expMap(P(1), 0.5f, 10.f) / headroom;
        sag = P(2);
        level = dbToGain(lerp(-24.f, 12.f, P(5)));
        comp = 0.7f / std::tanh(drive * 0.5f);
        dc.set(sr, 10);
        aA = std::exp(-1.f / (sr * 0.01f)); aR = std::exp(-1.f / (sr * 0.2f));
    }
    void run(float *b, int n) override {
        for (int i = 0; i < n; ++i) {
            float x = presF.process(depthF.process(pre.process(b[i])));
            float a = std::fabs(x);
            env = a > env ? a + aA * (env - a) : a + aR * (env - a);
            float d = dS.next(drive) / (1.f + sag * 3.f * env);
            float y = kind == 4 ? ss.process(x * d) : tube.process(x * d);
            b[i] = dc.process(y) * comp * lS.next(level);
        }
    }
};

// ---------------------------------------------------------------- Cabinet (built-in voicings or impulse response)
struct Cab : Module {
    static const int kMaxIR = 1024;
    Biquad f[6], lc, hc; float level = 1; int kind = 2; bool useIR = false;
    float rir[kMaxIR]; int irLen = 0; std::vector<float> hist; int hpos = 0;
    Cab() { type = kCab; setDefault(0, 2.f / 3.f); setDefault(1, 0.4f); setDefault(2, 0.2f); setDefault(3, 0.7f); setDefault(4, 0.5f); std::memset(rir, 0, sizeof(rir)); }
    int numParams() const override { return 5; }
    void allocate() override { hist.assign(2 * kMaxIR, 0.f); hpos = 0; }
    void reset() override { for (auto &q : f) q.reset(); lc.reset(); hc.reset(); std::fill(hist.begin(), hist.end(), 0.f); hpos = 0; }
    void update() override {
        kind = step(0, 4);
        useIR = (kind == 3 && irLen > 0);
        int k = (kind == 3 && irLen == 0) ? 2 : kind;
        float mic = P(1), lpMul = 1.25f - 0.5f * mic, pk3 = 4.f - 8.f * mic;
        if (k == 0) {        // 1x12 open back
            f[0].highpass(sr, 90, 0.7f); f[1].peak(sr, 120, 1.0f, 2.f); f[2].peak(sr, 2500, 1.2f, 3.f);
            f[3].peak(sr, 3000, 1.5f, pk3); f[4].lowpass(sr, 5500 * lpMul, 0.707f); f[5].lowpass(sr, 5500 * lpMul, 0.707f);
        } else if (k == 1) { // 2x12 combo
            f[0].highpass(sr, 80, 0.7f); f[1].peak(sr, 110, 1.0f, 3.f); f[2].peak(sr, 1800, 1.2f, 2.f);
            f[3].peak(sr, 3000, 1.5f, pk3); f[4].lowpass(sr, 5000 * lpMul, 0.707f); f[5].lowpass(sr, 5000 * lpMul, 0.707f);
        } else {             // 4x12 closed back
            f[0].highpass(sr, 70, 0.7f); f[1].peak(sr, 100, 0.9f, 5.f); f[2].peak(sr, 400, 1.0f, -3.f);
            f[3].peak(sr, 2800, 1.5f, pk3 + 2.f); f[4].lowpass(sr, 4500 * lpMul, 0.707f); f[5].lowpass(sr, 4500 * lpMul, 0.707f);
        }
        lc.highpass(sr, expMap(P(2), 20.f, 200.f), 0.707f);
        hc.lowpass(sr, expMap(P(3), 3000.f, 12000.f), 0.707f);
        level = dbToGain(lerp(-12.f, 12.f, P(4)));
    }
    inline float convolve(float x) {
        hist[hpos] = x; hist[hpos + kMaxIR] = x;
        const float *win = &hist[hpos + 1];
        int start = kMaxIR - irLen;
        float y;
#if defined(__APPLE__)
        vDSP_dotpr(win + start, 1, rir + start, 1, &y, (vDSP_Length)irLen);
#else
        float s0 = 0, s1 = 0, s2 = 0, s3 = 0; int j = start;
        for (; j + 3 < kMaxIR; j += 4) { s0 += win[j] * rir[j]; s1 += win[j + 1] * rir[j + 1]; s2 += win[j + 2] * rir[j + 2]; s3 += win[j + 3] * rir[j + 3]; }
        for (; j < kMaxIR; ++j) s0 += win[j] * rir[j];
        y = s0 + s1 + s2 + s3;
#endif
        hpos = (hpos + 1) % kMaxIR;
        return y;
    }
    void run(float *b, int n) override {
        for (int i = 0; i < n; ++i) {
            float x = b[i];
            if (useIR) x = convolve(x);
            else for (auto &q : f) x = q.process(x);
            b[i] = hc.process(lc.process(x)) * level;
        }
    }
    // Prepare reversed, resampled, normalised IR into out[kMaxIR]; returns length
    static int prepareIR(const float *h, int len, double irSr, double sr, float *out) {
        std::memset(out, 0, sizeof(float) * kMaxIR);
        if (len <= 0 || irSr <= 0) return 0;
        int L = (int)std::min<double>(kMaxIR, std::floor(len * sr / irSr));
        if (L < 8) return 0;
        std::vector<float> tmp(L);
        for (int i = 0; i < L; ++i) {
            double pos = i * irSr / sr; int i0 = (int)pos; double fr = pos - i0;
            float s0 = h[std::min(i0, len - 1)], s1 = h[std::min(i0 + 1, len - 1)];
            tmp[i] = (float)(s0 + (s1 - s0) * fr);
        }
        int fade = std::min(64, L / 4);
        for (int i = 0; i < fade; ++i) tmp[L - 1 - i] *= (float)i / fade;
        double e = 0; for (float v : tmp) e += (double)v * v;
        float norm = e > 0 ? (float)(0.7 / std::sqrt(e)) : 0.f;
        for (int k = 0; k < L; ++k) out[kMaxIR - 1 - k] = tmp[k] * norm;
        return L;
    }
};

// ---------------------------------------------------------------- 6-band graphic EQ
struct EQ : Module {
    Biquad band[6]; float level = 1;
    EQ() { type = kEQ; for (int i = 0; i < 7; ++i) setDefault(i, 0.5f); }
    int numParams() const override { return 7; }
    void reset() override { for (auto &q : band) q.reset(); }
    void update() override {
        const float fr[6] = {100, 200, 400, 800, 1600, 3200};
        for (int i = 0; i < 6; ++i) band[i].peak(sr, fr[i], 1.1f, lerp(-12.f, 12.f, P(i)));
        level = dbToGain(lerp(-12.f, 12.f, P(6)));
    }
    void run(float *b, int n) override {
        for (int i = 0; i < n; ++i) { float x = b[i]; for (auto &q : band) x = q.process(x); b[i] = x * level; }
    }
};

// ---------------------------------------------------------------- Chorus
struct Chorus : Module {
    DelayLine dl; float phase = 0, inc = 0, depth = 0, mix = 0.5f;
    Chorus() { type = kChorus; setDefault(0, 0.3f); setDefault(1, 0.5f); setDefault(2, 0.5f); }
    int numParams() const override { return 3; }
    void allocate() override { dl.allocate((int)(sr * 0.05f)); }
    void reset() override { dl.reset(); phase = 0; }
    void update() override { inc = 2.f * kPi * expMap(P(0), 0.1f, 5.f) / sr; depth = P(1) * 0.008f * sr; mix = P(2); }
    void run(float *b, int n) override {
        float base = 0.012f * sr;
        for (int i = 0; i < n; ++i) {
            dl.push(b[i]);
            phase += inc; if (phase > 2.f * kPi) phase -= 2.f * kPi;
            float wet = dl.read(base + depth * (0.5f + 0.5f * std::sin(phase)));
            b[i] = b[i] * (1.f - 0.5f * mix) + wet * mix;
        }
    }
};

// ---------------------------------------------------------------- Delay
struct Delay : Module {
    DelayLine dl; OnePoleLP fbLP; Smoother tS; float time = 0, fb = 0, mix = 0;
    Delay() { type = kDelay; setDefault(0, 0.55f); setDefault(1, 0.35f); setDefault(2, 0.3f); setDefault(3, 0.6f); }
    int numParams() const override { return 4; }
    void allocate() override { dl.allocate((int)(sr * 1.3f) + 4); }
    void reset() override { dl.reset(); fbLP.reset(); tS.setTime(sr, 150); tS.reset(expMap(P(0) < 0 ? 0.5f : P(0), 0.04f, 1.2f) * sr); }
    void update() override {
        time = expMap(P(0), 0.04f, 1.2f) * sr; fb = P(1) * 0.95f; mix = P(2);
        fbLP.set(sr, expMap(P(3), 1000.f, 12000.f));
        if (tS.y <= 0.f) tS.reset(time);
    }
    void run(float *b, int n) override {
        for (int i = 0; i < n; ++i) {
            float d = std::max(1.f, tS.next(time));
            float wet = dl.read(d);
            float in = b[i] + fbLP.process(wet) * fb;
            dl.push(clampf(in, -2.f, 2.f));
            b[i] = b[i] + wet * mix;
        }
    }
};

// ---------------------------------------------------------------- Reverb (Schroeder/Moorer comb + allpass network)
struct Reverb : Module {
    struct Comb { std::vector<float> buf; int idx = 0; float store = 0; };
    struct AP { std::vector<float> buf; int idx = 0; };
    Comb combs[8]; AP aps[4]; DelayLine pre; float fb = 0.8f, damp = 0.2f, mix = 0.3f; int preD = 1;
    Reverb() { type = kReverb; setDefault(0, 0.5f); setDefault(1, 0.5f); setDefault(2, 0.25f); setDefault(3, 0.2f); }
    int numParams() const override { return 4; }
    void allocate() override {
        const int ct[8] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617}, at[4] = {556, 441, 341, 225};
        float s = sr / 44100.f;
        for (int i = 0; i < 8; ++i) combs[i].buf.assign((size_t)(ct[i] * s), 0.f);
        for (int i = 0; i < 4; ++i) aps[i].buf.assign((size_t)(at[i] * s), 0.f);
        pre.allocate((int)(sr * 0.11f));
    }
    void reset() override {
        for (auto &c : combs) { std::fill(c.buf.begin(), c.buf.end(), 0.f); c.idx = 0; c.store = 0; }
        for (auto &a : aps) { std::fill(a.buf.begin(), a.buf.end(), 0.f); a.idx = 0; }
        pre.reset();
    }
    void update() override {
        fb = lerp(0.70f, 0.97f, P(0)); damp = lerp(0.6f, 0.05f, P(1)); mix = P(2);
        preD = std::max(1, (int)(P(3) * 0.1f * sr));
    }
    void run(float *b, int n) override {
        for (int i = 0; i < n; ++i) {
            pre.push(b[i]);
            float in = pre.readInt(preD) * 0.03f, out = 0;
            for (auto &c : combs) {
                float y = c.buf[c.idx];
                c.store = y * (1.f - damp) + c.store * damp;
                c.buf[c.idx] = in + c.store * fb;
                if (++c.idx >= (int)c.buf.size()) c.idx = 0;
                out += y;
            }
            for (auto &a : aps) {
                float bo = a.buf[a.idx];
                a.buf[a.idx] = out + bo * 0.5f;
                out = bo - out;
                if (++a.idx >= (int)a.buf.size()) a.idx = 0;
            }
            b[i] = b[i] * (1.f - 0.3f * mix) + out * mix * 2.5f;
        }
    }
};

// ---------------------------------------------------------------- Tremolo
struct Tremolo : Module {
    float phase = 0, inc = 0, depth = 0.5f, shape = 0;
    Tremolo() { type = kTremolo; setDefault(0, 0.4f); setDefault(1, 0.5f); setDefault(2, 0.f); }
    int numParams() const override { return 3; }
    void reset() override { phase = 0; }
    void update() override { inc = 2.f * kPi * expMap(P(0), 1.f, 12.f) / sr; depth = P(1); shape = P(2); }
    void run(float *b, int n) override {
        float k = 1.f + shape * 9.f, nk = std::tanh(k);
        for (int i = 0; i < n; ++i) {
            phase += inc; if (phase > 2.f * kPi) phase -= 2.f * kPi;
            float l = std::tanh(k * std::sin(phase)) / nk;      // -1..1, squarer with shape
            b[i] *= 1.f - depth * (0.5f + 0.5f * l);
        }
    }
};

inline Module *createModule(int type) {
    switch (type) {
        case kGate: return new Gate();
        case kComp: return new Comp();
        case kOverdrive: return new Overdrive();
        case kDistortion: return new Distortion();
        case kFuzz: return new Fuzz();
        case kBoost: return new Boost();
        case kAmp: return new Amp();
        case kPower: return new Power();
        case kCab: return new Cab();
        case kEQ: return new EQ();
        case kChorus: return new Chorus();
        case kDelay: return new Delay();
        case kReverb: return new Reverb();
        case kTremolo: return new Tremolo();
        default: return nullptr;
    }
}

} // namespace amp
