#include "frameitem.h"

#include "core/orientation.h"
#include "core/photos.h"

#include <QPointF>
#include <QPointer>
#include <QQuickWindow>
#include <QSGGeometry>
#include <QSGGeometryNode>
#include <QSGImageNode>
#include <QSGMaterial>
#include <QSGMaterialShader>
#include <QSGTexture>
#include <rhi/qrhi.h>

#include <cstring>
#include <utility>

namespace omacam {

namespace {

QPointF mapUprightToRawUv(double x, double y, int rotation)
{
    switch (((rotation % 360) + 360) % 360) {
    case 90:
        return {y, 1.0 - x};
    case 180:
        return {1.0 - x, 1.0 - y};
    case 270:
        return {1.0 - y, x};
    default:
        return {x, y};
    }
}

class Nv12Material final : public QSGMaterial
{
public:
    Nv12Material(QQuickWindow *win, std::shared_ptr<std::atomic<bool>> failedFlag)
        : window(win)
        , failed(std::move(failedFlag))
    {
        setFlag(QSGMaterial::NoBatching);
    }

    ~Nv12Material() override
    {
        releaseTextures();
    }

    QSGMaterialType *type() const override
    {
        static QSGMaterialType t;
        return &t;
    }

    int compare(const QSGMaterial *other) const override
    {
        return this == other ? 0 : (this < other ? -1 : 1);
    }

    QSGMaterialShader *createShader(QSGRendererInterface::RenderMode) const override;

    // createTextureFromRhiTexture() hands the QRhiTexture to the QSGTexture,
    // which deletes it with itself. Delete a QRhiTexture here only while no
    // QSGTexture has taken it (a failed create() or createTexture...()).
    void releaseTextures()
    {
        if (ySgTex)
            yRhiTex = nullptr;
        if (uvSgTex)
            uvRhiTex = nullptr;
        delete ySgTex;
        delete uvSgTex;
        delete yRhiTex;
        delete uvRhiTex;
        ySgTex = nullptr;
        uvSgTex = nullptr;
        yRhiTex = nullptr;
        uvRhiTex = nullptr;
        texSize = {};
    }

    QPointer<QQuickWindow> window;
    std::shared_ptr<std::atomic<bool>> failed;
    Nv12Frame frame;
    bool dirty = false;
    float peaking = -1;

    QSize texSize;
    QRhiTexture *yRhiTex = nullptr;
    QRhiTexture *uvRhiTex = nullptr;
    QSGTexture *ySgTex = nullptr;
    QSGTexture *uvSgTex = nullptr;
};

class Nv12MaterialShader final : public QSGMaterialShader
{
public:
    Nv12MaterialShader()
    {
        setShaderFileName(VertexStage, QStringLiteral(":/omacam/shaders/nv12.vert.qsb"));
        setShaderFileName(FragmentStage, QStringLiteral(":/omacam/shaders/nv12.frag.qsb"));
    }

    bool updateUniformData(RenderState &state, QSGMaterial *newMaterial, QSGMaterial *oldMaterial) override
    {
        QByteArray *buf = state.uniformData();
        bool changed = false;
        if (state.isMatrixDirty() || !oldMaterial) {
            const QMatrix4x4 m = state.combinedMatrix();
            std::memcpy(buf->data(), m.constData(), 64);
            changed = true;
        }
        if (state.isOpacityDirty() || !oldMaterial) {
            const float opacity = state.opacity();
            std::memcpy(buf->data() + 64, &opacity, sizeof(float));
            changed = true;
        }
        const auto *mat = static_cast<Nv12Material *>(newMaterial);
        // Passo de cerca de 1/640 do quadro: perto da analise reduzida do
        // Manual7, e sem marcar o ruido fino do sensor.
        const float step = qMax(1.0f, mat->frame.width / 640.0f);
        const float extra[3] = {mat->peaking, step / qMax(1, mat->frame.width), step / qMax(1, mat->frame.height)};
        if (std::memcmp(buf->constData() + 68, extra, sizeof(extra)) != 0) {
            std::memcpy(buf->data() + 68, extra, sizeof(extra));
            changed = true;
        }
        return changed;
    }

