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

#include "MaterialPreviewState.h"
#include "HDR/HdrIblRtss.h"

#include "MaterialPreviewPresets.h"
#include "SentryReporter.h"

#include <OgreMaterial.h>
#include <OgreMaterialManager.h>
#include <OgreTechnique.h>
#include <OgrePass.h>
#include <OgreTextureUnitState.h>
#include <OgreTextureManager.h>
#include <OgreRTShaderSystem.h>
#include <OgreImage.h>
#include <OgreHardwarePixelBuffer.h>
#include <OgreRoot.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace MaterialPreview {

const char* roleId(Role r)
{
    switch (r) {
    case Role::BaseColor: return "basecolor";
    case Role::Normal:    return "normal";
    case Role::Roughness: return "roughness";
    case Role::Metallic:  return "metallic";
    case Role::AO:        return "ao";
    case Role::Emissive:  return "emissive";
    case Role::Height:    return "height";
    default:              return "unknown";
    }
}

static bool hasAny(const QString& s, std::initializer_list<const char*> needles)
{
    for (const char* n : needles)
        if (s.contains(QLatin1String(n), Qt::CaseInsensitive)) return true;
    return false;
}

Role roleFromName(const QString& tusName, const QString& textureName, int unitIndex)
{
    // The TUS name wins (canonical slot names); the texture file name is only a
    // hint for units that were never named.
    for (const QString& s : {tusName, textureName}) {
        if (s.isEmpty()) continue;
        if (hasAny(s, {"normal", "nrm", "bump"}))              return Role::Normal;
        if (hasAny(s, {"rough", "gloss"}))                     return Role::Roughness;
        if (hasAny(s, {"metal", "orm", "arm"}))                return Role::Metallic;
        if (hasAny(s, {"occlusion", "_ao", "ao_", "ambient"})) return Role::AO;
        if (s.compare(QLatin1String("ao"), Qt::CaseInsensitive) == 0) return Role::AO;
        if (hasAny(s, {"emissi", "glow"}))                     return Role::Emissive;
        if (hasAny(s, {"height", "displace", "parallax"}))     return Role::Height;
        if (hasAny(s, {"albedo", "diffuse", "basecolor", "base_color", "color", "colour"}))
            return Role::BaseColor;
    }
    return unitIndex == 0 ? Role::BaseColor : Role::Unknown;
}

Rgba neutralRgba(Role r)
{
    switch (r) {
    case Role::Normal:    return {128, 128, 255, 255};  // flat tangent-space normal
    case Role::Roughness: return {128, 128, 128, 255};  // 0.5
    case Role::Metallic:  return {255, 128, 128, 255};  // packed ORM: AO 1, rough 0.5, metal 0.5
    case Role::Emissive:  return {0, 0, 0, 255};        // nothing emitted
    case Role::Height:    return {128, 128, 128, 255};  // mid height
    case Role::AO:
    case Role::BaseColor:
    default:              return {255, 255, 255, 255};  // multiplicative identity
    }
}

QString neutralTextureName(Role r)
{
    return QStringLiteral("__QME_PreviewNeutral_%1").arg(QLatin1String(roleId(r)));
}

bool parseSpec(const QString& spec, QVector<SpecOp>& out, QString* error)
{
    out.clear();
    auto fail = [&](const QString& msg) {
        out.clear();
        if (error) *error = msg;
        return false;
    };
    for (const QString& rawItem : spec.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const QString item = rawItem.trimmed();
        if (item.isEmpty()) continue;
        const int eq = item.indexOf(QLatin1Char('='));
        const int colon = item.indexOf(QLatin1Char(':'));
        if (eq < 0 || colon < 0 || colon > eq)
            return fail(QStringLiteral("Malformed item '%1' (expected pass:N=off or tus:P.U=off)").arg(item));

        const QString kind = item.left(colon).trimmed().toLower();
        const QString target = item.mid(colon + 1, eq - colon - 1).trimmed();
        const QString state = item.mid(eq + 1).trimmed().toLower();

        SpecOp op;
        if (state == QLatin1String("on") || state == QLatin1String("true") || state == QLatin1String("1"))
            op.enabled = true;
        else if (state == QLatin1String("off") || state == QLatin1String("false") || state == QLatin1String("0"))
            op.enabled = false;
        else
            return fail(QStringLiteral("Bad state '%1' in '%2' (use on/off)").arg(state, item));

        bool ok1 = false, ok2 = true;
        if (kind == QLatin1String("pass")) {
            op.isPass = true;
            op.pass = target.toInt(&ok1);
        } else if (kind == QLatin1String("tus")) {
            op.isPass = false;
            const QStringList parts = target.split(QLatin1Char('.'));
            if (parts.size() != 2)
                return fail(QStringLiteral("Bad texture-unit target '%1' in '%2' (expected P.U)").arg(target, item));
            op.pass = parts[0].toInt(&ok1);
            op.unit = parts[1].toInt(&ok2);
        } else {
            return fail(QStringLiteral("Unknown kind '%1' in '%2' (use pass or tus)").arg(kind, item));
        }
        if (!ok1 || !ok2 || op.pass < 0 || (!op.isPass && op.unit < 0))
            return fail(QStringLiteral("Bad index in '%1'").arg(item));
        out.push_back(op);
    }
    return true;
}

} // namespace MaterialPreview

