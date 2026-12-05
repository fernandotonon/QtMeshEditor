#include "AssetBatch.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QUuid>
#include <algorithm>

namespace AssetBatch {

QString typeName(AssetType t)
{
    switch (t) {
    case AssetType::Character:   return QStringLiteral("character");
    case AssetType::Creature:    return QStringLiteral("creature");
    case AssetType::Prop:        return QStringLiteral("prop");
    case AssetType::Environment: return QStringLiteral("environment");
    case AssetType::Uncertain:   return QStringLiteral("uncertain");
    }
    return QStringLiteral("uncertain");
}

AssetType typeFromName(const QString& s)
{
    const QString n = s.trimmed().toLower();
    if (n == "character" || n == "humanoid") return AssetType::Character;
    if (n == "creature" || n == "monster") return AssetType::Creature;
    if (n == "prop") return AssetType::Prop;
    if (n == "environment" || n == "static") return AssetType::Environment;
    return AssetType::Uncertain;
}

QJsonObject Requirements::toJson() const
{
    return {{"maxTriangles", maxTriangles}, {"rig", rig}, {"animations", QJsonArray::fromStringList(animations)},
            {"exportFormat", exportFormat}, {"visualQa", visualQa}, {"skeletonTemplate", skeletonTemplate}};
}

Requirements Requirements::fromJson(const QJsonObject& o)
{
    Requirements r;
    r.maxTriangles = o.value("maxTriangles").toInt(r.maxTriangles);
    r.rig = o.value("rig").toBool(r.rig);
    if (o.contains("animations")) {
        r.animations.clear();
        for (const QJsonValue& v : o.value("animations").toArray()) r.animations << v.toString();
    }
    r.exportFormat = o.value("exportFormat").toString(r.exportFormat);
    r.visualQa = o.value("visualQa").toBool(r.visualQa);
    r.skeletonTemplate = o.value("skeletonTemplate").toString();
    return r;
}

namespace {
struct Word { const char* re; AssetType type; double conf; };

Classification best(const QString& text, const QVector<Word>& words, double base)
{
    Classification c;
    for (const Word& w : words) {
        if (!QRegularExpression(QLatin1String(w.re), QRegularExpression::CaseInsensitiveOption).match(text).hasMatch()) continue;
        if (w.conf > c.confidence) { c.type = w.type; c.confidence = w.conf; c.why = QLatin1String(w.re); }
    }
    if (c.confidence > 0) c.confidence = qMin(1.0, c.confidence * base);
    return c;
}

const QVector<Word>& typeWords()
{
    static const QVector<Word> w = {
        {R"(\b(characters?|chars?|npcs?|heroes|hero|player|people|persons?|humans?|humanoids?|teacher|student|knight|warrior|soldier)\b)", AssetType::Character, 0.9},
        {R"(\b(creatures?|monsters?|beasts?|animals?|enemies|enemy|boss|dragon|orc|ogre|goblin|wolf|demon|zombie)\b)", AssetType::Creature, 0.85},
        {R"(\b(props?|items?|objects?|weapons?|furniture|tools?|pickups?|crate|barrel|chair|table|sword|shield|lamp)\b)", AssetType::Prop, 0.85},
        {R"(\b(environment|scenery|terrain|buildings?|trees?|rocks?|vegetation|architecture|landscape|house|bridge)\b)", AssetType::Environment, 0.8},
    };
    return w;
}
} // namespace

Classification classifyPath(const QString& relativePath)
{
    // Folder names say more than file names ("characters/teacher.jpg").
    const QString normalized = QString(relativePath).replace('\\', '/');
    const QStringList parts = normalized.split('/', Qt::SkipEmptyParts);
    QString folders = parts.mid(0, qMax(0, static_cast<int>(parts.size()) - 1)).join(' ');
    const QString file = QFileInfo(normalized).completeBaseName();
    Classification c = best(folders, typeWords(), 1.0);
    if (c.confidence <= 0) c = best(QString(file).replace('_', ' ').replace('-', ' '), typeWords(), 0.8);
    if (c.confidence <= 0) { c.type = AssetType::Uncertain; c.confidence = 0.0; c.why = QStringLiteral("no keyword in the path"); }
    return c;
}

Classification classifyText(const QString& text)
{
    // A caption names the subject: weaker than an explicit folder.
    Classification c = best(text, typeWords(), 0.75);
    static const QRegularExpression person(R"(\b(man|woman|boy|girl|person|figure|knight|wizard|robot)\b)", QRegularExpression::CaseInsensitiveOption);
    if (c.confidence <= 0 && person.match(text).hasMatch()) { c.type = AssetType::Character; c.confidence = 0.65; c.why = QStringLiteral("person in caption"); }
    return c;
}

QVector<StageDef> pipelineFor(AssetType type, const Requirements& req)
{
    QVector<StageDef> st;
    st << StageDef{"generate", "generate_mesh_from_image", "image → 3D mesh"};
    if (req.maxTriangles > 0) st << StageDef{"simplify", "decimate_mesh", "simplify to the triangle budget (only when over it)"};
    st << StageDef{"validate", "verify_asset", "validate geometry against the budget"};
    if (isCharacterLike(type) && req.rig) {
        st << StageDef{"rig", "auto_rig", "rig + skin"};
        for (const QString& a : req.animations) st << StageDef{QStringLiteral("animate_") + a, "generate_motion", QStringLiteral("animation: ") + a};
        st << StageDef{"validate_rig", "verify_asset", "validate rig, skin and animations"};
    } else if (type == AssetType::Prop || type == AssetType::Environment) {
        st << StageDef{"uv", "auto_uv_unwrap", "UVs (when missing)"};
    }
    st << StageDef{"render", "take_screenshot", "render preview"};
    if (req.visualQa) st << StageDef{"visual_qa", "inspect_image", "visual QA of the render"};
    st << StageDef{"export", "export_mesh", "export the final asset"};
    return st;
}

QJsonObject StageState::toJson() const
{
    return {{"id", id}, {"status", status}, {"inputHash", inputHash}, {"artifacts", artifacts},
            {"message", message}, {"attempts", attempts}, {"runToken", runToken},
            {"reviewReasons", QJsonArray::fromStringList(reviewReasons)}};
}

StageState StageState::fromJson(const QJsonObject& o)
{
    StageState s;
    s.id = o.value("id").toString(); s.status = o.value("status").toString("pending");
    s.inputHash = o.value("inputHash").toString(); s.artifacts = o.value("artifacts").toObject();
    s.message = o.value("message").toString(); s.attempts = o.value("attempts").toInt();
    s.runToken = o.value("runToken").toString();
    for (const QJsonValue& v : o.value("reviewReasons").toArray()) s.reviewReasons << v.toString();
    return s;
}

QJsonObject Asset::toJson() const
{
    QJsonArray sts;
    for (const StageState& s : stages) sts.append(s.toJson());
    return {{"source", source}, {"name", name}, {"type", typeName(type)}, {"typeConfidence", typeConfidence},
            {"status", status}, {"contentHash", contentHash}, {"duplicateOf", duplicateOf},
            {"requirements", requirements.toJson()}, {"stages", sts}, {"artifacts", artifacts},
            {"warnings", QJsonArray::fromStringList(warnings)}, {"reviewReasons", QJsonArray::fromStringList(reviewReasons)}};
}

Asset Asset::fromJson(const QJsonObject& o)
{
    Asset a;
    a.source = o.value("source").toString(); a.name = o.value("name").toString();
    a.type = typeFromName(o.value("type").toString()); a.typeConfidence = o.value("typeConfidence").toDouble();
    a.status = o.value("status").toString("pending"); a.contentHash = o.value("contentHash").toString();
    a.duplicateOf = o.value("duplicateOf").toString();
    a.requirements = Requirements::fromJson(o.value("requirements").toObject());
    for (const QJsonValue& v : o.value("stages").toArray()) a.stages << StageState::fromJson(v.toObject());
    a.artifacts = o.value("artifacts").toObject();
    for (const QJsonValue& v : o.value("warnings").toArray()) a.warnings << v.toString();
    for (const QJsonValue& v : o.value("reviewReasons").toArray()) a.reviewReasons << v.toString();
    return a;
}

const StageState* Asset::stage(const QString& id) const
{
    for (const StageState& s : stages) if (s.id == id) return &s;
    return nullptr;
}

StageState* Asset::stage(const QString& id)
{
    for (StageState& s : stages) if (s.id == id) return &s;
    return nullptr;
}

QJsonObject Manifest::toJson() const
{
    QJsonArray arr;
    for (const Asset& a : assets) arr.append(a.toJson());
    return {{"schema", "qtmesh-asset-batch-v1"}, {"project", project}, {"sourceFolder", sourceFolder},
            {"outputFolder", outputFolder}, {"assets", arr}};
}

Manifest Manifest::fromJson(const QJsonObject& o)
{
    Manifest m;
    m.project = o.value("project").toString(); m.sourceFolder = o.value("sourceFolder").toString();
    m.outputFolder = o.value("outputFolder").toString();
    for (const QJsonValue& v : o.value("assets").toArray()) m.assets << Asset::fromJson(v.toObject());
    return m;
}

bool Manifest::load(const QString& path, Manifest* out, QString* error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { if (error) *error = QStringLiteral("cannot read %1").arg(path); return false; }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()
        || doc.object().value("schema").toString() != QLatin1String("qtmesh-asset-batch-v1")) {
        if (error) *error = QStringLiteral("%1 is not a qtmesh-asset-batch-v1 manifest").arg(path);
        return false;
    }
    if (out) *out = fromJson(doc.object());
    return true;
}

