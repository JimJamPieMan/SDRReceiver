#ifndef FASTCHANNELIZER_H
#define FASTCHANNELIZER_H

// Frequency-domain (overlap-save) channelizer.
//
// One forward FFT of the main VFO stream is shared by every sub VFO. Each sub VFO
// then takes only the bins around its own frequency, applies its low-pass filter
// in the frequency domain and runs a small inverse FFT that directly produces the
// decimated output. This replaces a full-rate mixer + half-band decimator chain
// per sub VFO, which is where almost all of SDRReceiver's CPU time goes.

#include <complex>
#include <vector>
#include "kiss_fft130/kiss_fft.h"

typedef std::complex<float> cpx_typef;

class FastChannelizer
{
public:
    // fsIn: sample rate of the stream fed to process()
    explicit FastChannelizer(double fsIn);
    ~FastChannelizer();

    // Can a channel with this power-of-two decimation be served?
    bool supports(int decim) const;

    // centreHz: frequency (relative to the input stream) that becomes 0 Hz at the output
    // decim:    integer decimation factor (output rate = fsIn / decim)
    // returns a channel id
    int addChannel(double centreHz, int decim);

    void process(const cpx_typef *in, size_t n);

    // copy exactly n output samples of a channel; returns false if not enough yet
    bool pop(int id, cpx_typef *out, size_t n);

    int fftSize() const { return N; }

private:
    struct Channel {
        int decim = 1;
        int M = 0;                      // inverse FFT size = N / decim
        int k0 = 0;                     // integer bin shift
        double resid = 0;               // residual frequency (Hz), removed at output rate
        double finePhase = 0;
        double fineStep = 0;
        double blockStep = 0;           // phase correction per hop for the bin shift
        double blockPhase = 0;
        std::vector<cpx_typef> H;       // filter response, M bins in IFFT order
        kiss_fft_cfg inv = nullptr;
        std::vector<cpx_typef> work;
        std::vector<cpx_typef> fifo;
        size_t head = 0;
    };

    void runHop();

    double fs;
    int N, V, L;                        // FFT size, overlap, hop
    kiss_fft_cfg fwd;
    std::vector<cpx_typef> inbuf;       // N samples: V old + L new
    size_t fill;                        // number of new samples currently in inbuf
    std::vector<cpx_typef> X;
    std::vector<Channel> ch;
};

#endif // FASTCHANNELIZER_H
