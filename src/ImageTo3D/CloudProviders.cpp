// Built-in cloud image-to-3D providers (Meshy, Rodin). Each one DESCRIBES its settings here; the request
// construction lives with the HTTP code (RodinPredictor / MeshyPredictor) so it can be unit-tested without a network.
#include "CloudProvider.h"

#include "MeshyPredictor.h"
#include "RodinPredictor.h"

namespace {
using Type = CloudOption::Type;

CloudOption choice(const QString& id, const QString& label, const QString& help, const QString& group,
                   const QString& def, QList<QPair<QString, QString>> choices)
{
    CloudOption o;
    o.id = id; o.label = label; o.help = help; o.group = group; o.type = Type::Choice;
    o.defaultValue = def; o.choices = std::move(choices);
    return o;
}
CloudOption toggle(const QString& id, const QString& label, const QString& help, const QString& group, bool def)
{
    CloudOption o;
    o.id = id; o.label = label; o.help = help; o.group = group; o.type = Type::Toggle; o.defaultValue = def;
    return o;
}
CloudOption integer(const QString& id, const QString& label, const QString& help, const QString& group,
                    int def, int lo, int hi, bool zeroAuto)
{
    CloudOption o;
    o.id = id; o.label = label; o.help = help; o.group = group; o.type = Type::Integer;
    o.defaultValue = def; o.minValue = lo; o.maxValue = hi; o.zeroMeansAuto = zeroAuto;
    return o;
}

class RodinProvider : public CloudProvider {
public:
    QString id() const override { return QStringLiteral("rodin"); }
    QString displayName() const override { return QStringLiteral("Rodin (Hyper3D)"); }
    MeshGenPredictor::Backend backend() const override { return MeshGenPredictor::Backend::Rodin; }

    std::vector<CloudOption> options() const override
    {
        const QString geo = QStringLiteral("Geometry"), tex = QStringLiteral("Texture"), misc = QStringLiteral("Other");
        return {
            choice(QStringLiteral("tier"), QStringLiteral("Quality tier"),
                   QStringLiteral("Higher tiers are slower and cost more. The shared public trial key may reject the higher tiers."),
                   geo, QStringLiteral("Gen-2.5-Low"),
                   {{QStringLiteral("Gen-2.5-Extreme-Low"), QStringLiteral("Extreme low")},
                    {QStringLiteral("Gen-2.5-Low"), QStringLiteral("Low")},
                    {QStringLiteral("Gen-2.5-Medium"), QStringLiteral("Medium")},
                    {QStringLiteral("Gen-2.5-High"), QStringLiteral("High")},
                    {QStringLiteral("Gen-2.5-Extreme-High"), QStringLiteral("Extreme high")},
                    {QStringLiteral("Gen-2.5-Max"), QStringLiteral("Max")}}),
            choice(QStringLiteral("mesh_mode"), QStringLiteral("Mesh type"),
                   QStringLiteral("Raw = triangles, Quad = quad-dominant topology (cleaner loops for rigging/subdivision)."),
                   geo, QStringLiteral("Raw"), {{QStringLiteral("Raw"), QStringLiteral("Triangles")}, {QStringLiteral("Quad"), QStringLiteral("Quads")}}),
            choice(QStringLiteral("quality"), QStringLiteral("Polygon preset"),
                   QStringLiteral("Face-count preset (Raw 20k/60k/500k/1M, Quad 4k/8k/18k/50k). Ignored when a polygon budget is set."),
                   geo, QStringLiteral("auto"),
                   {{QStringLiteral("auto"), QStringLiteral("Tier default")}, {QStringLiteral("extra-low"), QStringLiteral("Extra low")},
                    {QStringLiteral("low"), QStringLiteral("Low")}, {QStringLiteral("medium"), QStringLiteral("Medium")},
                    {QStringLiteral("high"), QStringLiteral("High")}}),
            integer(QStringLiteral("polygon_budget"), QStringLiteral("Polygon budget"),
                    QStringLiteral("Exact face count (500 to 5,000,000; Quad up to 200,000). 0 = use the preset."),
                    geo, 0, 500, 5000000, true),
            choice(QStringLiteral("material"), QStringLiteral("Material"),
                   QStringLiteral("Auto = PBR when textures are on, none otherwise."),
                   tex, QStringLiteral("auto"),
                   {{QStringLiteral("auto"), QStringLiteral("Auto")}, {QStringLiteral("PBR"), QStringLiteral("PBR")},
                    {QStringLiteral("Shaded"), QStringLiteral("Shaded")}, {QStringLiteral("All"), QStringLiteral("All")},
                    {QStringLiteral("Hybrid"), QStringLiteral("Hybrid")}, {QStringLiteral("None"), QStringLiteral("None (geometry only)")}}),
            toggle(QStringLiteral("hd_texture"), QStringLiteral("HD texture pass"),
                   QStringLiteral("Extra texture super-resolution/enhancement pass."), tex, false),
            toggle(QStringLiteral("ta_pose"), QStringLiteral("T/A pose"),
                   QStringLiteral("Condition human-like subjects toward a rest pose (good for rigging)."), misc, false),
            integer(QStringLiteral("seed"), QStringLiteral("Seed"),
                    QStringLiteral("0 to 65535 for a repeatable result, -1 = random."), misc, -1, -1, 65535, false),
        };
    }