    void updateSampledImage(RenderState &state, int binding, QSGTexture **texture,
                            QSGMaterial *newMaterial, QSGMaterial *) override
    {
        auto *mat = static_cast<Nv12Material *>(newMaterial);
        if (!mat || !mat->frame.isValid() || !mat->window)
            return;

        QRhi *rhi = state.rhi();
        if (!rhi)
            return;

        const QSize sz(mat->frame.width, mat->frame.height);
        if (!mat->yRhiTex || !mat->uvRhiTex || mat->texSize != sz) {
            mat->releaseTextures();
            mat->yRhiTex = rhi->newTexture(QRhiTexture::R8, sz, 1, {});
            mat->uvRhiTex = rhi->newTexture(QRhiTexture::RG8, QSize(sz.width() / 2, sz.height() / 2), 1, {});
            if (!mat->yRhiTex || !mat->uvRhiTex || !mat->yRhiTex->create() || !mat->uvRhiTex->create()) {
                mat->releaseTextures();
                mat->failed->store(true);
                return;
            }
            mat->ySgTex = mat->window->createTextureFromRhiTexture(mat->yRhiTex);
            mat->uvSgTex = mat->window->createTextureFromRhiTexture(mat->uvRhiTex);
            if (!mat->ySgTex || !mat->uvSgTex) {
                mat->releaseTextures();
                mat->failed->store(true);
                return;
            }
            for (QSGTexture *tex : {mat->ySgTex, mat->uvSgTex}) {
                tex->setFiltering(QSGTexture::Linear);
                tex->setHorizontalWrapMode(QSGTexture::ClampToEdge);
                tex->setVerticalWrapMode(QSGTexture::ClampToEdge);
            }
            mat->texSize = sz;
            mat->dirty = true;
        }

        if (mat->dirty) {
            QRhiResourceUpdateBatch *u = state.resourceUpdateBatch();
            if (u) {
                QRhiTextureSubresourceUploadDescription yDesc(mat->frame.yData);
                yDesc.setSourceSize(sz);
                u->uploadTexture(mat->yRhiTex, QRhiTextureUploadDescription({0, 0, yDesc}));

                QRhiTextureSubresourceUploadDescription uvDesc(mat->frame.uvData);
                uvDesc.setSourceSize(QSize(sz.width() / 2, sz.height() / 2));
                u->uploadTexture(mat->uvRhiTex, QRhiTextureUploadDescription({0, 0, uvDesc}));
                mat->dirty = false;
            }
        }

        if (binding == 1)
            *texture = mat->ySgTex;
        else if (binding == 2)
            *texture = mat->uvSgTex;
    }
};

QSGMaterialShader *Nv12Material::createShader(QSGRendererInterface::RenderMode) const
{
    return new Nv12MaterialShader;
}

} // namespace

FrameItem::FrameItem(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents);
}

void FrameItem::setImage(const QImage &image)
{
    m_image = image;
    m_nv12 = {};
    m_hasNv12 = false;
    m_dirty = true;
    update();
}

void FrameItem::setPeaking(qreal threshold)
{
    if (m_peaking == threshold)
        return;
    m_peaking = threshold;
    Q_EMIT peakingChanged();
    update();
}

void FrameItem::setNv12Frame(const Nv12Frame &frame)
{
    m_nv12 = frame;
    m_image = {};
    m_hasNv12 = frame.isValid();
    m_dirty = true;
    update();
    Q_EMIT nv12Arrived(frame);
}

QPointF FrameItem::rawPoint(double x, double y) const
{
    const int rot = ((m_nv12.rotation % 360) + 360) % 360;
    const QSize upright = (rot == 90 || rot == 270) ? QSize(m_nv12.height, m_nv12.width) : QSize(m_nv12.width, m_nv12.height);
    if (upright.isEmpty() || width() <= 0 || height() <= 0)
        return {0.5, 0.5};
    const QRectF crop = cropToFill(upright, size());
    return mapUprightToRawUv((crop.x() + x / width() * crop.width()) / upright.width(),
                             (crop.y() + y / height() * crop.height()) / upright.height(), rot);
}

