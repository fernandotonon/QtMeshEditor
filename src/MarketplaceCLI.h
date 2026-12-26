#ifndef MARKETPLACE_CLI_H
#define MARKETPLACE_CLI_H

/// `qtmesh marketplace list|info|download` — headless access to the QtMesh
/// Cloud asset marketplace (epic #934). Listing and info are anonymous;
/// download uses the stored `qtmesh cloud login` session (or --api-key).
class MarketplaceCLI {
public:
    MarketplaceCLI() = delete;
    static int run(int argc, char* argv[]);
};

#endif // MARKETPLACE_CLI_H
