// SceneOps (#623) — `qtmesh submesh` argument gates (no scene needed: every
// case is rejected before Ogre starts).

#include <gtest/gtest.h>

#include "CLIPipeline.h"

#include <QTemporaryFile>

namespace {
int run(std::vector<std::string> args)
{
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(a.data());
    return CLIPipeline::cmdSubmesh(static_cast<int>(argv.size()), argv.data());
}
}

TEST(CLIPipelineSubmesh, UsageErrors)
{
    EXPECT_EQ(run({"submesh"}), 2);                                   // no input
    EXPECT_EQ(run({"submesh", "x.fbx"}), 2);                          // no operation
    EXPECT_EQ(run({"submesh", "x.fbx", "--join", "0,1"}), 2);         // no -o
    EXPECT_EQ(run({"submesh", "x.fbx", "--join", "0", "--remove", "1", "-o", "o.glb"}), 2); // two ops
    EXPECT_EQ(run({"submesh", "x.fbx", "--move", "0", "-o", "o.glb"}), 2);                  // no --to
    EXPECT_EQ(run({"submesh", "x.fbx", "--bogus"}), 2);
    EXPECT_EQ(run({"submesh", "x.fbx", "--join"}), 2);                // missing value
}

TEST(CLIPipelineSubmesh, MissingFileIsReported)
{
    EXPECT_EQ(run({"submesh", "/nonexistent/model.fbx", "--remove", "0", "-o", "o.glb"}), 1);
}