using namespace MaterialPreview;

MaterialPreviewState* MaterialPreviewState::m_pSingleton = nullptr;
int MaterialPreviewState::s_exportDepth = 0;

MaterialPreviewState* MaterialPreviewState::instance()
{
    if (!m_pSingleton) m_pSingleton = new MaterialPreviewState();
    return m_pSingleton;
}

MaterialPreviewState* MaterialPreviewState::qmlInstance(QQmlEngine*, QJSEngine*)
{
    auto* inst = instance();
    QQmlEngine::setObjectOwnership(inst, QQmlEngine::CppOwnership);
    return inst;
}

void MaterialPreviewState::kill()
{
    delete m_pSingleton;
    m_pSingleton = nullptr;
}

// ---------------------------------------------------------------- helpers ---

namespace {

Ogre::MaterialPtr findMaterial(const QString& name)
{
    auto* mm = Ogre::MaterialManager::getSingletonPtr();
    if (!mm || name.isEmpty()) return {};
    return mm->getByName(name.toStdString());
}

bool isSourceTechnique(const Ogre::Technique* t)
{
    return t->getSchemeName() != Ogre::MSN_SHADERGEN;
}

QString passKey(unsigned tech, unsigned pass)
{
    return QStringLiteral("%1/%2").arg(tech).arg(pass);
}

QString unitKey(unsigned tech, unsigned pass, unsigned unit)
{
    return QStringLiteral("%1/%2/%3").arg(tech).arg(pass).arg(unit);
}

/// A unit whose texture can be exchanged for a 1x1 neutral without breaking it.
bool swappable(const Ogre::TextureUnitState* tus)
{
    return tus->getContentType() == Ogre::TextureUnitState::CONTENT_NAMED
        && tus->getNumFrames() == 1
        && tus->getTextureType() == Ogre::TEX_TYPE_2D
        && !tus->getTextureName().empty();
}

} // namespace

void MaterialPreviewState::ensureNeutral(Role r)
{
    auto& tm = Ogre::TextureManager::getSingleton();
    const std::string name = neutralTextureName(r).toStdString();
    if (tm.resourceExists(name)) return;

    const Rgba c = neutralRgba(r);
    auto tex = tm.createManual(name, Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME,
                               Ogre::TEX_TYPE_2D, 1, 1, 0, Ogre::PF_BYTE_RGBA);
    unsigned char px[4] = {c.r, c.g, c.b, c.a};
    Ogre::PixelBox box(1, 1, 1, Ogre::PF_BYTE_RGBA, px);
    tex->getBuffer()->blitFromMemory(box);
}

void MaterialPreviewState::regenerate(Ogre::Material* mat)
{
    // Same recipe as MaterialEditorQML::regenerateRtssShaders: the generated
    // technique is a COPY of the source, so it has to be rebuilt to see the edit.
    if (auto* sg = Ogre::RTShader::ShaderGenerator::getSingletonPtr()) {
        const Ogre::String scheme = Ogre::RTShader::ShaderGenerator::DEFAULT_SCHEME_NAME;
        try {
            sg->invalidateMaterial(scheme, mat->getName(), mat->getGroup());
            sg->validateMaterial(scheme, mat->getName(), mat->getGroup());
        } catch (const Ogre::Exception&) {
            // Lazy rebuild on the next render is fine.
        }
    }
}

namespace {
bool isNeutralName(const QString& n)
{
    for (int r = 0; r < static_cast<int>(MaterialPreview::Role::Count); ++r)
        if (n == MaterialPreview::neutralTextureName(static_cast<MaterialPreview::Role>(r))) return true;
    return false;
}
} // namespace

// The RTSS-generated technique is a COPY the exporters also walk
// (forEachNamedTexture visits every technique), and regenerating it after a
// toggle copied the preview into it. Its originals are the SOURCE record's:
// a generated (pass, unit) maps to the same (pass, unit) of the source.
void MaterialPreviewState::restoreGenerated(Ogre::Material* mat, Entry& e)
{
    // Originals are recorded on the generated technique's OWN passes/units (its
    // layout can differ from the source's); stale keys (a regenerated technique)
    // are skipped, and a unit is restored only while it still holds our neutral.
    for (auto it = e.origGenPass.cbegin(); it != e.origGenPass.cend(); ++it) {
        const QStringList k = it.key().split(QLatin1Char('/'));
        if (k.size() != 2) continue;
        const unsigned t = k[0].toUInt(), p = k[1].toUInt();
        if (t >= mat->getNumTechniques() || isSourceTechnique(mat->getTechnique(t))) continue;
        auto* tech = mat->getTechnique(t);
        if (p >= tech->getNumPasses()) continue;
        tech->getPass(p)->setColourWriteEnabled(it->r, it->g, it->b, it->a);
        tech->getPass(p)->setDepthWriteEnabled(it->depth);
    }
    for (auto it = e.origGenTexture.cbegin(); it != e.origGenTexture.cend(); ++it) {
        const QStringList k = it.key().split(QLatin1Char('/'));
        if (k.size() != 3) continue;
        const unsigned t = k[0].toUInt(), p = k[1].toUInt(), u = k[2].toUInt();
        if (t >= mat->getNumTechniques() || isSourceTechnique(mat->getTechnique(t))) continue;
        auto* tech = mat->getTechnique(t);
        if (p >= tech->getNumPasses() || u >= tech->getPass(p)->getNumTextureUnitStates()) continue;
        auto* tus = tech->getPass(p)->getTextureUnitState(u);
        if (isNeutralName(QString::fromStdString(tus->getTextureName())))
            tus->setTextureName(it->toStdString());
    }
    e.origGenPass.clear();
    e.origGenTexture.clear();
}