bool Manifest::save(const QString& path, QString* error) const
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) { if (error) *error = QStringLiteral("cannot write %1").arg(path); return false; }
    f.write(QJsonDocument(toJson()).toJson(QJsonDocument::Indented));
    if (!f.commit()) { if (error) *error = QStringLiteral("cannot commit %1").arg(path); return false; }
    return true;
}

Asset* Manifest::find(const QString& source)
{
    for (Asset& a : assets) if (a.source == source) return &a;
    return nullptr;
}

QJsonObject Manifest::summary() const
{
    int completed = 0, review = 0, failed = 0, pending = 0, dupes = 0;
    QJsonArray reviewList, failedList;
    for (const Asset& a : assets) {
        if (!a.duplicateOf.isEmpty()) { ++dupes; continue; }
        if (a.status == "completed") ++completed;
        else if (a.status == "needs_review") { ++review; reviewList.append(QJsonObject{{"source", a.source}, {"reasons", QJsonArray::fromStringList(a.reviewReasons)}}); }
        else if (a.status == "failed") { ++failed; failedList.append(QJsonObject{{"source", a.source}, {"reasons", QJsonArray::fromStringList(a.reviewReasons)}}); }
        else ++pending;
    }
    return {{"total", static_cast<int>(assets.size())}, {"completed", completed}, {"needsReview", review},
            {"failed", failed}, {"pending", pending}, {"duplicates", dupes},
            {"review", reviewList}, {"failures", failedList}};
}

