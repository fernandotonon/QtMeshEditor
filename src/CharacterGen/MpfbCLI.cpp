#include "MpfbCLI.h"

#include "../CLIPipeline.h"
#include "../MeshImporterExporter.h"
#include "../SentryReporter.h"
#include "../DNA/DnaScene.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <OgreEntity.h>
#include <OgreSceneNode.h>

#include <cmath>

namespace CharacterGen {
namespace Mpfb {

Ogre::SceneNode* createCharacterInScene(const Data& data, const Params& params, const QString& baseName, BuildReport* report, QString* error)
{
    BuildReport local;
    BuildReport& rep = report ? *report : local;
    Dna::Rig rig = buildRig(data, params, &rep, error);
    if (rig.meshes.empty()) return nullptr;
    Dna::ImportReport imp;
    Ogre::SceneNode* node = Dna::importRigToScene(rig, baseName, &imp, error);
    if (!node) return nullptr;
    CharacterGen::Params tint;   // the shared tint materials: only the skin colour matters for this backend so far
    tint.skin = params.skin;
    for (Ogre::MovableObject* mo : node->getAttachedObjects())
        if (mo->getMovableType() == "Entity")
            applyTints(static_cast<Ogre::Entity*>(mo), tint, QString::fromStdString(node->getName()));
    for (const QString& w : imp.warnings) rep.warnings << w;
    SentryReporter::addBreadcrumb(QStringLiteral("ai.assist.character"), QStringLiteral("create mpfb vertices=%1 joints=%2").arg(rep.bodyVertices).arg(rep.joints));
    return node;
}

namespace {

void usage()
{
    CLIPipeline::writeCliError(QStringLiteral(
        "Usage: qtmesh character --backend mpfb -o <out.glb|fbx|...> [--gender F] [--age F] [--muscle F] [--weight F] [--height F]\n"
        "                        [--proportions F] [--race asian,caucasian,african] [--detail name=weight]... [--skin <#rrggbb|pale|light|tan|brown|dark>]\n"
        "                        [--bundle FILE] [--facing-z] [--json]\n"
        "       qtmesh character --backend mpfb --list-details [FILTER]\n"
        "\n"
        "Builds a rigged character from the MPFB / MakeHuman body (CC0 data): the macro sliders are 0..1 (0.5 = the middle; gender 0 female .. 1 male,\n"
        "age 0 baby, 0.19 child, 0.5 young adult, 1 old), --race mixes the three race targets (three weights, or one of asian caucasian african),\n"
        "--detail adds any named target (see --list-details). The data bundle (scripts/build-mpfb-assets.py) is read from --bundle,\n"
        "QTMESH_MPFB_BUNDLE or <character assets dir>/mpfb_body.qmcb.\n"));
}

bool parseRace(const QString& text, std::array<float, 3>& race)
{
    static const QStringList names{"asian", "caucasian", "african"};
    const int one = names.indexOf(text.toLower());
    if (one >= 0) { race = {0.0f, 0.0f, 0.0f}; race[size_t(one)] = 1.0f; return true; }
    const QStringList parts = text.split(QLatin1Char(','));
    if (parts.size() != 3) return false;
    for (int i = 0; i < 3; ++i) { bool ok = false; const float v = parts[i].toFloat(&ok); if (!ok || v < 0.0f) return false; race[size_t(i)] = v; }
    return race[0] + race[1] + race[2] > 0.0f;
}

bool parseSkin(const QString& text, std::array<float, 3>& rgb)
{
    CharacterGen::Rgb c;
    if (!parseColour(text, ColourKind::Skin, &c)) return false;
    rgb = c;
    return true;
}

}  // namespace

int runCli(int argc, char* argv[])
{
    Params p;
    QString outPath, bundle = bundlePath(), skinArg, listFilter;
    bool json = false, listDetails = false;
    for (int i = 1; i < argc; ++i) {
        const QString a = QString::fromLocal8Bit(argv[i]);
        bool missing = false;
        auto next = [&]() {
            if (i + 1 >= argc) { missing = true; return QString(); }
            const QString v = QString::fromLocal8Bit(argv[i + 1]);
            bool num = false; v.toDouble(&num);
            if (v.startsWith(QLatin1Char('-')) && !num) { missing = true; return QString(); }
            return QString::fromLocal8Bit(argv[++i]);
        };
        auto slider = [&](float& target) {
            bool ok = false;
            const float v = next().toFloat(&ok);
            if (!ok || missing || v < 0.0f || v > 1.0f) { CLIPipeline::writeCliError(QStringLiteral("Error: %1 expects a number between 0 and 1.\n").arg(a)); return false; }
            target = v;
            return true;
        };
        if (a == "--cli" || a == "--verbose" || a == "--no-telemetry" || a == "character") continue;
        if (a == "--backend") { next(); continue; }
        else if (a == "-o" || a == "--output") outPath = next();
        else if (a == "--gender") { if (!slider(p.macros.gender)) return 2; }
        else if (a == "--age") { if (!slider(p.macros.age)) return 2; }
        else if (a == "--muscle") { if (!slider(p.macros.muscle)) return 2; }
        else if (a == "--weight") { if (!slider(p.macros.weight)) return 2; }
        else if (a == "--height") { if (!slider(p.macros.height)) return 2; }
        else if (a == "--proportions") { if (!slider(p.macros.proportions)) return 2; }
        else if (a == "--race") {
            if (!parseRace(next(), p.macros.race) || missing) { CLIPipeline::writeCliError(QStringLiteral("Error: --race expects asian, caucasian, african or three weights a,c,f.\n")); return 2; }
        }
        else if (a == "--detail") {
            const QString kv = next();
            const int eq = kv.lastIndexOf(QLatin1Char('='));
            bool ok = false;
            const float w = kv.mid(eq + 1).toFloat(&ok);
            if (missing || eq <= 0 || !ok) { CLIPipeline::writeCliError(QStringLiteral("Error: --detail expects name=weight.\n")); return 2; }
            p.details.emplace_back(kv.left(eq), w);
        }
        else if (a == "--skin") skinArg = next();
        else if (a == "--bundle") bundle = next();
        else if (a == "--facing-z") p.facePlusZ = true;
        else if (a == "--json") json = true;
        else if (a == "--list-details") { listDetails = true; if (i + 1 < argc && argv[i + 1][0] != '-') listFilter = QString::fromLocal8Bit(argv[++i]); }
        else if (a == "-h" || a == "--help") { usage(); return 0; }
        else { CLIPipeline::writeCliError(QStringLiteral("Error: unknown option '%1'.\n").arg(a)); usage(); return 2; }
        if (missing) { CLIPipeline::writeCliError(QStringLiteral("Error: %1 needs a value.\n").arg(a)); return 2; }
    }
    if (!skinArg.isEmpty() && !parseSkin(skinArg, p.skin)) {
        CLIPipeline::writeCliError(QStringLiteral("Error: unknown skin colour '%1'.\n").arg(skinArg));
        return 2;
    }
    if (!listDetails && outPath.isEmpty()) { usage(); return 2; }

    QString err;
    Data data;
    if (!QFileInfo::exists(bundle)) {
        CLIPipeline::writeCliError(QStringLiteral("Error: the MPFB data bundle %1 does not exist (build it with scripts/build-mpfb-assets.py, then use --bundle or QTMESH_MPFB_BUNDLE).\n").arg(bundle));
        return 1;
    }
    if (!loadDataFromFile(bundle, data, &err)) { CLIPipeline::writeCliError(QStringLiteral("Error: %1\n").arg(err)); return 1; }
    if (listDetails) {
        for (const QString& n : data.targetNames)
            if (!n.startsWith(QLatin1String("macrodetails/")) && (listFilter.isEmpty() || n.contains(listFilter)))
                CLIPipeline::writeOutput(n + QLatin1Char('\n'));
        return 0;
    }
    for (const auto& d : p.details)
        if (data.targetIndexOf(d.first) < 0) { CLIPipeline::writeCliError(QStringLiteral("Error: unknown target '%1' (see --list-details).\n").arg(d.first)); return 2; }
    if (!CLIPipeline::initOgreHeadless()) return 1;
    BuildReport rep;
    Ogre::SceneNode* node = createCharacterInScene(data, p, QStringLiteral("character"), &rep, &err);
    if (!node) { CLIPipeline::writeCliError(QStringLiteral("Error: %1\n").arg(err)); return 1; }
    for (const QString& w : rep.warnings) CLIPipeline::writeCliError(QStringLiteral("Warning: %1\n").arg(w));
    if (MeshImporterExporter::exporter(node, QFileInfo(outPath).absoluteFilePath(), CLIPipeline::formatForExtension(outPath)) != 0) {
        CLIPipeline::writeCliError(QStringLiteral("Error: export to %1 failed.\n").arg(outPath));
        return 1;
    }
    if (json) {
        QJsonObject o;
        o["output"] = outPath; o["backend"] = "mpfb";
        o["bodyVertices"] = rep.bodyVertices; o["bodyTriangles"] = rep.bodyTriangles; o["joints"] = rep.joints;
        o["targetsApplied"] = rep.targetsApplied; o["heightMetres"] = double(rep.heightMetres);
        CLIPipeline::writeOutput(QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Indented)));
    } else {
        CLIPipeline::writeOutput(QStringLiteral("Character (MPFB) → %1 (%2 joints, %3 triangles, %4 targets, %5 m)\n")
            .arg(QFileInfo(outPath).fileName()).arg(rep.joints).arg(rep.bodyTriangles).arg(rep.targetsApplied).arg(double(rep.heightMetres), 0, 'f', 2));
    }
    return 0;
}

}  // namespace Mpfb
}  // namespace CharacterGen
