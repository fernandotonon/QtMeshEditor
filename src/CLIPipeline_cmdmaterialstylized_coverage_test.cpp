// Epic #743 — `qtmesh material` stylized-shader argument gates. Everything here
// must be rejected BEFORE any Ogre init (a typo must not cost a model load).

#include <gtest/gtest.h>
#include <string>
#include <vector>

#include "CLIPipeline.h"

namespace {
int runMaterial(std::vector<std::string> args)
{
    std::vector<std::string> full{"qtmesh", "material"};
    full.insert(full.end(), args.begin(), args.end());
    std::vector<char*> argv;
    for (auto& s : full) argv.push_back(s.data());
    return CLIPipeline::cmdMaterial(static_cast<int>(argv.size()), argv.data());
}
} // namespace

TEST(CLIPipelineMaterialStylized, TunableNeedsAStylizedPreset)
{
    EXPECT_EQ(runMaterial({"m.fbx", "--tunable", "bands=4"}), 2);                        // no preset
    EXPECT_EQ(runMaterial({"m.fbx", "--preset", "Plastic (Red)", "--tunable", "bands=4"}), 2);
}

TEST(CLIPipelineMaterialStylized, UnknownTunableKeyOrMalformedPairIsRejected)
{
    EXPECT_EQ(runMaterial({"m.fbx", "--preset", "Toon", "--tunable", "noSuchKey=1", "-o", "o.png"}), 2);
    EXPECT_EQ(runMaterial({"m.fbx", "--preset", "Toon", "--tunable", "bands", "-o", "o.png"}), 2);
    EXPECT_EQ(runMaterial({"m.fbx", "--preset", "Toon", "--tunable", "=3", "-o", "o.png"}), 2);
}

TEST(CLIPipelineMaterialStylized, ListTunablesRejectsANonStylizedPreset)
{
    EXPECT_EQ(runMaterial({"--list-tunables", "Plastic (Red)"}), 2);
    EXPECT_EQ(runMaterial({"--list-tunables", "nope"}), 2);
}

TEST(CLIPipelineMaterialStylized, ListPresetsStillSucceeds)
{
    EXPECT_EQ(runMaterial({"--list-presets"}), 0);
}

TEST(CLIPipelineMaterialStylized, TrailingOptionWithoutAValueIsAUsageError)
{
    // must not fall through and default the output to the input model
    EXPECT_EQ(runMaterial({"m.fbx", "--preset", "Toon", "--tunable"}), 2);
    EXPECT_EQ(runMaterial({"--list-tunables"}), 2);
    EXPECT_EQ(runMaterial({"m.fbx", "--preset", "Toon", "--tunable", ""}), 2);
}