QStringList supportedImageExtensions() { return {"png", "jpg", "jpeg", "webp", "bmp", "tga"}; }

QStringList scanImages(const QString& folder)
{
    QStringList out;
    const QDir root(folder);
    QStringList filters;
    for (const QString& e : supportedImageExtensions()) filters << QStringLiteral("*.") + e;
    QDirIterator it(folder, filters, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) out << root.relativeFilePath(it.next());
    std::sort(out.begin(), out.end());
    return out;
}

namespace {
QString sha1File(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash h(QCryptographicHash::Sha1);
    h.addData(&f);
    return QString::fromLatin1(h.result().toHex());
}

QString safeStem(const QString& rel)
{
    QString s = QFileInfo(rel).completeBaseName();
    const QString dir = QFileInfo(rel).path();
    if (dir != "." && !dir.isEmpty()) s = dir + '_' + s;
    return s.replace(QRegularExpression("[^A-Za-z0-9_.-]"), "_");
}
} // namespace

Manifest buildManifest(const QString& sourceFolder, const QString& outputFolder, const Requirements& defaults, const Manifest* previous)
{
    Manifest m;
    m.project = QFileInfo(sourceFolder).fileName();
    m.sourceFolder = sourceFolder;
    m.outputFolder = outputFolder;
    QHash<QString, QString> firstByHash;
    QSet<QString> usedNames;
    // names the previous manifest already handed out stay stable across resumes
    if (previous)
        for (const Asset& o : previous->assets) usedNames.insert(o.name);
    const auto uniqueName = [&](const QString& rel) {
        const Asset* old = previous ? const_cast<Manifest*>(previous)->find(rel) : nullptr;
        if (old && !old->name.isEmpty()) return old->name;
        QString base = safeStem(rel);
        QString n = base;
        // crate.png and crate.jpg must not share <name>_preview.png / <name>_final.glb
        if (usedNames.contains(n)) n = base + '_' + QFileInfo(rel).suffix().toLower();
        for (int i = 2; usedNames.contains(n); ++i) n = QStringLiteral("%1_%2").arg(base).arg(i);
        usedNames.insert(n);
        return n;
    };
    for (const QString& rel : scanImages(sourceFolder)) {
        Asset a;
        a.source = rel;
        a.name = uniqueName(rel);
        a.contentHash = sha1File(QDir(sourceFolder).filePath(rel));
        a.requirements = defaults;
        const Classification c = classifyPath(rel);
        a.type = c.type; a.typeConfidence = c.confidence;
        if (const Asset* old = previous ? const_cast<Manifest*>(previous)->find(rel) : nullptr) {
            if (old->contentHash == a.contentHash) {
                // resume: keep progress, the user's edits to type/requirements and the stage cache
                a = *old;
                // duplicate links come from the CURRENT scan only: the twin may be gone or edited
                if (!a.duplicateOf.isEmpty()) {
                    a.duplicateOf.clear();
                    if (a.status == QLatin1String("skipped")) a.status = QStringLiteral("pending");
                }
            } else {
                a.warnings << QStringLiteral("source image changed — previous results discarded");
            }
        }
        if (firstByHash.contains(a.contentHash)) a.duplicateOf = firstByHash.value(a.contentHash);
        else firstByHash.insert(a.contentHash, rel);
        m.assets << a;
    }
    return m;
}

