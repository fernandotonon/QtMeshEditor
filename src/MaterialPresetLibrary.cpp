#include "MaterialPresetLibrary.h"
#include "GamificationManager.h"
#include "HDR/HDREnvironmentManager.h"
#include "Manager.h"
#include "RTShaderHelper.h"
#include "SelectionSet.h"
#include "SentryReporter.h"
#include "StylizedShaders.h"
#include "UndoManager.h"
#include "commands/TransformCommands.h"
#include <Ogre.h>
#include <OgreRTShaderSystem.h>
#include <QColor>
#include <QHash>
#include <cmath>

MaterialPresetLibrary* MaterialPresetLibrary::m_pSingleton = nullptr;

MaterialPresetLibrary* MaterialPresetLibrary::instance()
{
    if (!m_pSingleton)
        m_pSingleton = new MaterialPresetLibrary();
    return m_pSingleton;
}

MaterialPresetLibrary* MaterialPresetLibrary::qmlInstance(QQmlEngine* engine, QJSEngine* scriptEngine)
{
    Q_UNUSED(engine);
    Q_UNUSED(scriptEngine);
    auto* inst = instance();
    QQmlEngine::setObjectOwnership(inst, QQmlEngine::CppOwnership);
    return inst;
}

void MaterialPresetLibrary::kill()
{
    delete m_pSingleton;
    m_pSingleton = nullptr;
}

MaterialPresetLibrary::MaterialPresetLibrary() : QObject(nullptr) {}

const char* MaterialPresetLibrary::kPbrWorkflowKey      = "pbr_workflow";
const char* MaterialPresetLibrary::kPbrWorkflowMetallic = "metallic_roughness";
const char* MaterialPresetLibrary::kPbrWorkflowSpecular = "specular_glossiness";
const char* MaterialPresetLibrary::kPbrWorkflowUnlit    = "unlit";

