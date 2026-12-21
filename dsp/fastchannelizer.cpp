#include "dsp/fastchannelizer.h"
#include <cmath>
#include <cstring>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static double besselI0(double x)
{
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 50; k++) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
        if (term < 1e-12 * sum) break;
    }
    return sum;
}

FastChannelizer::FastChannelizer(double fsIn) : fs(fsIn)
{
    // bins of ~47 Hz: 16384 points at 768 kHz, 4096 at 192 kHz
    N = 1024;
    while (fs / N > 50.0 && N < (1 << 18)) N <<= 1;
    V = N / 4;                          // filter length up to V+1 taps
    L = N - V;
    fwd = kiss_fft_alloc(N, 0, nullptr, nullptr);
    inbuf.assign(N, cpx_typef(0, 0));
    fill = 0;
    X.resize(N);
}

FastChannelizer::~FastChannelizer()
{
    kiss_fft_free(fwd);
    for (auto &c : ch) kiss_fft_free(c.inv);
}

bool FastChannelizer::supports(int decim) const
{
    return decim >= 2 && (decim & (decim - 1)) == 0 && (N / decim) >= 16 &&
           (V % decim) == 0 && (L % decim) == 0;
}

int FastChannelizer::addChannel(double centreHz, int decim)
{
    Channel c;
    c.decim = decim;
    c.M = N / decim;
    double binw = fs / N;
    c.k0 = (int)std::lround(centreHz / binw);
    c.resid = centreHz - c.k0 * binw;
    double fout = fs / decim;
    c.fineStep = -2.0 * M_PI * c.resid / fout;
    // the bin shift restarts at every hop; keep the mixer phase continuous
    c.blockStep = -2.0 * M_PI * (double)c.k0 * (double)L / (double)N;
    c.blockStep = std::fmod(c.blockStep, 2.0 * M_PI);

    // Kaiser low-pass, 80 dB, stop band starts at fout/2 (no aliasing into the output)
    const int taps = V + 1;
    const double A = 80.0, beta = 0.1102 * (A - 8.7);
    double tw = (A - 7.95) / (14.36 * (taps - 1)) * fs;          // transition width (Hz)
    double fc = 0.5 * fout - 0.5 * tw;                            // -6 dB point
    std::vector<double> h(taps);
    double sum = 0, mid = (taps - 1) / 2.0, i0b = besselI0(beta);
    for (int n = 0; n < taps; n++) {
        double x = n - mid;
        double s = (x == 0) ? 2.0 * fc / fs : std::sin(2.0 * M_PI * fc / fs * x) / (M_PI * x);
        double r = 2.0 * n / (taps - 1) - 1.0;
        double w = besselI0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / i0b;
        h[n] = s * w;
        sum += h[n];
    }
    // N-point response, keep the M bins around DC in IFFT order, include 1/N scaling
    std::vector<cpx_typef> hin(N, 0), hout(N);
    for (int n = 0; n < taps; n++) hin[n] = cpx_typef((float)(h[n] / sum), 0);
    kiss_fft_cfg tmp = kiss_fft_alloc(N, 0, nullptr, nullptr);
    kiss_fft(tmp, (kiss_fft_cpx *)hin.data(), (kiss_fft_cpx *)hout.data());
    kiss_fft_free(tmp);
    c.H.resize(c.M);
    for (int j = -c.M / 2; j < c.M / 2; j++)
        c.H[(j + c.M) % c.M] = hout[(j + N) % N] / (float)N;

    c.inv = kiss_fft_alloc(c.M, 1, nullptr, nullptr);
    c.work.resize(c.M);
    // prime the output so pop() never runs dry (adds one hop of latency)
    c.fifo.assign(L / decim, cpx_typef(0, 0));
    ch.push_back(std::move(c));
    return (int)ch.size() - 1;
}

void FastChannelizer::process(const cpx_typef *in, size_t n)
{
    while (n > 0) {
        size_t take = std::min(n, (size_t)L - fill);
        std::memcpy(&inbuf[V + fill], in, take * sizeof(cpx_typef));
        fill += take; in += take; n -= take;
        if (fill == (size_t)L) {
            runHop();
            std::memmove(&inbuf[0], &inbuf[L], V * sizeof(cpx_typef));
            fill = 0;
        }
    }
}

void FastChannelizer::runHop()
{
    kiss_fft(fwd, (const kiss_fft_cpx *)inbuf.data(), (kiss_fft_cpx *)X.data());
    for (auto &c : ch) {
        const int M = c.M, half = M / 2;
        cpx_typef *w = c.work.data();
        const cpx_typef *H = c.H.data();
        // bins k0-M/2 .. k0+M/2-1 -> IFFT order
        for (int j = -half; j < half; j++) {
            int src = c.k0 + j;
            src %= N; if (src < 0) src += N;
            int dst = j < 0 ? j + M : j;
            w[dst] = X[src] * H[dst];
        }
        kiss_fft(c.inv, (const kiss_fft_cpx *)w, (kiss_fft_cpx *)w);
        // overlap-save: first V/decim outputs are invalid
        const int skip = V / c.decim, keep = L / c.decim;
        if (c.head > 0 && c.head * 2 > c.fifo.size()) {
            c.fifo.erase(c.fifo.begin(), c.fifo.begin() + c.head);
            c.head = 0;
        }
        size_t base = c.fifo.size();
        c.fifo.resize(base + keep);
        cpx_typef *o = &c.fifo[base];
        double ph = c.blockPhase + c.finePhase;
        // rotate by the block phase and the residual-frequency mixer (recursive, renormalised per hop)
        cpx_typef rot((float)std::cos(ph), (float)std::sin(ph));
        const cpx_typef step((float)std::cos(c.fineStep), (float)std::sin(c.fineStep));
        for (int i = 0; i < keep; i++) {
            o[i] = w[skip + i] * rot;
            rot *= step;
        }
        c.finePhase = std::fmod(c.finePhase + keep * c.fineStep, 2.0 * M_PI);
        c.blockPhase = std::fmod(c.blockPhase + c.blockStep, 2.0 * M_PI);
    }
}

bool FastChannelizer::pop(int id, cpx_typef *out, size_t n)
{
    Channel &c = ch[id];
    if (c.fifo.size() - c.head < n) return false;
    std::memcpy(out, &c.fifo[c.head], n * sizeof(cpx_typef));
    c.head += n;
    return true;
}