QString stageInputHash(const Asset& asset, const QString& stageId)
{
    QCryptographicHash h(QCryptographicHash::Sha1);
    h.addData(asset.contentHash.toUtf8());
    h.addData(QJsonDocument(asset.requirements.toJson()).toJson(QJsonDocument::Compact));
    h.addData(typeName(asset.type).toUtf8());
    h.addData(stageId.toUtf8());
    // upstream completed stages feed this one: a re-run upstream invalidates it
    // walk the PIPELINE order (not the order the records were appended in: a stage added on
    // a later resume, e.g. a new animation, would otherwise hash stages that run after it)
    for (const StageDef& d : pipelineFor(asset.type, asset.requirements)) {
        if (d.id == stageId) break;
        const StageState* s = asset.stage(d.id);
        if (!s) continue;
        h.addData(s->inputHash.toUtf8());
        h.addData(s->runToken.toUtf8());   // a re-run changes the output even when its input did not
    }
    return QString::fromLatin1(h.result().toHex());
}

bool stageReusable(const Asset&, const StageState& st, const QString& inputHash)
{
    if (st.status != QLatin1String("completed") || st.inputHash != inputHash) return false;
    for (auto it = st.artifacts.begin(); it != st.artifacts.end(); ++it) {
        const QString p = it.value().toString();
        if (p.contains('/') && !QFileInfo::exists(p)) return false;   // a recorded file is gone
    }
    return true;
}

namespace {

// confidence / review gates → asset status
void finalizeAsset(Asset& a, bool anyFailed)
{
    if (anyFailed) { a.status = QStringLiteral("failed"); return; }
    if (a.typeConfidence < 0.6) a.reviewReasons << QStringLiteral("asset type uncertain (%1%)").arg(qRound(a.typeConfidence * 100));
    a.reviewReasons.removeDuplicates();
    a.status = a.reviewReasons.isEmpty() ? QStringLiteral("completed") : QStringLiteral("needs_review");
}

} // namespace

