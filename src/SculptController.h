#pragma once

#include <QObject>
#include <QPoint>
#include <QQmlEngine>
#include <QString>
#include <QVariantList>

#include <OgreVector.h>

#include <memory>
#include <string>
#include <vector>

class EditableMesh;
class OgreWidget;
namespace Ogre { class Entity; class Mesh; class ManualObject; class SceneNode; }

/**
 * Viewport sculpt brushes (epic #821 T6a, the interactive half). QML_SINGLETON (`PropertiesPanel 1.0`).
 *
 * With the brush armed, a left-drag over the single selected static mesh applies
 * `ModelingOps::sculptDab` (grab / smooth / inflate / pinch / flatten / crease, falloff, mirror) live;
 * the whole drag is ONE undo step (`LatticeApplyCommand`: dense before/after positions + the
 * authored normals, resolved by entity name). `TransformOperator` routes press / move / release here
 * (the SkinWeightController "brush owns the drag" idiom); MCP `sculpt_stroke` drives the same
 * begin/update/end path from screen or world points so it is testable without a mouse.
 *
 * The brush radius is a FRACTION of the mesh's local bounding-box diagonal, so one setting suits any size.
 */
class SculptController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)
    Q_PROPERTY(bool canSculpt READ canSculpt NOTIFY changed)
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY changed)
    Q_PROPERTY(double radius READ radius WRITE setRadius NOTIFY changed)       ///< fraction of the bbox diagonal
    Q_PROPERTY(double strength READ strength WRITE setStrength NOTIFY changed) ///< 0..1
    Q_PROPERTY(QString falloff READ falloff WRITE setFalloff NOTIFY changed)
    Q_PROPERTY(QString mirrorAxis READ mirrorAxis WRITE setMirrorAxis NOTIFY changed) ///< off|x|y|z
    Q_PROPERTY(QString status READ status NOTIFY changed)

public:
    static SculptController* instance();
    static SculptController* qmlInstance(QQmlEngine*, QJSEngine*);
    static void kill();

    bool enabled() const { return m_enabled; }
    bool canSculpt() const;
    QString mode() const { return m_mode; }
    double radius() const { return m_radius; }
    double strength() const { return m_strength; }
    QString falloff() const { return m_falloff; }
    QString mirrorAxis() const { return m_mirror; }
    QString status() const { return m_status; }
    bool strokeActive() const { return m_strokeActive; }

    bool setEnabled(bool on);
    bool setMode(const QString& id);
    void setRadius(double fraction);
    void setStrength(double s);
    bool setFalloff(const QString& id);
    bool setMirrorAxis(const QString& id);

    /// Viewport hooks (screen position in widget pixels, like a mouse event).
    bool beginStroke(OgreWidget* widget, const QPoint& pos);
    void updateStroke(OgreWidget* widget, const QPoint& pos);
    void endStroke();

    /// One whole stroke through the same hooks: `screenPoints` (widget pixels) or, when empty, `worldPoints`
    /// projected through the widget's camera. Returns the number of dabs applied, -1 + `error` on failure.
    int strokePoints(OgreWidget* widget, const std::vector<QPoint>& screenPoints, const std::vector<Ogre::Vector3>& worldPoints,
                     QString* error);

    /// Brush ring under the cursor (armed, no stroke running). `clearHover` hides it.
    void updateHover(OgreWidget* widget, const QPoint& pos);
    void clearHover();

    /// World position -> widget pixels (false when behind the camera).
    static bool worldToScreen(OgreWidget* widget, const Ogre::Vector3& world, QPoint* out);

signals:
    void changed();

private:
    SculptController() = default;
    ~SculptController() override = default;
    static SculptController* m_pSingleton;

    Ogre::Entity* selectedEntity(QString* why = nullptr) const;
    bool hit(OgreWidget* widget, const QPoint& pos, const EditableMesh* mesh, Ogre::Vector3* localHit, Ogre::Vector3* localDir,
             Ogre::Vector3* localNormal = nullptr) const;
    void drawRing(Ogre::Entity* entity, const Ogre::Vector3& localCenter, const Ogre::Vector3& localNormal, float localRadius);
    void dab(const Ogre::Vector3& center, const Ogre::Vector3& delta);
    void flush();
    void setStatus(const QString& s) { m_status = s; emit changed(); }

    bool m_enabled = false;
    QString m_mode = QStringLiteral("inflate");
    double m_radius = 0.08, m_strength = 0.5;
    QString m_falloff = QStringLiteral("smooth");
    QString m_mirror = QStringLiteral("off");
    QString m_status;

    // brush ring + hover geometry
    Ogre::ManualObject* m_ring = nullptr;
    Ogre::SceneNode* m_ringNode = nullptr;
    std::unique_ptr<EditableMesh> m_hoverMesh;
    const Ogre::Mesh* m_hoverIdentity = nullptr;
    float m_hoverDiagonal = 1.0f;

    // stroke state
    bool m_strokeActive = false;
    bool m_flushPending = false;
    int m_dabs = 0;
    std::string m_name;
    const Ogre::Mesh* m_identity = nullptr;
    std::unique_ptr<EditableMesh> m_mesh;
    std::vector<std::vector<Ogre::Vector3>> m_rest, m_restNormals;
    float m_radiusLocal = 0.1f;
    Ogre::Vector3 m_lastDab = Ogre::Vector3::ZERO, m_grabLast = Ogre::Vector3::ZERO, m_grabDir = Ogre::Vector3::UNIT_Z;
};
