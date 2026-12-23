#ifndef MESHINFOOVERLAY_H
#define MESHINFOOVERLAY_H

#include <QObject>
#include <QList>
class QQuickView;
#include <QPointer>
#include <Ogre.h>

class OgreWidget;


class MeshInfoOverlay : public QObject
{
    Q_OBJECT
public:
    explicit MeshInfoOverlay(QObject* parent);
    ~MeshInfoOverlay() override;

    bool isVisible() const { return mVisible; }

    /// Build overlay text from a list of entities (pure data, testable without GUI).
    static QString formatStats(const QList<Ogre::Entity*>& entities, bool isSelection);

signals:
    void visibilityChanged(bool visible);

public slots:
    void setVisible(bool visible);
    void refresh();
    void setActiveWidget(OgreWidget* widget);

protected:
    bool eventFilter(QObject* obj, QEvent* event) override;

private:
    void ensureLabel();
    void repositionLabel();
    QList<Ogre::Entity*> collectEntities(bool& isSelection) const;

    QObject* mMainWindow;
    bool mVisible = false;
    QQuickView* mLabel = nullptr;                  // top-level transparent overlay window
    QPointer<OgreWidget> mActiveWidget;       // currently focused viewport
};

#endif // MESHINFOOVERLAY_H
