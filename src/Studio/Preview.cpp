#include "Preview.h"

#ifdef QTMESH_STUDIO_MULTIMEDIA
#include <QPainter>
#include <QQuickPaintedItem>
#include <QVideoFrame>
#include <QVideoSink>
#include <qqml.h>

namespace Studio {
// The Ogre host uses Qt Quick's software backend. VideoOutput's textured
// scene-graph node leaves the poster visible on that backend.
class PreviewSurface : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QVideoSink *sink READ sink CONSTANT)
public:
    PreviewSurface()
    {
        connect(&output, &QVideoSink::videoFrameChanged, this, [this](const QVideoFrame &frame) {
            if (!frame.isValid()) return;
            const auto image = frame.toImage();
            if (image.isNull()) return;
            current = image;
            update();
        });
    }

    QVideoSink *sink() { return &output; }
    Q_INVOKABLE void clear() { current = {}; update(); }

    void paint(QPainter *painter) override
    {
        if (current.isNull()) return;
        const auto size = QSizeF(current.size()).scaled(boundingRect().size(), Qt::KeepAspectRatio);
        QRectF target(QPointF(), size);
        target.moveCenter(boundingRect().center());
        painter->fillRect(boundingRect(), Qt::black);
        painter->setRenderHint(QPainter::SmoothPixmapTransform);
        painter->drawImage(target, current);
    }
private:
    QImage current;
    QVideoSink output;
};

bool registerPreview()
{
    static const int type = qmlRegisterType<PreviewSurface>("QtMesh.Studio", 1, 0, "PreviewSurface");
    return type >= 0;
}
}
#include "Preview.moc"
#else
bool Studio::registerPreview() { return false; }
#endif