namespace {

// Canonical PBR texture-unit slot order. The runtime shading is
// Phong-approximated in slice E; slice F can read these slot names
// plus the pbr_workflow user binding to swap in a real PBR sub-render
// state without re-creating the material.
constexpr const char* kPbrSlots[] = {
    "albedo",      // base colour / diffuse
    "normal_map",  // tangent-space normal — name matches RTShaderHelper::applyNormalMap
    "metallic",    // metallic-roughness workflow only (specular-glossiness reuses for specular)
    "roughness",   // metallic-roughness workflow only (specular-glossiness reuses for glossiness)
    "ao",          // ambient occlusion
    "emissive"     // emissive map
};

// Configure a Pass with the six canonical PBR texture-unit slots in
// order. Slots are created with names only (no texture file) so the
// user can drag textures in via the existing Material Editor inspector.
// The albedo slot is given a 1×1 white fallback so the material renders
// before any texture is assigned.
void configurePbrSlots(Ogre::Pass* pass, const QString& workflow)
{
    // The `metallic`/`roughness` slots are canonical texture-unit names reused
    // across workflows. In METALLIC-ROUGHNESS they are BRDF specular-lobe
    // inputs (the real response comes from applyPbrIfTagged's Cook-Torrance
    // SRS) — modulating them into the FFP diffuse only darkens the surface, so
    // they're kept inert. In SPECULAR-GLOSSINESS the same two slots carry the
    // specular colour + glossiness, and that workflow stays on the FFP path
    // (applyPbrIfTagged skips it), so their FFP colour ops are the ONLY thing
    // that makes those maps visible — keep the legacy approximations there.
    const bool metalRough =
        workflow != MaterialPresetLibrary::kPbrWorkflowSpecular;
    for (const char* slotName : kPbrSlots) {
        Ogre::TextureUnitState* tus = pass->createTextureUnitState();
        tus->setName(slotName);
        // FFP approximations — see wirePbrSlotsForFFP in
        // MaterialEditorQML.cpp for the rationale per slot. Slice F
        // replaces these with a real PBR SubRenderState.
        const std::string n(slotName);
        if (n == "normal_map") {
            Ogre::RTShader::ShaderGenerator::_markNonFFP(tus);
        } else if (n == "albedo") {
            tus->setColourOperationEx(
                Ogre::LBX_MODULATE,
                Ogre::LBS_TEXTURE,
                Ogre::LBS_DIFFUSE);
        } else if (n == "ao") {
            tus->setColourOperationEx(
                Ogre::LBX_MODULATE,
                Ogre::LBS_TEXTURE,
                Ogre::LBS_DIFFUSE);
        } else if (n == "emissive") {
            tus->setColourOperationEx(
                Ogre::LBX_ADD,
                Ogre::LBS_TEXTURE,
                Ogre::LBS_CURRENT);
        } else if (n == "metallic") {
            if (metalRough) {
                // BRDF input — inert in FFP (real response via Cook-Torrance).
                Ogre::RTShader::ShaderGenerator::_markNonFFP(tus);
                tus->setColourOperationEx(
                    Ogre::LBX_SOURCE1, Ogre::LBS_CURRENT, Ogre::LBS_CURRENT);
            } else {
                // Spec-gloss: this slot is the SPECULAR map — brighten.
                tus->setColourOperationEx(
                    Ogre::LBX_ADD_SIGNED, Ogre::LBS_TEXTURE, Ogre::LBS_CURRENT);
            }
        } else if (n == "roughness") {
            if (metalRough) {
                Ogre::RTShader::ShaderGenerator::_markNonFFP(tus);
                tus->setColourOperationEx(
                    Ogre::LBX_SOURCE1, Ogre::LBS_CURRENT, Ogre::LBS_CURRENT);
            } else {
                // Spec-gloss: this slot is the GLOSSINESS map.
                tus->setColourOperationEx(
                    Ogre::LBX_MODULATE_X2, Ogre::LBS_TEXTURE, Ogre::LBS_CURRENT);
            }
        }
    }
}

void applyPbrTemplate(Ogre::MaterialPtr& mat,
                      const QString& workflow)
{
    Ogre::Pass* pass = mat->getTechnique(0)->getPass(0);
    if (workflow == MaterialPresetLibrary::kPbrWorkflowMetallic) {
        // Metallic-Roughness: neutral mid-gray albedo, mid shininess.
        // Real metallic/roughness response would need a custom shader;
        // for now we approximate "non-metal default" appearance.
        pass->setAmbient(Ogre::ColourValue(0.25f, 0.25f, 0.25f));
        pass->setDiffuse(Ogre::ColourValue(0.8f, 0.8f, 0.8f));
        pass->setSpecular(Ogre::ColourValue(0.5f, 0.5f, 0.5f));
        pass->setShininess(40.0f);
        pass->setLightingEnabled(true);
    } else if (workflow == MaterialPresetLibrary::kPbrWorkflowSpecular) {
        // Specular-Glossiness: brighter spec response baseline.
        pass->setAmbient(Ogre::ColourValue(0.25f, 0.25f, 0.25f));
        pass->setDiffuse(Ogre::ColourValue(0.8f, 0.8f, 0.8f));
        pass->setSpecular(Ogre::ColourValue(0.8f, 0.8f, 0.8f));
        pass->setShininess(60.0f);
        pass->setLightingEnabled(true);
    } else if (workflow == MaterialPresetLibrary::kPbrWorkflowUnlit) {
        // Unlit PBR: ignore lighting, treat albedo as final colour.
        pass->setLightingEnabled(false);
        pass->setDiffuse(Ogre::ColourValue::White);
    }
    configurePbrSlots(pass, workflow);

    // Tag the workflow on the pass so slice F can detect PBR intent
    // without name-matching the preset string. Ogre::Material doesn't
    // expose UserObjectBindings — Pass and Technique do — and the
    // pass-level tag is sufficient since PBR shading is per-pass.
    pass->getUserObjectBindings().setUserAny(
        MaterialPresetLibrary::kPbrWorkflowKey,
        Ogre::Any(Ogre::String(workflow.toStdString())));
}

struct HdrPresetConfig {
    float amb[3];
    float diff[3];
    float spec[3];
    float shininess;
    float alpha;
    float envIntensity;
    float tint[3];
    bool transparent;
};

void applyHdrPresetMaterial(Ogre::MaterialPtr& mat, const HdrPresetConfig& cfg)
{
    applyPbrTemplate(mat, MaterialPresetLibrary::kPbrWorkflowMetallic);
    Ogre::Pass* pass = mat->getTechnique(0)->getPass(0);
    pass->setAmbient(Ogre::ColourValue(cfg.amb[0], cfg.amb[1], cfg.amb[2]));
    pass->setDiffuse(Ogre::ColourValue(cfg.diff[0], cfg.diff[1], cfg.diff[2], cfg.alpha));
    pass->setSpecular(Ogre::ColourValue(cfg.spec[0], cfg.spec[1], cfg.spec[2]));
    pass->setShininess(cfg.shininess);
    pass->setLightingEnabled(true);
    if (cfg.transparent) {
        pass->setSceneBlending(Ogre::SBT_TRANSPARENT_ALPHA);
        pass->setDepthWriteEnabled(false);
    }
    RTShaderHelper::setPbrEnvIntensity(pass, cfg.envIntensity);
    RTShaderHelper::setPbrEnvTint(
        pass, Ogre::ColourValue(cfg.tint[0], cfg.tint[1], cfg.tint[2]));
}

const HdrPresetConfig* hdrPresetConfigForName(const QString& name)
{
    static const QHash<QString, HdrPresetConfig> kConfigs = {
        {QStringLiteral("Polished Metal (HDR)"),
         {{0.18f, 0.18f, 0.18f}, {0.82f, 0.82f, 0.84f}, {1.f, 1.f, 1.f}, 90.f, 1.f, 1.35f,
          {1.f, 1.f, 1.f}, false}},
        {QStringLiteral("Brushed Metal (HDR)"),
         {{0.15f, 0.15f, 0.15f}, {0.62f, 0.62f, 0.64f}, {0.55f, 0.55f, 0.55f}, 38.f, 1.f, 1.1f,
          {1.f, 1.f, 1.f}, false}},
        {QStringLiteral("Glass (HDR)"),
         {{0.05f, 0.05f, 0.06f}, {0.72f, 0.84f, 0.92f}, {1.f, 1.f, 1.f}, 110.f, 0.32f, 1.5f,
          {1.f, 1.f, 1.f}, true}},
        {QStringLiteral("Plastic (HDR)"),
         {{0.12f, 0.08f, 0.08f}, {0.82f, 0.18f, 0.16f}, {0.45f, 0.45f, 0.45f}, 32.f, 1.f, 1.0f,
          {1.f, 1.f, 1.f}, false}},
        {QStringLiteral("Painted Wood (HDR)"),
         {{0.18f, 0.12f, 0.08f}, {0.58f, 0.36f, 0.2f}, {0.12f, 0.1f, 0.08f}, 8.f, 1.f, 0.9f,
          {1.f, 0.96f, 0.9f}, false}},
        {QStringLiteral("Skin (HDR-friendly)"),
         {{0.22f, 0.16f, 0.14f}, {0.86f, 0.62f, 0.5f}, {0.18f, 0.14f, 0.12f}, 12.f, 1.f, 0.85f,
          {1.f, 0.95f, 0.9f}, false}},
        {QStringLiteral("Car Paint (HDR)"),
         {{0.08f, 0.04f, 0.12f}, {0.18f, 0.08f, 0.55f}, {0.9f, 0.9f, 0.95f}, 98.f, 1.f, 1.45f,
          {0.95f, 0.98f, 1.f}, false}},
    };
    const auto it = kConfigs.constFind(name);
    return it == kConfigs.constEnd() ? nullptr : &(*it);
}

bool isHdrPresetName(const QString& name)
{
    return name.contains(QStringLiteral("(HDR)"))
        || name.contains(QStringLiteral("HDR-friendly"), Qt::CaseInsensitive);
}


// ── Stylized presets keep the model's own diffuse texture ───────────────
// A stylized preset is a SHARED material, but a model's submeshes each have
// their own texture, so for every distinct original material we build a
// variant "Preset/<name>/<original>" of the stylized material with that
// material's diffuse texture bound (the shaders sample it through
// `textureAmount`). Submeshes without a texture use the plain preset material.

struct DiffuseSource {
    Ogre::TexturePtr tex;
    QString name;
    bool valid() const { return tex || !name.isEmpty(); }
};

DiffuseSource diffuseSourceOf(Ogre::Material* mat)
{
    DiffuseSource out;
    if (!mat || mat->getNumTechniques() == 0) return out;
    // Source (non-RTSS) technique 0, first pass carrying a colour texture.
    Ogre::Technique* tech = mat->getTechnique(0);
    DiffuseSource fallback;
    for (unsigned pi = 0; pi < tech->getNumPasses(); ++pi) {
        Ogre::Pass* pass = tech->getPass(static_cast<unsigned short>(pi));
        for (unsigned ui = 0; ui < pass->getNumTextureUnitStates(); ++ui) {
            Ogre::TextureUnitState* tus = pass->getTextureUnitState(static_cast<unsigned short>(ui));
            if (tus->getTextureType() != Ogre::TEX_TYPE_2D) continue;
            const QString unit = QString::fromStdString(tus->getName()).toLower();
            const QString texName = QString::fromStdString(tus->getTextureName());
            if (texName.isEmpty() && !tus->_getTexturePtr()) continue;
            if (texName.startsWith(QStringLiteral("__QME_PreviewNeutral"))) continue;
            // skip data maps: normal / roughness / metallic / ao / emissive / height
            if (unit.contains("normal") || unit.contains("rough") || unit.contains("metal")
                || unit == "ao" || unit.contains("emiss") || unit.contains("height")
                || texName.toLower().contains("normal"))
                continue;
            DiffuseSource cand{tus->_getTexturePtr(), texName};
            if (unit == "albedo" || unit == "diffuse_map") return cand;
            if (!fallback.valid()) fallback = cand;
        }
    }
    return fallback;
}

// The material a sub-entity had BEFORE any stylized preset touched it.
QString originalMaterialName(const std::string& current)
{
    auto* mgr = Ogre::MaterialManager::getSingletonPtr();
    if (!mgr || !mgr->resourceExists(current)) return QString::fromStdString(current);
    Ogre::MaterialPtr m = mgr->getByName(current);
    const QString src = StylizedShaders::sourceMaterialOf(m.get());
    return src.isEmpty() ? QString::fromStdString(current) : src;
}

// Returns the material to assign for `original` under the stylized `look`:
// the textured variant when the original has a diffuse texture, else `baseName`.
std::string stylizedVariantFor(const QString& presetName, StylizedShaders::Look look,
                               const std::string& baseName, const QString& original)
{
    auto* mgr = Ogre::MaterialManager::getSingletonPtr();
    if (!mgr || original.isEmpty()) return baseName;
    const std::string origStd = original.toStdString();
    if (!mgr->resourceExists(origStd)) return baseName;
    Ogre::MaterialPtr orig = mgr->getByName(origStd);
    StylizedShaders::Look origLook;
    if (StylizedShaders::lookOfMaterial(orig.get(), &origLook)) return baseName;  // already a stylized variant
    const DiffuseSource src = diffuseSourceOf(orig.get());
    if (!src.valid()) return baseName;

    const std::string variantName = baseName + "/" + origStd;
    if (mgr->resourceExists(variantName)) {
        // refresh in case the source's texture changed since the variant was built
        Ogre::MaterialPtr existing = mgr->getByName(variantName);
        StylizedShaders::setBaseTexture(existing.get(), src.tex, src.name);
        return variantName;
    }

    Ogre::MaterialPtr base = mgr->getByName(baseName);
    Ogre::MaterialPtr variant = mgr->create(variantName,
        Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME);
    if (!StylizedShaders::buildMaterial(variant, look)) {
        mgr->remove(variantName);
        return baseName;
    }
    // carry over any tunable edits made on the base preset
    for (const auto& t : StylizedShaders::tunablesFor(look)) {
        std::array<float, 3> v{};
        if (StylizedShaders::getTunable(base.get(), look, t.key, &v))
            StylizedShaders::setTunable(variant.get(), look, t.key, v);
    }
    if (!StylizedShaders::setBaseTexture(variant.get(), src.tex, src.name)) {
        mgr->remove(variantName);
        return baseName;
    }
    StylizedShaders::setSourceMaterial(variant.get(), original);
    return variantName;
}

// Every material derived from a stylized preset (the base + its variants).
QList<Ogre::MaterialPtr> presetMaterials(const QString& name)
{
    QList<Ogre::MaterialPtr> out;
    auto* mgr = Ogre::MaterialManager::getSingletonPtr();
    if (!mgr) return out;
    const std::string base = MaterialPresetLibrary::materialNameForPreset(name).toStdString();
    const std::string prefix = base + "/";
    auto it = mgr->getResourceIterator();
    for (auto& kv : it) {
        const std::string& n = kv.second->getName();
        if (n == base || n.compare(0, prefix.size(), prefix) == 0)
            out.append(Ogre::static_pointer_cast<Ogre::Material>(kv.second));
    }
    return out;
}

} // namespace

