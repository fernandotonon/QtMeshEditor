#ifndef STYLIZED_SHADERS_H
#define STYLIZED_SHADERS_H

#include <QString>
#include <QStringList>
#include <QVector>
#include <array>

#include <OgreMaterial.h>
#include <OgreTexture.h>

/**
 * Stylized / NPR shader presets (epic #743): toon, outline, rim light, matcap,
 * hologram, x-ray, gooch, flat shaded, vertex colour.
 *
 * Delivery: real GLSL 150 programs (not FFP approximations). The program
 * SOURCES ARE EMBEDDED in this translation unit and registered with
 * HighLevelGpuProgramManager on first use, so a preset can never go missing
 * from a package (.app / .deb / Windows / Docker) or when the app runs outside
 * the dev tree — the epic's "packaging is a real risk" point is removed by
 * construction rather than audited path by path.
 *
 * The catalogue half (names, tunables, ranges) is pure data and unit-tested
 * without Ogre; the Ogre half builds/updates `Ogre::Material`s.
 *
 * Skinned meshes: the programs do not declare hardware skinning, so Ogre
 * skins them on the CPU (Entity falls back to software skinning when the
 * vertex program does not include skeletal animation) and the stylized
 * shaders see the already-posed positions/normals.
 */
namespace StylizedShaders {

enum class Look {
    Toon,
    ToonOutline,
    Outline,
    RimLight,
    Matcap,
    Hologram,
    XRay,
    Gooch,
    FlatShaded,
    VertexColor
};

/// A user-adjustable shader parameter. Float tunables use value[0]; colour
/// tunables use value[0..2] (linear RGB, 0..1).
struct Tunable {
    QString key;              ///< GLSL uniform name (also the CLI/MCP key)
    QString label;            ///< human label for the inspector
    bool isColour = false;
    std::array<float, 3> def{{0.f, 0.f, 0.f}};
    float minValue = 0.f;     ///< float tunables only
    float maxValue = 1.f;     ///< float tunables only
};

/// Preset display names, in UI order.
QStringList presetNames();
bool isStylizedPreset(const QString& name);
bool lookForName(const QString& name, Look* out);
QString nameForLook(Look look);
/// Short description of the look (tooltips / docs / MCP listing).
QString descriptionForLook(Look look);

/// Tunables of a look (empty for a non-stylized name).
QVector<Tunable> tunablesFor(Look look);
/// Clamp a float tunable into its declared range (colours: 0..1).
float clampTunable(const Tunable& t, float v);

/// Approximate swatch colours for GUI thumbnails: base, shadow/secondary, accent.
struct Swatch { std::array<float, 3> base, shade, accent; };
Swatch swatchFor(Look look);

// ── Ogre side ───────────────────────────────────────────────────────────

/// Register (once) and load every GLSL program. Returns false and fills
/// `error` with the compiler log if any program is missing or fails to
/// compile / is unsupported by the running render system.
bool ensurePrograms(QString* error = nullptr);
/// Names of every program this module defines (for tests / diagnostics).
QStringList programNames();

/// Rebuild `mat` as the given look: clears its techniques, adds the GLSL
/// passes (default scheme + RTSS scheme technique, so the viewport's
/// MSN_SHADERGEN scheme finds them without RTSS touching the programs) and
/// applies every tunable default. Returns false (material left as a plain
/// lit fallback of the look's base colour) when the programs are unusable.
bool buildMaterial(Ogre::MaterialPtr& mat, Look look, QString* error = nullptr);

/// Read / write a tunable on an already-built stylized material. `key` is a
/// Tunable::key; for colours `v` holds RGB. Returns false for unknown keys.
bool setTunable(Ogre::Material* mat, Look look, const QString& key,
                const std::array<float, 3>& v);
bool getTunable(const Ogre::Material* mat, Look look, const QString& key,
                std::array<float, 3>* out);

/// Bind the submesh's ORIGINAL diffuse texture to a built material (base pass
/// of every technique) and switch the shaders' `useTexture` on. Prefer `tex`
/// (embedded textures are not always resolvable by name); `texName` is the
/// fallback. Looks that ignore it (Hologram, X-Ray, Vertex Color) are unaffected.
bool setBaseTexture(Ogre::Material* mat, const Ogre::TexturePtr& tex, const QString& texName);
/// Remember / read which original material a texture variant was made from, so
/// re-applying a preset never chains variants of variants.
void setSourceMaterial(Ogre::Material* mat, const QString& sourceName);
QString sourceMaterialOf(const Ogre::Material* mat);

/// True when `mat` was built by buildMaterial (carries the look tag).
bool lookOfMaterial(const Ogre::Material* mat, Look* out);

/// Re-tag a material parsed from a .material sidecar (name Preset/<look>[/<source>]):
/// restores the look/source/tunable bindings that scripts cannot carry. False if it
/// is not a stylized-program material.
bool adoptLoadedMaterial(Ogre::Material* mat);
/// adoptLoadedMaterial over every Preset/* material; returns how many were restored.
int adoptAllLoadedMaterials();

} // namespace StylizedShaders

#endif // STYLIZED_SHADERS_H