void MaterialPreviewState::applyGenerated(Ogre::Material* mat, Entry& e)
{
    for (unsigned t = 0; t < mat->getNumTechniques(); ++t) {
        auto* tech = mat->getTechnique(t);
        if (isSourceTechnique(tech)) continue;
        for (unsigned p = 0; p < tech->getNumPasses(); ++p) {
            auto* pass = tech->getPass(p);
            if (!e.toggles.passEnabled(static_cast<int>(p))) {
                PassSaved saved;
                pass->getColourWriteEnabled(saved.r, saved.g, saved.b, saved.a);
                saved.depth = pass->getDepthWriteEnabled();
                e.origGenPass.insert(passKey(t, p), saved);
                pass->setColourWriteEnabled(false);
                pass->setDepthWriteEnabled(false);
            }
            for (unsigned u = 0; u < pass->getNumTextureUnitStates(); ++u) {
                if (e.toggles.tusEnabled(static_cast<int>(p), static_cast<int>(u))) continue;
                auto* tus = pass->getTextureUnitState(u);
                if (!swappable(tus)) continue;
                const QString orig = QString::fromStdString(tus->getTextureName());
                const Role role = roleFromName(QString::fromStdString(tus->getName()), orig,
                                               static_cast<int>(u));
                ensureNeutral(role);
                e.origGenTexture.insert(unitKey(t, p, u), orig);
                tus->setTextureName(neutralTextureName(role).toStdString());
            }
        }
    }
}

void MaterialPreviewState::restoreEntry(Ogre::Material* mat, Entry& e)
{
    restoreGenerated(mat, e);
    for (unsigned t = 0; t < mat->getNumTechniques(); ++t) {
        auto* tech = mat->getTechnique(t);
        if (!isSourceTechnique(tech)) continue;
        for (unsigned p = 0; p < tech->getNumPasses(); ++p) {
            auto* pass = tech->getPass(p);
            const auto ps = e.origPass.constFind(passKey(t, p));
            if (ps != e.origPass.constEnd()) {
                pass->setColourWriteEnabled(ps->r, ps->g, ps->b, ps->a);
                pass->setDepthWriteEnabled(ps->depth);
            }
            for (unsigned u = 0; u < pass->getNumTextureUnitStates(); ++u) {
                const auto ot = e.origTexture.constFind(unitKey(t, p, u));
                if (ot == e.origTexture.constEnd()) continue;
                auto* tus = pass->getTextureUnitState(u);
                // A texture the user bound while the unit was off is the new
                // original: restoring the stale one would silently undo the edit
                // (e.g. before the material text is serialized).
                if (isNeutralName(QString::fromStdString(tus->getTextureName())))
                    tus->setTextureName(ot->toStdString());
            }
        }
    }
    // IBL intensity (every technique: the RTSS copy reads its own pass binding).
    for (unsigned t = 0; t < mat->getNumTechniques(); ++t) {
        auto* tech = mat->getTechnique(t);
        for (unsigned p = 0; p < tech->getNumPasses(); ++p) {
            const auto oe = e.origEnv.constFind(passKey(t, p));
            if (oe == e.origEnv.constEnd()) continue;
            auto& ub = tech->getPass(p)->getUserObjectBindings();
            if (std::isnan(*oe)) ub.eraseUserAny(HdrIblRtss::kPbrEnvIntensityKey);
            else ub.setUserAny(HdrIblRtss::kPbrEnvIntensityKey, Ogre::Any(*oe));
        }
    }
    e.origPass.clear();
    e.origTexture.clear();
    e.origEnv.clear();
}