    QString crossCheck(const QVariantMap& r) const override
    {
        if (r.value(QStringLiteral("mesh_mode")).toString() == QLatin1String("Quad") && r.value(QStringLiteral("polygon_budget")).toInt() > 200000)
            return QStringLiteral("Rodin: Quad meshes are limited to a polygon budget of 200,000.");
        return {};
    }

    QString costHint(const QVariantMap& r) const override
    {
        const bool extremeHigh = r.value(QStringLiteral("tier")).toString() == QLatin1String("Gen-2.5-Extreme-High");
        return QStringLiteral("about %1 credit(s) with a personal key; higher tiers can cost more").arg(extremeHigh ? QStringLiteral("1.0") : QStringLiteral("0.5"));
    }

    MeshGenPredictor::Result predict(const QImage& image, const MeshGenPredictor::Options& opts,
                                     const MeshGenPredictor::ProgressFn& progress) const override
    {
        return RodinPredictor::predict(image, opts, progress);
    }
};

class MeshyProvider : public CloudProvider {
public:
    QString id() const override { return QStringLiteral("meshy"); }
    QString displayName() const override { return QStringLiteral("Meshy"); }
    MeshGenPredictor::Backend backend() const override { return MeshGenPredictor::Backend::Meshy; }

    std::vector<CloudOption> options() const override
    {
        const QString geo = QStringLiteral("Geometry"), tex = QStringLiteral("Texture"), misc = QStringLiteral("Other");
        return {
            choice(QStringLiteral("ai_model"), QStringLiteral("Model"),
                   QStringLiteral("Meshy 6 Lite is the cheapest; 7.5 is the newest."), geo, QStringLiteral("latest"),
                   {{QStringLiteral("latest"), QStringLiteral("Latest (Meshy 7.5)")}, {QStringLiteral("meshy-7.5"), QStringLiteral("Meshy 7.5")},
                    {QStringLiteral("meshy-7.1"), QStringLiteral("Meshy 7.1")}, {QStringLiteral("meshy-6-lite"), QStringLiteral("Meshy 6 Lite (cheaper)")}}),
            choice(QStringLiteral("geometry_resolution"), QStringLiteral("Geometry detail"),
                   QStringLiteral("2K/4K add +5 credits and need Meshy 7.5 / 7.1."), geo, QStringLiteral("standard"),
                   {{QStringLiteral("standard"), QStringLiteral("Standard")}, {QStringLiteral("2k"), QStringLiteral("2K")}, {QStringLiteral("4k"), QStringLiteral("4K")}}),
            integer(QStringLiteral("polygon_budget"), QStringLiteral("Remesh to polygons"),
                    QStringLiteral("Decimate to about this many faces (100 to 300,000). 0 = keep the full-detail mesh."),
                    geo, 0, 100, 300000, true),
            choice(QStringLiteral("topology"), QStringLiteral("Topology"),
                   QStringLiteral("Used when remeshing (a polygon budget is set)."), geo, QStringLiteral("triangle"),
                   {{QStringLiteral("triangle"), QStringLiteral("Triangles")}, {QStringLiteral("quad"), QStringLiteral("Quads")}}),
            toggle(QStringLiteral("texture"), QStringLiteral("Texture"), QStringLiteral("Off = untextured mesh (cheaper)."), tex, true),
            toggle(QStringLiteral("pbr"), QStringLiteral("PBR maps"), QStringLiteral("Metallic, roughness and normal maps."), tex, false),
            choice(QStringLiteral("texture_resolution"), QStringLiteral("Texture size"), QStringLiteral("8K costs more."), tex,
                   QStringLiteral("2k"), {{QStringLiteral("2k"), QStringLiteral("2K")}, {QStringLiteral("4k"), QStringLiteral("4K")}, {QStringLiteral("8k"), QStringLiteral("8K")}}),
            choice(QStringLiteral("pose_mode"), QStringLiteral("Pose"), QStringLiteral("Ask for an A or T pose (good for rigging)."), misc,
                   QStringLiteral("none"),
                   {{QStringLiteral("none"), QStringLiteral("As in the image")}, {QStringLiteral("a-pose"), QStringLiteral("A pose")}, {QStringLiteral("t-pose"), QStringLiteral("T pose")}}),
        };
    }

