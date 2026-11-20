#pragma once

#include <array>
#include <complex>
#include <cstddef>

class SpectrumAnalysis
{
public:
    static constexpr int pointCount = 1024;
    using Trace = std::array<float, pointCount>;

    struct Traces {
        Trace weighted;
        Trace raw;
    };

    explicit SpectrumAnalysis(unsigned sampleRate);
    bool append(const float *stereo, std::size_t frameCount);
    Traces traces() const;
    void clear();

private:
    static constexpr int fftSize = 2048;
    static constexpr int hopSize = fftSize / 6;
    static constexpr int binCount = fftSize / 2 + 1;
    using Bins = std::array<float, binCount>;

    void analyze();
    Trace project(const Bins &bins) const;

    std::array<float, fftSize> m_samples{};
    std::array<float, fftSize> m_window;
    std::array<std::complex<float>, fftSize> m_fft;
    std::array<std::complex<float>, fftSize / 2> m_twiddles;
    std::array<int, fftSize> m_reversed;
    Bins m_weightingDb;
    Bins m_weightedDb;
    Bins m_rawDb;
    Trace m_logBins;
    float m_amplitudeScale;
    int m_writeIndex = 0;
    int m_untilAnalysis = fftSize;
    int m_sinceSignal = fftSize;
    bool m_hasAnalysis = false;
};
