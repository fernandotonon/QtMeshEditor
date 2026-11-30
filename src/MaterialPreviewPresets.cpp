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

#include "MaterialPreviewPresets.h"

#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include <algorithm>

namespace MaterialPreview {

namespace {

using TM = Preset::TusMode;

Preset make(const char* id, const char* label, const char* desc, TM mode,
            std::initializer_list<Role> roles, bool outline = false, bool iblOff = false)
{
    Preset p;
    p.id = QLatin1String(id);
    p.label = QLatin1String(label);
    p.description = QLatin1String(desc);
    p.bundled = true;
    p.tusMode = mode;
    for (Role r : roles) p.roles.insert(static_cast<int>(r));
    p.outlinePassesOff = outline;
    p.iblOff = iblOff;
    return p;
}

QVector<Preset> buildBundled()
{
    return {
        make("default", "Default (all on)", "Clear every toggle.", TM::None, {}),
        make("albedo_only", "Albedo only",
             "Base colour and lighting only: normal, roughness, metallic, AO, emissive and height maps off, "
             "and the HDR environment (IBL) contribution off.",
             TM::OffRoles, {Role::Normal, Role::Roughness, Role::Metallic, Role::AO,
                            Role::Emissive, Role::Height}, false, /*iblOff*/ true),
        make("clay", "Untextured (clay)", "Every texture off; the surface renders as lit grey clay.",
             TM::OffRoles, {Role::BaseColor, Role::Normal, Role::Roughness, Role::Metallic,
                            Role::AO, Role::Emissive, Role::Height, Role::Unknown}),
        make("lit_grey", "Lit grey", "Alias of Untextured (clay).",
             TM::OffRoles, {Role::BaseColor, Role::Normal, Role::Roughness, Role::Metallic,
                            Role::AO, Role::Emissive, Role::Height, Role::Unknown}),
        make("pbr_sans_normal", "PBR sans normal",
             "Only the normal maps off: shows what the base colour contributes without the baked-in relief.",
             TM::OffRoles, {Role::Normal}),
        make("emissive_only", "Emissive only", "Every texture except the emissive maps off.",
             TM::OffExceptRoles, {Role::Emissive}),
        // The issue also pushes roughness through a debug-display pass; that is
        // part of Slice G. Here: base colour off, so the packed maps stand out.
        make("roughness_preview", "Roughness preview", "Base colour off.",
             TM::OffRoles, {Role::BaseColor}),
        // Paint v2 auto-isolate (#616): what to look at while painting one channel.
        make("normal_isolate", "Normal isolate",
             "Base colour, roughness, metallic and emissive maps off; the normal map and the lighting stay.",
             TM::OffRoles, {Role::BaseColor, Role::Roughness, Role::Metallic, Role::Emissive}),
        make("metallic_isolate", "Metallic isolate", "Every texture except the metallic (packed ORM) map off.",
             TM::OffExceptRoles, {Role::Metallic}),
        make("ao_isolate", "AO isolate", "Every texture except the ambient-occlusion map off.",
             TM::OffExceptRoles, {Role::AO}),
        make("toon_outline_off", "Toon outline off",
             "Disables passes that look like toon outlines (named so, or an inverted-hull pass).",
             TM::None, {}, true),
    };
}

QSet<int> intSet(const QJsonValue& v)
{
    QSet<int> s;
    for (const QJsonValue& x : v.toArray()) s.insert(x.toInt());
    return s;
}

QJsonArray sortedArray(const QSet<int>& s)
{
    QList<int> l(s.begin(), s.end());
    std::sort(l.begin(), l.end());
    QJsonArray a;
    for (int i : l) a.append(i);
    return a;
}

} // namespace

bool isOutlinePass(const QString& passName, int passIndex, bool cullsFrontFaces)
{
    if (passName.contains(QLatin1String("outline"), Qt::CaseInsensitive)
        || passName.contains(QLatin1String("silhouette"), Qt::CaseInsensitive))
        return true;
    return passIndex > 0 && cullsFrontFaces;
}

Toggles resolve(const Preset& preset, const QVector<PassInfo>& passes,
                const QVector<UnitInfo>& units)
{
    Toggles t;
    t.passesOff = preset.passesOff;
    t.iblOff = preset.iblOff;
    if (preset.outlinePassesOff)
        for (const PassInfo& p : passes)
            if (p.outline) t.passesOff.insert(p.pass);
    for (const UnitInfo& u : units) {
        const bool listed = preset.roles.contains(static_cast<int>(u.role));
        const bool off = (preset.tusMode == TM::OffRoles && listed)
                         || (preset.tusMode == TM::OffExceptRoles && !listed);
        if (off) t.tusOff.insert({u.pass, u.unit});
    }
    return t;
}

Preset presetFromPattern(const QString& label, const Toggles& toggles,
                         const QVector<UnitInfo>& units)
{
    Preset p;
    p.label = label.trimmed();
    p.id = slugFor(p.label);
    p.tusMode = TM::OffRoles;
    p.passesOff = toggles.passesOff;
    p.iblOff = toggles.iblOff;
    for (const UnitInfo& u : units)
        if (toggles.tusOff.contains({u.pass, u.unit})) p.roles.insert(static_cast<int>(u.role));
    if (p.roles.isEmpty()) p.tusMode = TM::None;   // (a pattern may still carry passes / ibl)
    return p;
}

const QVector<Preset>& bundledPresets()
{
    static const QVector<Preset> kBundled = buildBundled();
    return kBundled;
}

QString presetIdForPaintChannel(const QString& channelId)
{
    // Ids are PaintChannelNS::id(); Height has no slot of its own (it bakes into Normal).
    if (channelId == QLatin1String("basecolor")) return QStringLiteral("albedo_only");
    if (channelId == QLatin1String("normal") || channelId == QLatin1String("height"))
        return QStringLiteral("normal_isolate");
    if (channelId == QLatin1String("roughness")) return QStringLiteral("roughness_preview");
    if (channelId == QLatin1String("metallic")) return QStringLiteral("metallic_isolate");
    if (channelId == QLatin1String("ao")) return QStringLiteral("ao_isolate");
    if (channelId == QLatin1String("emissive")) return QStringLiteral("emissive_only");
    if (channelId == QLatin1String("vertexcolor")) return QStringLiteral("clay");   // see the stroke clearly
    return {};
}

QString slugFor(const QString& label)
{
    QString s;
    for (const QChar c : label.trimmed().toLower()) {
        if (c.isLetterOrNumber() && c.unicode() < 128) s.append(c);
        else if (c == QLatin1Char(' ') || c == QLatin1Char('_') || c == QLatin1Char('-')) s.append(QLatin1Char('_'));
    }
    return s.isEmpty() ? QStringLiteral("preset") : s;
}

QString customPresetsDirectory()
{
    if (!QCoreApplication::instance()) return {};
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (base.isEmpty()) return {};
    const QString dir = QDir(base).filePath(QStringLiteral("preview_presets"));
    QDir().mkpath(dir);
    return dir;
}

QJsonObject toJson(const Preset& p)
{
    QJsonObject o;
    o["schema"] = QStringLiteral("qtmesh-preview-preset-v1");
    o["id"] = p.id;
    o["label"] = p.label;
    o["description"] = p.description;
    o["tusMode"] = p.tusMode == TM::OffRoles ? "off_roles"
                 : p.tusMode == TM::OffExceptRoles ? "off_except_roles" : "none";
    QJsonArray roles;
    QStringList ids;
    for (int r : p.roles) ids << QLatin1String(roleId(static_cast<Role>(r)));
    ids.sort();
    for (const QString& s : ids) roles.append(s);
    o["roles"] = roles;
    o["outlinePassesOff"] = p.outlinePassesOff;
    o["iblOff"] = p.iblOff;
    o["passesOff"] = sortedArray(p.passesOff);
    return o;
}

bool fromJson(const QJsonObject& o, Preset& out)
{
    if (o.value("schema").toString() != QLatin1String("qtmesh-preview-preset-v1")) return false;
    Preset p;
    p.label = o.value("label").toString();
    p.id = o.value("id").toString();
    if (p.id.isEmpty()) p.id = slugFor(p.label);
    p.description = o.value("description").toString();
    const QString mode = o.value("tusMode").toString();
    if (mode == QLatin1String("off_roles")) p.tusMode = TM::OffRoles;
    else if (mode == QLatin1String("off_except_roles")) p.tusMode = TM::OffExceptRoles;
    else if (mode == QLatin1String("none") || mode.isEmpty()) p.tusMode = TM::None;
    else return false;   // an unknown mode must not silently become "none"
    for (const QJsonValue& v : o.value("roles").toArray()) {
        bool found = false;
        for (int r = 0; r < static_cast<int>(Role::Count); ++r)
            if (v.toString() == QLatin1String(roleId(static_cast<Role>(r)))) {
                p.roles.insert(r);
                found = true;
            }
        if (!found) return false;
    }
    p.outlinePassesOff = o.value("outlinePassesOff").toBool();
    p.iblOff = o.value("iblOff").toBool();
    p.passesOff = intSet(o.value("passesOff"));
    if (!p.isValid()) return false;
    out = p;
    return true;
}

static QString fileFor(const QString& id)
{
    const QString dir = customPresetsDirectory();
    if (dir.isEmpty()) return {};
    return QDir(dir).filePath(id + QStringLiteral(".json"));
}

QVector<Preset> customPresets()
{
    QVector<Preset> out;
    const QString dir = customPresetsDirectory();
    if (dir.isEmpty()) return out;
    const QStringList files = QDir(dir).entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
    for (const QString& f : files) {
        QFile file(QDir(dir).filePath(f));
        if (!file.open(QIODevice::ReadOnly)) continue;
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        Preset p;
        if (!doc.isObject() || !fromJson(doc.object(), p)) continue;
        // A hand-edited file claiming a bundled id would shadow it; ignore it.
        bool clash = false;
        for (const Preset& b : bundledPresets()) clash = clash || b.id == p.id;
        if (clash) continue;
        p.bundled = false;
        out.append(p);
    }
    return out;
}

QVector<Preset> allPresets()
{
    QVector<Preset> all = bundledPresets();
    all += customPresets();
    return all;
}

bool findPreset(const QString& id, Preset& out)
{
    for (const Preset& p : allPresets())
        if (p.id == id) { out = p; return true; }
    return false;
}

QString saveCustomPreset(const Preset& in)
{
    Preset p = in;
    p.label = p.label.trimmed();
    if (p.label.isEmpty()) return QStringLiteral("Preset name is empty");
    p.id = slugFor(p.label);
    for (const Preset& b : bundledPresets())
        if (b.id == p.id) return QStringLiteral("'%1' is a built-in preset name").arg(p.label);
    const QString path = fileFor(p.id);
    if (path.isEmpty()) return QStringLiteral("No writable preset directory");
    // "My Pattern!" and "my pattern" share a slug: never silently replace another
    // preset — only the same label may overwrite (an explicit update).
    if (QFileInfo::exists(path)) {
        QFile existing(path);
        Preset old;
        if (existing.open(QIODevice::ReadOnly)
            && fromJson(QJsonDocument::fromJson(existing.readAll()).object(), old)
            && old.label != p.label)
            return QStringLiteral("A preset named '%1' already exists (same file name as '%2')")
                .arg(old.label, p.label);
    }
    QSaveFile f(path);   // atomic: a short write must not truncate an existing preset
    if (!f.open(QIODevice::WriteOnly)) return QStringLiteral("Cannot write %1").arg(path);
    const QByteArray bytes = QJsonDocument(toJson(p)).toJson(QJsonDocument::Indented);
    if (f.write(bytes) != bytes.size() || !f.commit()) return QStringLiteral("Write failed");
    return {};
}

bool deleteCustomPreset(const QString& id)
{
    for (const Preset& b : bundledPresets())
        if (b.id == id) return false;
    const QString path = fileFor(id);
    return !path.isEmpty() && QFile::remove(path);
}

} // namespace MaterialPreview
