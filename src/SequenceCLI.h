#pragma once

/// Headless `qtmesh sequence` (epic #821, Track 6d): render a camera path over time.
namespace SequenceCLI
{
/// `qtmesh sequence model.glb --camera "0:0,2,6>0,1,0;2:6,2,0>0,1,0" --fps 24 -o frames/`. Returns the exit code.
int renderScene(int argc, char* argv[]);
int run(int argc, char* argv[]);
}
