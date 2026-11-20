#include "playbackcapture.h"

#include <QSocketNotifier>

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <mutex>

namespace {
constexpr unsigned channels = 2;
constexpr int reconnectIntervalMs = 3000;
}

PlaybackCapture::PlaybackCapture(QObject *parent)
    : QObject(parent)
{
    static std::once_flag initializePipeWire;
    std::call_once(initializePipeWire, [] { pw_init(nullptr, nullptr); });

    m_retry.setSingleShot(true);
    m_retry.setInterval(reconnectIntervalMs);
    connect(&m_retry, &QTimer::timeout, this, &PlaybackCapture::connectStream);
    connectStream();
}

PlaybackCapture::~PlaybackCapture()
{
    disconnectStream();
}

void PlaybackCapture::connectStream()
{
    disconnectStream();

    m_loop = pw_loop_new(nullptr);
    if (!m_loop) {
        m_retry.start();
        return;
    }

    // Dispatch the PipeWire main loop through Qt. The stream's process callback
    // runs here too because we don't request realtime callbacks.
    pw_loop_enter(m_loop);
    m_notifier = std::make_unique<QSocketNotifier>(pw_loop_get_fd(m_loop), QSocketNotifier::Read);
    connect(m_notifier.get(), &QSocketNotifier::activated, this, [this] {
        const int result = pw_loop_iterate(m_loop, 0);
        if (result < 0 && result != -EINTR && !m_retry.isActive()) {
            m_retry.start();
        }
    });

    static const pw_stream_events events = {
        .version = PW_VERSION_STREAM_EVENTS,
        .state_changed = [](void *data, pw_stream_state previous, pw_stream_state state, const char *) {
            auto *capture = static_cast<PlaybackCapture *>(data);
            if (state == PW_STREAM_STATE_ERROR
                || (state == PW_STREAM_STATE_UNCONNECTED && previous != PW_STREAM_STATE_UNCONNECTED)) {
                // Tear down outside the callback so the current dispatch can finish.
                capture->m_retry.start();
            }
        },
        .process = [](void *data) { static_cast<PlaybackCapture *>(data)->readSamples(); },
    };
    m_stream = pw_stream_new_simple(
        m_loop, "Disha Playback Spectrum",
        pw_properties_new(PW_KEY_APP_NAME, "Disha",
                          PW_KEY_NODE_NAME, "disha.playback-spectrum",
                          PW_KEY_MEDIA_TYPE, "Audio",
                          PW_KEY_MEDIA_CATEGORY, "Capture",
                          PW_KEY_STREAM_CAPTURE_SINK, "true",
                          PW_KEY_NODE_PASSIVE, "true",
                          nullptr),
        &events, this);
    if (!m_stream) {
        disconnectStream();
        m_retry.start();
        return;
    }

    spa_audio_info_raw audio{};
    audio.format = SPA_AUDIO_FORMAT_F32;
    audio.rate = sampleRate;
    audio.channels = channels;
    audio.position[0] = SPA_AUDIO_CHANNEL_FL;
    audio.position[1] = SPA_AUDIO_CHANNEL_FR;

    std::uint8_t formatBuffer[256];
    auto builder = SPA_POD_BUILDER_INIT(formatBuffer, sizeof(formatBuffer));
    const spa_pod *format = spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat, &audio);

    const auto flags = static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS);
    if (pw_stream_connect(m_stream, PW_DIRECTION_INPUT, PW_ID_ANY, flags, &format, 1) < 0) {
        disconnectStream();
        m_retry.start();
    }
}

void PlaybackCapture::disconnectStream()
{
    m_notifier.reset();
    if (m_stream) {
        pw_stream_destroy(m_stream);
        m_stream = nullptr;
    }
    if (m_loop) {
        pw_loop_leave(m_loop);
        pw_loop_destroy(m_loop);
        m_loop = nullptr;
    }
    m_retry.stop();
}

void PlaybackCapture::readSamples()
{
    while (auto *buffer = pw_stream_dequeue_buffer(m_stream)) {
        const auto *spaBuffer = buffer->buffer;
        if (spaBuffer->n_datas > 0) {
            const auto &data = spaBuffer->datas[0];
            if (data.chunk && data.maxsize > 0 && !(data.chunk->flags & SPA_CHUNK_FLAG_CORRUPTED)) {
                const auto offset = data.chunk->offset % data.maxsize;
                const auto size = std::min(data.chunk->size, data.maxsize - offset);
                const auto frames = size / (channels * sizeof(float));
                if (data.chunk->flags & SPA_CHUNK_FLAG_EMPTY) {
                    Q_EMIT samplesReady(nullptr, frames);
                } else if (data.data && offset % alignof(float) == 0) {
                    const auto *samples = reinterpret_cast<const float *>(static_cast<const char *>(data.data) + offset);
                    Q_EMIT samplesReady(samples, frames);
                }
            }
        }
        pw_stream_queue_buffer(m_stream, buffer);
    }
}
