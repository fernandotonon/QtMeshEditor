/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/

#ifndef ENVELOPECONTROLLER_H
#define ENVELOPECONTROLLER_H

#include "EnvelopeWeights.h"
#include "SkinWeights.h"

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <cstdint>
#include <vector>

class QJSEngine;
class QQmlEngine;
namespace Ogre {
class Entity;
class ManualObject;
class SceneNode;
}

/// Skel Slice I (#563) — Maya-style tubular envelope skinning UI.
///
/// Owns a per-entity EnvelopeWeights::Document, the painted-vertex
/// override mask used by envelope+paint mode, the translucent capsule
/// overlay, and the "Apply envelopes to weights" bake path (which
/// routes through SkinWeights::Algorithm::Envelope +
/// ComputeSkinWeightsCommand so it is undoable).
class EnvelopeController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool hasSkinnedSelection READ hasSkinnedSelection NOTIFY selectionChanged)
    Q_PROPERTY(bool hasBone READ hasBone NOTIFY envelopeChanged)
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY envelopeChanged)
    Q_PROPERTY(bool preservePaint READ preservePaint WRITE setPreservePaint NOTIFY envelopeChanged)
    Q_PROPERTY(bool showCapsules READ showCapsules WRITE setShowCapsules NOTIFY envelopeChanged)
    Q_PROPERTY(QStringList falloffIds READ falloffIds CONSTANT)
    Q_PROPERTY(int falloffIndex READ falloffIndex NOTIFY envelopeChanged)
    Q_PROPERTY(int maxInfluences READ maxInfluences NOTIFY envelopeChanged)
    Q_PROPERTY(double headRadius READ headRadius NOTIFY envelopeChanged)
    Q_PROPERTY(double tailRadius READ tailRadius NOTIFY envelopeChanged)
    Q_PROPERTY(double outerRadius READ outerRadius NOTIFY envelopeChanged)
    Q_PROPERTY(QString status READ status NOTIFY envelopeChanged)
    Q_PROPERTY(int paintedVertexCount READ paintedVertexCount NOTIFY envelopeChanged)

public:
    static EnvelopeController* instance();
    static EnvelopeController* qmlInstance(QQmlEngine* engine, QJSEngine* scriptEngine);
    static void kill();

    bool hasSkinnedSelection() const;
    bool hasBone() const;
    bool enabled() const { return m_enabled; }
    void setEnabled(bool on);
    bool preservePaint() const { return m_preservePaint; }
    void setPreservePaint(bool on);
    bool showCapsules() const { return m_showCapsules; }
    void setShowCapsules(bool on);
    QStringList falloffIds() const { return EnvelopeWeights::falloffIds(); }
    int falloffIndex() const;
    int maxInfluences() const;
    double headRadius() const;
    double tailRadius() const;
    double outerRadius() const;
    QString status() const { return m_status; }
    int paintedVertexCount() const;

    Q_INVOKABLE void setFalloffIndex(int index);
    Q_INVOKABLE void setMaxInfluences(int n);
    Q_INVOKABLE void setHeadRadius(double v);
    Q_INVOKABLE void setTailRadius(double v);
    Q_INVOKABLE void setOuterRadius(double v);

    /// Fit every bone's radii from nearby mesh verts. Undoable.
    Q_INVOKABLE bool autoFitSelected();
    /// Bake envelope weights into VertexBoneAssignments. Undoable.
    Q_INVOKABLE QVariantMap applyToWeights();
    /// Clear the painted override mask (envelope will refill those verts
    /// on the next apply). Does not change the mesh until apply.
    Q_INVOKABLE void clearPaintedMask();
    /// Drop painted overrides and re-bake envelopes over the whole mesh.
    Q_INVOKABLE QVariantMap resetPaintedToEnvelope();
    /// Fill the envelope-specific fields of `opts` (radii, falloff, painted
    /// mask, max influences) from this entity's document — so the Skin
    /// Weights dialog's "Envelope" algorithm uses the Inspector's envelopes.
    bool fillSkinOptions(Ogre::Entity* entity, SkinWeightsOptions& opts);

    /// Called from SkinWeightController while painting so envelope+paint
    /// mode can leave those verts alone on the next recompute.
    void markPaintedNear(Ogre::Entity* entity, const double center[3], double radius);
    /// Mark exact vertex indices (the brush's own, in ITS pose/index space).
    void markPaintedIndices(Ogre::Entity* entity, const std::vector<int>& indices, int vertexCount);
    /// Snapshot / restore of the painted mask (for undo).
    std::vector<std::uint8_t> paintedSnapshot(Ogre::Entity* entity) const;
    void applyPaintedMask(const QString& entityName, const std::vector<std::uint8_t>& mask);

    /// Undo/redo support for EnvelopeDocCommand.
    void applyDocument(const QString& entityName, const EnvelopeWeights::Document& doc);
    EnvelopeWeights::Document documentFor(Ogre::Entity* entity) const;

signals:
    void selectionChanged();
    void envelopeChanged();
    void error(const QString& message);

private:
    explicit EnvelopeController(QObject* parent = nullptr);
    ~EnvelopeController() override;

    void bindSignals();
    void forgetNode(Ogre::SceneNode* node);
    Ogre::Entity* selectedEntity() const;
    QString selectedBoneName() const;
    EnvelopeWeights::Document* mutableDoc(Ogre::Entity* entity);
    void commitDoc(Ogre::Entity* entity,
                   EnvelopeWeights::Document before,
                   EnvelopeWeights::Document after,
                   const QString& text);
    void note(const QString& category, const QString& message) const;
    void setStatus(const QString& s);

    bool extractMeshLocals(Ogre::Entity* entity,
                           std::vector<float>* positions,
                           std::vector<EnvelopeWeights::BoneSegment>* bones,
                           QStringList* boneNames,
                           QString* error) const;
    void ensurePaintedMask(Ogre::Entity* entity, int vertexCount);
    const std::uint8_t* paintedMaskFor(Ogre::Entity* entity, int vertexCount);

    void rebuildOverlay();
    void destroyOverlay();
    void updateOverlay();
    void ensureMaterials();
    void drawCapsule(Ogre::ManualObject* mo,
                     const EnvelopeWeights::BoneSegment& seg,
                     double headR, double tailR, double outerR,
                     bool outerPass) const;

    QHash<Ogre::Entity*, EnvelopeWeights::Document> m_docs;
    QHash<Ogre::Entity*, std::vector<std::uint8_t>> m_painted;
    /// Stable storage for the pointer handed to SkinWeightsOptions
    /// during applyToWeights (must outlive ComputeSkinWeightsCommand::redo).
    std::vector<std::uint8_t> m_applyMaskScratch;

    bool m_enabled = false;
    bool m_preservePaint = true;
    bool m_showCapsules = true;
    QString m_status;

    Ogre::ManualObject* m_overlay = nullptr;
    Ogre::SceneNode* m_overlayNode = nullptr;
    Ogre::Entity* m_overlayEntity = nullptr;
    QTimer m_overlayTimer;

    static EnvelopeController* m_pSingleton;
    bool m_mgrBound = false;
    bool m_animBound = false;
    bool m_selBound = false;
};

#endif
