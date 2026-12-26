#pragma once

/// Headless `qtmesh modeling` (epic #821, Track 3): inset / bridge / solidify / symmetrize / proportional move.
namespace ModelingCLI
{
/// `qtmesh modeling <file> --op inset --faces 0,1 --thickness 0.1 -o out.glb`. Returns the exit code.
int run(int argc, char* argv[]);
}
