#include "CharacterScene.h"

#include "../Manager.h"
#include "../RTShaderHelper.h"
#include "../AppStorage.h"
#include "../SentryReporter.h"

#include <QDateTime>
#include <QCryptographicHash>
#include <QDir>
#include <QImage>
#include <algorithm>
#include <array>
#include <cstring>
#include <QFile>
#include <QFileInfo>
#include <OgreEntity.h>
#include <OgreImage.h>
#include <OgreTextureManager.h>
#include <OgreResourceGroupManager.h>
#include <OgreTextureUnitState.h>
#include <OgreMaterialManager.h>
#include <OgreMesh.h>
#include <OgrePass.h>
#include <OgreTechnique.h>
#include <OgreSceneNode.h>
#include <OgreSubEntity.h>
#include <OgreSubMesh.h>

namespace CharacterGen {

namespace {

// Bind a baked skin PNG as the diffuse texture. The texture is loaded under the file's own name and its directory is registered
// with the resource system, so the exporters find the same file.
void bindSkinTexture(Ogre::Pass* pass, const QString& file)
{
    const QFileInfo info(file);
    const std::string name = info.fileName().toStdString();
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) return;
    const QByteArray bytes = f.readAll();
    Ogre::Image image;
    auto* stream = new Ogre::MemoryDataStream(size_t(bytes.size()));
    std::memcpy(stream->getPtr(), bytes.constData(), size_t(bytes.size()));
    Ogre::DataStreamPtr ds(stream);
    image.load(ds, "png");
    // a reused name (a character regenerated under the same node name) must show the NEW image, not the cached one
    auto& textures = Ogre::TextureManager::getSingleton();
    if (textures.resourceExists(name)) textures.remove(name);
    textures.loadImage(name, Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME, image);
    try {
        auto& rgm = Ogre::ResourceGroupManager::getSingleton();
        const std::string dir = info.absolutePath().toStdString();
        if (!rgm.resourceLocationExists(dir, Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME))
            rgm.addResourceLocation(dir, "FileSystem", Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME);
    } catch (const Ogre::Exception&) {
        // the viewport still has the in-memory texture; only an export would miss the file
    }
    pass->setDiffuse(Ogre::ColourValue::White);
    pass->setAmbient(Ogre::ColourValue(0.6f, 0.6f, 0.6f));
    pass->createTextureUnitState(name)->setName("diffuse_map");
    pass->createTextureUnitState(name)->setName("albedo");
}

// Bind a hairstyle texture (PNG with alpha) to a hair material: alpha-tested cards, visible from both sides.
void bindHairTexture(Ogre::Pass* pass, const QString& file)
{
    bindSkinTexture(pass, file);
    pass->setCullingMode(Ogre::CULL_NONE);
    pass->setManualCullingMode(Ogre::MANUAL_CULL_NONE);
    pass->setAlphaRejectSettings(Ogre::CMPF_GREATER_EQUAL, 128);
    pass->setAlphaToCoverageEnabled(true);
}

}  // namespace

void bindTextureFile(Ogre::Pass* pass, const QString& file, bool alphaTested)
{
    if (!pass) return;
    if (alphaTested) bindHairTexture(pass, file);
    else bindSkinTexture(pass, file);
}

QString writeGeneratedTexture(const QString& prefix, const QByteArray& png)
{
    if (png.isEmpty()) return QString();
    const QString dir = QDir(AppStorage::persistentRoot()).filePath(QStringLiteral("generated_textures"));
    QDir().mkpath(dir);
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(png, QCryptographicHash::Sha1).toHex().left(10));
    const QString file = QDir(dir).filePath(QStringLiteral("%1_%2.png").arg(prefix, hash));
    const QFileInfo info(file);
    if (!info.exists() || info.size() != png.size()) {
        QFile f(file);
        if (!f.open(QIODevice::WriteOnly) || f.write(png) != png.size()) return QString();
    }
    return file;
}

}  // namespace CharacterGen
