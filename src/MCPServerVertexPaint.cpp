/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/

// MCP tools for the VertexPaint epic (#631, Slice G #638): per-face shading
// modes, flat-aware fills, palette extraction / quantisation, AO and dirt bakes,
// the eyedropper. Thin wrappers over VertexPaintController's entity-level
// operations — the same code the GUI buttons and `qtmesh vertex-paint` run.

#include "MCPServer.h"

#include "ColorPaletteLibrary.h"
#include "SceneOps.h"
#include "SentryReporter.h"
#include "VertexPaintController.h"

#include <OgreEntity.h>

#include <QColor>
#include <QJsonArray>
#include <QJsonDocument>

#include <cmath>

namespace {

using Controller = VertexPaintController;

Ogre::Entity* entityArg(const QJsonObject& args, QString* error)
{
    const QJsonValue v = args.value(QStringLiteral("entity_name"));
    if (!v.isString() || v.toString().isEmpty()) {
        *error = QStringLiteral("Error: 'entity_name' is required");
        return nullptr;
    }
    Ogre::Entity* e = SceneOps::findEntity(v.toString().toStdString());
    if (!e) *error = QStringLiteral("Error: no entity named '%1'").arg(v.toString());
    return e;
}

/// Optional array of whole non-negative numbers; false when present but malformed.
bool faceList(const QJsonObject& args, const char* key, std::vector<int>* out, QString* error)
{
    const QJsonValue v = args.value(QLatin1String(key));
    if (v.isUndefined() || v.isNull()) return true;
    if (!v.isArray()) { *error = QStringLiteral("Error: '%1' must be an array of face indices").arg(key); return false; }
    for (const QJsonValue& e : v.toArray()) {
        const double d = e.toDouble(-1);
        if (!e.isDouble() || d < 0 || d != std::floor(d) || d > 1e9) {
            *error = QStringLiteral("Error: '%1' must contain non-negative integers").arg(key);
            return false;
        }
        out->push_back(static_cast<int>(d));
    }
    return true;
}

bool colourArg(const QJsonObject& args, const char* key, QColor* out, QString* error, bool required)
{
    const QJsonValue v = args.value(QLatin1String(key));
    if (v.isUndefined() || v.isNull()) {
        if (required) *error = QStringLiteral("Error: '%1' (\"#rrggbb\") is required").arg(key);
        return !required;
    }
    *out = QColor(v.toString());
    if (!v.isString() || !out->isValid()) {
        *error = QStringLiteral("Error: '%1' must be a colour like \"#a0aabb\"").arg(key);
        return false;
    }
    return true;
}

bool numberArg(const QJsonObject& args, const char* key, double lo, double hi, double* out, QString* error)
{
    const QJsonValue v = args.value(QLatin1String(key));
    if (v.isUndefined() || v.isNull()) return true;
    if (!v.isDouble() || v.toDouble() < lo || v.toDouble() > hi) {
        *error = QStringLiteral("Error: '%1' must be a number in %2..%3").arg(key).arg(lo).arg(hi);
        return false;
    }
    *out = v.toDouble();
    return true;
}

QString fmt(const Controller::OpResult& r, const char* what)
{
    QJsonObject o = r.details;
    o["operation"] = QString::fromLatin1(what);
    o["changed"] = r.changed;
    o["topologyChanged"] = r.topologyChanged;
    if (!r.error.isEmpty()) o["note"] = r.error;
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

/// Palette from `palette` (a bundled / saved name) or `swatches` (array of "#rrggbb").
bool paletteArg(const QJsonObject& args, std::vector<VertexPalette::Swatch>* out, QString* error)
{
    if (args.value("swatches").isArray()) {
        for (const QJsonValue& v : args.value("swatches").toArray()) {
            VertexPalette::Swatch s;
            if (!ColorPaletteLibrary::swatchFromHex(v.toString().toStdString(), s)) {
                *error = QStringLiteral("Error: 'swatches' must be \"#rrggbb\" strings");
                return false;
            }
            out->push_back(s);
        }
        if (out->empty()) { *error = QStringLiteral("Error: 'swatches' is empty"); return false; }
        return true;
    }
    const QString name = args.value("palette").toString();
    if (name.isEmpty()) { *error = QStringLiteral("Error: give 'palette' (a palette name) or 'swatches'"); return false; }
    *out = Controller::paletteByName(name);
    if (out->empty()) { *error = QStringLiteral("Error: unknown palette '%1'").arg(name); return false; }
    return true;
}

} // namespace

QJsonObject MCPServer::toolSetFaceShadingMode(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "set_face_shading_mode");
    QString err;
    Ogre::Entity* e = entityArg(args, &err);
    if (!e) return makeErrorResult(err);
    std::vector<int> faces;
    if (!faceList(args, "faces", &faces, &err)) return makeErrorResult(err);
    if (faces.empty()) return makeErrorResult("Error: 'faces' must list at least one face index");
    FaceShadingMode mode;
    if (!args.value("mode").isString() || !VertexShading::modeFromId(args.value("mode").toString().toStdString(), &mode))
        return makeErrorResult("Error: 'mode' must be one of: smooth, flat, textured, textured-smooth");
    const QJsonValue keep = args.value("keep_colours");
    if (!keep.isUndefined() && !keep.isBool()) return makeErrorResult("Error: 'keep_colours' must be a boolean");
    const auto r = Controller::setShadingMode(e, faces, mode, !keep.toBool(false));
    if (!r.ok) return makeErrorResult(QStringLiteral("Error: ") + r.error);
    return makeSuccessResult(fmt(r, "set_face_shading_mode"));
}

