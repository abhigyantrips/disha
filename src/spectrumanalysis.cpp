#include "spectrumanalysis.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>

namespace {
constexpr float analysisFloorDb = -140.0f;
constexpr float displayFloorDb = -120.0f;
constexpr float averageFactor = 0.92f;
constexpr float silenceThreshold = 0.0001f;
constexpr int smoothRadius = 19;
constexpr int smoothPasses = 4;

float aWeightingDb(double frequency)
{
    if (frequency <= 0) {
        return -80;
    }

    constexpr double low = 20.598997 * 20.598997;
    constexpr double lowerMid = 107.65265 * 107.65265;
    constexpr double upperMid = 737.86223 * 737.86223;
    constexpr double high = 12194.217 * 12194.217;
    const double squared = frequency * frequency;
    const double response = high * squared * squared
        / ((squared + low) * std::sqrt((squared + lowerMid) * (squared + upperMid)) * (squared + high));
    return std::max(-80.0, 20.0 * std::log10(response) + 2.0);
}

void smooth(SpectrumAnalysis::Trace &trace)
{
    // Prefix sums give the triangular weighted mean in constant time per point.
    constexpr int count = SpectrumAnalysis::pointCount;
    std::array<double, count + 1> sum{};
    std::array<double, count + 1> moments{};
    for (int pass = 0; pass < smoothPasses; ++pass) {
        for (int i = 0; i < count; ++i) {
            sum[i + 1] = sum[i] + trace[i];
            moments[i + 1] = moments[i] + i * static_cast<double>(trace[i]);
        }
        for (int i = 0; i < count; ++i) {
            const int left = std::max(0, i - smoothRadius);
            const int right = std::min(count - 1, i + smoothRadius);
            const int middle = i + 1;
            const double leftSum = (moments[middle] - moments[left])
                + (smoothRadius + 1 - i) * (sum[middle] - sum[left]);
            const double rightSum = (smoothRadius + 1 + i) * (sum[right + 1] - sum[middle])
                - (moments[right + 1] - moments[middle]);
            const int leftWidth = i - left;
            const int rightWidth = right - i;
            const int weight = (leftWidth + rightWidth + 1) * (smoothRadius + 1)
                - leftWidth * (leftWidth + 1) / 2 - rightWidth * (rightWidth + 1) / 2;
            trace[i] = (leftSum + rightSum) / weight;
        }
    }
}
}

SpectrumAnalysis::SpectrumAnalysis(unsigned sampleRate)
{
    for (int i = 0; i < fftSize; ++i) {
        const double phase = 2.0 * std::numbers::pi * i / (fftSize - 1);
        m_window[i] = 0.35875 - 0.48829 * std::cos(phase)
            + 0.14128 * std::cos(2 * phase) - 0.01168 * std::cos(3 * phase);
        m_reversed[i] = i == 0 ? 0 : (m_reversed[i / 2] / 2 + (i % 2) * (fftSize / 2));
    }
    m_amplitudeScale = 2.0f / std::accumulate(m_window.begin(), m_window.end(), 0.0f);
    for (int i = 0; i < fftSize / 2; ++i) {
        const auto phase = -2.0 * std::numbers::pi * i / fftSize;
        m_twiddles[i] = {static_cast<float>(std::cos(phase)), static_cast<float>(std::sin(phase))};
    }

    for (int bin = 0; bin < binCount; ++bin) {
        m_weightingDb[bin] = aWeightingDb(bin * static_cast<double>(sampleRate) / fftSize);
    }
    for (int i = 0; i < pointCount; ++i) {
        const double position = static_cast<double>(i) / (pointCount - 1);
        m_logBins[i] = (20.0 * std::pow(1000.0, position)) * fftSize / sampleRate;
    }

    clear();
}

bool SpectrumAnalysis::append(const float *stereo, std::size_t frameCount)
{
    bool detected = false;
    for (std::size_t frame = 0; frame < frameCount; ++frame) {
        const float input = stereo ? 0.5f * (stereo[frame * 2] + stereo[frame * 2 + 1]) : 0;
        const float sample = std::isfinite(input) ? input : 0;
        m_samples[m_writeIndex] = sample;
        m_writeIndex = (m_writeIndex + 1) % fftSize;
        if (std::abs(sample) >= silenceThreshold) {
            m_sinceSignal = 0;
            detected = true;
        } else {
            m_sinceSignal = std::min(m_sinceSignal + 1, fftSize);
        }

        if (--m_untilAnalysis == 0) {
            if (m_sinceSignal < fftSize) {
                analyze();
            }
            m_untilAnalysis = hopSize;
        }
    }
    return detected;
}

void SpectrumAnalysis::analyze()
{
    const float dc = std::accumulate(m_samples.begin(), m_samples.end(), 0.0f) / fftSize;
    for (int i = 0; i < fftSize; ++i) {
        m_fft[m_reversed[i]] = (m_samples[(m_writeIndex + i) % fftSize] - dc) * m_window[i];
    }

    // Iterative radix-2 FFT with cached twiddle factors and bit-reversed input.
    for (int length = 2; length <= fftSize; length *= 2) {
        const int half = length / 2;
        const int stride = fftSize / length;
        for (int start = 0; start < fftSize; start += length) {
            for (int i = 0; i < half; ++i) {
                auto &even = m_fft[start + i];
                auto &odd = m_fft[start + i + half];
                const auto rotation = m_twiddles[i * stride];
                const std::complex<float> rotated{
                    odd.real() * rotation.real() - odd.imag() * rotation.imag(),
                    odd.real() * rotation.imag() + odd.imag() * rotation.real(),
                };
                odd = even - rotated;
                even += rotated;
            }
        }
    }

    const auto averaged = [this](float previous, float next) {
        return m_hasAnalysis && previous > analysisFloorDb
            ? std::lerp(next, previous, averageFactor)
            : next;
    };
    for (int bin = 0; bin < binCount; ++bin) {
        const float scale = (bin == 0 || bin == binCount - 1) ? m_amplitudeScale / 2 : m_amplitudeScale;
        const float power = std::norm(m_fft[bin]) * scale * scale;
        const float raw = 10.0f * std::log10(std::max(power, 1.0e-14f));
        const float weighted = std::max(analysisFloorDb, raw + m_weightingDb[bin]);
        m_rawDb[bin] = averaged(m_rawDb[bin], raw);
        m_weightedDb[bin] = averaged(m_weightedDb[bin], weighted);
    }
    m_hasAnalysis = true;
}

SpectrumAnalysis::Trace SpectrumAnalysis::project(const Bins &bins) const
{
    Trace trace;
    for (int i = 0; i < pointCount; ++i) {
        const float bin = std::min(m_logBins[i], static_cast<float>(binCount - 1));
        const auto lower = std::min(static_cast<int>(bin), binCount - 2);
        const float db = std::lerp(bins[lower], bins[lower + 1], bin - lower);
        trace[i] = std::clamp((db - displayFloorDb) / -displayFloorDb, 0.0f, 1.0f);
    }
    smooth(trace);
    return trace;
}

SpectrumAnalysis::Traces SpectrumAnalysis::traces() const
{
    return {project(m_weightedDb), project(m_rawDb)};
}

void SpectrumAnalysis::clear()
{
    m_samples.fill(0);
    m_rawDb.fill(analysisFloorDb);
    m_weightedDb.fill(analysisFloorDb);
    m_writeIndex = 0;
    m_untilAnalysis = fftSize;
    m_sinceSignal = fftSize;
    m_hasAnalysis = false;
}
