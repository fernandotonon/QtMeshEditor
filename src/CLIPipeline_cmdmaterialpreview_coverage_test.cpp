/*
-----------------------------------------------------------------------------------
A QtMeshEditor file — `qtmesh material --preview-*` argument-gate coverage (#617).

Everything here must succeed or fail BEFORE any Ogre init: the preset listing and
every validation (missing arguments, a non-.png output, an unknown preset, a
malformed toggle spec). The render itself needs a render system and is verified
by hand against a real model.

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)
The MIT License — see other project sources for the full header.
-----------------------------------------------------------------------------------
*/
#include <gtest/gtest.h>
#include <string>
#include <vector>

#include "CLIPipeline.h"

TEST(CLIPipelineMaterialPreview, ListPresetsNeedsNoModelAndSucceeds)
{
    EXPECT_EQ(CLIPipeline::cmdMaterialPreview("", "", "", "", true, 512, 512), 0);
}

TEST(CLIPipelineMaterialPreview, MissingInputOrOutputIsAUsageError)
{
    EXPECT_EQ(CLIPipeline::cmdMaterialPreview("", "out.png", "clay", "", false, 512, 512), 2);
    EXPECT_EQ(CLIPipeline::cmdMaterialPreview("model.fbx", "", "clay", "", false, 512, 512), 2);
}

TEST(CLIPipelineMaterialPreview, OutputMustBeAPngNeverTheModel)
{
    EXPECT_EQ(CLIPipeline::cmdMaterialPreview("model.fbx", "out.fbx", "clay", "", false, 512, 512), 2);
}

TEST(CLIPipelineMaterialPreview, UnknownPresetIsRejectedBeforeAnythingLoads)
{
    EXPECT_EQ(CLIPipeline::cmdMaterialPreview("model.fbx", "out.png", "no_such_preset", "", false, 512, 512), 2);
}

TEST(CLIPipelineMaterialPreview, MalformedToggleSpecIsRejectedWhole)
{
    EXPECT_EQ(CLIPipeline::cmdMaterialPreview("model.fbx", "out.png", "", "pass:0=maybe", false, 512, 512), 2);
    EXPECT_EQ(CLIPipeline::cmdMaterialPreview("model.fbx", "out.png", "", "pass:0=off,bogus", false, 512, 512), 2);
}

TEST(CLIPipelineMaterialPreview, MissingModelFileIsARuntimeError)
{
    EXPECT_EQ(CLIPipeline::cmdMaterialPreview("/no/such/model.fbx", "out.png", "clay", "", false, 512, 512), 1);
}

TEST(CLIPipelineMaterialPreview, PreviewOptionsNeverFallThroughToAModelExport)
{
    // A trailing option without a value, or a preview request next to an
    // operation that exports the model, must be a usage error (those paths would
    // default their output to the input file).
    std::vector<std::string> a1{"qtmesh", "material", "m.fbx", "--env-tint", "#fff", "--preview-toggle"};
    std::vector<std::string> a2{"qtmesh", "material", "m.fbx", "--preview-apply", "clay", "--describe", "red"};
    std::vector<std::string> a3{"qtmesh", "material", "m.fbx", "--preview-apply", "clay", "--preset", "Plastic"};
    for (auto* args : {&a1, &a2, &a3}) {
        std::vector<char*> argv;
        for (auto& s : *args) argv.push_back(s.data());
        EXPECT_EQ(CLIPipeline::cmdMaterial(static_cast<int>(argv.size()), argv.data()), 2);
    }
}
