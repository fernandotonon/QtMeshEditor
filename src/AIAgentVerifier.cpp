#include "AIAgentVerifier.h"

#include <QHash>
#include <QRegularExpression>
#include <cmath>

namespace AIAgentVerify {

QString verdictName(Verdict v)
{
    switch (v) {
    case Verdict::Pass:             return QStringLiteral("pass");
    case Verdict::Warning:          return QStringLiteral("warning");
    case Verdict::RetryableFailure: return QStringLiteral("retryable_failure");
    case Verdict::FatalFailure:     return QStringLiteral("fatal_failure");
    }
    return QStringLiteral("pass");
}

Verdict verdictFromName(const QString& name, bool* ok)
{
    const QString n = name.trimmed().toLower();
    if (ok) *ok = true;
    if (n == QLatin1String("pass")) return Verdict::Pass;
    if (n == QLatin1String("warning")) return Verdict::Warning;
    if (n == QLatin1String("retryable_failure")) return Verdict::RetryableFailure;
    if (n == QLatin1String("fatal_failure")) return Verdict::FatalFailure;
    if (ok) *ok = false;
    return Verdict::Pass;
}

QJsonObject Policy::toJson() const
{
    return {{"maxTriangles", maxTriangles}, {"maxInfluences", maxInfluences},
            {"minSkinCoverage", minSkinCoverage}, {"maxDegenerateFraction", maxDegenerateFraction},
            {"requireUv", requireUv}, {"requireMaterial", requireMaterial},
            {"requireSkeleton", requireSkeleton}, {"requireSkin", requireSkin},
            {"minAnimations", minAnimations},
            {"requireAnimations", QJsonArray::fromStringList(requireAnimations)}};
}

Policy Policy::fromJson(const QJsonObject& o)
{
    Policy p;
    p.maxTriangles = o.value("maxTriangles").toInt(p.maxTriangles);
    p.maxInfluences = o.value("maxInfluences").toInt(p.maxInfluences);
    p.minSkinCoverage = o.value("minSkinCoverage").toDouble(p.minSkinCoverage);
    p.maxDegenerateFraction = o.value("maxDegenerateFraction").toDouble(p.maxDegenerateFraction);
    p.requireUv = o.value("requireUv").toBool(false);
    p.requireMaterial = o.value("requireMaterial").toBool(false);
    p.requireSkeleton = o.value("requireSkeleton").toBool(false);
    p.requireSkin = o.value("requireSkin").toBool(false);
    p.minAnimations = o.value("minAnimations").toInt(0);
    for (const QJsonValue& v : o.value("requireAnimations").toArray()) p.requireAnimations << v.toString();
    return p;
}

Policy Policy::fromGoal(const QString& goal)
{
    Policy p;
    const QString g = goal.toLower();
    static const QRegularExpression budget(
        R"((?:under|below|max(?:imum)?|at most|<=?|up to|less than)\s*(\d+(?:,\d{3})*(?:[.,]\d+)?)\s*(k|thousand)?\s*(?:tri(?:s|angles?)?|faces|polys?|polygons?))");
    const auto m = budget.match(g);
    if (m.hasMatch()) {
        QString num = m.captured(1);
        static const QRegularExpression grouped(QStringLiteral(R"(^\d{1,3}(,\d{3})+$)"));
        if (grouped.match(num).hasMatch()) num.remove(','); // "20,000" is twenty thousand, not 20
        else num.replace(',', '.');
        double n = num.toDouble();
        if (!m.captured(2).isEmpty()) n *= 1000.0;
        p.maxTriangles = static_cast<int>(n);
    } else if (g.contains(QLatin1String("low-poly")) || g.contains(QLatin1String("low poly"))
               || g.contains(QLatin1String("game-ready")) || g.contains(QLatin1String("game ready"))
               || g.contains(QLatin1String("suitable for a game"))) {
        p.maxTriangles = 20000;
    }
    return p;
}

QJsonObject Check::toJson() const
{
    return {{"id", id}, {"category", category}, {"verdict", verdictName(verdict)},
            {"message", message}, {"suggest", QJsonArray::fromStringList(suggest)}};
}

void Result::add(const Check& c)
{
    checks.push_back(c);
    verdict = worst(verdict, c.verdict);
    if (c.verdict == Verdict::Pass) return;
    for (const QString& s : c.suggest)
        if (!suggestedCapabilities.contains(s)) suggestedCapabilities << s;
}

QStringList Result::warnings() const
{
    QStringList out;
    for (const Check& c : checks) if (c.verdict == Verdict::Warning) out << c.message;
    return out;
}

QStringList Result::failures() const
{
    QStringList out;
    for (const Check& c : checks)
        if (c.verdict == Verdict::RetryableFailure || c.verdict == Verdict::FatalFailure) out << c.message;
    return out;
}

QJsonObject Result::toJson() const
{
    QJsonArray arr;
    for (const Check& c : checks) arr.append(c.toJson());
    return {{"verdict", verdictName(verdict)}, {"checks", arr},
            {"suggestedCapabilities", QJsonArray::fromStringList(suggestedCapabilities)}, {"facts", facts}};
}

Result Result::fromJson(const QJsonObject& o)
{
    Result r;
    r.facts = o.value("facts").toObject();
    for (const QJsonValue& v : o.value("checks").toArray()) {
        const QJsonObject co = v.toObject();
        Check c;
        c.id = co.value("id").toString();
        c.category = co.value("category").toString();
        c.verdict = verdictFromName(co.value("verdict").toString());
        c.message = co.value("message").toString();
        for (const QJsonValue& s : co.value("suggest").toArray()) c.suggest << s.toString();
        r.add(c);
    }
    bool ok = false;
    const Verdict declared = verdictFromName(o.value("verdict").toString(), &ok);
    if (ok) r.verdict = worst(r.verdict, declared);
    return r;
}

QString Result::toPromptLine() const
{
    QStringList bad;
    for (const Check& c : checks)
        if (c.verdict != Verdict::Pass) bad << QStringLiteral("%1: %2").arg(c.id, c.message);
    QString line = QStringLiteral("verification %1").arg(verdictName(verdict));
    if (!bad.isEmpty()) line += QStringLiteral(" — ") + bad.join(QStringLiteral("; "));
    if (!suggestedCapabilities.isEmpty() && verdict != Verdict::Pass)
        line += QStringLiteral(" (fix with: %1)").arg(suggestedCapabilities.join(QStringLiteral(", ")));
    return line;
}

QStringList categoriesForTool(const QString& tool)
{
    static const QHash<QString, QStringList> table = {
        {"generate_mesh_from_image", {"geometry", "material"}},
        {"generate_mesh_from_text", {"geometry", "material"}},
        {"generate_character", {"geometry", "rigging"}},
        {"load_mesh", {"geometry"}},
        {"decimate_mesh", {"geometry"}},
        {"generate_lods", {"geometry"}},
        {"retopologize", {"geometry"}},
        {"auto_uv_unwrap", {"material"}},
        {"apply_material", {"material"}},
        {"generate_mesh_texture", {"material"}},
        {"auto_rig", {"rigging"}},
        {"compute_skin_weights", {"rigging"}},
        {"generate_motion", {"animation"}},
        {"add_animation", {"animation"}},
        {"apply_animation", {"animation"}},
    };
    return table.value(tool);
}

Policy effectivePolicy(const QString& tool, Policy base)
{
    if (tool == QLatin1String("auto_rig")) base.requireSkeleton = true;
    else if (tool == QLatin1String("compute_skin_weights")) { base.requireSkeleton = true; base.requireSkin = true; }
    else if (tool == QLatin1String("generate_motion") && base.minAnimations < 1) base.minAnimations = 1;
    else if (tool == QLatin1String("auto_uv_unwrap")) base.requireUv = true;
    return base;
}

namespace {

Check make(const QString& id, const QString& cat, Verdict v, const QString& msg, const QStringList& suggest = {})
{
    Check c; c.id = id; c.category = cat; c.verdict = v; c.message = msg; c.suggest = suggest;
    return c;
}

bool wants(const QStringList& cats, const char* c) { return cats.isEmpty() || cats.contains(QLatin1String(c)); }

void geometry(const QJsonObject& p, const Policy& pol, Result& r)
{
    const double verts = p.value("vertices").toDouble();
    const double tris = p.value("triangles").toDouble();
    if (verts <= 0 || tris <= 0) {
        r.add(make("mesh_exists", "geometry", Verdict::RetryableFailure,
                   QStringLiteral("no geometry found (%1 vertices, %2 triangles)").arg(verts).arg(tris),
                   {"generation_3d"}));
        return;
    }
    r.add(make("mesh_exists", "geometry", Verdict::Pass, QStringLiteral("%1 triangles").arg(tris)));
    if (p.value("nonFinite").toBool(false))
        r.add(make("finite_positions", "geometry", Verdict::FatalFailure, QStringLiteral("mesh has NaN/inf vertex positions")));
    if (pol.maxTriangles > 0 && tris > pol.maxTriangles)
        r.add(make("triangle_budget", "geometry", Verdict::RetryableFailure,
                   QStringLiteral("%1 triangles exceeds the budget of %2").arg(tris).arg(pol.maxTriangles),
                   {"mesh_optimize"}));
    const double degenerate = p.value("degenerateTriangles").toDouble();
    if (tris > 0 && degenerate / tris > pol.maxDegenerateFraction)
        r.add(make("degenerate_faces", "geometry", Verdict::Warning,
                   QStringLiteral("%1 degenerate triangles (%2%)").arg(degenerate).arg(100.0 * degenerate / tris, 0, 'f', 1),
                   {"mesh_optimize"}));
    if (p.contains("hasNormals") && !p.value("hasNormals").toBool())
        r.add(make("normals", "geometry", Verdict::Warning, QStringLiteral("mesh has no normals"), {"mesh_optimize"}));
}

void material(const QJsonObject& p, const Policy& pol, Result& r)
{
    if (p.value("vertices").toDouble() <= 0) return;
    const int uv = p.value("uvChannels").toInt();
    if (uv <= 0)
        r.add(make("uv_present", "material", pol.requireUv ? Verdict::RetryableFailure : Verdict::Warning,
                   QStringLiteral("no UV coordinates"), {"uv"}));
    const int mats = p.value("materialCount").toInt();
    if (mats <= 0)
        r.add(make("material_present", "material", pol.requireMaterial ? Verdict::RetryableFailure : Verdict::Warning,
                   QStringLiteral("no material assigned"), {"materials"}));
    const int missing = p.value("missingTextures").toInt();
    if (missing > 0)
        r.add(make("textures_resolve", "material", Verdict::Warning,
                   QStringLiteral("%1 referenced texture(s) not found on disk").arg(missing), {"textures"}));
}

void rigging(const QJsonObject& p, const Policy& pol, Result& r)
{
    const bool skel = p.value("hasSkeleton").toBool();
    const int bones = p.value("boneCount").toInt();
    if (pol.requireSkeleton && (!skel || bones <= 0)) {
        r.add(make("skeleton_present", "rigging", Verdict::RetryableFailure, QStringLiteral("no skeleton on the mesh"), {"rigging"}));
        return;
    }
    if (!skel && pol.requireSkin) {
        r.add(make("skeleton_present", "rigging", Verdict::RetryableFailure,
                   QStringLiteral("skin weights required but the mesh has no skeleton"), {"rigging"}));
        return;
    }
    if (!skel) return;
    const double verts = p.value("vertices").toDouble();
    const double skinned = p.value("skinnedVertices").toDouble();
    if ((pol.requireSkin || skinned > 0) && verts > 0) {
        const double cov = skinned / verts;
        if (cov < pol.minSkinCoverage)
            r.add(make("skin_coverage", "rigging", pol.requireSkin ? Verdict::RetryableFailure : Verdict::Warning,
                       QStringLiteral("only %1% of vertices carry skin weights").arg(100.0 * cov, 0, 'f', 1),
                       {"rigging"}));
        else
            r.add(make("skin_coverage", "rigging", Verdict::Pass, QStringLiteral("%1% skinned").arg(100.0 * cov, 0, 'f', 1)));
    }
    const int infl = p.value("maxInfluences").toInt();
    if (infl > pol.maxInfluences)
        r.add(make("skin_influences", "rigging", Verdict::Warning,
                   QStringLiteral("up to %1 influences per vertex (limit %2)").arg(infl).arg(pol.maxInfluences), {"rigging"}));
}

void animation(const QJsonObject& p, const Policy& pol, Result& r)
{
    const QJsonArray anims = p.value("animations").toArray();
    if (pol.minAnimations > 0 && anims.size() < pol.minAnimations)
        r.add(make("animation_count", "animation", Verdict::RetryableFailure,
                   QStringLiteral("%1 animation(s), need %2").arg(anims.size()).arg(pol.minAnimations), {"animation"}));
    QStringList names;
    for (const QJsonValue& v : anims) {
        const QJsonObject a = v.toObject();
        names << a.value("name").toString();
        if (a.value("duration").toDouble() <= 0.0)
            r.add(make("animation_duration", "animation", Verdict::RetryableFailure,
                       QStringLiteral("animation '%1' has zero duration").arg(a.value("name").toString()), {"animation"}));
    }
    for (const QString& need : pol.requireAnimations) {
        bool found = false;
        for (const QString& n : names) found = found || n.contains(need, Qt::CaseInsensitive);
        if (!found)
            r.add(make("animation_named", "animation", Verdict::RetryableFailure,
                       QStringLiteral("no '%1' animation").arg(need), {"animation"}));
    }
}

} // namespace

Result verifyProbe(const QJsonObject& probe, const Policy& policy, const QStringList& categories)
{
    Result r;
    r.facts = probe;
    if (wants(categories, "geometry")) geometry(probe, policy, r);
    if (wants(categories, "material")) material(probe, policy, r);
    if (wants(categories, "rigging")) rigging(probe, policy, r);
    if (wants(categories, "animation")) animation(probe, policy, r);
    return r;
}

} // namespace AIAgentVerify