void MaterialPreviewState::applyEntry(Ogre::Material* mat, Entry& e, bool doRegenerate)
{
    // Put everything back first, then apply the CURRENT toggles on top. This
    // keeps apply idempotent and makes "on" the single code path for restoring.
    // (A texture re-bound by the user while its unit was off is picked up
    // below: the unit no longer holds our neutral, so what it holds IS the new
    // original.)
    QHash<QString, QString> carried;
    for (unsigned t = 0; t < mat->getNumTechniques(); ++t) {
        auto* tech = mat->getTechnique(t);
        if (!isSourceTechnique(tech)) continue;
        for (unsigned p = 0; p < tech->getNumPasses(); ++p) {
            auto* pass = tech->getPass(p);
            for (unsigned u = 0; u < pass->getNumTextureUnitStates(); ++u) {
                const QString k = unitKey(t, p, u);
                const auto ot = e.origTexture.constFind(k);
                if (ot == e.origTexture.constEnd()) continue;
                const QString cur = QString::fromStdString(pass->getTextureUnitState(u)->getTextureName());
                if (!isNeutralName(cur)) carried.insert(k, cur);   // user changed it meanwhile
            }
        }
    }
    // restoreEntry would overwrite the user's change with the stale original;
    // drop those from the restore set first.
    for (auto it = carried.cbegin(); it != carried.cend(); ++it)
        e.origTexture.remove(it.key());
    restoreEntry(mat, e);

    for (unsigned t = 0; t < mat->getNumTechniques(); ++t) {
        auto* tech = mat->getTechnique(t);
        if (!isSourceTechnique(tech)) continue;
        for (unsigned p = 0; p < tech->getNumPasses(); ++p) {
            auto* pass = tech->getPass(p);
            if (!e.toggles.passEnabled(static_cast<int>(p))) {
                PassSaved saved;
                pass->getColourWriteEnabled(saved.r, saved.g, saved.b, saved.a);
                saved.depth = pass->getDepthWriteEnabled();
                e.origPass.insert(passKey(t, p), saved);
                pass->setColourWriteEnabled(false);
                pass->setDepthWriteEnabled(false);
            }
            for (unsigned u = 0; u < pass->getNumTextureUnitStates(); ++u) {
                if (e.toggles.tusEnabled(static_cast<int>(p), static_cast<int>(u))) continue;
                auto* tus = pass->getTextureUnitState(u);
                if (!swappable(tus)) continue;
                const QString orig = QString::fromStdString(tus->getTextureName());
                const Role role = roleFromName(QString::fromStdString(tus->getName()), orig,
                                               static_cast<int>(u));
                ensureNeutral(role);
                e.origTexture.insert(unitKey(t, p, u), orig);
                tus->setTextureName(neutralTextureName(role).toStdString());
            }
        }
    }
    applyGenerated(mat, e);
    if (e.toggles.iblOff) {
        for (unsigned t = 0; t < mat->getNumTechniques(); ++t) {
            auto* tech = mat->getTechnique(t);
            for (unsigned p = 0; p < tech->getNumPasses(); ++p) {
                auto& ub = tech->getPass(p)->getUserObjectBindings();
                const auto any = ub.getUserAny(HdrIblRtss::kPbrEnvIntensityKey);
                e.origEnv.insert(passKey(t, p),
                                 any.has_value() ? Ogre::any_cast<float>(any)
                                                 : std::numeric_limits<float>::quiet_NaN());
                ub.setUserAny(HdrIblRtss::kPbrEnvIntensityKey, Ogre::Any(0.0f));
            }
        }
    }
    if (doRegenerate) regenerate(mat);
}

// ------------------------------------------------------------- public API ---

bool MaterialPreviewState::setPassEnabled(const QString& material, int passIndex, bool enabled)
{
    auto mat = findMaterial(material);
    if (!mat || passIndex < 0) return false;
    bool exists = false;
    for (unsigned t = 0; t < mat->getNumTechniques() && !exists; ++t)
        exists = isSourceTechnique(mat->getTechnique(t))
                 && static_cast<unsigned>(passIndex) < mat->getTechnique(t)->getNumPasses();
    if (!exists) return false;

    if (editOverride()) {
        const auto* cur = effectiveToggles(material);
        MaterialPreview::Toggles t = cur ? *cur : MaterialPreview::Toggles{};
        if (enabled) t.passesOff.remove(passIndex);
        else         t.passesOff.insert(passIndex);
        return commitViewportToggles(material, t,
            QStringLiteral("pass %1 %2").arg(passIndex).arg(enabled ? "on" : "off"));
    }

    Entry& e = m_entries[material];
    e.preset.clear();   // hand edit: no longer a preset
    if (enabled) e.toggles.passesOff.remove(passIndex);
    else         e.toggles.passesOff.insert(passIndex);

    if (!suspended()) applyEntry(mat.get(), e, true);
    if (e.toggles.isEmpty() && e.origPass.isEmpty() && e.origTexture.isEmpty() && e.origEnv.isEmpty())
        m_entries.remove(material);

    SentryReporter::addBreadcrumb("material.preview.pass_toggle",
        QStringLiteral("%1 pass %2 %3").arg(material).arg(passIndex).arg(enabled ? "on" : "off"));
    emit previewStateChanged(material);
    return true;
}

bool MaterialPreviewState::setTextureUnitEnabled(const QString& material, int passIndex,
                                                 int unitIndex, bool enabled)
{
    auto mat = findMaterial(material);
    if (!mat || passIndex < 0 || unitIndex < 0) return false;

    // Validate against the live material: the unit must exist and, when it is
    // being turned off, be swappable.
    bool ok = false;
    for (unsigned t = 0; t < mat->getNumTechniques(); ++t) {
        auto* tech = mat->getTechnique(t);
        if (!isSourceTechnique(tech) || static_cast<unsigned>(passIndex) >= tech->getNumPasses())
            continue;
        auto* pass = tech->getPass(passIndex);
        if (static_cast<unsigned>(unitIndex) >= pass->getNumTextureUnitStates()) continue;
        auto* tus = pass->getTextureUnitState(unitIndex);
        // A unit that is already off holds our neutral, so it is "swappable"
        // as far as turning it back on goes.
        ok = enabled || swappable(tus);
        break;
    }
    if (!ok) return false;

    if (editOverride()) {
        const auto* cur = effectiveToggles(material);
        MaterialPreview::Toggles t = cur ? *cur : MaterialPreview::Toggles{};
        if (enabled) t.tusOff.remove({passIndex, unitIndex});
        else         t.tusOff.insert({passIndex, unitIndex});
        return commitViewportToggles(material, t,
            QStringLiteral("unit %1.%2 %3").arg(passIndex).arg(unitIndex).arg(enabled ? "on" : "off"));
    }

    Entry& e = m_entries[material];
    e.preset.clear();
    const TusKey key{passIndex, unitIndex};
    if (enabled) e.toggles.tusOff.remove(key);
    else         e.toggles.tusOff.insert(key);

    if (!suspended()) applyEntry(mat.get(), e, true);
    if (e.toggles.isEmpty() && e.origPass.isEmpty() && e.origTexture.isEmpty() && e.origEnv.isEmpty())
        m_entries.remove(material);

    SentryReporter::addBreadcrumb("material.preview.tus_toggle",
        QStringLiteral("%1 pass %2 unit %3 %4").arg(material).arg(passIndex).arg(unitIndex)
            .arg(enabled ? "on" : "off"));
    emit previewStateChanged(material);
    return true;
}

