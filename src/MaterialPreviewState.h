/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
-----------------------------------------------------------------------------------
*/

#ifndef MATERIALPREVIEWSTATE_H
#define MATERIALPREVIEWSTATE_H

// Layered material preview (epic #610, Slices A #611 + B #612).
//
// A NON-DESTRUCTIVE, in-memory switchboard: turn off any pass or any texture
// unit (TUS) of a material, watch the viewport update, turn it back on. The
// state is never written to a .material file — every serializer site wraps
// itself in ExportScope, which puts the original values back for the duration
// of the write and re-applies the preview afterwards.
//
// Layout:
//   * namespace MaterialPreview — pure data (TUS role guess, neutral colours,
//     toggle set). No Ogre, unit-tested without a GL context.
//   * MaterialPreviewState — QML_SINGLETON adapter that applies the toggles to
//     the live Ogre material.
//
// Pass off  -> colour writes + depth writes disabled on the pass (the pass
//              stays in the technique, so the scheme/RTSS state is unharmed).
// TUS off   -> the unit is rebound to a 1x1 neutral texture for its channel
//              (white base colour, flat-blue normal, mid-grey roughness...).
//              The ORIGINAL texture name is remembered and re-bound on restore;
//              nothing is reloaded from disk.
// Only the source (non-RTSS) techniques are edited; the RTSS-generated copy is
// regenerated from them.

#include <QHash>
#include <QObject>
#include <QPair>
#include <QSet>
#include <QString>
#include <QVector>
#include <QStringList>
#include <QQmlEngine>

namespace Ogre { class Material; class Pass; }

namespace MaterialPreview {

/// What a texture unit carries, as far as the neutral replacement goes.
enum class Role { BaseColor = 0, Normal, Roughness, Metallic, AO, Emissive, Height, Unknown, Count };

/// Stable lowercase id for QML / breadcrumbs.
const char* roleId(Role r);

/// Guess a unit's role from its TUS name (the canonical slot names the PBR
/// pipeline binds: albedo/diffuse_map/normal_map/roughness/metallic/ao/emissive,
/// plus common texture-name hints). An unnamed or unrecognised unit is
/// BaseColor when it is the pass's first unit (the classic diffuse slot), else
/// Unknown. Unknown neutralises to white, which is the multiplicative identity.
Role roleFromName(const QString& tusName, const QString& textureName, int unitIndex);

/// 8-bit RGBA of the neutral 1x1 texture for a role.
struct Rgba { unsigned char r, g, b, a; };
Rgba neutralRgba(Role r);

/// Name of the shared neutral Ogre texture for a role.
QString neutralTextureName(Role r);

using TusKey = QPair<int, int>;  ///< (passIndex, unitIndex)

/// The set of toggles held for one material. Everything defaults to enabled.
struct Toggles {
    QSet<int> passesOff;
    QSet<TusKey> tusOff;
    /// Image-based lighting contributes nothing (pbr_environment_intensity 0) so
    /// a channel can be judged without the HDR environment's reflections.
    bool iblOff = false;

    bool isEmpty() const { return passesOff.isEmpty() && tusOff.isEmpty() && !iblOff; }
    bool passEnabled(int pass) const { return !passesOff.contains(pass); }
    bool tusEnabled(int pass, int unit) const { return !tusOff.contains({pass, unit}); }
    bool operator==(const Toggles& o) const { return passesOff == o.passesOff && tusOff == o.tusOff && iblOff == o.iblOff; }
    bool operator!=(const Toggles& o) const { return !(*this == o); }
};

/// One parsed toggle of the textual spec ("pass:0=off,tus:0.1=on").
struct SpecOp {
    bool isPass = true;
    int pass = 0;
    int unit = -1;        ///< -1 for a pass op
    bool enabled = true;
};

struct PassInfo;   // MaterialPreviewPresets.h
struct UnitInfo;

/// Parse "pass:<N>=on|off" and "tus:<P>.<U>=on|off" items, comma separated
/// (whitespace tolerated, case-insensitive; on/off/true/false/1/0). Returns
/// false and fills \p error on the first malformed item — a typo must not be
/// half-applied. An empty spec is valid (no ops).
bool parseSpec(const QString& spec, QVector<SpecOp>& out, QString* error = nullptr);

} // namespace MaterialPreview

