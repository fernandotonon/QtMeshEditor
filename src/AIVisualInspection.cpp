#include "AIVisualInspection.h"

#include "ImageTo3D/ImageCaptioner.h"

#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

namespace AIVisualInspection {

QJsonObject ModelCapabilities::toJson() const
{
    return {{"vision", vision}, {"toolCalling", toolCalling}, {"contextTokens", contextTokens},
            {"estimatedMemoryMB", estimatedMemoryMB}, {"family", family}};
}

ModelCapabilities ModelCapabilities::fromModelName(const QString& name)
{
    ModelCapabilities c;
    const QString n = name.toLower();
    static const QRegularExpression sizeRe(R"((?<![\d.])(\d+(?:\.\d+)?)b(?![a-z]))");
    const auto m = sizeRe.match(n);
    const double billions = m.hasMatch() ? m.captured(1).toDouble() : 0.0;

    static const QStringList visionMarks = {"-vl", "_vl", "vl-", "smolvlm", "llava", "minicpm-v", "pixtral",
                                            "internvl", "moondream", "gemma-3", "gemma3", "gemma-4", "gemma4",
                                            "mistral-small-3", "llama-3.2-vision", "mllama"};
    for (const QString& v : visionMarks) if (n.contains(v)) { c.vision = true; break; }
    // Gemma 3 only has vision from 4B up; the 1B is text-only.
    if ((n.contains("gemma-3") || n.contains("gemma3")) && billions > 0 && billions < 3.5) c.vision = false;

    static const QStringList toolMarks = {"qwen", "llama-3.1", "llama-3.2", "llama-3.3", "llama3.1", "mistral",
                                          "gemma-3", "gemma3", "gemma-4", "gemma4", "hermes", "functionary", "granite"};
    for (const QString& t : toolMarks) if (n.contains(t)) { c.toolCalling = true; break; }

    if (n.contains("qwen")) c.family = n.contains("-vl") ? QStringLiteral("qwen-vl") : QStringLiteral("qwen");
    else if (n.contains("gemma")) c.family = QStringLiteral("gemma");
    else if (n.contains("llama")) c.family = QStringLiteral("llama");
    else if (n.contains("smolvlm")) c.family = QStringLiteral("smolvlm");

    c.contextTokens = (c.toolCalling && billions >= 3) ? 32768 : 8192;
    if (billions > 0) {
        double bytesPerParam = 0.6;                       // Q4-ish default
        if (n.contains("q8")) bytesPerParam = 1.1;
        else if (n.contains("q6")) bytesPerParam = 0.85;
        else if (n.contains("f16") || n.contains("bf16")) bytesPerParam = 2.1;
        c.estimatedMemoryMB = static_cast<int>(billions * 1000.0 * bytesPerParam * 1.15)   // weights + KV/runtime
                              + (c.vision ? 700 : 0);                                      // mmproj
    }
    return c;
}

QString checkId(VisualCheck c)
{
    switch (c) {
    case VisualCheck::SubjectVisible:       return QStringLiteral("subject_visible");
    case VisualCheck::PlainBackground:      return QStringLiteral("plain_background");
    case VisualCheck::PoseSuitable:         return QStringLiteral("pose_suitable");
    case VisualCheck::ReferenceSuitability: return QStringLiteral("reference_suitability");
    case VisualCheck::RenderDefects:        return QStringLiteral("render_defects");
    case VisualCheck::MaterialMismatch:     return QStringLiteral("material_mismatch");
    case VisualCheck::Composition:          return QStringLiteral("composition");
    }
    return {};
}

QStringList allCheckIds()
{
    QStringList ids;
    for (int i = 0; i <= static_cast<int>(VisualCheck::Composition); ++i) ids << checkId(static_cast<VisualCheck>(i));
    return ids;
}

bool checkFromId(const QString& id, VisualCheck* out)
{
    const QString k = id.trimmed().toLower();
    for (int i = 0; i <= static_cast<int>(VisualCheck::Composition); ++i) {
        if (checkId(static_cast<VisualCheck>(i)) == k) { if (out) *out = static_cast<VisualCheck>(i); return true; }
    }
    return false;
}

QString checkPrompt(VisualCheck c, const QString& context)
{
    QString q;
    switch (c) {
    case VisualCheck::SubjectVisible:
        q = QStringLiteral("Is the WHOLE main subject fully inside the frame, from head to feet / top to bottom, with nothing cropped by the image edge?"); break;
    case VisualCheck::PlainBackground:
        q = QStringLiteral("Is the background plain and uncluttered (a single flat colour or soft gradient, no scenery, no floor clutter, no other objects)?"); break;
    case VisualCheck::PoseSuitable:
        q = QStringLiteral("Is the subject in a neutral, front-facing standing pose (arms and legs separated from the body, nothing hidden or overlapping)?"); break;
    case VisualCheck::ReferenceSuitability:
        q = QStringLiteral("Is this image a good reference for reconstructing a 3D model: one full-body subject, centred, completely in frame, front-facing, on a plain background?"); break;
    case VisualCheck::RenderDefects:
        q = QStringLiteral("Does this 3D render look free of obvious defects (no holes, no black patches, no stretched or smeared textures, no inside-out faces, no floating fragments)?"); break;
    case VisualCheck::MaterialMismatch:
        q = QStringLiteral("Do the colours and materials of the object match the requested description?"); break;
    case VisualCheck::Composition:
        q = QStringLiteral("Does the scene composition match the requested description (right objects, plausible placement, nothing important missing)?"); break;
    }
    QString p = QStringLiteral("You are a strict visual QA checker. %1\n").arg(q);
    if (!context.trimmed().isEmpty()) p += QStringLiteral("Requested: %1\n").arg(context.trimmed().left(300));
    p += QStringLiteral("Answer with ONE JSON object and nothing else: {\"pass\": true or false, \"issues\": [\"short problem\", ...]}");
    return p;
}

QJsonObject Outcome::toJson() const
{
    return {{"check", checkId(check)}, {"answered", answered}, {"pass", pass},
            {"issues", QJsonArray::fromStringList(issues)}};
}

Outcome parseOutcome(VisualCheck c, const QString& reply)
{
    Outcome o;
    o.check = c;
    o.raw = reply;
    const qsizetype a = reply.indexOf('{');
    const qsizetype b = reply.lastIndexOf('}');
    if (a >= 0 && b > a) {
        const QJsonDocument doc = QJsonDocument::fromJson(reply.mid(a, b - a + 1).toUtf8());
        if (doc.isObject() && doc.object().contains("pass")) {
            const QJsonValue pv = doc.object().value("pass");
            if (pv.isBool() || pv.isString()) {
                o.answered = true;
                o.pass = pv.isBool() ? pv.toBool() : pv.toString().toLower() == QLatin1String("true");
                for (const QJsonValue& v : doc.object().value("issues").toArray())
                    if (!v.toString().isEmpty()) o.issues << v.toString();
                return o;
            }
        }
    }
    static const QRegularExpression yn(R"(^\W*(yes|no)\b)", QRegularExpression::CaseInsensitiveOption);
    const auto m = yn.match(reply.trimmed());
    if (m.hasMatch()) {
        o.answered = true;
        o.pass = m.captured(1).toLower() == QLatin1String("yes");
        if (!o.pass) o.issues << reply.trimmed().left(160);
    }
    return o;
}

QVector<Outcome> inspect(Inspector& inspector, const QString& imagePath, const QVector<VisualCheck>& checks, const QString& context)
{
    QVector<Outcome> out;
    if (!inspector.available()) return out;
    for (VisualCheck c : checks) out << parseOutcome(c, inspector.ask(imagePath, checkPrompt(c, context)));
    return out;
}

AIAgentVerify::Result toVerifyResult(const QVector<Outcome>& outcomes, bool blocking)
{
    AIAgentVerify::Result r;
    for (const Outcome& o : outcomes) {
        if (!o.answered) continue;
        AIAgentVerify::Check c;
        c.id = checkId(o.check);
        c.category = QStringLiteral("visual");
        if (o.pass) {
            c.verdict = AIAgentVerify::Verdict::Pass;
            c.message = QStringLiteral("ok");
        } else {
            c.verdict = blocking ? AIAgentVerify::Verdict::RetryableFailure : AIAgentVerify::Verdict::Warning;
            c.message = o.issues.isEmpty() ? QStringLiteral("failed visual check") : o.issues.join(QStringLiteral(", "));
            if (blocking) c.suggest << QStringLiteral("textures_ai");   // regenerate the reference
        }
        r.add(c);
    }
    return r;
}

bool CaptionerInspector::available() const
{
    if (m_injected) return m_available;
    return ImageCaptioner::isAvailable() && ImageCaptioner::modelsPresent();
}

QString CaptionerInspector::status() const
{
    if (available()) return QStringLiteral("Visual inspection: available (local vision model)");
    if (m_injected || !ImageCaptioner::isAvailable())
        return QStringLiteral("Visual inspection: unavailable — this build has no local vision support; visual checks are skipped");
    return QStringLiteral("Visual inspection: unavailable — the local vision model is not downloaded yet; visual checks are skipped");
}

QString CaptionerInspector::ask(const QString& imagePath, const QString& prompt)
{
    if (m_injected) return m_ask ? m_ask(imagePath, prompt) : QString();
    if (!available()) return {};
    QImage img(imagePath);
    if (img.isNull()) return {};
    return ImageCaptioner::caption(img, prompt);
}

} // namespace AIVisualInspection
