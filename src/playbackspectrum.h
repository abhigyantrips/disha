#pragma once

#include "playbackcapture.h"
#include "spectrumanalysis.h"

#include <QElapsedTimer>
#include <QQuickItem>
#include <QtQmlIntegration/qqmlintegration.h>

class PlaybackSpectrum : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT

public:
    explicit PlaybackSpectrum(QQuickItem *parent = nullptr);

protected:
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) override;

private:
    void refresh();

    SpectrumAnalysis m_analysis{PlaybackCapture::sampleRate};
    PlaybackCapture m_capture;
    QElapsedTimer m_lastAudio;
    QElapsedTimer m_frameClock;
    QTimer m_refresh;
    float m_heightFraction = 0.0f;
    qint64 m_frameNumber = 0;
};
