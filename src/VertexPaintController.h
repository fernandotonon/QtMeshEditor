/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#ifndef VERTEX_PAINT_CONTROLLER_H
#define VERTEX_PAINT_CONTROLLER_H

#include "BrushEngine.h"
#include "VertexBake.h"
#include "VertexPaintOps.h"
#include "VertexPalette.h"
#include "VertexShading.h"

#include <QColor>
#include <QJsonObject>
#include <QObject>
#include <QQmlEngine>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <set>
#include <string>
#include <vector>

namespace Ogre { class Entity; }

/**
 * VertexPaint authoring controller (epic #631). QML_SINGLETON.
 *
 * Two layers:
 *  - STATIC, entity-level operations (setShadingMode, fills, quantise, bakes,
 *    eyedropper, summary). They load the entity's EditableMesh, run a pure
 *    VertexPaint* function, write the result back and push ONE undo command.
 *    The CLI, the MCP tools and the GUI all call these, so they cannot drift.
 *    Faces are addressed in the GLOBAL face space (submeshes concatenated; a
 *    face is a polygon when the submesh has n-gons, else a triangle).
 *  - INSTANCE state for the live brush: stroke shading override, channel
 *    restriction, pen pressure, palette constraint and the flat-face overlay.
 *    The viewport stroke itself is driven by TexturePaintController's Vertex
 *    target, which calls paintDab().
 */
class VertexPaintController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(int strokeShading READ strokeShading WRITE setStrokeShading NOTIFY settingsChanged)
    Q_PROPERTY(QString channelMode READ channelMode WRITE setChannelMode NOTIFY settingsChanged)
    Q_PROPERTY(double penPressure READ penPressure WRITE setPenPressure NOTIFY settingsChanged)
    Q_PROPERTY(bool constrainToPalette READ constrainToPalette WRITE setConstrainToPalette NOTIFY settingsChanged)
    Q_PROPERTY(QString activePalette READ activePalette WRITE setActivePalette NOTIFY settingsChanged)
    Q_PROPERTY(QString fillMode READ fillMode WRITE setFillMode NOTIFY settingsChanged)
    Q_PROPERTY(QString wandMode READ wandMode WRITE setWandMode NOTIFY settingsChanged)
    Q_PROPERTY(int wandSharpAngle READ wandSharpAngle WRITE setWandSharpAngle NOTIFY settingsChanged)
    Q_PROPERTY(bool eyedropperNearestCorner READ eyedropperNearestCorner WRITE setEyedropperNearestCorner NOTIFY settingsChanged)
    Q_PROPERTY(bool showShadingOverlay READ showShadingOverlay WRITE setShowShadingOverlay NOTIFY settingsChanged)
    Q_PROPERTY(bool hasMeshSelection READ hasMeshSelection NOTIFY summaryChanged)
    Q_PROPERTY(int selectedFaceCount READ selectedFaceCount NOTIFY summaryChanged)
    Q_PROPERTY(QString shadingSummary READ shadingSummary NOTIFY summaryChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusChanged)
    Q_PROPERTY(bool statusIsError READ statusIsError NOTIFY statusChanged)

