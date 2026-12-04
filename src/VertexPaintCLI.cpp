#include "VertexPaintCLI.h"

#include "CLIPipeline.h"
#include "ColorPaletteLibrary.h"
#include "Manager.h"
#include "MeshImporterExporter.h"
#include "SentryReporter.h"
#include "VertexPaintController.h"

#include <OgreEntity.h>
#include <OgreMesh.h>
#include <OgreSceneNode.h>

#include <QColor>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>

#include <functional>

namespace
{

using Controller = VertexPaintController;

void out(const QString& s) { CLIPipeline::writeOutput(s); }
void fail(const QString& s) { CLIPipeline::writeCliError(QStringLiteral("Error: %1\n").arg(s)); }

QString json(const QJsonObject& o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Indented)); }

bool parseColourArg(const QString& text, QColor* c)
{
    *c = QColor(text.trimmed());
    return c->isValid();
}

bool parseVec3(const QString& text, QJsonArray* out)
{
    const QStringList p = text.split(',', Qt::SkipEmptyParts);
    if (p.size() != 3) return false;
    for (const QString& s : p) {
        bool ok = false;
        const double v = s.trimmed().toDouble(&ok);
        if (!ok) return false;
        out->append(v);
    }
    return true;
}

Ogre::Entity* loadFirstEntity(const QString& path, QString* error)
{
    const QFileInfo fi(path);
    if (!fi.exists()) { *error = QStringLiteral("file not found: %1").arg(path); return nullptr; }
    if (!CLIPipeline::initOgreHeadless()) { *error = QStringLiteral("could not initialise the renderer"); return nullptr; }
    MeshImporterExporter::importer({fi.absoluteFilePath()});
    for (Ogre::Entity* e : Manager::getSingleton()->getEntities())
        if (e && e->getMovableType() == "Entity" && e->getMesh()) return e;
    *error = QStringLiteral("failed to load %1").arg(path);
    return nullptr;
}

bool exportEntity(Ogre::Entity* e, const QString& outputPath)
{
    Ogre::SceneNode* node = e->getParentSceneNode();
    return node && MeshImporterExporter::exporter(node, QFileInfo(outputPath).absoluteFilePath(),
                                                  CLIPipeline::formatForExtension(outputPath)) == 0;
}

bool loadPaletteArg(const QString& arg, std::vector<VertexPalette::Swatch>* out, QString* error)
{
    // A JSON file (ColorPaletteLibrary schema), or the name of a bundled / saved palette.
    if (arg.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive) && QFileInfo::exists(arg)) {
        QFile f(arg);
        if (!f.open(QIODevice::ReadOnly)) { *error = QStringLiteral("cannot read %1").arg(arg); return false; }
        ColorPaletteLibrary::Palette p;
        if (!ColorPaletteLibrary::fromJson(QString::fromUtf8(f.readAll()).toStdString(), p) || p.swatches.empty()) {
            *error = QStringLiteral("%1 is not a palette JSON ({\"name\":..., \"swatches\":[\"#rrggbb\", ...]})").arg(arg);
            return false;
        }
        *out = p.swatches;
        return true;
    }
    *out = Controller::paletteByName(arg);
    if (out->empty()) { *error = QStringLiteral("unknown palette '%1'").arg(arg); return false; }
    return true;
}

} // namespace