QStringList MaterialPresetLibrary::presetNames() const
{
    return QStringList{"Plastic (Red)", "Plastic (Blue)", "Plastic (White)",
            "Metal (Silver)", "Metal (Gold)", "Metal (Copper)",
            "Wood (Oak)", "Wood (Birch)",
            "Glass (Clear)", "Glass (Tinted)",
            "Unlit (White)", "Wireframe",
            "Metallic-Roughness", "Specular-Glossiness", "Unlit PBR",
            "Polished Metal (HDR)", "Brushed Metal (HDR)", "Glass (HDR)",
            "Plastic (HDR)", "Painted Wood (HDR)", "Skin (HDR-friendly)",
            "Car Paint (HDR)"}
        + StylizedShaders::presetNames();
}

void MaterialPresetLibrary::applyPreset(const QString& name)
{
    auto* sel = SelectionSet::getSingleton();

    GamificationManager::noteFeature(QStringLiteral("material_editor"));

    const bool isHdrPreset = isHdrPresetName(name);
    if (isHdrPreset) {
        SentryReporter::addBreadcrumb(QStringLiteral("render.hdr.preset"), name);
        if (auto* hdrMgr = HDREnvironmentManager::getSingletonPtr()) {
            if (!hdrMgr->hasEnvironment())
                hdrMgr->loadEnvironment(QStringLiteral("studio_neutral.hdr"));
        }
    } else {
        SentryReporter::addBreadcrumb("ui.action",
            QString("Apply material preset: %1").arg(name));
    }

    auto* mgr = Ogre::MaterialManager::getSingletonPtr();
    if (!mgr) return;

    // Create or get material named after preset
    QString matName = "Preset/" + name;
    Ogre::MaterialPtr mat;
    if (mgr->resourceExists(matName.toStdString())) {
        mat = mgr->getByName(matName.toStdString());
    } else {
        mat = mgr->create(matName.toStdString(), Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME);
        Ogre::Pass* pass = mat->getTechnique(0)->getPass(0);

        // PBR templates must be matched first: "Metallic-Roughness"
        // would otherwise hit the `name.startsWith("Metal")` branch
        // below and never run configurePbrSlots, leaving 0 TUS on the
        // pass. Specular-Glossiness and Unlit PBR are unambiguous but
        // we keep them grouped here for readability.
        StylizedShaders::Look stylizedLook;
        if (StylizedShaders::lookForName(name, &stylizedLook)) {
            // GLSL program passes (epic #743). A failed compile degrades to a
            // plain lit material inside buildMaterial, never to no material.
            QString shaderError;
            if (!StylizedShaders::buildMaterial(mat, stylizedLook, &shaderError))
                SentryReporter::addBreadcrumb(QStringLiteral("render.shader.stylized"),
                    QStringLiteral("fallback for %1: %2").arg(name, shaderError));
        } else if (name == "Metallic-Roughness") {
            applyPbrTemplate(mat, kPbrWorkflowMetallic);
        } else if (name == "Specular-Glossiness") {
            applyPbrTemplate(mat, kPbrWorkflowSpecular);
        } else if (name == "Unlit PBR") {
            applyPbrTemplate(mat, kPbrWorkflowUnlit);
        } else if (const HdrPresetConfig* hdrCfg = hdrPresetConfigForName(name)) {
            applyHdrPresetMaterial(mat, *hdrCfg);
        } else if (name.startsWith("Plastic")) {
            Ogre::ColourValue c(0.8f, 0.2f, 0.2f);
            if (name.contains("Blue"))  c = Ogre::ColourValue(0.2f, 0.3f, 0.9f);
            else if (name.contains("White")) c = Ogre::ColourValue(0.9f, 0.9f, 0.9f);
            pass->setAmbient(c * 0.3f);
            pass->setDiffuse(c);
            pass->setSpecular(Ogre::ColourValue(0.5f, 0.5f, 0.5f));
            pass->setShininess(30.0f);
        } else if (name.startsWith("Metal")) {
            Ogre::ColourValue c(0.8f, 0.8f, 0.8f);
            if (name.contains("Gold"))   c = Ogre::ColourValue(0.9f, 0.75f, 0.3f);
            else if (name.contains("Copper")) c = Ogre::ColourValue(0.85f, 0.5f, 0.3f);
            pass->setAmbient(c * 0.2f);
            pass->setDiffuse(c);
            pass->setSpecular(Ogre::ColourValue(1.0f, 1.0f, 1.0f));
            pass->setShininess(80.0f);
        } else if (name.startsWith("Wood")) {
            Ogre::ColourValue c(0.6f, 0.4f, 0.2f);
            if (name.contains("Birch")) c = Ogre::ColourValue(0.78f, 0.66f, 0.47f);
            pass->setAmbient(c * 0.4f);
            pass->setDiffuse(c);
            pass->setSpecular(Ogre::ColourValue(0.1f, 0.1f, 0.1f));
            pass->setShininess(5.0f);
        } else if (name.startsWith("Glass")) {
            Ogre::ColourValue c(0.6f, 0.8f, 0.9f, 0.35f);
            if (name.contains("Tinted")) c = Ogre::ColourValue(0.27f, 0.4f, 0.53f, 0.55f);
            pass->setAmbient(Ogre::ColourValue(0.1f, 0.1f, 0.1f));
            pass->setDiffuse(c);
            pass->setSpecular(Ogre::ColourValue(1.0f, 1.0f, 1.0f));
            pass->setShininess(100.0f);
            pass->setSceneBlending(Ogre::SBT_TRANSPARENT_ALPHA);
            pass->setDepthWriteEnabled(false);
        } else if (name == "Unlit (White)") {
            pass->setLightingEnabled(false);
            pass->setDiffuse(Ogre::ColourValue::White);
        } else if (name == "Wireframe") {
            pass->setPolygonMode(Ogre::PM_WIREFRAME);
            pass->setLightingEnabled(false);
            pass->setDiffuse(Ogre::ColourValue(0.6f, 0.9f, 0.6f));
        }
        // PBR templates are dispatched at the top of this branch — see
        // the comment there for why they must be matched before the
        // Plastic/Metal/etc startsWith() checks.

        // autoManageTextureUnits=false: keep all 6 PBR slots on a single
        // pass. With the default `true`, Ogre splits the pass when the
        // render system's max-texture-units cap is below the slot count
        // (e.g., Mesa software in CI reports 8 but auto-manage still
        // re-shuffles), which causes getTechnique(0)->getPass(0) to lose
        // slots. Tests + slice F shaders need the slot count preserved.
        if (!StylizedShaders::isStylizedPreset(name))
            mat->compile(/*autoManageTextureUnits=*/false);

        // Slice F: if the just-built material is tagged with the
        // metallic_roughness PBR workflow, attach Ogre's stock
        // SRS_COOK_TORRANCE_LIGHTING SRS so it renders with a real
        // Cook-Torrance BRDF instead of the slice E FFP approximation.
        // applyPbrIfTagged returns false (and the material falls back
        // to FFP) for other workflows or when SRS_COOK_TORRANCE_LIGHTING
        // isn't built into the running Ogre.
        RTShaderHelper::applyPbrIfTagged(mat);
    }

    // Apply to resolved entities (handles node selection as well as direct entity/sub-entity selection)
    std::string stdMatName = matName.toStdString();
    auto resolvedEntities = sel->getResolvedEntities();
    auto subEntities = sel->getSubEntitiesSelectionList();

    if (resolvedEntities.isEmpty() && subEntities.isEmpty())
        return;

    // Stylized looks keep each submesh's own diffuse texture via a per-original
    // material variant (see stylizedVariantFor).
    StylizedShaders::Look styLook;
    const bool stylized = StylizedShaders::lookForName(name, &styLook);
    auto newMaterialFor = [&](const std::string& currentName) {
        return stylized ? stylizedVariantFor(name, styLook, stdMatName, originalMaterialName(currentName))
                        : stdMatName;
    };

    // Snapshot ALL sub-entity materials before applying, so undo can restore
    // entities with mixed per-sub-entity materials correctly.
    QList<MaterialPresetCommand::EntityMaterial> entMats;
    QList<MaterialPresetCommand::SubEntityMaterial> subMats;

    for (Ogre::Entity* ent : resolvedEntities) {
        MaterialPresetCommand::EntityMaterial em;
        em.entity = ent;
        em.newMaterialName = stdMatName;
        entMats.append(em);

        for (unsigned int i = 0; i < ent->getNumSubEntities(); ++i) {
            MaterialPresetCommand::SubEntityMaterial sm;
            sm.subEntity = ent->getSubEntity(i);
            sm.oldMaterialName = sm.subEntity->getMaterialName();
            sm.newMaterialName = newMaterialFor(sm.oldMaterialName);
            subMats.append(sm);
        }
    }

    for (Ogre::SubEntity* sub : subEntities) {
        MaterialPresetCommand::SubEntityMaterial sm;
        sm.subEntity = sub;
        sm.oldMaterialName = sub->getMaterialName();
        sm.newMaterialName = newMaterialFor(sm.oldMaterialName);
        subMats.append(sm);
    }

    // Apply after full snapshot is captured
    for (Ogre::Entity* ent : resolvedEntities)
        ent->setMaterialName(stdMatName);
    for (const auto& sm : subMats)
        sm.subEntity->setMaterialName(sm.newMaterialName);

    UndoManager::getSingleton()->push(
        new MaterialPresetCommand(entMats, subMats, name));

    emit presetApplied(name);
}


