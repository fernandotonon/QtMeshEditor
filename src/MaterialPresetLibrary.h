#ifndef MATERIAL_PRESET_LIBRARY_H
#define MATERIAL_PRESET_LIBRARY_H

#include <QObject>
#include <QStringList>
#include <QVariant>
#include <QVariantList>
#include <QQmlEngine>

class MaterialPresetLibrary : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(QStringList presetNames READ presetNames CONSTANT)

public:
    static MaterialPresetLibrary* instance();
    static MaterialPresetLibrary* qmlInstance(QQmlEngine* engine, QJSEngine* scriptEngine);
    static void kill();

    QStringList presetNames() const;
    Q_INVOKABLE void applyPreset(const QString& name);

    // ── Stylized shader presets (epic #743) ────────────────────────────
    /// True for the NPR family (Toon, Outline, Rim Light, Matcap, ...).
    Q_INVOKABLE bool isStylized(const QString& name) const;
    /// One-line description of a stylized preset ("" otherwise).
    Q_INVOKABLE QString presetDescription(const QString& name) const;
    /// Tunables of a stylized preset as a QVariantList of maps:
    /// {key, label, isColour, value (float, or "#rrggbb" for colours),
    ///  min, max}. Values are the CURRENT ones of the preset's material (the
    /// defaults until edited). Empty for a non-stylized name.
    Q_INVOKABLE QVariantList presetTunables(const QString& name);
    /// Set one tunable on the preset's material (shared by every mesh using
    /// it). `value` is a number, or a colour ("#rrggbb"/QColor name) for a
    /// colour tunable. Returns false for an unknown preset/key/value.
    Q_INVOKABLE bool setPresetTunable(const QString& name, const QString& key,
                                      const QVariant& value);
    /// Preview thumbnail swatches {base, shade, accent} as "#rrggbb" strings.
    Q_INVOKABLE QVariantMap presetSwatch(const QString& name) const;
    /// The Ogre material name a preset applies ("Preset/<name>").
    static QString materialNameForPreset(const QString& name);

    /// PBR workflow tagging keys for templates. Slice E ships the
    /// material structure (six canonical TUS slots, defined as
    /// kPbrSlots in MaterialPresetLibrary.cpp — albedo / normal_map
    /// / metallic / roughness / ao / emissive); slice F will swap in
    /// real PBR shading by reading the slot names plus the
    /// "pbr_workflow" user-object binding (kPbrWorkflowKey) on the
    /// Pass without recreating the material.
    static const char* kPbrWorkflowKey;          // "pbr_workflow" (user-binding key)
    static const char* kPbrWorkflowMetallic;     // "metallic_roughness"
    static const char* kPbrWorkflowSpecular;     // "specular_glossiness"
    static const char* kPbrWorkflowUnlit;        // "unlit"

signals:
    void presetApplied(const QString& name);
    void presetTunableChanged(const QString& name, const QString& key);

private:
    MaterialPresetLibrary();
    ~MaterialPresetLibrary() override = default;
    static MaterialPresetLibrary* m_pSingleton;
};

#endif // MATERIAL_PRESET_LIBRARY_H