namespace VertexPaintCLI
{

bool parseFaceList(const QString& text, std::vector<int>* outList)
{
    outList->clear();
    for (const QString& part : text.split(',', Qt::SkipEmptyParts)) {
        const QStringList range = part.trimmed().split('-');
        bool a = false, b = true;
        const int lo = range[0].toInt(&a);
        const int hi = range.size() == 2 ? range[1].toInt(&b) : lo;
        if (range.size() > 2 || !a || !b || lo < 0 || hi < lo || hi - lo > 10'000'000) return false;
        for (int i = lo; i <= hi; ++i) outList->push_back(i);
    }
    return !outList->empty();
}

int runPaint(int argc, char* argv[])
{
    const auto usage = [&]() {
        CLIPipeline::writeCliError(QStringLiteral(
            "Usage: qtmesh vertex-paint <mesh> --list-shading [--json]\n"
            "       qtmesh vertex-paint <mesh> --set-shading <faces> --mode flat|smooth|textured|textured-smooth [--keep-colours] -o out\n"
            "       qtmesh vertex-paint <mesh> --fill <faces> --colour \"#a0aabb\" [--fill-mode face|island|material] -o out\n"
            "       qtmesh vertex-paint <mesh> --fill-palette <name|file.json> [--faces <faces>] [--seed N] -o out\n"
            "       qtmesh vertex-paint <mesh> --fill-gradient --colour A --to B [--faces <faces>] [--radial] -o out\n"
            "       qtmesh vertex-paint <mesh> --extract-palette N [--algo median-cut|kmeans] [--save NAME] [--json]\n"
            "       qtmesh vertex-paint <mesh> --quantize-palette <name|file.json> [--metric rgb|ciede2000] -o out\n"
            "       qtmesh vertex-paint <mesh> --quantize-ps1 -o out\n"
            "       qtmesh vertex-paint <mesh> --eyedropper <face> [--point x,y,z [--nearest-corner] | --barycentric a,b,c] [--json]\n"
            "       qtmesh vertex-paint <mesh> --reset-alpha -o out\n"
            "<faces> is a GLOBAL face list: \"0,2,5-8\" (faces are polygons when the mesh has n-gons, else triangles).\n"
            "Several editing options may be combined; they run in command-line order and are written once.\n"));
        return 2;
    };

    QString input, output, mode, colour, toColour, faceText, fillMode = QStringLiteral("face"), metric = QStringLiteral("rgb"),
            algo = QStringLiteral("median-cut"), saveName;
    bool jsonOut = false, keepColours = false, radial = false, nearestCorner = false;
    int seed = 1;
    QJsonObject where;
    // Modifiers (--mode/--colour/--to/--fill-mode) given AFTER an operation bind to that operation only;
// ones given before the first operation are defaults for every operation that sets none of its own.
struct Step { QString kind; QString arg; QString mode, colour, to, fillMode; };
    std::vector<Step> steps;

    for (int i = 1; i < argc; ++i) {
        const QString a = QString::fromLocal8Bit(argv[i]);
        const auto value = [&](QString* dst) {
            if (i + 1 >= argc) { fail(QStringLiteral("%1 requires a value").arg(a)); return false; }
            *dst = QString::fromLocal8Bit(argv[++i]);
            return true;
        };
        QString v;
        if (a == "vertex-paint" || a == "--cli") continue;
        else if (a == "--json") jsonOut = true;
        else if (a == "--keep-colours" || a == "--keep-colors") keepColours = true;
        else if (a == "--radial") radial = true;
        else if (a == "--nearest-corner") nearestCorner = true;
        else if (a == "-o" || a == "--output") { if (!value(&output)) return 2; }
        else if (a == "--mode") { if (!value(&v)) return 2; (steps.empty() ? mode : steps.back().mode) = v; }
        else if (a == "--colour" || a == "--color") { if (!value(&v)) return 2; (steps.empty() ? colour : steps.back().colour) = v; }
        else if (a == "--to") { if (!value(&v)) return 2; (steps.empty() ? toColour : steps.back().to) = v; }
        else if (a == "--faces") { if (!value(&faceText)) return 2; }
        else if (a == "--fill-mode") { if (!value(&v)) return 2; (steps.empty() ? fillMode : steps.back().fillMode) = v; }
        else if (a == "--metric") { if (!value(&metric)) return 2; }
        else if (a == "--algo") { if (!value(&algo)) return 2; }
        else if (a == "--save") { if (!value(&saveName)) return 2; }
        else if (a == "--seed") { if (!value(&v)) return 2; seed = v.toInt(); }
        else if (a == "--point") {
            if (!value(&v)) return 2;
            QJsonArray p;
            if (!parseVec3(v, &p)) { fail(QStringLiteral("--point needs x,y,z")); return 2; }
            where["point"] = p;
        } else if (a == "--barycentric") {
            if (!value(&v)) return 2;
            QJsonArray p;
            if (!parseVec3(v, &p)) { fail(QStringLiteral("--barycentric needs a,b,c")); return 2; }
            where["barycentric"] = p;
        }
        else if (a == "--list-shading") steps.push_back({"list", {}, {}, {}, {}, {}});
        else if (a == "--set-shading") { if (!value(&v)) return 2; steps.push_back({"set-shading", v, {}, {}, {}, {}}); }
        else if (a == "--fill") { if (!value(&v)) return 2; steps.push_back({"fill", v, {}, {}, {}, {}}); }
        else if (a == "--fill-palette") { if (!value(&v)) return 2; steps.push_back({"fill-palette", v, {}, {}, {}, {}}); }
        else if (a == "--fill-gradient") steps.push_back({"fill-gradient", {}, {}, {}, {}, {}});
        else if (a == "--extract-palette") { if (!value(&v)) return 2; steps.push_back({"extract", v, {}, {}, {}, {}}); }
        else if (a == "--quantize-palette") { if (!value(&v)) return 2; steps.push_back({"quantize", v, {}, {}, {}, {}}); }
        else if (a == "--quantize-ps1") steps.push_back({"ps1", {}, {}, {}, {}, {}});
        else if (a == "--eyedropper") { if (!value(&v)) return 2; steps.push_back({"eyedropper", v, {}, {}, {}, {}}); }
        else if (a == "--reset-alpha") steps.push_back({"reset-alpha", {}, {}, {}, {}, {}});
        else if (a.startsWith('-')) { fail(QStringLiteral("unknown option %1").arg(a)); return usage(); }
        else if (input.isEmpty()) input = a;
        else { fail(QStringLiteral("unexpected argument %1").arg(a)); return usage(); }
    }
    if (input.isEmpty() || steps.empty()) return usage();
    if (nearestCorner) where["nearest_corner"] = true;

    // Validate everything that does not need the mesh BEFORE importing (a bad flag must not cost an import).
    bool mutating = false;
    for (const Step& s : steps)
        if (s.kind != "list" && s.kind != "extract" && s.kind != "eyedropper") mutating = true;
    if (mutating && output.isEmpty()) { fail(QStringLiteral("editing options need -o <output mesh>")); return 2; }
    VertexPalette::Metric metricV = VertexPalette::Metric::Rgb;
    VertexPalette::Algorithm algoV = VertexPalette::Algorithm::MedianCut;
    if (!VertexPalette::metricFromId(metric.toStdString(), &metricV)) { fail(QStringLiteral("--metric must be rgb or ciede2000")); return 2; }
    if (!VertexPalette::algorithmFromId(algo.toStdString(), &algoV)) { fail(QStringLiteral("--algo must be median-cut or kmeans")); return 2; }
    // Resolve every operation's own parameters up front (a later operation must not change an earlier one's).
    struct Resolved { FaceShadingMode shading = FaceShadingMode::Smooth; QColor col{255, 0, 0}, toCol{0, 0, 0};
                      QString fillMode; int extractCount = 0; };
    std::vector<Resolved> resolved(steps.size());
    for (size_t si = 0; si < steps.size(); ++si) {
        const Step& s = steps[si];
        Resolved& rs = resolved[si];
        const QString smode = s.mode.isEmpty() ? mode : s.mode;
        const QString scol = s.colour.isEmpty() ? colour : s.colour;
        const QString sto = s.to.isEmpty() ? toColour : s.to;
        rs.fillMode = s.fillMode.isEmpty() ? fillMode : s.fillMode;
        if (s.kind == "set-shading" && (smode.isEmpty() || !VertexShading::modeFromId(smode.toStdString(), &rs.shading))) {
            fail(QStringLiteral("--set-shading needs --mode flat|smooth|textured|textured-smooth")); return 2;
        }
        if ((s.kind == "fill" || s.kind == "fill-gradient") && (scol.isEmpty() || !parseColourArg(scol, &rs.col))) {
            fail(QStringLiteral("%1 needs --colour \"#rrggbb\"").arg(s.kind == "fill" ? "--fill" : "--fill-gradient")); return 2;
        }
        if (s.kind == "fill-gradient" && (sto.isEmpty() || !parseColourArg(sto, &rs.toCol))) {
            fail(QStringLiteral("--fill-gradient needs --to \"#rrggbb\"")); return 2;
        }
        if ((s.kind == "set-shading" || s.kind == "fill") && !s.arg.isEmpty()) {
            std::vector<int> tmp;
            if (!parseFaceList(s.arg, &tmp)) { fail(QStringLiteral("bad face list '%1' (use 0,2,5-8)").arg(s.arg)); return 2; }
        }
        if (s.kind == "extract") {
            rs.extractCount = s.arg.toInt();
            if (rs.extractCount < 1 || rs.extractCount > 256) { fail(QStringLiteral("--extract-palette needs a count in 1..256")); return 2; }
        }
        if (s.kind == "fill" && rs.fillMode != "face" && rs.fillMode != "island" && rs.fillMode != "material") {
            fail(QStringLiteral("--fill-mode must be face, island or material")); return 2;
        }
    }
    std::vector<int> facesArg;
    if (!faceText.isEmpty() && !parseFaceList(faceText, &facesArg)) { fail(QStringLiteral("bad face list '%1'").arg(faceText)); return 2; }

    QString err;
    Ogre::Entity* entity = loadFirstEntity(input, &err);
    if (!entity) { fail(err); return 1; }

    QJsonObject report;
    QJsonArray log;
    for (size_t si = 0; si < steps.size(); ++si) {
        const Step& s = steps[si];
        const Resolved& rs = resolved[si];
        Controller::OpResult r;
        std::vector<int> faces;
        if ((s.kind == "set-shading" || s.kind == "fill") ) parseFaceList(s.arg, &faces);
        else faces = facesArg;

        if (s.kind == "list") {
            const QJsonObject o = Controller::shadingSummaryJson(entity);
            report["shading"] = o;
            if (!jsonOut)
                out(QStringLiteral("Faces: %1  Smooth: %2  Flat: %3  Textured: %4  Textured smooth: %5\n")
                        .arg(o["total"].toInt()).arg(o["smooth"].toInt()).arg(o["flat"].toInt())
                        .arg(o["textured"].toInt()).arg(o["texturedSmooth"].toInt()));
            continue;
        }
        if (s.kind == "set-shading") r = Controller::setShadingMode(entity, faces, rs.shading, !keepColours, false);
        else if (s.kind == "fill") r = Controller::fillByMode(entity, rs.fillMode, faces, rs.col, {}, false);
        else if (s.kind == "fill-palette") {
            std::vector<VertexPalette::Swatch> pal;
            if (!loadPaletteArg(s.arg, &pal, &err)) { fail(err); return 1; }
            r = Controller::fillRandomPalette(entity, faces, pal, static_cast<uint32_t>(std::max(seed, 0)), false);
        } else if (s.kind == "fill-gradient")
            r = Controller::fillGradient(entity, faces, rs.col, rs.toCol,
                                         radial ? VertexPaint::GradientShape::Radial : VertexPaint::GradientShape::Linear, false);
        else if (s.kind == "extract") {
            r = Controller::extractPalette(entity, rs.extractCount, algoV);
            if (r.ok && !saveName.isEmpty()) {
                ColorPaletteLibrary::Palette p;
                p.name = saveName.toStdString();
                for (const QJsonValue& v : r.details.value("swatches").toArray()) {
                    ColorPaletteLibrary::Swatch sw;
                    if (ColorPaletteLibrary::swatchFromHex(v.toString().toStdString(), sw)) p.swatches.push_back(sw);
                }
                r.details["savedAs"] = QString::fromStdString(ColorPaletteLibrary::saveCustom(p));
            }
            if (r.ok && !jsonOut) {
                QStringList l;
                for (const QJsonValue& v : r.details.value("swatches").toArray()) l << v.toString();
                out(QStringLiteral("Palette (%1): %2\n").arg(l.size()).arg(l.join(' ')));
                if (r.details.contains("savedAs")) out(QStringLiteral("Saved: %1\n").arg(r.details.value("savedAs").toString()));
            }
        } else if (s.kind == "quantize") {
            std::vector<VertexPalette::Swatch> pal;
            if (!loadPaletteArg(s.arg, &pal, &err)) { fail(err); return 1; }
            r = Controller::quantizeToPalette(entity, pal, metricV, false);
        } else if (s.kind == "ps1") r = Controller::quantizeToPs1(entity, false);
        else if (s.kind == "reset-alpha") r = Controller::resetAlpha(entity, false);
        else if (s.kind == "eyedropper") {
            bool ok = false;
            const int face = s.arg.toInt(&ok);
            if (!ok) { fail(QStringLiteral("--eyedropper needs a face index")); return 2; }
            r = Controller::eyedropper(entity, face, where);
            if (r.ok && !jsonOut)
                out(QStringLiteral("%1 (%2 face)\n").arg(r.details.value("colour").toString(), r.details.value("mode").toString()));
        }
        if (!r.ok) { fail(r.error); return 1; }
        QJsonObject entry = r.details;
        entry["step"] = s.kind;
        entry["changed"] = r.changed;
        log.append(entry);
        if (!jsonOut && s.kind != "extract" && s.kind != "eyedropper")
            out(QStringLiteral("%1: %2\n").arg(s.kind, r.changed ? QStringLiteral("applied") : QStringLiteral("nothing to change")));
    }
    report["steps"] = log;

    if (mutating) {
        if (!exportEntity(entity, output)) { fail(QStringLiteral("export failed for %1").arg(output)); return 1; }
        report["output"] = QFileInfo(output).absoluteFilePath();
        if (!jsonOut) out(QStringLiteral("Wrote %1\n").arg(output));
    }
    if (jsonOut) out(json(report));
    return 0;
}

int runBake(int argc, char* argv[])
{
    const auto usage = [&]() {
        CLIPipeline::writeCliError(QStringLiteral(
            "Usage: qtmesh vertex-bake <mesh> --ao [--target rgb|alpha|both] [--samples N] [--distance PCT] [--replace] -o out\n"
            "       qtmesh vertex-bake <mesh> --dirt [--colour \"#2a1a0a\"] [--strength 0..1] [--threshold 0..1] -o out\n"
            "       qtmesh vertex-bake <mesh> --reset-alpha -o out\n"
            "--distance is the AO ray length as a percentage of the mesh bounding-box diagonal (default 5).\n"
            "Add --json for a machine-readable report. Several bakes may be combined; they run in order.\n"));
        return 2;
    };
    QString input, output, target = QStringLiteral("both"), colour = QStringLiteral("#2a1a0a");
    bool ao = false, dirt = false, resetAlpha = false, replace = false, jsonOut = false;
    int samples = 16;
    double distancePct = 5.0, strength = 0.5, threshold = 0.3;
    std::vector<QString> order;
    for (int i = 1; i < argc; ++i) {
        const QString a = QString::fromLocal8Bit(argv[i]);
        const auto value = [&](QString* dst) {
            if (i + 1 >= argc) { fail(QStringLiteral("%1 requires a value").arg(a)); return false; }
            *dst = QString::fromLocal8Bit(argv[++i]);
            return true;
        };
        QString v;
        bool ok = true;
        if (a == "vertex-bake" || a == "--cli") continue;
        else if (a == "--ao") { ao = true; order.push_back("ao"); }
        else if (a == "--dirt") { dirt = true; order.push_back("dirt"); }
        else if (a == "--reset-alpha") { resetAlpha = true; order.push_back("alpha"); }
        else if (a == "--replace") replace = true;
        else if (a == "--json") jsonOut = true;
        else if (a == "-o" || a == "--output") { if (!value(&output)) return 2; }
        else if (a == "--target") { if (!value(&target)) return 2; }
        else if (a == "--colour" || a == "--color") { if (!value(&colour)) return 2; }
        else if (a == "--samples") { if (!value(&v)) return 2; samples = v.toInt(&ok); }
        else if (a == "--distance") { if (!value(&v)) return 2; distancePct = v.toDouble(&ok); }
        else if (a == "--strength") { if (!value(&v)) return 2; strength = v.toDouble(&ok); }
        else if (a == "--threshold") { if (!value(&v)) return 2; threshold = v.toDouble(&ok); }
        else if (a.startsWith('-')) { fail(QStringLiteral("unknown option %1").arg(a)); return usage(); }
        else if (input.isEmpty()) input = a;
        else { fail(QStringLiteral("unexpected argument %1").arg(a)); return usage(); }
        if (!ok) { fail(QStringLiteral("bad number for %1").arg(a)); return 2; }
    }
    if (input.isEmpty() || (!ao && !dirt && !resetAlpha)) return usage();
    if (output.isEmpty()) { fail(QStringLiteral("a bake needs -o <output mesh>")); return 2; }
    VertexBake::AoOptions aoOpt;
    if (!VertexBake::aoTargetFromId(target.toStdString(), &aoOpt.target)) { fail(QStringLiteral("--target must be rgb, alpha or both")); return 2; }
    if (samples < 1 || samples > 1024) { fail(QStringLiteral("--samples must be in 1..1024")); return 2; }
    if (distancePct <= 0.0 || distancePct > 100.0) { fail(QStringLiteral("--distance must be in (0, 100] (percent of the diagonal)")); return 2; }
    if (strength < 0.0 || strength > 1.0 || threshold < 0.0 || threshold >= 1.0) {
        fail(QStringLiteral("--strength must be 0..1 and --threshold 0..<1")); return 2;
    }
    QColor dirtColour;
    if (!parseColourArg(colour, &dirtColour)) { fail(QStringLiteral("--colour must be \"#rrggbb\"")); return 2; }
    aoOpt.samples = samples;
    aoOpt.distanceFraction = static_cast<float>(distancePct / 100.0);
    aoOpt.multiply = !replace;
    VertexBake::DirtOptions dirtOpt;
    dirtOpt.colour = Ogre::ColourValue(static_cast<float>(dirtColour.redF()), static_cast<float>(dirtColour.greenF()),
                                       static_cast<float>(dirtColour.blueF()), 1.0f);
    dirtOpt.strength = static_cast<float>(strength);
    dirtOpt.threshold = static_cast<float>(threshold);

    QString err;
    Ogre::Entity* entity = loadFirstEntity(input, &err);
    if (!entity) { fail(err); return 1; }

    QJsonArray log;
    for (const QString& what : order) {
        Controller::OpResult r;
        if (what == "ao") r = Controller::bakeAo(entity, aoOpt, false);
        else if (what == "dirt") r = Controller::bakeDirt(entity, dirtOpt, false);
        else r = Controller::resetAlpha(entity, false);
        if (!r.ok) { fail(r.error); return 1; }
        QJsonObject entry = r.details;
        entry["bake"] = what;
        log.append(entry);
        if (!jsonOut) out(QStringLiteral("%1: %2\n").arg(what, QString::fromUtf8(QJsonDocument(r.details).toJson(QJsonDocument::Compact))));
    }
    if (!exportEntity(entity, output)) { fail(QStringLiteral("export failed for %1").arg(output)); return 1; }
    if (jsonOut) out(json(QJsonObject{{"input", QFileInfo(input).fileName()}, {"output", QFileInfo(output).absoluteFilePath()}, {"bakes", log}}));
    else out(QStringLiteral("Wrote %1\n").arg(output));
    return 0;
}

} // namespace VertexPaintCLI
