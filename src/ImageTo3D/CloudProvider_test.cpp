#include <gtest/gtest.h>

#include "CloudProvider.h"
#include "MeshyPredictor.h"
#include "RodinPredictor.h"

namespace {
const CloudProvider& rodin() { return *CloudProviderRegistry::instance().find("rodin"); }
const CloudProvider& meshy() { return *CloudProviderRegistry::instance().find("meshy"); }
QByteArray field(const QList<QPair<QByteArray, QByteArray>>& f, const char* key)
{
    for (const auto& p : f) if (p.first == key) return p.second;
    return "<absent>";
}

class FakeProvider : public CloudProvider {
public:
    QString id() const override { return "fake"; }
    QString displayName() const override { return "Fake"; }
    MeshGenPredictor::Backend backend() const override { return MeshGenPredictor::Backend::TripoSR; }
    std::vector<CloudOption> options() const override
    {
        CloudOption o; o.id = "size"; o.type = CloudOption::Type::Integer; o.minValue = 1; o.maxValue = 9; o.defaultValue = 3;
        return {o};
    }
    MeshGenPredictor::Result predict(const QImage&, const MeshGenPredictor::Options&, const MeshGenPredictor::ProgressFn&) const override
    { MeshGenPredictor::Result r; r.error = "fake"; return r; }
};
} // namespace

TEST(CloudProvider, BuiltInProvidersAreRegisteredAndDescribeTheirOptions)
{
    auto& reg = CloudProviderRegistry::instance();
    EXPECT_TRUE(reg.ids().contains("meshy"));
    EXPECT_TRUE(reg.ids().contains("rodin"));
    EXPECT_EQ(reg.forBackend(MeshGenPredictor::Backend::Rodin)->id(), "rodin");
    EXPECT_EQ(reg.forBackend(MeshGenPredictor::Backend::TripoSR), nullptr);
    const QVariantList all = reg.describeAll();
    ASSERT_GE(all.size(), 2);
    for (const QVariant& p : all) {
        EXPECT_FALSE(p.toMap().value("options").toList().isEmpty());
        for (const QVariant& o : p.toMap().value("options").toList()) {
            EXPECT_FALSE(o.toMap().value("label").toString().isEmpty());
            if (o.toMap().value("type") == "choice") EXPECT_FALSE(o.toMap().value("choices").toList().isEmpty());
        }
    }
}

TEST(CloudProvider, ResolveFillsDefaultsAndRejectsBadInput)
{
    QString err;
    const QVariantMap d = rodin().resolve({}, &err);
    EXPECT_TRUE(err.isEmpty()) << err.toStdString();
    EXPECT_EQ(d.value("tier").toString(), "Gen-2.5-Low");   // the pre-options behaviour is the default
    EXPECT_EQ(d.value("mesh_mode").toString(), "Raw");

    rodin().resolve({{"nope", 1}}, &err);          EXPECT_NE(err.indexOf("no option 'nope'"), -1);
    rodin().resolve({{"tier", "Gen-9"}}, &err);    EXPECT_NE(err.indexOf("must be one of"), -1);
    rodin().resolve({{"polygon_budget", 100}}, &err); EXPECT_FALSE(err.isEmpty());          // below 500
    rodin().resolve({{"polygon_budget", "abc"}}, &err); EXPECT_FALSE(err.isEmpty());
    rodin().resolve({{"ta_pose", "maybe"}}, &err); EXPECT_FALSE(err.isEmpty());
    EXPECT_EQ(rodin().resolve({{"polygon_budget", "20000"}, {"ta_pose", "true"}, {"tier", "gen-2.5-high"}}, &err).value("tier").toString(), "Gen-2.5-High");
    EXPECT_TRUE(err.isEmpty());
    // 0 means "auto" for budgets
    rodin().resolve({{"polygon_budget", 0}}, &err); EXPECT_TRUE(err.isEmpty());
}

TEST(CloudProvider, CrossChecksCatchCombinationsTheServiceWouldReject)
{
    QString err;
    rodin().resolve({{"mesh_mode", "Quad"}, {"polygon_budget", 300000}}, &err);
    EXPECT_NE(err.indexOf("200,000"), -1);
    meshy().resolve({{"ai_model", "meshy-6-lite"}, {"geometry_resolution", "4k"}}, &err);
    EXPECT_FALSE(err.isEmpty());
    meshy().resolve({{"ai_model", "meshy-6-lite"}, {"texture_resolution", "4k"}, {"texture", false}}, &err);
    EXPECT_TRUE(err.isEmpty());   // mesh-only: the texture resolution is irrelevant
    rodin().resolve({{"polygon_budget", "99999999999"}}, &err);   // no UB on absurd numbers
    EXPECT_FALSE(err.isEmpty());
    rodin().resolve({{"polygon_budget", "1e30"}}, &err);
    EXPECT_FALSE(err.isEmpty());
    meshy().resolve({{"texture", false}, {"pbr", true}}, &err);
    EXPECT_FALSE(err.isEmpty());
}