QSGNode *FrameItem::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    if (!window()) {
        delete old;
        return nullptr;
    }

    QSGRendererInterface *ri = window()->rendererInterface();
    QRhi *rhi = ri && ri->graphicsApi() != QSGRendererInterface::Software
        ? static_cast<QRhi *>(ri->getResource(window(), QSGRendererInterface::RhiResource))
        : nullptr;
    // The shader samples Y from an R8 and UV from an RG8 texture. A GPU
    // without them (OpenGL ES 2 without GL_EXT_texture_rg, for instance)
    // takes the CPU route instead of showing a blank preview.
    if (rhi && !m_gpuChecked) {
        m_gpuChecked = true;
        if (!rhi->isTextureFormatSupported(QRhiTexture::R8) || !rhi->isTextureFormatSupported(QRhiTexture::RG8))
            m_gpuFailed->store(true);
    }
    if (m_gpuFailed->load() && !m_gpuReported) {
        m_gpuReported = true;
        Q_EMIT gpuUnavailable();
    }
    const bool useRhi = m_hasNv12 && rhi && !m_gpuFailed->load();

    if (useRhi) {
        auto *node = (old && old->type() == QSGNode::GeometryNodeType)
            ? static_cast<QSGGeometryNode *>(old)
            : nullptr;
        if (old && !node)
            delete old;

        Nv12Material *mat = nullptr;
        if (!node) {
            node = new QSGGeometryNode;
            auto *geom = new QSGGeometry(QSGGeometry::defaultAttributes_TexturedPoint2D(), 4);
            geom->setDrawingMode(QSGGeometry::DrawTriangleStrip);
            node->setGeometry(geom);
            node->setFlag(QSGNode::OwnsGeometry);
            mat = new Nv12Material(window(), m_gpuFailed);
            node->setMaterial(mat);
            node->setFlag(QSGNode::OwnsMaterial);
        } else {
            mat = static_cast<Nv12Material *>(node->material());
            mat->window = window();
        }

        if (mat->peaking != float(m_peaking)) {
            mat->peaking = float(m_peaking);
            node->markDirty(QSGNode::DirtyMaterial);
        }
        if (m_dirty) {
            mat->frame = m_nv12;
            mat->dirty = true;
            m_dirty = false;
            node->markDirty(QSGNode::DirtyMaterial);
        }

        const int rot = ((m_nv12.rotation % 360) + 360) % 360;
        const QSize upright = (rot == 90 || rot == 270)
            ? QSize(m_nv12.height, m_nv12.width)
            : QSize(m_nv12.width, m_nv12.height);
        const QRectF crop = cropToFill(upright, size());
        const double x0 = crop.left() / upright.width();
        const double x1 = crop.right() / upright.width();
        const double y0 = crop.top() / upright.height();
        const double y1 = crop.bottom() / upright.height();

        const QRectF r = boundingRect();
        const QPointF uvTL = mapUprightToRawUv(x0, y0, rot);
        const QPointF uvBL = mapUprightToRawUv(x0, y1, rot);
        const QPointF uvTR = mapUprightToRawUv(x1, y0, rot);
        const QPointF uvBR = mapUprightToRawUv(x1, y1, rot);

        auto *v = node->geometry()->vertexDataAsTexturedPoint2D();
        v[0].set(float(r.left()), float(r.top()), float(uvTL.x()), float(uvTL.y()));
        v[1].set(float(r.left()), float(r.bottom()), float(uvBL.x()), float(uvBL.y()));
        v[2].set(float(r.right()), float(r.top()), float(uvTR.x()), float(uvTR.y()));
        v[3].set(float(r.right()), float(r.bottom()), float(uvBR.x()), float(uvBR.y()));
        node->markDirty(QSGNode::DirtyGeometry);
        return node;
    }

    // Software renderer or CPU-converted QImage fallback (also handles NV12 if RHI is unavailable).
    QImage img = m_image;
    if (img.isNull() && m_hasNv12) {
        YuvFrame yf;
        yf.format = YuvFrame::NV12;
        yf.width = m_nv12.width;
        yf.height = m_nv12.height;
        yf.y = reinterpret_cast<const uchar *>(m_nv12.yData.constData());
        yf.yStride = m_nv12.width;
        yf.uv = reinterpret_cast<const uchar *>(m_nv12.uvData.constData());
        yf.uvStride = m_nv12.width;
        img = toUprightImage(yf, m_nv12.rotation, 1);
    }

    if (img.isNull()) {
        delete old;
        return nullptr;
    }

    auto *node = (old && old->type() != QSGNode::GeometryNodeType)
        ? static_cast<QSGImageNode *>(old)
        : nullptr;
    if (old && !node)
        delete old;

    if (!node) {
        node = window()->createImageNode();
        node->setOwnsTexture(true);
        node->setFiltering(QSGTexture::Linear);
    }
    if (m_dirty) {
        node->setTexture(window()->createTextureFromImage(img));
        m_dirty = false;
    }
    node->setRect(boundingRect());
    node->setSourceRect(cropToFill(img.size(), size()));
    return node;
}

} // namespace omacam
