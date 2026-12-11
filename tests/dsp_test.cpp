// Desktop test for the AmpLab engine: g++ -O2 -std=c++17 -I../AmpLab/DSP ../AmpLab/DSP/Engine.cpp dsp_test.cpp
#include "Engine.h"
#include "DSPUtil.hpp"
#include <cstdio>
#include <cmath>
#include <vector>
#include <chrono>
#include <complex>

static int failures = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL: %s\n", msg); ++failures; } else printf("ok:   %s\n", msg); } while (0)

// plucked-string-ish test signal: decaying sawtooth notes
static std::vector<float> guitar(float sr, float secs, float amp = 0.3f) {
    std::vector<float> s((size_t)(sr * secs));
    const float notes[4] = {82.4f, 110.f, 146.8f, 196.f};
    for (size_t i = 0; i < s.size(); ++i) {
        float t = i / sr; int k = (int)(t / 0.5f) % 4; float tn = std::fmod(t, 0.5f);
        float ph = std::fmod(tn * notes[k], 1.f);
        s[i] = amp * (2 * ph - 1) * std::exp(-tn * 4.f);
    }
    return s;
}

static double rms(const std::vector<float> &v, size_t a = 0) { double s = 0; for (size_t i = a; i < v.size(); ++i) s += v[i] * v[i]; return std::sqrt(s / (v.size() - a)); }

static std::vector<float> run(AmpEngine *e, const std::vector<float> &in, int block = 128) {
    std::vector<float> out(in.size());
    for (size_t i = 0; i + block <= in.size(); i += block) amp_process(e, &in[i], &out[i], block);
    return out;
}

static double toneStackDb(int kind, double f, double t, double m, double l) {
    dsp::ToneStack ts; ts.setKind(kind); ts.update(48000, t, m, l);
    std::complex<double> z = std::polar(1.0, -2 * M_PI * f / 48000), num = 0, den = 0, zp = 1;
    for (int i = 0; i < 4; ++i) { num += ts.b[i] * zp; den += ts.a[i] * zp; zp *= z; }
    return 20 * std::log10(std::abs(num / den));
}

