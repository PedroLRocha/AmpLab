// AmpLab engine: signal chain, looper, tuner, levels.
#include "Engine.h"
#include "Modules.hpp"
#include <thread>
#include <cstring>

using namespace amp;
using namespace dsp;

namespace {

struct SpinLock {
    std::atomic_flag f = ATOMIC_FLAG_INIT;
    void lock() { while (f.test_and_set(std::memory_order_acquire)) std::this_thread::yield(); }
    bool tryLock() { return !f.test_and_set(std::memory_order_acquire); }
    void unlock() { f.clear(std::memory_order_release); }
};

struct Looper {
    std::vector<float> buf;
    int len = 0, pos = 0, maxLen = 0;
    float sr = 48000;
    std::atomic<int> state{AMP_LOOP_EMPTY};
    std::atomic<int> pending{-1};
    std::atomic<float> level{1.f};
    std::atomic<float> posFrac{0.f}, lenSec{0.f};

    void prepare(float sampleRate) {
        sr = sampleRate; maxLen = (int)(sr * 60.f);
        buf.assign((size_t)maxLen, 0.f);
        len = pos = 0; state = AMP_LOOP_EMPTY; posFrac = 0; lenSec = 0;
    }
    void closeLoop() {
        len = pos; pos = 0;
        if (len < (int)(sr * 0.1f)) { len = 0; state = AMP_LOOP_EMPTY; return; }
        int f = std::min(256, len / 4);           // short fades to avoid a click at the loop point
        for (int i = 0; i < f; ++i) { float g = (float)i / f; buf[i] *= g; buf[len - 1 - i] *= g; }
        state = AMP_LOOP_PLAYING;
    }
    void command(int cmd) {
        int s = state.load();
        if (cmd == AMP_LOOPCMD_CLEAR) { state = AMP_LOOP_EMPTY; len = pos = 0; return; }
        if (cmd == AMP_LOOPCMD_REC) {
            if (s == AMP_LOOP_EMPTY) { pos = 0; state = AMP_LOOP_RECORDING; }
            else if (s == AMP_LOOP_RECORDING) closeLoop();
            else if (s == AMP_LOOP_PLAYING) state = AMP_LOOP_OVERDUBBING;
            else if (s == AMP_LOOP_OVERDUBBING) state = AMP_LOOP_PLAYING;
            else if (s == AMP_LOOP_STOPPED) { pos = 0; state = AMP_LOOP_OVERDUBBING; }
        } else if (cmd == AMP_LOOPCMD_PLAY) {
            if (s == AMP_LOOP_RECORDING) closeLoop();
            else if (s == AMP_LOOP_PLAYING || s == AMP_LOOP_OVERDUBBING) state = AMP_LOOP_STOPPED;
            else if (s == AMP_LOOP_STOPPED) { pos = 0; state = AMP_LOOP_PLAYING; }
        }
    }
    void process(float *io, int n) {
        int c = pending.exchange(-1);
        if (c >= 0) command(c);
        float lv = level.load(std::memory_order_relaxed);
        for (int i = 0; i < n; ++i) {
            int s = state.load(std::memory_order_relaxed);
            float x = io[i];
            if (s == AMP_LOOP_RECORDING) {
                buf[pos++] = x;
                if (pos >= maxLen) closeLoop();
            } else if (s == AMP_LOOP_PLAYING) {
                io[i] = x + buf[pos] * lv;
                if (++pos >= len) pos = 0;
            } else if (s == AMP_LOOP_OVERDUBBING) {
                io[i] = x + buf[pos] * lv;
                buf[pos] = clampf(buf[pos] + x, -4.f, 4.f);
                if (++pos >= len) pos = 0;
            }
        }
        int s = state.load();
        if (s == AMP_LOOP_RECORDING) { posFrac = 0; lenSec = pos / sr; }
        else if (len > 0 && s != AMP_LOOP_EMPTY) { posFrac = (float)pos / len; lenSec = len / sr; }
        else { posFrac = 0; lenSec = 0; }
    }
};

} // namespace

struct AmpEngine {
    float sr = 48000.f;
    int maxFrames = 4096;
    std::vector<Module *> chain;
    Module *byId[128] = {nullptr};
    SpinLock lock;
    std::vector<float> work, dry;
    std::atomic<float> inGain{1.f}, outGain{1.f};
    Smoother inS, outS;
    std::atomic<float> inPeak{0.f}, outPeak{0.f};
    std::atomic<int> outMute{0};
    Looper looper;
    static const int kRing = 8192;
    float ring[kRing];
    std::atomic<int> ringW{0};
    bool needsReset = false;
};

static void resetAll(AmpEngine *e) { for (Module *m : e->chain) m->reset(); }