QJsonObject MCPServer::toolGetFaceShadingSummary(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "get_face_shading_summary");
    QString err;
    Ogre::Entity* e = entityArg(args, &err);
    if (!e) return makeErrorResult(err);
    return makeSuccessResult(QString::fromUtf8(QJsonDocument(Controller::shadingSummaryJson(e)).toJson(QJsonDocument::Compact)));
}

QJsonObject MCPServer::toolFillVertexColor(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "fill_vertex_color");
    QString err;
    Ogre::Entity* e = entityArg(args, &err);
    if (!e) return makeErrorResult(err);
    std::vector<int> faces;
    if (!faceList(args, "faces", &faces, &err)) return makeErrorResult(err);
    QColor colour, to;
    const QString mode = args.value("mode").isUndefined() ? QStringLiteral("face") : args.value("mode").toString();

    if (mode == QLatin1String("random_palette")) {
        std::vector<VertexPalette::Swatch> pal;
        if (!paletteArg(args, &pal, &err)) return makeErrorResult(err);
        double seed = 1;
        if (!numberArg(args, "seed", 0, 4294967295.0, &seed, &err)) return makeErrorResult(err);
        const auto r = Controller::fillRandomPalette(e, faces, pal, static_cast<uint32_t>(seed));
        if (!r.ok) return makeErrorResult(QStringLiteral("Error: ") + r.error);
        return makeSuccessResult(fmt(r, "fill_vertex_color"));
    }
    if (!colourArg(args, "colour", &colour, &err, true)) return makeErrorResult(err);
    if (mode == QLatin1String("gradient")) {
        if (!colourArg(args, "to_colour", &to, &err, true)) return makeErrorResult(err);
        const bool radial = args.value("shape").toString() == QLatin1String("radial");
        const auto r = Controller::fillGradient(e, faces, colour, to,
                                                radial ? VertexPaint::GradientShape::Radial : VertexPaint::GradientShape::Linear);
        if (!r.ok) return makeErrorResult(QStringLiteral("Error: ") + r.error);
        return makeSuccessResult(fmt(r, "fill_vertex_color"));
    }
    if (faces.empty()) return makeErrorResult("Error: 'faces' must list at least one face index");
    VertexPaint::IslandOptions island;
    const QJsonObject o = args.value("island").toObject();
    if (o.contains("stop_at_shading")) island.stopAtShadingBoundary = o.value("stop_at_shading").toBool(true);
    if (o.contains("stop_at_material")) island.stopAtMaterialBoundary = o.value("stop_at_material").toBool(true);
    if (o.contains("stop_at_sharp_edge")) island.stopAtSharpEdge = o.value("stop_at_sharp_edge").toBool(false);
    double angle = island.sharpAngleDeg;
    if (!numberArg(o, "sharp_angle", 0, 180, &angle, &err)) return makeErrorResult(err);
    island.sharpAngleDeg = static_cast<float>(angle);
    const auto r = Controller::fillByMode(e, mode, faces, colour, island);
    if (!r.ok) return makeErrorResult(QStringLiteral("Error: ") + r.error);
    return makeSuccessResult(fmt(r, "fill_vertex_color"));
}