bool MaterialPreviewState::isPassEnabled(const QString& material, int passIndex) const
{
    const auto* t = effectiveToggles(material);
    return !t || t->passEnabled(passIndex);
}

bool MaterialPreviewState::isTextureUnitEnabled(const QString& material, int passIndex,
                                                int unitIndex) const
{
    const auto* t = effectiveToggles(material);
    return !t || t->tusEnabled(passIndex, unitIndex);
}

bool MaterialPreviewState::hasPreview(const QString& material) const
{
    if (const auto* vo = editOverride()) return vo->byMaterial.contains(material);
    return m_entries.contains(material);
}

int MaterialPreviewState::activeMaterialCount() const
{
    return m_entries.size();
}

void MaterialPreviewState::clear(const QString& material)
{
    if (auto* vo = editOverride()) {   // back to following the global state for this material
        if (vo->byMaterial.remove(material)) {
            vo->preset.remove(material);
            SentryReporter::addBreadcrumb("material.preview.viewport_override",
                QStringLiteral("%1 %2 reset").arg(vo->label, material));
            emit previewStateChanged(material);
        }
        return;
    }
    auto it = m_entries.find(material);
    if (it == m_entries.end()) return;
    if (auto mat = findMaterial(material)) {
        if (!suspended()) {
            restoreEntry(mat.get(), *it);
            regenerate(mat.get());
        }
    }
    m_entries.erase(it);
    SentryReporter::addBreadcrumb("material.preview.clear", material);
    emit previewStateChanged(material);
}

void MaterialPreviewState::clearAll()
{
    // While a viewport override is the edit target, "all" means ITS materials.
    const auto* vo = editOverride();
    const QStringList names = vo ? vo->byMaterial.keys() : m_entries.keys();
    for (const QString& n : names) clear(n);
}

QStringList MaterialPreviewState::describe(const QString& material) const
{
    const auto* t = effectiveToggles(material);
    return t ? describeToggles(*t) : QStringList{};
}

QStringList MaterialPreviewState::describeToggles(const MaterialPreview::Toggles& t)
{
    QStringList out;
    QList<int> passes(t.passesOff.begin(), t.passesOff.end());
    std::sort(passes.begin(), passes.end());
    for (int p : passes) out << QStringLiteral("pass:%1=off").arg(p);
    QList<TusKey> units(t.tusOff.begin(), t.tusOff.end());
    std::sort(units.begin(), units.end());
    for (const auto& k : units) out << QStringLiteral("tus:%1.%2=off").arg(k.first).arg(k.second);
    if (t.iblOff) out << QStringLiteral("ibl=off");
    return out;
}

void MaterialPreviewState::describeMaterial(Ogre::Material* mat,
                                            QVector<MaterialPreview::PassInfo>& passes,
                                            QVector<MaterialPreview::UnitInfo>& units,
                                            const Entry* entry) const
{
    QSet<int> seenPass;
    QSet<TusKey> seenUnit;
    for (unsigned t = 0; t < mat->getNumTechniques(); ++t) {
        auto* tech = mat->getTechnique(t);
        if (!isSourceTechnique(tech)) continue;
        for (unsigned p = 0; p < tech->getNumPasses(); ++p) {
            auto* pass = tech->getPass(p);
            if (!seenPass.contains(static_cast<int>(p))) {
                seenPass.insert(static_cast<int>(p));
                passes.append({static_cast<int>(p),
                               isOutlinePass(QString::fromStdString(pass->getName()),
                                             static_cast<int>(p),
                                             pass->getCullingMode() == Ogre::CULL_ANTICLOCKWISE)});
            }
            for (unsigned u = 0; u < pass->getNumTextureUnitStates(); ++u) {
                const TusKey key{static_cast<int>(p), static_cast<int>(u)};
                if (seenUnit.contains(key)) continue;
                auto* tus = pass->getTextureUnitState(u);
                if (!swappable(tus)) continue;
                seenUnit.insert(key);
                // A unit that is off holds our neutral; classify by what it WAS.
                QString tex = QString::fromStdString(tus->getTextureName());
                if (entry) {
                    const auto ot = entry->origTexture.constFind(unitKey(t, p, u));
                    if (ot != entry->origTexture.constEnd()) tex = *ot;
                }
                units.append({key.first, key.second,
                              roleFromName(QString::fromStdString(tus->getName()), tex,
                                           static_cast<int>(u))});
            }
        }
    }
}

