#ifndef CHARACTERGEN_CHARACTERSCENE_H
#define CHARACTERGEN_CHARACTERSCENE_H

// Character generator, Ogre side: turns a built Dna::Rig into a skinned entity (the DNA scene importer does the skeleton, the
// skinning and the ARKit morph targets) and gives every part its tint material.

#include "CharacterModel.h"
#include "../DNA/DnaScene.h"

#include <QString>

namespace Ogre { class SceneNode; class Entity; class Pass; }

namespace CharacterGen {

struct SceneBuild {
    BuildReport build;
    Dna::ImportReport import;
};

/// Build and add a character to the active scene under a new node named after `baseName`. Returns nullptr and sets `error` on
/// failure. Requires an active Ogre scene.
Ogre::SceneNode* createCharacterInScene(const Assets& assets, const Params& params, const QString& baseName,
                                        SceneBuild* report = nullptr, QString* error = nullptr);

/// (Re)assign the tint material of every submesh of `entity` from `params` (skin / mouth / teeth / sclera / iris / lashes).
/// Materials are named "<prefix>_<surface>" and shared by all parts of that surface (body + head skin stay the same tone).
/// `skinTextureFile` (optional): a PNG baked for the body's UVs, bound as the body's diffuse texture; `hairTextureFile`: the
/// hairstyle's PNG (alpha-tested cards); `eyeTextureFile`: the procedural eye's PNG; `lashTextureFile`: the eyelash strand PNG (alpha-tested strips).
void applyTints(Ogre::Entity* entity, const Params& params, const QString& prefix, const QString& skinTextureFile = QString(),
                const QString& hairTextureFile = QString(), const QString& eyeTextureFile = QString(), const QString& lashTextureFile = QString());

/// Bind a PNG file as the diffuse texture of `pass` (replacing what it had: the same texture name always shows the NEW image);
/// `alphaTested`: cutout cards drawn from both sides (hair, lashes, brows).
void bindTextureFile(Ogre::Pass* pass, const QString& file, bool alphaTested);
/// <AppData>/generated_textures/<prefix>_<hash of the bytes>.png (written when missing; empty on failure). Named by content: Ogre / RTSS cache by name.
QString writeGeneratedTexture(const QString& prefix, const QByteArray& png);

}  // namespace CharacterGen

#endif  // CHARACTERGEN_CHARACTERSCENE_H
