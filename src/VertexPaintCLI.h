#pragma once

#include <QString>

#include <vector>

/// Headless `qtmesh vertex-paint` / `qtmesh vertex-bake` subcommands (epic #631, Slice G #638).
/// Both share VertexPaintController's entity-level operations with the GUI and the MCP tools.
namespace VertexPaintCLI
{
/// `qtmesh vertex-paint …` — shading modes, fills, palettes, eyedropper. Returns the exit code.
int runPaint(int argc, char* argv[]);
/// `qtmesh vertex-bake …` — AO / dirt / alpha bakes. Returns the exit code.
int runBake(int argc, char* argv[]);

/// "0,2,5-8" -> {0,2,5,6,7,8}. False on malformed input or a negative index.
bool parseFaceList(const QString& text, std::vector<int>* out);
} // namespace VertexPaintCLI
