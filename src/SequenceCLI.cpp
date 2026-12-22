/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "SequenceCLI.h"

#include "CLIPipeline.h"
#include "CameraObjects.h"
#include "MapBakerCLI.h"
#include "ModelTurntableRenderer.h"
#include "SentryReporter.h"

#include <OgreEntity.h>

#include <QDir>
#include <QRegularExpression>
#include <cmath>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace SequenceCLI {

namespace {
void usage()
{
    CLIPipeline::writeCliError(QStringLiteral(
        "Usage: qtmesh sequence <file> --camera \"time:px,py,pz>tx,ty,tz;...\" -o <dir|pattern> [options]\n"
        "  --camera SPEC     camera keys: time(s):position>look-at target, separated by ';' (one key = a still camera)\n"
        "  --interp smooth|linear   between keys (default smooth: ease in/out)\n"
        "  --fov D  --near N  --far F   lens (default 45 / 0.05 / 10000)\n"
        "  --fps N (24)  --start S (0)  --end S (default: the last camera key, or the animation length)\n"
        "  --animation NAME  play this skeletal animation on the model while the camera moves\n"
        "  --width W --height H (640x360)  --studio   three-point lighting\n"
        "  -o DIR            writes DIR/frame_0000.png ...;  -o 'shot_%04d.png' uses the pattern as given\n"
        "  --sheet FILE      also write a contact sheet of all frames\n"
        "  --json            machine-readable result\n"));
}
} // namespace