TEST(CloudProvider, RodinRequestMatchesTheChosenOptionsAndKeepsLegacyBehaviourByDefault)
{
    MeshGenPredictor::Options o;
    QString err;
    auto f = RodinPredictor::requestFields(o, rodin().resolve({}, &err));
    EXPECT_EQ(field(f, "tier"), "Gen-2.5-Low");
    EXPECT_EQ(field(f, "mesh_mode"), "Raw");
    EXPECT_EQ(field(f, "material"), "PBR");
    EXPECT_EQ(field(f, "quality_override"), "<absent>");
    EXPECT_EQ(field(f, "seed"), "<absent>");
    o.targetTriangles = 12000;   // --target-tris still works
    EXPECT_EQ(field(RodinPredictor::requestFields(o, rodin().resolve({}, &err)), "quality_override"), "12000");

    o = {};
    f = RodinPredictor::requestFields(o, rodin().resolve({{"tier", "Gen-2.5-Medium"}, {"mesh_mode", "Quad"}, {"quality", "low"},
                                                          {"ta_pose", true}, {"hd_texture", true}, {"seed", 7}, {"material", "Shaded"}}, &err));
    EXPECT_EQ(field(f, "tier"), "Gen-2.5-Medium");
    EXPECT_EQ(field(f, "mesh_mode"), "Quad");
    EXPECT_EQ(field(f, "quality"), "low");
    EXPECT_EQ(field(f, "TAPose"), "true");
    EXPECT_EQ(field(f, "hd_texture"), "true");
    EXPECT_EQ(field(f, "seed"), "7");
    EXPECT_EQ(field(f, "material"), "Shaded");
    // an explicit budget beats the preset
    f = RodinPredictor::requestFields(o, rodin().resolve({{"quality", "low"}, {"polygon_budget", 9000}}, &err));
    EXPECT_EQ(field(f, "quality_override"), "9000");
    EXPECT_EQ(field(f, "quality"), "<absent>");
    // --no-color means geometry only whatever the material option says
    o.vertexColor = false;
    EXPECT_EQ(field(RodinPredictor::requestFields(o, rodin().resolve({{"material", "Shaded"}}, &err)), "material"), "None");
}

TEST(CloudProvider, MeshyRequestMatchesTheChosenOptionsAndKeepsLegacyBehaviourByDefault)
{
    MeshGenPredictor::Options o;
    QString err;
    QJsonObject b = MeshyPredictor::requestBody(o, meshy().resolve({}, &err), "data:x");
    EXPECT_EQ(b.value("ai_model").toString(), "latest");
    EXPECT_TRUE(b.value("should_texture").toBool());
    EXPECT_EQ(b.value("texture_model").toString(), "meshy-7");
    EXPECT_FALSE(b.contains("should_remesh"));
    EXPECT_FALSE(b.contains("enable_pbr"));
    EXPECT_FALSE(b.contains("pose_mode"));
    o.targetTriangles = 5000;   // --target-tris still works
    b = MeshyPredictor::requestBody(o, meshy().resolve({}, &err), "data:x");
    EXPECT_EQ(b.value("target_polycount").toInt(), 5000);

    o = {};
    b = MeshyPredictor::requestBody(o, meshy().resolve({{"ai_model", "meshy-6-lite"}, {"polygon_budget", 20000}, {"topology", "quad"},
                                                        {"pbr", true}, {"pose_mode", "t-pose"}, {"texture_resolution", "2k"}}, &err), "data:x");
    EXPECT_EQ(b.value("ai_model").toString(), "meshy-6-lite");
    EXPECT_FALSE(b.contains("texture_model"));                 // 6 Lite uses its own texture model
    EXPECT_EQ(b.value("target_polycount").toInt(), 20000);
    EXPECT_EQ(b.value("topology").toString(), "quad");
    EXPECT_TRUE(b.value("enable_pbr").toBool());
    EXPECT_EQ(b.value("pose_mode").toString(), "t-pose");
    o.bakeTexture = false;   // --no-bake-texture: mesh only
    b = MeshyPredictor::requestBody(o, meshy().resolve({{"pbr", true}}, &err), "data:x");
    EXPECT_FALSE(b.value("should_texture").toBool());
    EXPECT_FALSE(b.contains("enable_pbr"));
}

TEST(CloudProvider, ANewProviderPlugsInWithoutTouchingTheDispatcher)
{
    CloudProviderRegistry::instance().registerProvider(std::make_unique<FakeProvider>());
    const CloudProvider* p = CloudProviderRegistry::instance().find("fake");
    ASSERT_NE(p, nullptr);
    QString err;
    EXPECT_EQ(p->resolve({}, &err).value("size").toInt(), 3);
    p->resolve({{"size", 10}}, &err);
    EXPECT_FALSE(err.isEmpty());
    EXPECT_EQ(CloudProviderRegistry::instance().describeAll().size(), CloudProviderRegistry::instance().ids().size());
    CloudProviderRegistry::instance().unregisterProvider("fake");   // the registry is process-wide
    EXPECT_EQ(CloudProviderRegistry::instance().find("fake"), nullptr);
}

TEST(CloudProvider, CostHintsAreShownOnlyForValidOptions)
{
    QString err;
    EXPECT_NE(meshy().costHint(meshy().resolve({{"ai_model", "meshy-6-lite"}, {"texture", false}}, &err)).indexOf("5 credits"), -1);
    EXPECT_NE(meshy().costHint(meshy().resolve({}, &err)).indexOf("30 credits"), -1);
    EXPECT_FALSE(rodin().costHint(rodin().resolve({}, &err)).isEmpty());
}