bool MaterialPreviewState::setToggles(const QString& material, const Toggles& toggles)
{
    auto mat = findMaterial(material);
    if (!mat) return false;
    if (editOverride()) return commitViewportToggles(material, toggles, QStringLiteral("toggles"));
    if (toggles.isEmpty() && !m_entries.contains(material)) return true;   // already default
    Entry& e = m_entries[material];
    e.preset.clear();
    e.toggles = toggles;
    if (!suspended()) applyEntry(mat.get(), e, true);
    if (e.toggles.isEmpty() && e.origPass.isEmpty() && e.origTexture.isEmpty() && e.origEnv.isEmpty())
        m_entries.remove(material);
    emit previewStateChanged(material);
    return true;
}

bool MaterialPreviewState::applyPreset(const QString& material, const QString& presetId)
{
    Preset preset;
    if (!findPreset(presetId, preset)) return false;
    auto mat = findMaterial(material);
    if (!mat) return false;

    QVector<PassInfo> passes;
    QVector<UnitInfo> units;
    const auto it = m_entries.constFind(material);
    describeMaterial(mat.get(), passes, units, it == m_entries.constEnd() ? nullptr : &*it);
    if (!setToggles(material, resolve(preset, passes, units))) return false;

    // setToggles cleared the id; a preset that resolves to nothing leaves no
    // entry at all, which currentPreset() already reports as "default".
    if (auto* vo = editOverride()) {
        vo->preset[material] = presetId;
    } else {
        const auto e = m_entries.find(material);
        if (e != m_entries.end()) e->preset = presetId;
    }
    SentryReporter::addBreadcrumb("material.preview.preset_apply",
        QStringLiteral("%1 <- %2").arg(material, presetId));
    return true;
}

QString MaterialPreviewState::currentPreset(const QString& material) const
{
    QString preset;
    const auto* t = effectiveToggles(material, &preset);
    if (!t || t->isEmpty()) return QStringLiteral("default");
    return preset;
}

QStringList MaterialPreviewState::presetIds() const
{
    QStringList ids;
    for (const Preset& p : allPresets()) ids << p.id;
    return ids;
}

QString MaterialPreviewState::presetLabel(const QString& presetId) const
{
    Preset p;
    return findPreset(presetId, p) ? p.label : QString();
}

QString MaterialPreviewState::saveCurrentAsPreset(const QString& material, const QString& label)
{
    auto mat = findMaterial(material);
    if (!mat) return QStringLiteral("Material not found");
    const auto* t = effectiveToggles(material);
    if (!t || t->isEmpty()) return QStringLiteral("Nothing is toggled off");
    const auto g = m_entries.constFind(material);
    QVector<PassInfo> passes;
    QVector<UnitInfo> units;
    describeMaterial(mat.get(), passes, units, g == m_entries.constEnd() ? nullptr : &*g);
    const QString err = saveCustomPreset(presetFromPattern(label, *t, units));
    if (err.isEmpty())
        SentryReporter::addBreadcrumb("material.preview.preset_save", slugFor(label));
    return err;
}

bool MaterialPreviewState::deleteCustomPreset(const QString& presetId)
{
    return MaterialPreview::deleteCustomPreset(presetId);
}

QString MaterialPreviewState::unitRole(const QString& material, int passIndex, int unitIndex) const
{
    auto mat = findMaterial(material);
    if (!mat || mat->getNumTechniques() == 0) return {};
    for (unsigned t = 0; t < mat->getNumTechniques(); ++t) {
        auto* tech = mat->getTechnique(t);
        if (!isSourceTechnique(tech) || passIndex < 0
            || static_cast<unsigned>(passIndex) >= tech->getNumPasses()) continue;
        auto* pass = tech->getPass(passIndex);
        if (unitIndex < 0 || static_cast<unsigned>(unitIndex) >= pass->getNumTextureUnitStates())
            return {};
        auto* tus = pass->getTextureUnitState(unitIndex);
        // While the unit is off it holds a neutral — report the role the
        // ORIGINAL texture had, which is what the neutral was chosen for.
        QString tex = QString::fromStdString(tus->getTextureName());
        const auto e = m_entries.constFind(material);
        if (e != m_entries.constEnd()) {
            const auto ot = e->origTexture.constFind(unitKey(t, passIndex, unitIndex));
            if (ot != e->origTexture.constEnd()) tex = *ot;
        }
        return QLatin1String(roleId(roleFromName(QString::fromStdString(tus->getName()), tex,
                                                 unitIndex)));
    }
    return {};
}

void MaterialPreviewState::forgetMissingMaterials()
{
    for (auto it = m_entries.begin(); it != m_entries.end();) {
        if (!findMaterial(it.key())) it = m_entries.erase(it);
        else ++it;
    }
}

void MaterialPreviewState::suspendAll()
{
    ++m_suspend;
    if (m_suspend != 1) return;
    for (auto it = m_entries.begin(); it != m_entries.end(); ++it)
        if (auto mat = findMaterial(it.key())) restoreEntry(mat.get(), *it);
}

void MaterialPreviewState::resumeAll()
{
    if (m_suspend > 0) --m_suspend;
    if (m_suspend != 0 || s_exportDepth > 0) return;   // an outer scope is still open
    for (auto it = m_entries.begin(); it != m_entries.end(); ++it)
        if (auto mat = findMaterial(it.key())) applyEntry(mat.get(), *it, false);
}

