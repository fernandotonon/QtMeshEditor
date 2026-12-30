#ifndef CHARACTERGEN_MPFBCLI_H
#define CHARACTERGEN_MPFBCLI_H

#include "MpfbBody.h"
#include "CharacterModel.h"
#include "CharacterScene.h"

namespace Ogre { class SceneNode; }

namespace CharacterGen {
namespace Mpfb {

/// Build the MPFB body and add it to the active scene under a new node named after `baseName` (needs an Ogre scene).
Ogre::SceneNode* createCharacterInScene(const Data& data, const Params& params, const QString& baseName,
                                        BuildReport* report = nullptr, QString* error = nullptr, const AssetPack* pack = nullptr);

/// `qtmesh character --backend mpfb ...` (CharacterCLI::run hands over when it sees `--backend mpfb`).
int runCli(int argc, char* argv[]);

}  // namespace Mpfb
}  // namespace CharacterGen

#endif