extern "C" {

AmpEngine *amp_create(double sampleRate, int maxFrames) {
    AmpEngine *e = new AmpEngine();
    e->maxFrames = std::max(64, maxFrames);
    e->work.assign(e->maxFrames, 0.f);
    e->dry.assign(e->maxFrames, 0.f);
    std::memset(e->ring, 0, sizeof(e->ring));
    amp_set_sample_rate(e, sampleRate);
    return e;
}

void amp_destroy(AmpEngine *e) {
    if (!e) return;
    amp_clear_chain(e);
    delete e;
}

void amp_set_sample_rate(AmpEngine *e, double sampleRate) {
    e->lock.lock();
    e->sr = (float)sampleRate;
    e->inS.setTime(e->sr, 20); e->outS.setTime(e->sr, 20);
    e->inS.reset(e->inGain.load()); e->outS.reset(e->outGain.load());
    for (Module *m : e->chain) m->prepare(e->sr);
    e->looper.prepare(e->sr);
    e->lock.unlock();
}

double amp_get_sample_rate(AmpEngine *e) { return e->sr; }

void amp_process(AmpEngine *e, const float *in, float *out, int n) {
    if (n > e->maxFrames) { std::memset(out, 0, sizeof(float) * n); return; }
    float *b = e->work.data();
    float ig = e->inGain.load(std::memory_order_relaxed), pk = 0;
    int w = e->ringW.load(std::memory_order_relaxed);
    for (int i = 0; i < n; ++i) {
        float x = in[i] * e->inS.next(ig);
        b[i] = x;
        e->ring[(w + i) & (AmpEngine::kRing - 1)] = x;
        pk = std::max(pk, std::fabs(x));
    }
    e->ringW.store((w + n) & (AmpEngine::kRing - 1), std::memory_order_release);
    if (pk > e->inPeak.load(std::memory_order_relaxed)) e->inPeak.store(pk, std::memory_order_relaxed);

    if (!e->lock.tryLock()) { std::memset(out, 0, sizeof(float) * n); return; }
    if (e->needsReset) { resetAll(e); e->needsReset = false; }
    float step = 1.f / (0.01f * e->sr);
    for (Module *m : e->chain) {
        bool byp = m->bypass.load(std::memory_order_relaxed);
        float target = byp ? 0.f : 1.f;
        if (byp && m->mix <= 0.f) continue;
        if (!byp && m->mix >= 1.f) { m->process(b, n); continue; }
        std::memcpy(e->dry.data(), b, sizeof(float) * n);
        m->process(b, n);
        for (int i = 0; i < n; ++i) {
            m->mix += (target > m->mix) ? step : -step;
            m->mix = clampf(m->mix, 0.f, 1.f);
            b[i] = e->dry[i] + (b[i] - e->dry[i]) * m->mix;
        }
    }
    e->lock.unlock();

    e->looper.process(b, n);

    float og = e->outGain.load(std::memory_order_relaxed), opk = 0;
    bool mute = e->outMute.load(std::memory_order_relaxed) != 0;
    bool bad = false;
    for (int i = 0; i < n; ++i) {
        float y = b[i] * e->outS.next(og);
        if (!std::isfinite(y)) { y = 0; bad = true; }
        y = clampf(y, -1.f, 1.f);
        opk = std::max(opk, std::fabs(y));
        out[i] = mute ? 0.f : y;
    }
    if (bad) e->needsReset = true;
    if (opk > e->outPeak.load(std::memory_order_relaxed)) e->outPeak.store(opk, std::memory_order_relaxed);
}

int amp_add_module(AmpEngine *e, int type) {
    Module *m = createModule(type);
    if (!m) return 0;
    int id = 0;
    for (int i = 1; i < 128; ++i) if (!e->byId[i]) { id = i; break; }
    if (!id) { delete m; return 0; }
    m->id = id;
    m->prepare(e->sr);
    e->lock.lock();
    e->chain.push_back(m);
    e->lock.unlock();
    e->byId[id] = m;
    return id;
}

void amp_remove_module(AmpEngine *e, int id) {
    if (id <= 0 || id >= 128 || !e->byId[id]) return;
    Module *m = e->byId[id];
    e->lock.lock();
    e->chain.erase(std::remove(e->chain.begin(), e->chain.end(), m), e->chain.end());
    e->lock.unlock();
    e->byId[id] = nullptr;
    delete m;
}

void amp_move_module(AmpEngine *e, int id, int newIndex) {
    if (id <= 0 || id >= 128 || !e->byId[id]) return;
    Module *m = e->byId[id];
    e->lock.lock();
    auto &c = e->chain;
    c.erase(std::remove(c.begin(), c.end(), m), c.end());
    newIndex = std::max(0, std::min(newIndex, (int)c.size()));
    c.insert(c.begin() + newIndex, m);
    e->lock.unlock();
}

void amp_clear_chain(AmpEngine *e) {
    std::vector<Module *> old;
    e->lock.lock();
    old.swap(e->chain);
    e->lock.unlock();
    for (Module *m : old) delete m;
    for (auto &p : e->byId) p = nullptr;
}

void amp_set_param(AmpEngine *e, int id, int param, float v) {
    if (id <= 0 || id >= 128 || !e->byId[id]) return;
    Module *m = e->byId[id];
    if (param < 0 || param >= m->numParams()) return;
    m->params[param].store(clampf(v, 0.f, 1.f), std::memory_order_relaxed);
}

void amp_set_bypass(AmpEngine *e, int id, int bypass) {
    if (id <= 0 || id >= 128 || !e->byId[id]) return;
    e->byId[id]->bypass.store(bypass != 0);
}

int amp_load_ir(AmpEngine *e, int id, const float *samples, int length, double irSr) {
    if (id <= 0 || id >= 128 || !e->byId[id] || e->byId[id]->type != kCab) return 0;
    Cab *cab = static_cast<Cab *>(e->byId[id]);
    float tmp[Cab::kMaxIR];
    int L = Cab::prepareIR(samples, length, irSr, e->sr, tmp);
    e->lock.lock();
    std::memcpy(cab->rir, tmp, sizeof(tmp));
    cab->irLen = L;
    cab->cache[0] = -1.f;   // force update() so the IR gets picked up
    e->lock.unlock();
    return L;
}

int amp_cab_has_ir(AmpEngine *e, int id) {
    if (id <= 0 || id >= 128 || !e->byId[id] || e->byId[id]->type != kCab) return 0;
    return static_cast<Cab *>(e->byId[id])->irLen > 0;
}

void amp_set_input_gain(AmpEngine *e, float g) { e->inGain.store(g); }
void amp_set_output_gain(AmpEngine *e, float g) { e->outGain.store(g); }
float amp_take_input_peak(AmpEngine *e) { return e->inPeak.exchange(0.f); }
float amp_take_output_peak(AmpEngine *e) { return e->outPeak.exchange(0.f); }

void amp_looper_command(AmpEngine *e, int cmd) { e->looper.pending.store(cmd); }
int amp_looper_state(AmpEngine *e) { return e->looper.state.load(); }
float amp_looper_position(AmpEngine *e) { return e->looper.posFrac.load(); }
float amp_looper_length(AmpEngine *e) { return e->looper.lenSec.load(); }
void amp_looper_set_level(AmpEngine *e, float g) { e->looper.level.store(g); }
void amp_set_output_mute(AmpEngine *e, int mute) { e->outMute.store(mute); }

// YIN pitch detection on the latest input samples
float amp_tuner_detect(AmpEngine *e) {
    const int N = 2048, W = N / 2;
    std::vector<float> x(N);
    int w = e->ringW.load(std::memory_order_acquire);
    double rms = 0;
    for (int i = 0; i < N; ++i) {
        x[i] = e->ring[(w - N + i) & (AmpEngine::kRing - 1)];
        rms += (double)x[i] * x[i];
    }
    rms = std::sqrt(rms / N);
    if (rms < 0.002) return 0.f;
    float sr = e->sr;
    int tauMin = std::max(2, (int)(sr / 1100.f)), tauMax = std::min(W - 2, (int)(sr / 55.f));
    std::vector<float> d(tauMax + 2, 0.f);
    for (int tau = 1; tau <= tauMax + 1; ++tau) {
        double s = 0;
        for (int j = 0; j < W; ++j) { float df = x[j] - x[j + tau]; s += df * df; }
        d[tau] = (float)s;
    }
    d[0] = 1.f;
    double run = 0;
    for (int tau = 1; tau <= tauMax + 1; ++tau) { run += d[tau]; d[tau] = run > 0 ? (float)(d[tau] * tau / run) : 1.f; }
    int best = -1;
    for (int tau = tauMin; tau <= tauMax; ++tau) {
        if (d[tau] < 0.12f) {
            while (tau + 1 <= tauMax && d[tau + 1] < d[tau]) ++tau;
            best = tau; break;
        }
    }
    if (best < 0) {
        float mn = 1e9f;
        for (int tau = tauMin; tau <= tauMax; ++tau) if (d[tau] < mn) { mn = d[tau]; best = tau; }
        if (mn > 0.3f) return 0.f;
    }
    float t = (float)best;
    if (best > 1 && best < tauMax + 1) {
        float a = d[best - 1], b = d[best], c = d[best + 1], den = a - 2 * b + c;
        if (std::fabs(den) > 1e-9f) t += 0.5f * (a - c) / den;
    }
    return sr / t;
}

} // extern "C"