// ── Stylized shader presets (epic #743) ─────────────────────────────────

namespace {

QString hexOf(const std::array<float, 3>& v)
{
    return QColor::fromRgbF(qBound(0.f, v[0], 1.f), qBound(0.f, v[1], 1.f),
                            qBound(0.f, v[2], 1.f)).name();
}

// The preset's material, built on demand (a tunable can be read or edited
// before the preset was ever applied to a mesh).
Ogre::MaterialPtr stylizedMaterial(const QString& name, StylizedShaders::Look look)
{
    auto* mgr = Ogre::MaterialManager::getSingletonPtr();
    if (!mgr) return {};
    const std::string matName = MaterialPresetLibrary::materialNameForPreset(name).toStdString();
    Ogre::MaterialPtr mat;
    if (mgr->resourceExists(matName)) {
        mat = mgr->getByName(matName);
    } else {
        mat = mgr->create(matName, Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME);
        StylizedShaders::buildMaterial(mat, look);
    }
    return mat;
}

} // namespace

QString MaterialPresetLibrary::materialNameForPreset(const QString& name)
{
    return "Preset/" + name;
}

bool MaterialPresetLibrary::isStylized(const QString& name) const
{
    return StylizedShaders::isStylizedPreset(name);
}

QString MaterialPresetLibrary::presetDescription(const QString& name) const
{
    StylizedShaders::Look look;
    return StylizedShaders::lookForName(name, &look) ? StylizedShaders::descriptionForLook(look)
                                                     : QString();
}

