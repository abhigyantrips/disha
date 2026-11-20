#pragma once

#include <QTimer>

#include <cstddef>
#include <memory>

class QSocketNotifier;
struct pw_loop;
struct pw_stream;

class PlaybackCapture : public QObject
{
    Q_OBJECT

public:
    explicit PlaybackCapture(QObject *parent = nullptr);
    ~PlaybackCapture() override;

    static constexpr unsigned sampleRate = 48000;

Q_SIGNALS:
    // Samples are interleaved stereo and valid only during direct delivery.
    void samplesReady(const float *samples, std::size_t frameCount);

private:
    void connectStream();
    void disconnectStream();
    void readSamples();

    pw_loop *m_loop = nullptr;
    pw_stream *m_stream = nullptr;
    std::unique_ptr<QSocketNotifier> m_notifier;
    QTimer m_retry;
};
