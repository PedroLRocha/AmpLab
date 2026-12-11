// Small DSP building blocks. All original code for AmpLab.
#pragma once
#include <cmath>
#include <vector>
#include <atomic>
#include <algorithm>

namespace dsp {

constexpr float kPi = 3.14159265358979f;

inline float dbToGain(float db) { return std::pow(10.0f, db / 20.0f); }
inline float clampf(float x, float a, float b) { return std::min(std::max(x, a), b); }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
inline float expMap(float t, float lo, float hi) { return lo * std::pow(hi / lo, t); }

struct Smoother {
    float y = 0.f, a = 0.999f;
    void setTime(float sr, float ms) { a = std::exp(-1.0f / (sr * ms * 0.001f)); }
    void reset(float v) { y = v; }
    inline float next(float target) { y = target + a * (y - target); return y; }
};

struct OnePoleLP {
    float a = 0.f, y = 0.f;
    void set(float sr, float f) { a = std::exp(-2.0f * kPi * std::min(f, 0.45f * sr) / sr); }
    inline float process(float x) { y = x + a * (y - x); return y; }
    void reset() { y = 0.f; }
};

struct OnePoleHP {
    OnePoleLP lp;
    void set(float sr, float f) { lp.set(sr, f); }
    inline float process(float x) { return x - lp.process(x); }
    void reset() { lp.reset(); }
};

// RBJ cookbook biquad, transposed direct form II
struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    inline float process(float x) {
        float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void reset() { z1 = z2 = 0; }
    void setNorm(double B0, double B1, double B2, double A0, double A1, double A2) {
        b0 = (float)(B0 / A0); b1 = (float)(B1 / A0); b2 = (float)(B2 / A0);
        a1 = (float)(A1 / A0); a2 = (float)(A2 / A0);
    }
    static double w0(float sr, float f) { return 2.0 * M_PI * std::min((double)f, 0.45 * sr) / sr; }
    void lowpass(float sr, float f, float q) {
        double w = w0(sr, f), c = std::cos(w), al = std::sin(w) / (2 * q);
        setNorm((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void highpass(float sr, float f, float q) {
        double w = w0(sr, f), c = std::cos(w), al = std::sin(w) / (2 * q);
        setNorm((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void peak(float sr, float f, float q, float db) {
        double A = std::pow(10.0, db / 40.0), w = w0(sr, f), c = std::cos(w), al = std::sin(w) / (2 * q);
        setNorm(1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    void lowShelf(float sr, float f, float db) {
        double A = std::pow(10.0, db / 40.0), w = w0(sr, f), c = std::cos(w), s = std::sin(w);
        double al = s / 2 * std::sqrt(2.0), sq = 2 * std::sqrt(A) * al;
        setNorm(A * ((A + 1) - (A - 1) * c + sq), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sq),
                (A + 1) + (A - 1) * c + sq, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sq);
    }
    void highShelf(float sr, float f, float db) {
        double A = std::pow(10.0, db / 40.0), w = w0(sr, f), c = std::cos(w), s = std::sin(w);
        double al = s / 2 * std::sqrt(2.0), sq = 2 * std::sqrt(A) * al;
        setNorm(A * ((A + 1) + (A - 1) * c + sq), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sq),
                (A + 1) - (A - 1) * c + sq, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sq);
    }
};

// ---- Waveshapers with first-order antiderivative anti-aliasing (ADAA) ----
inline double logcosh(double x) {
    double a = std::fabs(x);
    return a + std::log1p(std::exp(-2.0 * a)) - 0.6931471805599453;
}

// tanh with DC bias -> asymmetric, even harmonics (triode-like)
struct TanhShape {
    double b = 0, tb = 0;
    void setBias(double bias) { b = bias; tb = std::tanh(bias); }
    double f(double x) const { return std::tanh(x + b) - tb; }
    double F(double x) const { return logcosh(x + b) - x * tb; }
};

// hard clip (diodes / solid state)
struct HardShape {
    double f(double x) const { return x > 1 ? 1 : (x < -1 ? -1 : x); }
    double F(double x) const { double a = std::fabs(x); return a <= 1 ? 0.5 * x * x : a - 0.5; }
};

// soft clip that saturates earlier on the negative side (fuzz / diode asymmetry)
struct AsymShape {
    double k = 3;
    double f(double x) const { return x >= 0 ? std::tanh(x) : std::tanh(k * x) / k; }
    double F(double x) const { return x >= 0 ? logcosh(x) : logcosh(k * x) / (k * k); }
};

template <class S>
struct ADAA {
    S s;
    double x1 = 0, F1 = 0;
    void reset() { x1 = 0; F1 = s.F(0); }
    inline float process(float xf) {
        double x = xf, Fx = s.F(x), d = x - x1;
        double y = std::fabs(d) < 1e-5 ? s.f(0.5 * (x + x1)) : (Fx - F1) / d;
        x1 = x; F1 = Fx;
        return (float)y;
    }
};

// Passive 3-knob tone stack (bass / middle / treble), analog transfer function
// from published circuit analysis, discretised with the bilinear transform.
struct ToneStack {
    double C1 = 0, C2 = 0, C3 = 0, R1 = 0, R2 = 0, R3 = 0, R4 = 0;
    double b[4] = {0, 0, 0, 0}, a[4] = {1, 0, 0, 0}, z[3] = {0, 0, 0};
    int kind = -1;

    void setKind(int k) {
        if (k == kind) return;
        kind = k;
        if (k == 0) { // "American" style values
            C1 = 250e-12; C2 = 20e-9; C3 = 20e-9; R1 = 250e3; R2 = 1e6; R3 = 25e3; R4 = 56e3;
        } else {      // "British" style values
            C1 = 470e-12; C2 = 22e-9; C3 = 22e-9; R1 = 220e3; R2 = 1e6; R3 = 22e3; R4 = 33e3;
        }
    }

    void update(double fs, double treble, double middle, double bass) {
        double t = treble, m = middle, l = std::exp((bass - 1.0) * 3.4); // log-taper bass pot
        double b1 = t * C1 * R1 + m * C3 * R3 + l * (C1 * R2 + C2 * R2) + (C1 * R3 + C2 * R3);
        double b2 = t * (C1 * C2 * R1 * R4 + C1 * C3 * R1 * R4) - m * m * (C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3)
                  + m * (C1 * C3 * R1 * R3 + C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3)
                  + l * (C1 * C2 * R1 * R2 + C1 * C2 * R2 * R4 + C1 * C3 * R2 * R4)
                  + l * m * (C1 * C3 * R2 * R3 + C2 * C3 * R2 * R3)
                  + (C1 * C2 * R1 * R3 + C1 * C2 * R3 * R4 + C1 * C3 * R3 * R4);
        double b3 = l * m * (C1 * C2 * C3 * R1 * R2 * R3 + C1 * C2 * C3 * R2 * R3 * R4)
                  - m * m * (C1 * C2 * C3 * R1 * R3 * R3 + C1 * C2 * C3 * R3 * R3 * R4)
                  + m * (C1 * C2 * C3 * R1 * R3 * R3 + C1 * C2 * C3 * R3 * R3 * R4)
                  + t * C1 * C2 * C3 * R1 * R3 * R4 - t * m * C1 * C2 * C3 * R1 * R3 * R4
                  + t * l * C1 * C2 * C3 * R1 * R2 * R4;
        double a0 = 1;
        double a1 = (C1 * R1 + C1 * R3 + C2 * R3 + C2 * R4 + C3 * R4) + m * C3 * R3 + l * (C1 * R2 + C2 * R2);
        double a2 = m * (C1 * C3 * R1 * R3 - C2 * C3 * R3 * R4 + C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3)
                  + l * m * (C1 * C3 * R2 * R3 + C2 * C3 * R2 * R3)
                  - m * m * (C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3)
                  + l * (C1 * C2 * R2 * R4 + C1 * C2 * R1 * R2 + C1 * C3 * R2 * R4 + C2 * C3 * R2 * R4)
                  + (C1 * C2 * R1 * R4 + C1 * C3 * R1 * R4 + C1 * C2 * R3 * R4 + C1 * C2 * R1 * R3 + C1 * C3 * R3 * R4 + C2 * C3 * R3 * R4);
        double a3 = l * m * (C1 * C2 * C3 * R1 * R2 * R3 + C1 * C2 * C3 * R2 * R3 * R4)
                  - m * m * (C1 * C2 * C3 * R1 * R3 * R3 + C1 * C2 * C3 * R3 * R3 * R4)
                  + m * (C1 * C2 * C3 * R3 * R3 * R4 + C1 * C2 * C3 * R1 * R3 * R3 - C1 * C2 * C3 * R1 * R3 * R4)
                  + l * C1 * C2 * C3 * R1 * R2 * R4 + C1 * C2 * C3 * R1 * R3 * R4;

        // bilinear transform s = c (1 - z^-1) / (1 + z^-1)
        double c = 2.0 * fs;
        const double P0[4] = {1, 3, 3, 1}, P1[4] = {1, 1, -1, -1}, P2[4] = {1, -1, -1, 1}, P3[4] = {1, -3, 3, -1};
        double nb[4], na[4];
        for (int i = 0; i < 4; ++i) {
            nb[i] = b1 * c * P1[i] + b2 * c * c * P2[i] + b3 * c * c * c * P3[i];
            na[i] = a0 * P0[i] + a1 * c * P1[i] + a2 * c * c * P2[i] + a3 * c * c * c * P3[i];
        }
        for (int i = 0; i < 4; ++i) { b[i] = nb[i] / na[0]; a[i] = na[i] / na[0]; }
    }
    void reset() { z[0] = z[1] = z[2] = 0; }
    inline float process(float xf) {
        double x = xf, y = b[0] * x + z[0];
        z[0] = b[1] * x - a[1] * y + z[1];
        z[1] = b[2] * x - a[2] * y + z[2];
        z[2] = b[3] * x - a[3] * y;
        return (float)y;
    }
};

// fractional delay line
struct DelayLine {
    std::vector<float> buf;
    int w = 0, mask = 0;
    void allocate(int minSize) {
        int n = 1; while (n < minSize) n <<= 1;
        buf.assign(n, 0.f); mask = n - 1; w = 0;
    }
    void reset() { std::fill(buf.begin(), buf.end(), 0.f); w = 0; }
    inline void push(float x) { buf[w] = x; w = (w + 1) & mask; }
    inline float read(float delaySamples) const { // delay >= 1
        float rp = (float)w - delaySamples;
        while (rp < 0) rp += (float)(mask + 1);
        int i0 = (int)rp; float fr = rp - (float)i0;
        float s0 = buf[i0 & mask], s1 = buf[(i0 + 1) & mask];
        return s0 + (s1 - s0) * fr;
    }
    inline float readInt(int d) const { return buf[(w - d) & mask]; }
};

} // namespace dsp