public:
    static VertexPaintController* instance();
    static VertexPaintController* qmlInstance(QQmlEngine* engine, QJSEngine* scriptEngine);
    static void kill();

    // ------------------------------------------------------------ results
    struct OpResult {
        bool ok = true;
        bool changed = false;
        bool topologyChanged = false;
        QString error;
        QJsonObject details;
    };
    /// Edit callback: mutate the submeshes; set *topology when vertices were split / merged.
    using EditFn = std::function<bool(std::vector<EditableSubMesh>&, bool* topology, QString* error)>;

    /// Load -> edit -> write back -> push ONE undo command (when `undoable` and an
    /// UndoManager exists). The one place every entity-level operation goes through.
    static OpResult editEntity(Ogre::Entity* entity, const QString& undoText, const QString& breadcrumb,
                               bool undoable, const EditFn& fn);
    static std::vector<EditableSubMesh> readSubMeshes(Ogre::Entity* entity);
    /// Resolve global face indices (empty list = every face when `allIfEmpty`).
    static bool resolveFaces(const std::vector<EditableSubMesh>& subs, const std::vector<int>& globalFaces,
                             bool allIfEmpty, std::vector<VertexPaint::FaceRef>* out, QString* error);

    // ----------------------------------------------- entity-level operations
    static QJsonObject shadingSummaryJson(Ogre::Entity* entity);
    /// Import hook (PS1 MAT): set the shading of EVERY face from `modesPerSubmesh[submesh][face]`
    /// (missing = Smooth) in one pass, marking the mesh as "shading authored". Not undoable
    /// (it is part of loading the file).
    static OpResult applyImportedShading(Ogre::Entity* entity, const std::vector<std::vector<uint8_t>>& modesPerSubmesh);
    static OpResult setShadingMode(Ogre::Entity* entity, const std::vector<int>& faces,
                                   FaceShadingMode mode, bool flattenColour, bool undoable = true);
    static OpResult fillFaces(Ogre::Entity* entity, const std::vector<int>& faces, const QColor& colour,
                              uint8_t channels = VertexPaint::ChAll, bool undoable = true);
    /// mode: "face" (the given faces) | "island" | "material" | "selection" (same as face).
    static OpResult fillByMode(Ogre::Entity* entity, const QString& mode, const std::vector<int>& faces,
                               const QColor& colour, const VertexPaint::IslandOptions& island,
                               bool undoable = true);
    static OpResult fillRandomPalette(Ogre::Entity* entity, const std::vector<int>& faces,
                                      const std::vector<VertexPalette::Swatch>& palette, uint32_t seed,
                                      bool undoable = true);
    static OpResult fillGradient(Ogre::Entity* entity, const std::vector<int>& faces, const QColor& from,
                                 const QColor& to, VertexPaint::GradientShape shape, bool undoable = true);
    static OpResult extractPalette(Ogre::Entity* entity, int count, VertexPalette::Algorithm algo);
    static OpResult quantizeToPalette(Ogre::Entity* entity, const std::vector<VertexPalette::Swatch>& palette,
                                      VertexPalette::Metric metric, bool undoable = true);
    static OpResult quantizeToPs1(Ogre::Entity* entity, bool undoable = true);
    static OpResult bakeAo(Ogre::Entity* entity, const VertexBake::AoOptions& opt, bool undoable = true);
    static OpResult bakeDirt(Ogre::Entity* entity, const VertexBake::DirtOptions& opt, bool undoable = true);
    static OpResult resetAlpha(Ogre::Entity* entity, bool undoable = true);
    static OpResult eyedropper(Ogre::Entity* entity, int face, const QJsonObject& where);
    /// Palette by name from ColorPaletteLibrary (bundled + custom); empty when unknown.
    static std::vector<VertexPalette::Swatch> paletteByName(const QString& name);

    // ----------------------------------------------------------- live brush
    int strokeShading() const { return static_cast<int>(m_strokeShading); }
    void setStrokeShading(int s);
    QString channelMode() const { return m_channelMode; }
    void setChannelMode(const QString& id);
    double penPressure() const { return m_penPressure; }
    void setPenPressure(double p);
    bool constrainToPalette() const { return m_constrain; }
    void setConstrainToPalette(bool on);
    QString activePalette() const { return m_activePalette; }
    void setActivePalette(const QString& name);
    /// Magic Wand behaviour on the Vertex target: "face" | "island" | "material" | "sharp".
    /// Bucket tool fill: "solid" | "random" (active palette) | "linear" | "radial" (FG -> BG gradient).
    QString fillMode() const { return m_fillMode; }
    void setFillMode(const QString& id);
    /// Run the current fill mode on the wand / Edit Mode selection.
    void fillSelectionWithMode();
    /// Bucket click: fill the current selection, or (none) the region the wand would select at `pt`.
    bool bucketFill(const EditableMesh& mesh, Ogre::Entity* entity, const Ogre::Vector3& pt);
    QString wandMode() const { return m_wandMode; }
    void setWandMode(const QString& id);
    int wandSharpAngle() const { return m_wandSharp; }
    /// One drag-scrubbed tolerance [0..1] shared by the sharp-edge angle (x120 deg) and the colour distance.
    double wandTolerance() const { return m_wandSharp / 120.0; }
    void setWandTolerance(double t) { setWandSharpAngle(static_cast<int>(std::lround(std::clamp(t, 0.0, 1.0) * 120.0))); }
    void setWandSharpAngle(int deg);
    /// Magic Wand click: select faces around `pt` (mesh-local). combine: 0 replace, 1 add, 2 subtract.
    /// Goes into Edit Mode's face selection while it is active, else into a paint-local selection.
    bool wandSelect(const EditableMesh& mesh, Ogre::Entity* entity, const Ogre::Vector3& pt, int combine);
    bool eyedropperNearestCorner() const { return m_nearestCorner; }
    void setEyedropperNearestCorner(bool on);
    bool showShadingOverlay() const { return m_showOverlay; }
    void setShowShadingOverlay(bool on);

    /// Reset the per-stroke state (gradient path length).
    void beginVertexStroke();
    /// One brush dab on the live paint mesh. Applies the stroke override, channel
    /// mask, pen pressure, palette constraint, symmetry and writes the GPU buffers.
    /// Returns true when something changed.
    bool paintDab(EditableMesh& mesh, Ogre::Entity* entity, VertexPaint::BrushParams params, int symmetryAxes,
                  const Ogre::Vector3& pivot, bool* topologyChanged);
    /// Eyedropper at a mesh-local point; returns the sampled colour.
    bool eyedrop(const EditableMesh& mesh, const Ogre::Vector3& localPoint, QColor* out);
    /// Push the undo command for a finished viewport stroke.
    void finishStroke(Ogre::Entity* entity, std::vector<EditableSubMesh> before, const std::vector<EditableSubMesh>& after);

    bool hasMeshSelection() const;
    int selectedFaceCount() const;
    QString shadingSummary() const;
    QString statusMessage() const { return m_status; }
    bool statusIsError() const { return m_statusError; }

    // ----------------------------------------------------- GUI invokables
    Q_INVOKABLE void setSelectedFacesShading(const QString& modeId);
    Q_INVOKABLE void fillSelection();
    Q_INVOKABLE void clearWandSelection();
    bool hasWandSelection() const { return !m_wandFaces.empty(); }
    Q_INVOKABLE void fillSelectionRandomPalette(const QString& paletteName, int seed);
    Q_INVOKABLE void fillSelectionGradient(bool radial);
    Q_INVOKABLE void extractPaletteFromMesh(int count, const QString& algorithm, const QString& paletteName);
    Q_INVOKABLE void quantizeMeshToPalette(const QString& paletteName, const QString& metric);
    Q_INVOKABLE void quantizeMeshToPs1();
    Q_INVOKABLE void bakeAmbientOcclusion(int samples, double distancePct, const QString& target, bool multiply);
    Q_INVOKABLE void bakeDirtMask(double strength, double threshold);
    Q_INVOKABLE void resetVertexAlpha();
    Q_INVOKABLE QStringList paletteNames() const;
    Q_INVOKABLE void refreshSummary();

