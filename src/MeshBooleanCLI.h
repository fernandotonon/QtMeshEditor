#pragma once

/// Headless `qtmesh boolean` (epic #821, Track 2).
namespace MeshBooleanCLI
{
/// `qtmesh boolean --op difference a.obj b.obj -o out.glb`. Returns the exit code.
int run(int argc, char* argv[]);
}
