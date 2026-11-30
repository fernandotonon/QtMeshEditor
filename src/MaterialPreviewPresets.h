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

#ifndef MATERIALPREVIEWPRESETS_H
#define MATERIALPREVIEWPRESETS_H

// Channel-isolate quick presets for the layered material preview (epic #610,
// Slice C #613). A preset is a RULE, not a fixed (pass, unit) list, so one
// preset applies to any material: "turn off every Normal unit" resolves to
// different indices on different materials. Pure data — no Ogre, no GL — the
// Ogre side only describes the material (PassInfo / UnitInfo) and applies the
// resolved Toggles.
//
// Bundled presets are defined in C++ (the BrushPresetLibrary precedent) so they
// cannot go missing from an install; custom ones are JSON in
// <AppData>/preview_presets/ and override a bundled preset only by never
// sharing its id (a custom save with a bundled id is refused).

#include "MaterialPreviewState.h"

#include <QJsonObject>
#include <QString>
#include <QVector>

namespace MaterialPreview {

struct Preset {
    enum class TusMode { None = 0, OffRoles, OffExceptRoles };

    QString id;            ///< stable slug, also the file stem base
    QString label;
    QString description;
    bool bundled = false;

    TusMode tusMode = TusMode::None;
    QSet<int> roles;       ///< Role values the tusMode refers to
    bool outlinePassesOff = false;   ///< disable passes that look like toon outlines
    QSet<int> passesOff;   ///< explicit pass indices (custom presets saved from a pattern)
    bool iblOff = false;   ///< also switch the HDR/IBL contribution off (#617)

    bool isValid() const { return !id.isEmpty() && !label.isEmpty(); }
};

/// What the resolver needs to know about one pass / unit.
struct PassInfo { int pass = 0; bool outline = false; };
struct UnitInfo { int pass = 0; int unit = 0; Role role = Role::Unknown; };

/// Outline-pass heuristic: a name that says so, or a later pass that culls FRONT
/// faces (the inverted-hull outline). A first pass is never an outline.
bool isOutlinePass(const QString& passName, int passIndex, bool cullsFrontFaces);

/// The toggle set a preset produces for a material described by passes/units.
/// Only units listed in \p units (callers list the swappable ones) can be
/// turned off.
Toggles resolve(const Preset& preset, const QVector<PassInfo>& passes,
                const QVector<UnitInfo>& units);

/// Preset to show while painting a Paint v2 channel (PaintChannelNS::id() strings,
/// plus "vertexcolor"); "" for anything that is not a channel-routed tool (#616).
QString presetIdForPaintChannel(const QString& channelId);

/// Derive a custom preset from a hand-made toggle pattern: the roles of the
/// units that are off become an OffRoles rule, the off passes are kept by index.
Preset presetFromPattern(const QString& label, const Toggles& toggles,
                         const QVector<UnitInfo>& units);

const QVector<Preset>& bundledPresets();
/// User presets from <AppData>/preview_presets/ (empty without a QCoreApplication).
QVector<Preset> customPresets();
/// Bundled first, then custom.
QVector<Preset> allPresets();
bool findPreset(const QString& id, Preset& out);

/// slug of a label ("My Preset!" -> "my_preset"); never empty.
QString slugFor(const QString& label);

/// Persist a custom preset. Returns "" on success or an error message. A bundled
/// id, an empty label or an unwritable directory is refused.
QString saveCustomPreset(const Preset& p);
bool deleteCustomPreset(const QString& id);

QJsonObject toJson(const Preset& p);
bool fromJson(const QJsonObject& o, Preset& out);

/// Directory the custom presets live in ("" when unavailable).
QString customPresetsDirectory();

} // namespace MaterialPreview

#endif // MATERIALPREVIEWPRESETS_H
