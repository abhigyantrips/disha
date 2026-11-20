#include "playbackspectrum.h"

#include <QQuickWindow>
#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>

#include <algorithm>
#include <array>
#include <cmath>

namespace {
constexpr int refreshRateHz = 60;
constexpr qint64 nanosecondsPerSecond = 1'000'000'000;
constexpr qint64 nanosecondsPerMillisecond = 1'000'000;
constexpr int holdMs = 160;
constexpr int fadeMs = 440;
constexpr int meshPointCount = 512;
constexpr float colorFloor = 0.20f;

struct Color {
    float r, g, b, a;
};

constexpr std::array palette = {
    Color{0, 0, 0, 0}, Color{56, 27, 85, 255}, Color{155, 0, 0, 255},
    Color{231, 124, 0, 255}, Color{255, 188, 90, 255}, Color{255, 255, 0, 255},
};

Color fillColor(float level)
{
    const float intensity = std::clamp((level - colorFloor) / (1 - colorFloor), 0.0f, 1.0f);
    const float position = intensity * (palette.size() - 1);
    const auto index = std::min(static_cast<std::size_t>(position), palette.size() - 2);
    const auto &lower = palette[index];
    const auto &upper = palette[index + 1];
    const auto offset = position - index;
    return {std::lerp(lower.r, upper.r, offset), std::lerp(lower.g, upper.g, offset),
            std::lerp(lower.b, upper.b, offset), std::lerp(lower.a, upper.a, offset)};
}

void setVertex(QSGGeometry::ColoredPoint2D &vertex, float x, float y, Color color, float opacity = 1)
{
    // QSG vertex colors use premultiplied alpha.
    const float alpha = color.a * opacity / 255.0f;
    vertex.set(x, y, color.r * alpha, color.g * alpha, color.b * alpha, color.a * opacity);
}

QSGGeometryNode *addMesh(QSGNode *parent, int rows)
{
    auto *geometry = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(),
                                      meshPointCount * rows, (meshPointCount - 1) * (rows - 1) * 6);
    geometry->setDrawingMode(QSGGeometry::DrawTriangles);
    geometry->setVertexDataPattern(QSGGeometry::DynamicPattern);
    geometry->setIndexDataPattern(QSGGeometry::StaticPattern);
    auto *index = geometry->indexDataAsUShort();
    for (int point = 0; point < meshPointCount - 1; ++point) {
        for (int row = 0; row < rows - 1; ++row) {
            const auto left = static_cast<unsigned short>(point * rows + row);
            const auto right = static_cast<unsigned short>(left + rows);
            *index++ = left;
            *index++ = right;
            *index++ = left + 1;
            *index++ = left + 1;
            *index++ = right;
            *index++ = right + 1;
        }
    }
    geometry->markIndexDataDirty();

    auto *node = new QSGGeometryNode;
    node->setGeometry(geometry);
    node->setMaterial(new QSGVertexColorMaterial);
    node->setFlag(QSGNode::OwnsGeometry);
    node->setFlag(QSGNode::OwnsMaterial);
    parent->appendChildNode(node);
    return node;
}

float meshLevel(const SpectrumAnalysis::Trace &trace, int index)
{
    return trace[index * (trace.size() - 1) / (meshPointCount - 1)];
}

float verticalPixelSize(const SpectrumAnalysis::Trace &trace, int index,
                        float step, float traceHeight, float pixelSize)
{
    const int left = std::max(0, index - 1);
    const int right = std::min(meshPointCount - 1, index + 1);
    const float rise = (meshLevel(trace, right) - meshLevel(trace, left)) * traceHeight;
    const float run = std::max(0.001f, (right - left) * step);
    const float slope = rise / run;
    // A vertical offset needs to grow on diagonals to stay one pixel across the edge.
    return pixelSize * std::sqrt(1 + slope * slope);
}

void drawFill(QSGGeometryNode *node, const SpectrumAnalysis::Trace &trace,
              float width, float baseline, float traceHeight, float pixelSize)
{
    auto *geometry = node->geometry();
    auto *vertex = geometry->vertexDataAsColoredPoint2D();
    const float step = width / (meshPointCount - 1);
    for (int i = 0; i < meshPointCount; ++i) {
        const float level = meshLevel(trace, i);
        const auto color = fillColor(level);
        const float x = i * step;
        const float y = baseline - level * traceHeight;
        const float feather = 0.5f * verticalPixelSize(trace, i, step, traceHeight, pixelSize);
        setVertex(*vertex++, x, std::max(0.0f, y - feather), color, 0);
        setVertex(*vertex++, x, std::min(baseline, y + feather), color, 0.85f);
        setVertex(*vertex++, x, baseline, color, 0.45f);
    }
    geometry->markVertexDataDirty();
    node->markDirty(QSGNode::DirtyGeometry);
}

