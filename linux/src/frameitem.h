// The live camera preview item: on GPU boards, uploads NV12 Y + UV planes
// directly to R8 / RG8 RHI textures and converts YUV->RGB with rotation and
// aspect-fill crop in a fragment shader (zero CPU color conversion). On
// software-rendered boards (or non-NV12 formats such as YUYV), displays the
// upright QImage produced by the worker. A GPU that cannot sample R8 / RG8
// textures, or fails to create them, falls back to that CPU route as well.
#pragma once

#include <QByteArray>
#include <QImage>
#include <QMetaType>
#include <QQuickItem>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <memory>

namespace omacam {

struct Nv12Frame {
    int width = 0;
    int height = 0;
    int rotation = 0; // clockwise degrees: 0, 90, 180, 270
    QByteArray yData;  // tightly packed width * height
    QByteArray uvData; // tightly packed width * (height / 2)

    bool isValid() const
    {
        return width > 0 && height > 0 && (width % 2) == 0 && (height % 2) == 0
            && yData.size() >= qsizetype(width) * qsizetype(height)
            && uvData.size() >= qsizetype(width) * qsizetype(height / 2);
    }
};

class FrameItem : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(qreal peaking READ peaking WRITE setPeaking NOTIFY peakingChanged)
public:
    explicit FrameItem(QQuickItem *parent = nullptr);
    void setImage(const QImage &image);
    void setNv12Frame(const Nv12Frame &frame);
    qreal peaking() const { return m_peaking; }
    void setPeaking(qreal threshold);
    // Um ponto do item nas coordenadas do quadro do sensor, 0 a 1.
    QPointF rawPoint(double x, double y) const;

Q_SIGNALS:
    // Emitted once, from the render thread, when the GPU route cannot be used:
    // the worker should send upright QImages instead of NV12 frames.
    void gpuUnavailable();
    void peakingChanged();
    void nv12Arrived(const omacam::Nv12Frame &frame);

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;

private:
    QImage m_image;
    Nv12Frame m_nv12;
    bool m_hasNv12 = false;
    bool m_dirty = false;
    qreal m_peaking = -1;
    // Set by the render thread when the GPU lacks the texture formats or
    // texture creation fails; shared with the material, which can outlive
    // a frame of this item.
    std::shared_ptr<std::atomic<bool>> m_gpuFailed = std::make_shared<std::atomic<bool>>(false);
    bool m_gpuChecked = false;
    bool m_gpuReported = false;
};

} // namespace omacam

Q_DECLARE_METATYPE(omacam::Nv12Frame)