QVariantMap MaterialPresetLibrary::presetSwatch(const QString& name) const
{
    StylizedShaders::Look look;
    if (!StylizedShaders::lookForName(name, &look)) return {};
    const auto sw = StylizedShaders::swatchFor(look);
    return {{"base", hexOf(sw.base)}, {"shade", hexOf(sw.shade)}, {"accent", hexOf(sw.accent)}};
}

QVariantList MaterialPresetLibrary::presetTunables(const QString& name)
{
    QVariantList out;
    StylizedShaders::Look look;
    if (!StylizedShaders::lookForName(name, &look)) return out;
    Ogre::MaterialPtr mat = stylizedMaterial(name, look);
    for (const auto& t : StylizedShaders::tunablesFor(look)) {
        std::array<float, 3> v = t.def;
        StylizedShaders::getTunable(mat.get(), look, t.key, &v);
        QVariantMap m;
        m["key"] = t.key;
        m["label"] = t.label;
        m["isColour"] = t.isColour;
        m["value"] = t.isColour ? QVariant(hexOf(v))
                                : QVariant(static_cast<double>(v[0]));
        m["min"] = static_cast<double>(t.minValue);
        m["max"] = static_cast<double>(t.maxValue);
        out << m;
    }
    return out;
}

bool MaterialPresetLibrary::setPresetTunable(const QString& name, const QString& key,
                                             const QVariant& value)
{
    StylizedShaders::Look look;
    if (!StylizedShaders::lookForName(name, &look)) return false;

    bool isColour = false, known = false;
    StylizedShaders::Tunable tunable;
    for (const auto& t : StylizedShaders::tunablesFor(look))
        if (t.key == key) { tunable = t; isColour = t.isColour; known = true; break; }
    if (!known) return false;

    std::array<float, 3> v{{0.f, 0.f, 0.f}};
    if (isColour) {
        QColor c;
        if (value.canConvert<QColor>() && value.metaType().id() == QMetaType::QColor)
            c = value.value<QColor>();
        else
            c = QColor(value.toString());
        if (!c.isValid()) return false;
        v = {{static_cast<float>(c.redF()), static_cast<float>(c.greenF()),
              static_cast<float>(c.blueF())}};
    } else {
        bool ok = false;
        const double d = value.toDouble(&ok);
        if (!ok || !std::isfinite(d)) return false;
        // clamp in double BEFORE narrowing: 1e100 -> float is +inf, which would
        // otherwise fall back to the default instead of the upper bound
        v[0] = static_cast<float>(qBound(static_cast<double>(tunable.minValue), d,
                                         static_cast<double>(tunable.maxValue)));
    }

    Ogre::MaterialPtr mat = stylizedMaterial(name, look);
    // A fallback (fixed-function) material has no shader to receive the value.
    StylizedShaders::Look builtLook;
    if (!mat || !StylizedShaders::lookOfMaterial(mat.get(), &builtLook) || builtLook != look)
        return false;
    if (!StylizedShaders::setTunable(mat.get(), look, key, v)) return false;
    for (const Ogre::MaterialPtr& variant : presetMaterials(name))
        if (variant != mat) StylizedShaders::setTunable(variant.get(), look, key, v);
    SentryReporter::addBreadcrumb(QStringLiteral("render.shader.stylized"),
        QStringLiteral("tunable %1.%2").arg(name, key));
    emit presetTunableChanged(name, key);
    return true;
}