int run(int argc, char* argv[])
{
    QString in, out, camSpec, anim, sheet;
    CameraObjects::Lens lens;
    CameraObjects::SequenceOptions so;
    CameraObjects::Interp interp = CameraObjects::Interp::Smooth;
    bool json = false;
    bool badArgs = false;
    auto badNum = [](const QString& opt) { CLIPipeline::writeCliError(QStringLiteral("Error: %1 needs a number\n").arg(opt)); };
    auto num = [&](const QString& opt, const QString& text, float* dst) {
        bool k = false; const float f = text.toFloat(&k);
        if (!k || !std::isfinite(f)) { badNum(opt); return false; }
        *dst = f; return true;
    };
    for (int i = 1; i < argc; ++i) {
        const QString a(argv[i]);
        auto val = [&](QString* d) {
            if (i + 1 < argc) { *d = QString(argv[++i]); return true; }
            CLIPipeline::writeCliError(QStringLiteral("Error: %1 needs a value\n").arg(a));
            badArgs = true;
            return false;
        };
        QString v;
        if (a == "sequence" || a == "--cli") continue;
        if (a == "-o" || a == "--output") { val(&out); continue; }
        if (a == "--camera") { val(&camSpec); continue; }
        if (a == "--interp" && val(&v)) { interp = v == "linear" ? CameraObjects::Interp::Linear : CameraObjects::Interp::Smooth; continue; }
        if (a == "--fov" && val(&v)) { if (!num(a, v, &lens.fovYDeg)) badArgs = true; continue; }
        if (a == "--near" && val(&v)) { if (!num(a, v, &lens.nearClip)) badArgs = true; continue; }
        if (a == "--far" && val(&v)) { if (!num(a, v, &lens.farClip)) badArgs = true; continue; }
        if (a == "--fps" && val(&v)) { if (!num(a, v, &so.fps)) badArgs = true; continue; }
        if (a == "--start" && val(&v)) { if (!num(a, v, &so.start)) badArgs = true; continue; }
        if (a == "--end" && val(&v)) { if (!num(a, v, &so.end)) badArgs = true; continue; }
        if (a == "--width" && val(&v)) { bool k = false; so.width = v.toInt(&k); if (!k) { badNum(a); badArgs = true; } continue; }
        if (a == "--height" && val(&v)) { bool k = false; so.height = v.toInt(&k); if (!k) { badNum(a); badArgs = true; } continue; }
        if (a == "--animation" && val(&v)) { so.animation = v; continue; }
        if (a == "--sheet") { val(&sheet); continue; }
        if (a == "--studio") { so.studio = true; continue; }
        if (a == "--json") { json = true; continue; }
        if (!a.startsWith('-') && in.isEmpty()) { in = a; continue; }
    }
    if (badArgs) return 2;
    if (in.isEmpty() || out.isEmpty() || camSpec.isEmpty()) { usage(); return 2; }

    // Everything that can be validated without loading the model is checked first.
    CameraObjects::Path path;
    QString err;
    if (!CameraObjects::parsePath(camSpec, &path, &err)) { CLIPipeline::writeCliError(QStringLiteral("Error: %1\n").arg(err)); return 2; }
    path.interp = interp;
    if (!CameraObjects::validateLens(lens, &err)) { CLIPipeline::writeCliError(QStringLiteral("Error: %1\n").arg(err)); return 2; }
    if (so.width < 16 || so.height < 16 || so.width > 8192 || so.height > 8192) {
        CLIPipeline::writeCliError(QStringLiteral("Error: width and height must be between 16 and 8192\n")); return 2;
    }
    if (so.end < 0.0f && path.keys.back().time > 0.0f) so.end = path.keys.back().time;

    const std::vector<Ogre::Entity*> ents = MapBakerCLI::loadNewEntities(in, &err);
    if (ents.empty()) { CLIPipeline::writeCliError(err + QLatin1Char('\n')); return 1; }
    QList<Ogre::Entity*> list;
    for (Ogre::Entity* e : ents) list.append(e);

    SentryReporter::addBreadcrumb("scene.camera.sequence.cli", QStringLiteral("keys=%1").arg(path.keys.size()));
    QList<QImage> frames;
    const bool ok = CameraObjects::renderSequence(list, [&](float t, CameraObjects::Shot* shot) {
        Ogre::Vector3 p, target;
        CameraObjects::evaluate(path, t, &p, &target);
        shot->position = p;
        shot->orientation = CameraObjects::lookAt(p, target);
        shot->lens = lens;
        return true;
    }, so, &frames, &err);
    if (!ok) { CLIPipeline::writeCliError(QStringLiteral("Error: %1\n").arg(err)); return 1; }

    QString pattern = out;
    // Only a real integer conversion in the FILE NAME is a frame pattern ("100%done" in a folder name is not).
    static const QRegularExpression kFramePattern(QStringLiteral("%0?\\d*d"));
    if (!QFileInfo(out).fileName().contains(kFramePattern)) { QDir().mkpath(out); pattern = QDir(out).filePath(QStringLiteral("frame_%04d.png")); }
    else QDir().mkpath(QFileInfo(out).absolutePath());
    QJsonArray written;
    for (int i = 0; i < frames.size(); ++i) {
        const QString file = QString::asprintf(pattern.toUtf8().constData(), i);
        if (!frames[i].save(file)) { CLIPipeline::writeCliError(QStringLiteral("Error: cannot write %1\n").arg(file)); return 1; }
        written.append(file);
    }
    if (!sheet.isEmpty()) {
        const QImage s = ModelTurntableRenderer::composeSpriteSheet(frames, std::min<int>(8, frames.size()));
        if (!s.save(sheet)) { CLIPipeline::writeCliError(QStringLiteral("Error: cannot write %1\n").arg(sheet)); return 1; }
    }
    if (json)
        CLIPipeline::writeOutput(QString::fromUtf8(QJsonDocument(QJsonObject{{"frames", int(frames.size())}, {"fps", double(so.fps)},
            {"width", so.width}, {"height", so.height}, {"files", written}}).toJson(QJsonDocument::Indented)));
    else
        CLIPipeline::writeOutput(QStringLiteral("Rendered %1 frame(s) at %2 fps (%3x%4) -> %5\n").arg(frames.size()).arg(double(so.fps)).arg(so.width).arg(so.height).arg(pattern));
    return 0;
}

} // namespace SequenceCLI