signals:
    void settingsChanged();
    void summaryChanged();
    void statusChanged();

private:
    VertexPaintController();
    ~VertexPaintController() override;
    Q_DISABLE_COPY_MOVE(VertexPaintController)

    Ogre::Entity* targetEntity() const;
    std::vector<int> editSelectionAsFaces(Ogre::Entity* entity) const;
    void report(const OpResult& r, const QString& okText);
    void refreshOverlay();
    void clearOverlay();

    VertexPaint::StrokeShading m_strokeShading = VertexPaint::StrokeShading::Inherit;
    QString m_channelMode = QStringLiteral("all");
    double m_penPressure = 1.0;
    bool m_constrain = false;
    QString m_activePalette;
    bool m_nearestCorner = false;
    QString m_fillMode = QStringLiteral("solid");
    QString m_wandMode = QStringLiteral("island");
    int m_wandSharp = 30;
    std::set<int> m_wandFaces;   ///< global face indices selected by the wand outside Edit Mode
    std::string m_wandEntity;
    bool m_showOverlay = true;
    float m_strokePath = 0.0f;
    bool m_haveLastDab = false;
    Ogre::Vector3 m_lastDab = Ogre::Vector3::ZERO;
    std::vector<VertexPalette::Swatch> m_constrainPalette;
    QString m_status;
    bool m_statusError = false;
    QString m_summary;
    class OverlayState;
    OverlayState* m_overlay = nullptr;

    static VertexPaintController* s_instance;
};

#endif // VERTEX_PAINT_CONTROLLER_H