    QString crossCheck(const QVariantMap& r) const override
    {
        const QString model = r.value(QStringLiteral("ai_model")).toString();
        if (r.value(QStringLiteral("geometry_resolution")).toString() != QLatin1String("standard") && model == QLatin1String("meshy-6-lite"))
            return QStringLiteral("Meshy: 2K/4K geometry needs Meshy 7.5 or 7.1, not Meshy 6 Lite.");
        if (model == QLatin1String("meshy-6-lite") && r.value(QStringLiteral("texture")).toBool()
            && r.value(QStringLiteral("texture_resolution")).toString() != QLatin1String("2k"))
            return QStringLiteral("Meshy: Meshy 6 Lite textures are 2K only; pick 2K or another model.");
        if (!r.value(QStringLiteral("texture")).toBool() && (r.value(QStringLiteral("pbr")).toBool()))
            return QStringLiteral("Meshy: PBR maps need the texture to be on.");
        return {};
    }

    QString costHint(const QVariantMap& r) const override
    {
        const bool lite = r.value(QStringLiteral("ai_model")).toString() == QLatin1String("meshy-6-lite");
        const bool tex = r.value(QStringLiteral("texture")).toBool();
        int credits = lite ? (tex ? 15 : 5) : (tex ? 30 : 20);
        if (tex && r.value(QStringLiteral("texture_resolution")).toString() == QLatin1String("8k") && !lite) credits = 35;
        if (r.value(QStringLiteral("geometry_resolution")).toString() != QLatin1String("standard")) credits += 5;
        return QStringLiteral("about %1 credits").arg(credits);
    }

    MeshGenPredictor::Result predict(const QImage& image, const MeshGenPredictor::Options& opts,
                                     const MeshGenPredictor::ProgressFn& progress) const override
    {
        return MeshyPredictor::predict(image, opts, progress);
    }
};
} // namespace

void registerBuiltInCloudProviders(CloudProviderRegistry& registry)
{
    registry.registerProvider(std::make_unique<MeshyProvider>());
    registry.registerProvider(std::make_unique<RodinProvider>());
}