class MaterialPreviewState : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    static MaterialPreviewState* instance();
    static MaterialPreviewState* qmlInstance(QQmlEngine* engine, QJSEngine* scriptEngine);
    static void kill();

    /// Suspends every preview in the process for its lifetime (the Ogre
    /// materials hold their real values), then re-applies it. Wrap EVERY
    /// serializer/export of a material in one. Nests; no-op when no preview is
    /// active. No RTSS regeneration (nothing renders in between).
    class ExportScope {
    public:
        ExportScope();
        ~ExportScope();
        ExportScope(const ExportScope&) = delete;
        ExportScope& operator=(const ExportScope&) = delete;
    private:
        bool m_active = false;
    };

    // ---- QML / script API (all by material NAME) --------------------------
    /// Turn a pass on/off. False when the material or pass does not exist.
    Q_INVOKABLE bool setPassEnabled(const QString& material, int passIndex, bool enabled);
    /// Turn a texture unit on/off (off = neutral texture). False when the
    /// material/pass/unit does not exist or the unit cannot be swapped (cube
    /// map, animated, shadow/compositor content, no texture bound).
    Q_INVOKABLE bool setTextureUnitEnabled(const QString& material, int passIndex,
                                           int unitIndex, bool enabled);
    Q_INVOKABLE bool isPassEnabled(const QString& material, int passIndex) const;
    Q_INVOKABLE bool isTextureUnitEnabled(const QString& material, int passIndex,
                                          int unitIndex) const;
    Q_INVOKABLE bool hasPreview(const QString& material) const;
    /// Number of materials currently carrying a preview.
    Q_INVOKABLE int activeMaterialCount() const;
    /// Restore one material completely and forget its toggles.
    Q_INVOKABLE void clear(const QString& material);
    Q_INVOKABLE void clearAll();
    /// "pass:0=off" / "tus:0.1=off" lines describing the current toggles
    /// (stable order) — the same grammar the CLI/MCP will take in Slice G.
    Q_INVOKABLE QStringList describe(const QString& material) const;
    /// Replace the material's whole toggle set in ONE apply (one RTSS
    /// regeneration) — what presets use. Units that cannot be swapped are
    /// skipped. Does not touch the preset id (see applyPreset).
    bool setToggles(const QString& material, const MaterialPreview::Toggles& toggles);
    /// Apply a bundled/custom preset (Slice C #613) by id. "default" clears.
    /// False for an unknown preset or material.
    Q_INVOKABLE bool applyPreset(const QString& material, const QString& presetId);
    /// Id of the preset last applied to the material, "" when the toggles were
    /// hand-edited since (or none), "default" when nothing is on.
    Q_INVOKABLE QString currentPreset(const QString& material) const;
    /// Ids / labels of every preset (bundled first) for pickers.
    Q_INVOKABLE QStringList presetIds() const;
    Q_INVOKABLE QString presetLabel(const QString& presetId) const;
    /// Save the material's current toggle pattern as a custom preset named
    /// \p label. "" on success, else the reason.
    Q_INVOKABLE QString saveCurrentAsPreset(const QString& material, const QString& label);
    Q_INVOKABLE bool deleteCustomPreset(const QString& presetId);
    // ---- Global snapshot / restore (Paint auto-isolate, Slice F #616) ------
    // These always act on the GLOBAL state, whatever viewport the inspector
    // currently targets.
    struct Snapshot { bool had = false; MaterialPreview::Toggles toggles; QString preset; };
    Snapshot snapshotGlobal(const QString& material) const;
    bool restoreGlobal(const QString& material, const Snapshot& snap);
    bool applyPresetGlobal(const QString& material, const QString& presetId);

    // ---- Per-viewport overrides (Slice E #615) -----------------------------
    // A viewport is "Follow global" (default) or "Manual": a Manual viewport
    // holds its OWN toggles per material, which win over the global state for
    // the materials it mentions (unmentioned materials follow the global
    // state). The override is only ever applied while THAT viewport renders
    // (ViewportPass), so it never reaches a serializer, an export or another
    // viewport. Viewports are identified by an opaque key (the OgreWidget).
    // While the inspector's target viewport is Manual, every toggle / preset /
    // clear above edits that viewport instead of the global state.
    bool viewportIsManual(const void* key) const;
    QString viewportLabel(const void* key) const;
    /// Make the viewport Manual, seeded with the current global state (so
    /// nothing visibly changes). No-op when it already is.
    void setViewportManual(const void* key, const QString& label);
    void setViewportFollow(const void* key);
    /// One-shot snapshot of \p src's effective state into \p dst (which becomes
    /// Manual). Not live. False when src == dst.
    bool inheritViewport(const void* dst, const QString& dstLabel, const void* src);
    /// Closing a viewport drops its override.
    void forgetViewport(const void* key);
    /// Which viewport the inspector edits (the focused one); null = global.
    void setEditViewport(const void* key);
    /// True when the inspector currently edits a Manual viewport.
    const void* editViewport() const { return m_editViewport; }
    Q_INVOKABLE bool editingViewport() const;
    Q_INVOKABLE QString editViewportLabel() const;
    /// Materials a viewport overrides / their toggles ("pass:0=off" lines).
    QStringList viewportMaterials(const void* key) const;
    QStringList describeViewport(const void* key, const QString& material) const;
    /// The material was removed and re-created under the same name (a re-parse):
    /// forget everything held for the OLD one (no restore: it is gone) — global
    /// entry and every viewport override.
    static void notifyMaterialReplaced(const QString& material);
    /// The editor wrote this pass's colour/depth flags itself: while the pass is
    /// previewed off, those are its new "real" values (static, never constructs).
    static void noteAuthoredPassFlags(const QString& material, int passIndex,
                                      bool r, bool g, bool b, bool a, bool depth);

    /// Static so a closing OgreWidget can call it without constructing the singleton.
    static void notifyViewportClosed(const void* key);

    /// RAII: swap a Manual viewport's toggles onto the live materials for the
    /// duration of that viewport's render. Costs nothing (no singleton
    /// construction, one hash lookup) when no viewport overrides anything.
    class ViewportPass {
    public:
        explicit ViewportPass(const void* key);
        ~ViewportPass();
        ViewportPass(const ViewportPass&) = delete;
        ViewportPass& operator=(const ViewportPass&) = delete;
    private:
        bool m_active = false;
    };

    /// Role the unit would be neutralised as (for tooltips).
    Q_INVOKABLE QString unitRole(const QString& material, int passIndex, int unitIndex) const;

    /// Drop toggles of materials that no longer exist; restore nothing (the
    /// material is gone). Called opportunistically.
    void forgetMissingMaterials();