MaterialPreviewState::ExportScope::ExportScope()
{
    // Counted even when nothing is previewed yet: a toggle that arrives while the
    // save pumps the event loop must update the state without touching the live
    // materials (applied when the outermost scope ends).
    ++s_exportDepth;
    // Never construct the singleton just to find out there is nothing to do.
    if (!m_pSingleton || m_pSingleton->m_entries.isEmpty()) return;
    m_active = true;
    m_pSingleton->suspendAll();
}

MaterialPreviewState::ExportScope::~ExportScope()
{
    if (s_exportDepth > 0) --s_exportDepth;
    if (!m_pSingleton) return;
    if (m_active) {
        m_pSingleton->resumeAll();
    } else if (s_exportDepth == 0 && m_pSingleton->m_suspend == 0) {
        // Entries created mid-scope were recorded but not applied: do it now.
        for (auto it = m_pSingleton->m_entries.begin(); it != m_pSingleton->m_entries.end(); ++it)
            if (auto mat = findMaterial(it.key())) m_pSingleton->applyEntry(mat.get(), *it, true);
    }
}

// ------------------------------------------------- per-viewport overrides ---
// Slice E #615.

MaterialPreviewState::ViewportOverride* MaterialPreviewState::editOverride()
{
    if (!m_editViewport) return nullptr;
    auto it = m_viewports.find(m_editViewport);
    return it == m_viewports.end() ? nullptr : &*it;
}

const MaterialPreviewState::ViewportOverride* MaterialPreviewState::editOverride() const
{
    if (!m_editViewport) return nullptr;
    const auto it = m_viewports.constFind(m_editViewport);
    return it == m_viewports.constEnd() ? nullptr : &*it;
}

const Toggles* MaterialPreviewState::effectiveToggles(const QString& material, QString* preset) const
{
    if (const auto* vo = editOverride()) {
        const auto it = vo->byMaterial.constFind(material);
        if (it != vo->byMaterial.constEnd()) {
            if (preset) *preset = vo->preset.value(material);
            return &*it;
        }
    }
    const auto g = m_entries.constFind(material);
    if (g == m_entries.constEnd()) return nullptr;
    if (preset) *preset = g->preset;
    return &g->toggles;
}

bool MaterialPreviewState::commitViewportToggles(const QString& material, const Toggles& t,
                                                 const QString& crumb)
{
    auto* vo = editOverride();
    if (!vo) return false;
    vo->byMaterial.insert(material, t);   // kept even when empty: "explicitly fully lit"
    vo->preset.remove(material);
    SentryReporter::addBreadcrumb("material.preview.viewport_override",
        QStringLiteral("%1 %2 %3").arg(vo->label, material, crumb));
    emit previewStateChanged(material);
    return true;
}

bool MaterialPreviewState::viewportIsManual(const void* key) const
{
    return key && m_viewports.contains(key);
}

QString MaterialPreviewState::viewportLabel(const void* key) const
{
    return m_viewports.value(key).label;
}

void MaterialPreviewState::setViewportManual(const void* key, const QString& label)
{
    if (!key || m_viewports.contains(key)) return;
    ViewportOverride vo;
    vo.label = label;
    for (auto it = m_entries.cbegin(); it != m_entries.cend(); ++it) {
        vo.byMaterial.insert(it.key(), it->toggles);
        vo.preset.insert(it.key(), it->preset);
    }
    m_viewports.insert(key, vo);
    SentryReporter::addBreadcrumb("material.preview.viewport_override", label + " manual");
    emit previewStateChanged(QString());
}

void MaterialPreviewState::setViewportFollow(const void* key)
{
    const auto it = m_viewports.find(key);
    if (it == m_viewports.end()) return;
    SentryReporter::addBreadcrumb("material.preview.viewport_override", it->label + " follow global");
    m_viewports.erase(it);
    emit previewStateChanged(QString());
}

bool MaterialPreviewState::inheritViewport(const void* dst, const QString& dstLabel, const void* src)
{
    if (!dst || dst == src) return false;
    ViewportOverride vo;
    vo.label = dstLabel;
    const auto sit = m_viewports.constFind(src);
    if (sit != m_viewports.constEnd()) {
        vo.byMaterial = sit->byMaterial;
        vo.preset = sit->preset;
    } else {
        for (auto it = m_entries.cbegin(); it != m_entries.cend(); ++it) {
            vo.byMaterial.insert(it.key(), it->toggles);
            vo.preset.insert(it.key(), it->preset);
        }
    }
    const QString srcLabel = sit != m_viewports.constEnd() ? sit->label : QStringLiteral("global/follow");
    m_viewports.insert(dst, vo);
    SentryReporter::addBreadcrumb("material.preview.viewport_override",
        QStringLiteral("%1 inherit from %2").arg(dstLabel, srcLabel));
    emit previewStateChanged(QString());
    return true;
}

void MaterialPreviewState::forgetViewport(const void* key)
{
    if (m_editViewport == key) m_editViewport = nullptr;
    if (m_viewports.remove(key) > 0) {
        SentryReporter::addBreadcrumb("material.preview.viewport_override", "viewport closed");
        emit previewStateChanged(QString());
    }
}