QJsonObject MCPServer::toolExtractPalette(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "extract_palette");
    QString err;
    Ogre::Entity* e = entityArg(args, &err);
    if (!e) return makeErrorResult(err);
    double count = 16;
    if (!numberArg(args, "count", 1, 256, &count, &err)) return makeErrorResult(err);
    VertexPalette::Algorithm algo = VertexPalette::Algorithm::MedianCut;
    if (args.contains("algorithm") && !VertexPalette::algorithmFromId(args.value("algorithm").toString().toStdString(), &algo))
        return makeErrorResult("Error: 'algorithm' must be median-cut or kmeans");
    auto r = Controller::extractPalette(e, static_cast<int>(count), algo);
    if (!r.ok) return makeErrorResult(QStringLiteral("Error: ") + r.error);
    const QString saveAs = args.value("save_as").toString();
    if (!saveAs.isEmpty()) {
        ColorPaletteLibrary::Palette p;
        p.name = saveAs.toStdString();
        for (const QJsonValue& v : r.details.value("swatches").toArray()) {
            ColorPaletteLibrary::Swatch s;
            if (ColorPaletteLibrary::swatchFromHex(v.toString().toStdString(), s)) p.swatches.push_back(s);
        }
        const std::string path = ColorPaletteLibrary::saveCustom(p);
        if (path.empty()) return makeErrorResult("Error: could not save the palette");
        r.details["saved_as"] = saveAs;
    }
    return makeSuccessResult(fmt(r, "extract_palette"));
}

QJsonObject MCPServer::toolQuantizeToPalette(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "quantize_to_palette");
    QString err;
    Ogre::Entity* e = entityArg(args, &err);
    if (!e) return makeErrorResult(err);
    VertexPalette::Metric metric = VertexPalette::Metric::Rgb;
    if (args.contains("metric") && !VertexPalette::metricFromId(args.value("metric").toString().toStdString(), &metric))
        return makeErrorResult("Error: 'metric' must be rgb or ciede2000");
    if (args.value("ps1").toBool(false)) {
        const auto r = Controller::quantizeToPs1(e);
        if (!r.ok) return makeErrorResult(QStringLiteral("Error: ") + r.error);
        return makeSuccessResult(fmt(r, "quantize_to_palette"));
    }
    std::vector<VertexPalette::Swatch> pal;
    if (!paletteArg(args, &pal, &err)) return makeErrorResult(err);
    const auto r = Controller::quantizeToPalette(e, pal, metric);
    if (!r.ok) return makeErrorResult(QStringLiteral("Error: ") + r.error);
    return makeSuccessResult(fmt(r, "quantize_to_palette"));
}

QJsonObject MCPServer::toolBakeAoToVertex(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "bake_ao_to_vertex");
    QString err;
    Ogre::Entity* e = entityArg(args, &err);
    if (!e) return makeErrorResult(err);
    VertexBake::AoOptions o;
    if (args.contains("target") && !VertexBake::aoTargetFromId(args.value("target").toString().toStdString(), &o.target))
        return makeErrorResult("Error: 'target' must be rgb, alpha or both");
    double samples = o.samples, dist = 5.0;
    if (!numberArg(args, "samples", 1, 1024, &samples, &err) || !numberArg(args, "distance", 0.01, 100, &dist, &err))
        return makeErrorResult(err);
    const QString mode = args.value("mode").isUndefined() ? QStringLiteral("multiply") : args.value("mode").toString();
    if (mode != QLatin1String("multiply") && mode != QLatin1String("replace"))
        return makeErrorResult("Error: 'mode' must be multiply or replace");
    o.samples = static_cast<int>(samples);
    o.distanceFraction = static_cast<float>(dist / 100.0);
    o.multiply = mode == QLatin1String("multiply");
    const auto r = Controller::bakeAo(e, o);
    if (!r.ok) return makeErrorResult(QStringLiteral("Error: ") + r.error);
    return makeSuccessResult(fmt(r, "bake_ao_to_vertex"));
}

