#pragma once

/// Headless `qtmesh text` (epic #821, Track 6c): 3D text from a system font.
namespace TextCLI
{
/// `qtmesh text "Hello" --font Arial --size 1 --depth 0.2 -o hello.glb`. Returns the exit code.
int run(int argc, char* argv[]);
}