int main() {
    const float sr = 48000;
    // ---- tone stack sanity
    for (int k = 0; k < 2; ++k) {
        double lo = toneStackDb(k, 100, .5, .5, .5), mid = toneStackDb(k, 500, .5, .5, .5), hi = toneStackDb(k, 3000, .5, .5, .5);
        printf("tonestack %d @ noon: 100Hz %.1f dB, 500Hz %.1f dB, 3k %.1f dB\n", k, lo, mid, hi);
        CHECK(mid < lo && mid < hi, "tone stack has mid scoop at noon");
        CHECK(toneStackDb(k, 80, .5, .5, 1) > toneStackDb(k, 80, .5, .5, 0) + 4, "bass knob raises lows");
        CHECK(toneStackDb(k, 4000, 1, .5, .5) > toneStackDb(k, 4000, 0, .5, .5) + 6, "treble knob raises highs");
        CHECK(toneStackDb(k, 600, .5, 1, .5) > toneStackDb(k, 600, .5, 0, .5) + 3, "middle knob raises mids");
        CHECK(lo < 3 && hi < 3, "tone stack is passive (no gain)");
    }

    AmpEngine *e = amp_create(sr, 4096);
    auto in = guitar(sr, 4);
    printf("input rms %.3f\n", rms(in));

    // ---- each module alone: stable, finite, sensible level
    const char *names[14] = {"gate", "comp", "overdrive", "distortion", "fuzz", "boost", "amp", "power", "cab", "eq", "chorus", "delay", "reverb", "tremolo"};
    for (int t = 0; t < 14; ++t) {
        amp_clear_chain(e);
        int id = amp_add_module(e, t);
        auto out = run(e, in);
        double r = rms(out, out.size() / 4);
        bool finite = true; for (float v : out) if (!std::isfinite(v)) finite = false;
        char msg[128]; snprintf(msg, sizeof msg, "%-10s rms %.3f finite & in range", names[t], r);
        CHECK(finite && r > 0.01 && r < 0.9, msg);
        // sweep every parameter to extremes
        for (int p = 0; p < 7; ++p) { amp_set_param(e, id, p, 1.f); }
        out = run(e, in); finite = true; for (float v : out) if (!std::isfinite(v)) finite = false;
        snprintf(msg, sizeof msg, "%-10s stable with all params at max", names[t]);
        CHECK(finite, msg);
        for (int p = 0; p < 7; ++p) { amp_set_param(e, id, p, 0.f); }
        out = run(e, in); finite = true; for (float v : out) if (!std::isfinite(v)) finite = false;
        snprintf(msg, sizeof msg, "%-10s stable with all params at min", names[t]);
        CHECK(finite, msg);
    }

    // ---- amp voices and power types levels
    for (int v = 0; v < 3; ++v) for (float g : {0.f, 0.5f, 1.f}) {
        amp_clear_chain(e); int a = amp_add_module(e, 6); int p = amp_add_module(e, 7); int c = amp_add_module(e, 8); (void)p; (void)c;
        amp_set_param(e, a, 5, v / 2.f); amp_set_param(e, a, 0, g);
        auto out = run(e, in); printf("  amp voice %d gain %.1f -> full rig rms %.3f\n", v, g, rms(out, out.size() / 4));
    }
    for (int k = 0; k < 5; ++k) {
        amp_clear_chain(e); amp_add_module(e, 6); int p = amp_add_module(e, 7); amp_add_module(e, 8);
        amp_set_param(e, p, 0, k / 4.f);
        auto out = run(e, in); printf("  power type %d -> rms %.3f\n", k, rms(out, out.size() / 4));
    }

    // ---- IR convolution: delta IR should pass signal
    {
        amp_clear_chain(e); int c = amp_add_module(e, 8);
        std::vector<float> ir(2000, 0.f); ir[0] = 1.f; ir[10] = 0.5f;
        int L = amp_load_ir(e, c, ir.data(), (int)ir.size(), 44100);
        amp_set_param(e, c, 0, 1.f); amp_set_param(e, c, 2, 0.f); amp_set_param(e, c, 3, 1.f);
        auto out = run(e, in);
        printf("  IR len %d, out rms %.3f\n", L, rms(out, out.size() / 4));
        CHECK(L == 1024 && rms(out, out.size() / 4) > 0.03, "IR loads and convolves");
    }

    // ---- bypass
    {
        amp_clear_chain(e); int d = amp_add_module(e, 3); amp_set_bypass(e, d, 1);
        run(e, in); auto out = run(e, in);
        double diff = 0; for (size_t i = 0; i < in.size() - 256; ++i) diff = std::max(diff, (double)std::fabs(out[i] - in[i]));
        CHECK(diff < 1e-5, "bypassed module is transparent");
    }

    // ---- looper
    {
        amp_clear_chain(e);
        std::vector<float> blk(128, 0.1f), out(128);
        amp_looper_command(e, AMP_LOOPCMD_REC);
        for (int i = 0; i < 375; ++i) amp_process(e, blk.data(), out.data(), 128); // 1 s
        amp_looper_command(e, AMP_LOOPCMD_REC);
        amp_process(e, blk.data(), out.data(), 128);
        printf("  looper state %d len %.2fs\n", amp_looper_state(e), amp_looper_length(e));
        CHECK(amp_looper_state(e) == AMP_LOOP_PLAYING && std::fabs(amp_looper_length(e) - 1.0f) < 0.01f, "looper records 1 s loop");
        std::vector<float> zero(128, 0.f);
        for (int i = 0; i < 100; ++i) amp_process(e, zero.data(), out.data(), 128);
        CHECK(std::fabs(out[64] - 0.1f) < 1e-3, "looper plays recorded audio");
        amp_looper_command(e, AMP_LOOPCMD_PLAY); amp_process(e, zero.data(), out.data(), 128);
        CHECK(amp_looper_state(e) == AMP_LOOP_STOPPED && std::fabs(out[64]) < 1e-6, "looper stops");
        amp_looper_command(e, AMP_LOOPCMD_CLEAR); amp_process(e, zero.data(), out.data(), 128);
        CHECK(amp_looper_state(e) == AMP_LOOP_EMPTY, "looper clears");
    }

    // ---- tuner
    for (float f : {82.41f, 110.f, 196.f, 329.63f}) {
        amp_clear_chain(e);
        std::vector<float> s(4096), out(4096);
        for (int i = 0; i < 4096; ++i) { float ph = std::fmod(i * f / sr, 1.f); s[i] = 0.3f * ((2 * ph - 1) * 0.6f + std::sin(2 * M_PI * ph) * 0.4f); }
        for (int i = 0; i < 4096; i += 128) amp_process(e, &s[i], &out[i], 128);
        float det = amp_tuner_detect(e);
        char msg[96]; snprintf(msg, sizeof msg, "tuner %.2f Hz -> %.2f Hz", f, det);
        CHECK(std::fabs(1200 * std::log2(det / f)) < 3, msg);
    }

    // ---- CPU: heavy rig, 10 s of audio
    {
        amp_clear_chain(e);
        int ids[] = {amp_add_module(e, 0), amp_add_module(e, 3), amp_add_module(e, 6), amp_add_module(e, 7), amp_add_module(e, 8),
                     amp_add_module(e, 9), amp_add_module(e, 10), amp_add_module(e, 11), amp_add_module(e, 12)};
        amp_set_param(e, ids[2], 5, 1.f);
        std::vector<float> ir(1024, 0.f); for (int i = 0; i < 1024; ++i) ir[i] = std::exp(-i / 100.f) * std::sin(i * 0.3f);
        amp_load_ir(e, ids[4], ir.data(), 1024, sr); amp_set_param(e, ids[4], 0, 1.f);
        auto sig = guitar(sr, 10);
        auto t0 = std::chrono::steady_clock::now();
        auto out = run(e, sig);
        double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        printf("  full rig with 1024-tap IR: %.1f%% of one desktop core (A9 likely ~5-10x slower)\n", el / 10.0 * 100);
        double pk = 0; for (float v : out) pk = std::max(pk, (double)std::fabs(v));
        printf("  full rig output rms %.3f peak %.3f\n", rms(out, out.size() / 4), pk);
    }
    amp_destroy(e);
    printf(failures ? "\n%d FAILURES\n" : "\nALL TESTS PASSED\n", failures);
    return failures ? 1 : 0;
}