signals:
    void previewStateChanged(const QString& materialName);

private:
    MaterialPreviewState() = default;
    ~MaterialPreviewState() override = default;

    struct PassSaved { bool r = true, g = true, b = true, a = true; bool depth = true; };   // all 4 colour-write flags
    struct Entry {
        MaterialPreview::Toggles toggles;
        // Original texture name per (technique, pass, unit) while a TUS is off.
        QHash<QString, QString> origTexture;
        // Original pass flags per (technique, pass) while a pass is off.
        QHash<QString, PassSaved> origPass;
        // pbr_environment_intensity per (technique, pass) while iblOff (NaN = no binding existed).
        QHash<QString, float> origEnv;
        // The RTSS-generated technique's OWN originals (its layout can differ from the source's).
        QHash<QString, QString> origGenTexture;
        QHash<QString, PassSaved> origGenPass;
        // Preset the toggles came from; cleared by any hand edit.
        QString preset;
    };
    struct ViewportOverride {
        QString label;
        QHash<QString, MaterialPreview::Toggles> byMaterial;   // present (even empty) = overridden
        QHash<QString, QString> preset;
    };
    struct PassRecord { QString material; Entry tmp; };

    static QStringList describeToggles(const MaterialPreview::Toggles& t);
    ViewportOverride* editOverride();
    const ViewportOverride* editOverride() const;
    /// Toggles in force for the inspector's target (override, else global).
    const MaterialPreview::Toggles* effectiveToggles(const QString& material,
                                                     QString* preset = nullptr) const;
    bool commitViewportToggles(const QString& material, const MaterialPreview::Toggles& t,
                               const QString& crumb);
    void beginViewportPass(const void* key);
    void endViewportPass();

    /// Describe the live material for the preset resolver (source techniques,
    /// swappable units only).
    void describeMaterial(Ogre::Material* mat, QVector<MaterialPreview::PassInfo>& passes,
                          QVector<MaterialPreview::UnitInfo>& units,
                          const Entry* entry) const;
    void applyEntry(Ogre::Material* mat, Entry& e, bool regenerate);
    void restoreEntry(Ogre::Material* mat, Entry& e);
    void restoreGenerated(Ogre::Material* mat, Entry& e);
    void applyGenerated(Ogre::Material* mat, Entry& e);
    bool suspended() const { return m_suspend > 0 || s_exportDepth > 0; }
    void regenerate(Ogre::Material* mat);
    static void ensureNeutral(MaterialPreview::Role r);
    void suspendAll();
    void resumeAll();

    QHash<QString, Entry> m_entries;
    QHash<const void*, ViewportOverride> m_viewports;   // key present == Manual
    const void* m_editViewport = nullptr;
    QVector<PassRecord> m_activePass;
    int m_suspend = 0;
    static int s_exportDepth;   // ExportScopes alive, even when no preview existed at their start
    static MaterialPreviewState* m_pSingleton;
};

#endif // MATERIALPREVIEWSTATE_H
