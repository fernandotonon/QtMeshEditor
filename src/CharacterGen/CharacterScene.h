#ifndef CHARACTERGEN_CHARACTERSCENE_H
#define CHARACTERGEN_CHARACTERSCENE_H

// Character generator, Ogre side helpers: texture binding for the generated parts (the DNA scene importer builds the skinned entity).

#include <QByteArray>
#include <QString>

namespace Ogre { class Pass; }

namespace CharacterGen {

/// Bind a PNG file as the diffuse texture of `pass` (replacing what it had: the same texture name always shows the NEW image);
/// `alphaTested`: cutout cards drawn from both sides (hair, lashes).
void bindTextureFile(Ogre::Pass* pass, const QString& file, bool alphaTested);
/// <AppData>/generated_textures/<prefix>_<hash of the bytes>.png (written when missing; empty on failure). Named by content: Ogre / RTSS cache by name.
QString writeGeneratedTexture(const QString& prefix, const QByteArray& png);

}  // namespace CharacterGen

#endif  // CHARACTERGEN_CHARACTERSCENE_H