QJsonObject MCPServer::toolBakeDirtToVertex(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "bake_dirt_to_vertex");
    QString err;
    Ogre::Entity* e = entityArg(args, &err);
    if (!e) return makeErrorResult(err);
    VertexBake::DirtOptions o;
    QColor c(42, 26, 10);
    if (!colourArg(args, "colour", &c, &err, false)) return makeErrorResult(err);
    double strength = o.strength, threshold = o.threshold;
    if (!numberArg(args, "strength", 0, 1, &strength, &err) || !numberArg(args, "threshold", 0, 0.999, &threshold, &err))
        return makeErrorResult(err);
    o.colour = Ogre::ColourValue(static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF()), 1.0f);
    o.strength = static_cast<float>(strength);
    o.threshold = static_cast<float>(threshold);
    const auto r = Controller::bakeDirt(e, o);
    if (!r.ok) return makeErrorResult(QStringLiteral("Error: ") + r.error);
    return makeSuccessResult(fmt(r, "bake_dirt_to_vertex"));
}

QJsonObject MCPServer::toolResetVertexAlpha(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "reset_vertex_alpha");
    QString err;
    Ogre::Entity* e = entityArg(args, &err);
    if (!e) return makeErrorResult(err);
    const auto r = Controller::resetAlpha(e);
    if (!r.ok) return makeErrorResult(QStringLiteral("Error: ") + r.error);
    return makeSuccessResult(fmt(r, "reset_vertex_alpha"));
}

QJsonObject MCPServer::toolEyedropperSample(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "eyedropper_sample");
    QString err;
    Ogre::Entity* e = entityArg(args, &err);
    if (!e) return makeErrorResult(err);
    const QJsonValue f = args.value("face");
    if (!f.isDouble() || f.toDouble() < 0 || f.toDouble() != std::floor(f.toDouble()))
        return makeErrorResult("Error: 'face' must be a non-negative integer face index");
    QJsonObject where;
    if (args.contains("barycentric")) where["barycentric"] = args.value("barycentric");
    if (args.contains("point")) where["point"] = args.value("point");
    if (args.contains("nearest_corner")) where["nearest_corner"] = args.value("nearest_corner");
    const auto r = Controller::eyedropper(e, static_cast<int>(f.toDouble()), where);
    if (!r.ok) return makeErrorResult(QStringLiteral("Error: ") + r.error);
    return makeSuccessResult(fmt(r, "eyedropper_sample"));
}

QJsonObject MCPServer::toolSetVertexPaintBrush(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "set_vertex_paint_brush");
    auto* vp = Controller::instance();
    if (args.contains("stroke_shading")) {
        VertexPaint::StrokeShading s;
        if (!VertexPaint::strokeShadingFromId(args.value("stroke_shading").toString().toStdString(), &s))
            return makeErrorResult("Error: 'stroke_shading' must be inherit, flat or smooth");
        vp->setStrokeShading(static_cast<int>(s));
    }
    if (args.contains("channel")) {
        uint8_t m;
        if (!VertexPaint::channelsFromId(args.value("channel").toString().toStdString(), &m))
            return makeErrorResult("Error: 'channel' must be all, colour, alpha, r, g or b");
        vp->setChannelMode(args.value("channel").toString());
    }
    QString err;
    double pressure = vp->penPressure();
    if (!numberArg(args, "pressure", 0, 1, &pressure, &err)) return makeErrorResult(err);
    vp->setPenPressure(pressure);
    if (args.contains("palette")) vp->setActivePalette(args.value("palette").toString());
    if (args.value("constrain_to_palette").isBool()) vp->setConstrainToPalette(args.value("constrain_to_palette").toBool());
    return makeSuccessResult(QString::fromUtf8(QJsonDocument(QJsonObject{
        {"stroke_shading", QString::fromLatin1(VertexPaint::strokeShadingId(static_cast<VertexPaint::StrokeShading>(vp->strokeShading())))},
        {"channel", vp->channelMode()}, {"pressure", vp->penPressure()},
        {"palette", vp->activePalette()}, {"constrain_to_palette", vp->constrainToPalette()}}).toJson(QJsonDocument::Compact)));
}

