#pragma once

/// Headless `qtmesh sim` (epic #821, Track 4): rigid bodies, ragdoll, cloth -> baked animation.
namespace PhysicsCLI
{
/// `qtmesh sim scene.glb --mode rigid|ragdoll|cloth ... -o out`. Returns the exit code.
int run(int argc, char* argv[]);
}