void MaterialPreviewState::setEditViewport(const void* key)
{
    if (m_editViewport == key) return;
    m_editViewport = key;
    emit previewStateChanged(QString());   // inspector re-reads its toggles
}

bool MaterialPreviewState::editingViewport() const
{
    return editOverride() != nullptr;
}

QString MaterialPreviewState::editViewportLabel() const
{
    const auto* vo = editOverride();
    return vo ? vo->label : QString();
}

QStringList MaterialPreviewState::viewportMaterials(const void* key) const
{
    QStringList l = m_viewports.value(key).byMaterial.keys();
    l.sort();
    return l;
}

QStringList MaterialPreviewState::describeViewport(const void* key, const QString& material) const
{
    const auto it = m_viewports.constFind(key);
    if (it == m_viewports.constEnd()) return {};
    const auto m = it->byMaterial.constFind(material);
    return m == it->byMaterial.constEnd() ? QStringList{} : describeToggles(*m);
}

void MaterialPreviewState::notifyViewportClosed(const void* key)
{
    if (m_pSingleton) m_pSingleton->forgetViewport(key);
}

// Swap the viewport's toggles onto the live materials while it renders. For
// each overridden material that differs from the global state: put the real
// values back (undoing the global preview), apply the override on top; the
// matching end() undoes the override and re-applies the global preview. No
// RTSS regeneration: only texture names / pass flags change, and the
// generated technique is mirrored by applyEntry.
void MaterialPreviewState::beginViewportPass(const void* key)
{
    if (suspended() || !m_activePass.isEmpty()) return;
    const auto vit = m_viewports.constFind(key);
    if (vit == m_viewports.constEnd()) return;
    for (auto it = vit->byMaterial.cbegin(); it != vit->byMaterial.cend(); ++it) {
        auto mat = findMaterial(it.key());
        if (!mat) continue;
        const auto g = m_entries.find(it.key());
        const Toggles globalT = g == m_entries.end() ? Toggles{} : g->toggles;
        if (it.value() == globalT) continue;
        if (g != m_entries.end()) restoreEntry(mat.get(), *g);
        PassRecord rec;
        rec.material = it.key();
        rec.tmp.toggles = it.value();
        applyEntry(mat.get(), rec.tmp, false);
        m_activePass.append(rec);
    }
}

void MaterialPreviewState::endViewportPass()
{
    for (PassRecord& rec : m_activePass) {
        auto mat = findMaterial(rec.material);
        if (!mat) continue;
        restoreEntry(mat.get(), rec.tmp);
        const auto g = m_entries.find(rec.material);
        if (g != m_entries.end()) applyEntry(mat.get(), *g, false);
    }
    m_activePass.clear();
}

MaterialPreviewState::ViewportPass::ViewportPass(const void* key)
{
    if (!m_pSingleton || m_pSingleton->m_viewports.isEmpty()) return;
    m_pSingleton->beginViewportPass(key);
    m_active = true;
}

MaterialPreviewState::ViewportPass::~ViewportPass()
{
    if (m_active && m_pSingleton) m_pSingleton->endViewportPass();
}

// ---------------------------------------- global snapshot (Slice F #616) ---

MaterialPreviewState::Snapshot MaterialPreviewState::snapshotGlobal(const QString& material) const
{
    Snapshot s;
    const auto it = m_entries.constFind(material);
    if (it != m_entries.constEnd()) {
        s.had = true;
        s.toggles = it->toggles;
        s.preset = it->preset;
    }
    return s;
}

bool MaterialPreviewState::applyPresetGlobal(const QString& material, const QString& presetId)
{
    const void* target = m_editViewport;
    m_editViewport = nullptr;
    const bool ok = applyPreset(material, presetId);
    m_editViewport = target;
    return ok;
}

bool MaterialPreviewState::restoreGlobal(const QString& material, const Snapshot& snap)
{
    const void* target = m_editViewport;
    m_editViewport = nullptr;
    bool ok = true;
    if (!snap.had) {
        clear(material);
    } else {
        ok = setToggles(material, snap.toggles);
        const auto it = m_entries.find(material);
        if (it != m_entries.end()) it->preset = snap.preset;
    }
    m_editViewport = target;
    return ok;
}

void MaterialPreviewState::notifyMaterialReplaced(const QString& material)
{
    if (!m_pSingleton) return;
    m_pSingleton->m_entries.remove(material);   // the old material is gone: nothing to restore
    for (auto it = m_pSingleton->m_viewports.begin(); it != m_pSingleton->m_viewports.end(); ++it) {
        it->byMaterial.remove(material);
        it->preset.remove(material);
    }
    emit m_pSingleton->previewStateChanged(material);
}

void MaterialPreviewState::noteAuthoredPassFlags(const QString& material, int passIndex,
                                                 bool r, bool g, bool b, bool a, bool depth)
{
    if (!m_pSingleton) return;
    auto it = m_pSingleton->m_entries.find(material);
    if (it == m_pSingleton->m_entries.end()) return;
    for (auto o = it->origPass.begin(); o != it->origPass.end(); ++o) {
        const QStringList k = o.key().split(QLatin1Char('/'));
        if (k.size() == 2 && k[1].toInt() == passIndex) {
            o->r = r; o->g = g; o->b = b; o->a = a; o->depth = depth;
        }
    }
}