void MCPServer::appendVertexPaintToolDefs(QJsonArray& tools)
{
    const auto str = [](const char* d) { return QJsonObject{{"type", "string"}, {"description", d}}; };
    const auto num = [](const char* d) { return QJsonObject{{"type", "number"}, {"description", d}}; };
    const auto boolean = [](const char* d) { return QJsonObject{{"type", "boolean"}, {"description", d}}; };
    const auto ints = [](const char* d) {
        return QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "integer"}}}, {"description", d}};
    };
    const auto add = [&](const char* name, const char* desc, QJsonObject props, const QStringList& required) {
        QJsonObject schema{{"type", "object"}, {"properties", props}};
        if (!required.isEmpty()) schema["required"] = QJsonArray::fromStringList(required);
        tools.append(buildToolDefinition(QString::fromLatin1(name), QString::fromLatin1(desc), schema));
    };
    const QJsonObject ent = str("Entity (mesh) name, as listed by get_scene_info / list_submeshes.");
    const QJsonObject faces = ints("GLOBAL face indices (submeshes concatenated; a face is a polygon when the submesh has n-gons, else a triangle).");

    add("set_face_shading_mode",
        "Set the per-face shading mode of faces (VertexPaint): 'flat' = ONE solid colour per face that never bleeds into "
        "neighbours (like PS1 MAT F/C), 'smooth' = per-corner colours interpolate (G), 'textured' = texture + flat tint (D), "
        "'textured-smooth' = texture + smooth tint (H). Flat faces get private corner vertices (the mesh gains vertices); "
        "converting to flat also replaces the corner colours by their mean unless keep_colours is true. Undoable.",
        {{"entity_name", ent}, {"faces", faces},
         {"mode", QJsonObject{{"type", "string"}, {"enum", QJsonArray{"smooth", "flat", "textured", "textured-smooth"}},
                              {"description", "Shading mode"}}},
         {"keep_colours", boolean("Leave the corner colours untouched when going flat (default false)")}},
        {"entity_name", "faces", "mode"});
    add("get_face_shading_summary",
        "Count the faces of a mesh per shading mode (smooth / flat / textured / textured-smooth), overall and per submesh. Read-only.",
        {{"entity_name", ent}}, {"entity_name"});
    add("fill_vertex_color",
        "Fill faces with a vertex colour, shading-mode aware (a flat face takes one colour; a smooth face's corners all take it "
        "and the region is separated so neighbours keep theirs). mode: 'face'/'selection' = the given faces, 'island' = flood "
        "fill from each given face, 'material' = every face sharing the face's material, 'random_palette' = random swatches "
        "(reproducible via seed; faces optional = all), 'gradient' = colour -> to_colour across the faces (shape linear/radial). Undoable.",
        {{"entity_name", ent}, {"faces", faces},
         {"mode", QJsonObject{{"type", "string"}, {"enum", QJsonArray{"face", "selection", "island", "material", "random_palette", "gradient"}},
                              {"description", "Fill mode (default face)"}}},
         {"colour", str("\"#rrggbb\" fill colour (gradient start)")}, {"to_colour", str("Gradient end colour")},
         {"shape", str("Gradient shape: linear (default) or radial")},
         {"palette", str("Palette name for random_palette")}, {"swatches", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "string"}}}, {"description", "Explicit \"#rrggbb\" list for random_palette"}}},
         {"seed", num("Seed for random_palette")},
         {"island", QJsonObject{{"type", "object"}, {"description", "Island limits: stop_at_shading (default true), stop_at_material (default true), stop_at_sharp_edge, sharp_angle (degrees, default 30)"}}}},
        {"entity_name"});
    add("extract_palette",
        "Extract the N most prominent colours of a mesh's vertex colours (flat faces count once, smooth faces per corner). "
        "save_as stores it as a named palette usable by quantize_to_palette and the paint swatches. Read-only unless save_as is given.",
        {{"entity_name", ent}, {"count", num("Number of colours 1..256 (default 16)")},
         {"algorithm", str("median-cut (default) or kmeans")}, {"save_as", str("Save the palette under this name")}},
        {"entity_name"});
    add("quantize_to_palette",
        "Replace every vertex / flat-face colour by its nearest palette colour (alpha and shading modes preserved). "
        "Give 'palette' (name) or 'swatches'; metric rgb (default) or ciede2000; ps1:true instead rounds to the PS1's 15-bit colour depth. Undoable.",
        {{"entity_name", ent}, {"palette", str("Palette name")},
         {"swatches", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "string"}}}, {"description", "Explicit \"#rrggbb\" list"}}},
         {"metric", str("rgb (default) or ciede2000")}, {"ps1", boolean("Round to PS1 15-bit instead of a palette")}},
        {"entity_name"});
    add("bake_ao_to_vertex",
        "Bake ambient occlusion into vertex colour: per vertex, 'samples' cosine-weighted rays of length 'distance' % of the "
        "mesh diagonal. target rgb / alpha / both (default both); mode multiply (default) or replace. Flat faces stay one colour. Undoable.",
        {{"entity_name", ent}, {"target", str("rgb, alpha or both")}, {"samples", num("Rays per vertex 1..1024 (default 16)")},
         {"distance", num("Ray length, percent of the bounding-box diagonal (default 5)")}, {"mode", str("multiply or replace")}},
        {"entity_name"});
    add("bake_dirt_to_vertex",
        "Bake a cavity-driven dirt mask into vertex colour: concave vertices blend toward 'colour' (default #2a1a0a) by "
        "strength (0..1, default 0.5); threshold (0..1, default 0.3) is the cavity below which nothing is dirtied. Undoable.",
        {{"entity_name", ent}, {"colour", str("Dirt colour \"#rrggbb\"")}, {"strength", num("0..1")}, {"threshold", num("0..1")}},
        {"entity_name"});
    add("reset_vertex_alpha", "Set the vertex alpha of the whole mesh back to 1.0 without touching RGB. Undoable.",
        {{"entity_name", ent}}, {"entity_name"});
    add("eyedropper_sample",
        "Sample the vertex colour of a face: a flat face returns its single colour, a smooth face the corner colours blended "
        "at 'barycentric' [b0,b1,b2] (first three corners) or at mesh-local 'point' [x,y,z] (nearest_corner:true returns the "
        "closest corner instead); default = the face centre. Read-only.",
        {{"entity_name", ent}, {"face", QJsonObject{{"type", "integer"}, {"description", "Global face index"}}},
         {"barycentric", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "number"}}}, {"description", "Three weights"}}},
         {"point", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "number"}}}, {"description", "Mesh-local x,y,z"}}},
         {"nearest_corner", boolean("Return the nearest corner's colour")}},
        {"entity_name", "face"});
    add("set_vertex_paint_brush",
        "Configure the live vertex-paint brush: stroke_shading (inherit = flat faces take one colour and smooth faces per "
        "corner; flat / smooth force every touched face into that mode), channel (all, colour, alpha, r, g, b), pressure 0..1, "
        "palette + constrain_to_palette (snap the brush colour to the palette). Returns the resulting settings.",
        {{"stroke_shading", str("inherit, flat or smooth")}, {"channel", str("all, colour, alpha, r, g or b")},
         {"pressure", num("Pen pressure 0..1 (scales radius and strength)")}, {"palette", str("Active palette name")},
         {"constrain_to_palette", boolean("Snap the brush colour to the active palette")}},
        {});
}