void drawLine(QSGGeometryNode *node, const SpectrumAnalysis::Trace &trace,
              float width, float baseline, float traceHeight, float pixelSize, Color color)
{
    auto *geometry = node->geometry();
    auto *vertex = geometry->vertexDataAsColoredPoint2D();
    const float step = width / (meshPointCount - 1);
    for (int i = 0; i < meshPointCount; ++i) {
        const float level = meshLevel(trace, i);
        const float x = i * step;
        const float y = baseline - level * traceHeight;
        const float opacity = std::clamp(level * 12, 0.0f, 1.0f);
        const float pixel = verticalPixelSize(trace, i, step, traceHeight, pixelSize);
        const float inner = 0.45f * pixel;
        const float outer = inner + pixel;
        setVertex(*vertex++, x, std::max(0.0f, y - outer), color, 0);
        setVertex(*vertex++, x, std::max(0.0f, y - inner), color, opacity);
        setVertex(*vertex++, x, std::min(baseline, y + inner), color, opacity);
        setVertex(*vertex++, x, std::min(baseline, y + outer), color, 0);
    }
    geometry->markVertexDataDirty();
    node->markDirty(QSGNode::DirtyGeometry);
}
}

PlaybackSpectrum::PlaybackSpectrum(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    setOpacity(0);

    m_refresh.setSingleShot(true);
    m_refresh.setTimerType(Qt::PreciseTimer);
    connect(&m_refresh, &QTimer::timeout, this, &PlaybackSpectrum::refresh);
    connect(&m_capture, &PlaybackCapture::samplesReady, this, [this](const float *samples, std::size_t frameCount) {
        if (m_analysis.append(samples, frameCount)) {
            m_lastAudio.start();
            if (!m_refresh.isActive()) {
                m_frameClock.start();
                m_frameNumber = 0;
                refresh();
            }
        }
    }, Qt::DirectConnection);
}

void PlaybackSpectrum::refresh()
{
    const auto quietMs = m_lastAudio.elapsed();
    m_heightFraction = std::clamp(1.0f - (quietMs - holdMs) / static_cast<float>(fadeMs), 0.0f, 1.0f);
    // Collapse toward the baseline first, then fade the last few pixels.
    setOpacity(std::min(1.0f, m_heightFraction * 8.0f));
    if (m_heightFraction > 0) {
        // Use absolute deadlines to avoid accumulating timer rounding and skip missed ticks.
        const qint64 elapsed = m_frameClock.nsecsElapsed();
        const qint64 elapsedFrames = elapsed * refreshRateHz / nanosecondsPerSecond;
        m_frameNumber = std::max(m_frameNumber, elapsedFrames) + 1;
        const qint64 untilFrame = m_frameNumber * nanosecondsPerSecond / refreshRateHz - elapsed;
        m_refresh.start(static_cast<int>((untilFrame + nanosecondsPerMillisecond - 1) / nanosecondsPerMillisecond));
        update();
    } else {
        m_analysis.clear();
    }
}

QSGNode *PlaybackSpectrum::updatePaintNode(QSGNode *root, UpdatePaintNodeData *)
{
    if (!root) {
        root = new QSGNode;
        addMesh(root, 3);
        addMesh(root, 4);
        addMesh(root, 4);
    }

    const auto traces = m_analysis.traces();
    const float baseline = height();
    const float traceHeight = baseline * m_heightFraction;
    const float pixelSize = 1.0 / window()->effectiveDevicePixelRatio();
    drawFill(static_cast<QSGGeometryNode *>(root->childAtIndex(0)), traces.weighted,
             width(), baseline, traceHeight, pixelSize);
    drawLine(static_cast<QSGGeometryNode *>(root->childAtIndex(1)), traces.weighted,
             width(), baseline, traceHeight, pixelSize, {240, 218, 196, 220});
    drawLine(static_cast<QSGGeometryNode *>(root->childAtIndex(2)), traces.raw,
             width(), baseline, traceHeight, pixelSize, {226, 226, 236, 85});
    return root;
}
