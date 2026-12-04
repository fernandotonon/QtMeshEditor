#pragma once

/// Headless `qtmesh agent-bench` and `qtmesh batch-assets` (epic #1000, #1007/#1008).
namespace AIAgentCLI
{
/// qtmesh agent-bench --list | --compare A B | --run
int runBench(int argc, char* argv[]);
/// qtmesh batch-assets <folder> -o <out> [--plan] [--status] ...
int runBatch(int argc, char* argv[]);
} // namespace AIAgentCLI