QJsonObject run(Manifest& m, StageRunner& runner, const RunOptions& opt)
{
    const int total = static_cast<int>(m.assets.size());
    int done = 0;
    for (Asset& a : m.assets) {
        ++done;
        if (!a.duplicateOf.isEmpty()) { a.status = QStringLiteral("skipped"); continue; }
        if (a.status == QLatin1String("completed") && !opt.dryRun) {
            // still valid? every stage reusable → nothing to do
            bool all = true;
            for (const StageDef& d : pipelineFor(a.type, a.requirements)) {
                const StageState* s = a.stage(d.id);
                all = all && s && stageReusable(a, *s, stageInputHash(a, d.id));
            }
            if (all) continue;
        }
        if (opt.cancelled && opt.cancelled()) break;
        const QVector<StageDef> stages = pipelineFor(a.type, a.requirements);
        // a changed type/requirement shrinks or grows the pipeline: drop stages no longer in it
        for (int i = static_cast<int>(a.stages.size()) - 1; i >= 0; --i) {
            bool keep = false;
            for (const StageDef& d : stages) keep = keep || d.id == a.stages[i].id;
            if (!keep) a.stages.removeAt(i);
        }
        if (opt.dryRun) { for (const StageDef& d : stages) if (!a.stage(d.id)) a.stages << StageState{d.id}; continue; }
        a.status = QStringLiteral("running");
        a.reviewReasons.clear();
        bool failed = false;
        bool interrupted = false;
        runner.prepareAsset(a);
        // Resume: the scene was just emptied. Completed scene-changing stages are not
        // re-run, so reload the state the last of them left behind; when that is not
        // possible, redo them from the start instead of running on an empty scene.
        int firstRun = static_cast<int>(stages.size());
        for (int i = 0; i < stages.size(); ++i) {
            const StageState* s = a.stage(stages[i].id);
            if (!s || !stageReusable(a, *s, stageInputHash(a, stages[i].id))) { firstRun = i; break; }
        }
        for (int i = firstRun - 1; i >= 0 && firstRun < stages.size(); --i) {
            StageState* s = a.stage(stages[i].id);
            const QString cp = s ? s->artifacts.value("checkpoint").toString() : QString();
            if (cp.isEmpty()) continue;
            if (!runner.restoreCheckpoint(a, cp)) {
                for (int j = 0; j <= i; ++j)
                    if (StageState* r = a.stage(stages[j].id)) { r->status = QStringLiteral("pending"); r->inputHash.clear(); }
                a.warnings << QStringLiteral("could not restore the saved mesh after '%1' — re-running from the start").arg(stages[i].id);
            }
            break;
        }
        for (const StageDef& d : stages) {
            if (opt.cancelled && opt.cancelled()) { interrupted = true; break; }
            const QString hash = stageInputHash(a, d.id);
            StageState* st = a.stage(d.id);
            if (!st) { a.stages << StageState{d.id}; st = &a.stages.last(); }
            if (stageReusable(a, *st, hash)) {
                for (const QString& r : st->reviewReasons) a.reviewReasons << r;   // the human gate survives a resume
                if (opt.progress) opt.progress(a.name, d.id, done, total);
                continue;
            }
            if (opt.progress) opt.progress(a.name, d.id, done, total);
            StageResult res;
            st->inputHash = hash;
            st->attempts = 0;
            st->reviewReasons.clear();
            st->runToken = QString::fromLatin1(QCryptographicHash::hash(
                QUuid::createUuid().toByteArray(), QCryptographicHash::Sha1).toHex());
            do {
                ++st->attempts;
                res = runner.run(a, d, m.outputFolder);
            } while (!res.ok && !res.fatal && st->attempts < opt.maxAttempts);
            st->message = res.message;
            st->artifacts = res.artifacts;
            for (auto it = res.artifacts.begin(); it != res.artifacts.end(); ++it) a.artifacts[it.key()] = it.value();
            for (const QString& w : res.warnings) if (!a.warnings.contains(w)) a.warnings << w;
            if (res.hasVerification && !res.verification.ok() && d.id == QLatin1String("visual_qa")) {
                // a VLM opinion never fails an asset by itself: it asks a human to look
                st->status = QStringLiteral("completed");
                for (const QString& f : res.verification.failures()) {
                    const QString reason = QStringLiteral("visual QA: %1").arg(f);
                    a.reviewReasons << reason;
                    st->reviewReasons << reason;
                }
            } else if (res.hasVerification && !res.verification.ok()) {
                st->status = QStringLiteral("failed");
                for (const QString& f : res.verification.failures()) a.reviewReasons << QStringLiteral("%1: %2").arg(d.id, f);
                failed = true;
            } else if (!res.ok) {
                st->status = QStringLiteral("failed");
                a.reviewReasons << QStringLiteral("%1 failed after %2 attempt(s): %3").arg(d.id).arg(st->attempts).arg(res.message.left(160));
                failed = true;
            } else {
                st->status = QStringLiteral("completed");
                if (res.hasVerification)
                    for (const QString& w : res.verification.warnings()) if (!a.warnings.contains(w)) a.warnings << w;
            }
            if (opt.checkpoint) opt.checkpoint(m);
            if (failed) break;
        }
        if (interrupted) a.status = QStringLiteral("pending");   // unfinished: a resume continues it
        else finalizeAsset(a, failed);
        if (opt.checkpoint) opt.checkpoint(m);
    }
    return m.summary();
}

} // namespace AssetBatch
