#include "ApplyMaterialCommand.h"

#include "Manager.h"

#include <OgreEntity.h>
#include <OgreSceneManager.h>
#include <OgreSubEntity.h>

ApplyMaterialCommand::ApplyMaterialCommand(std::vector<Target> targets,
                                           std::string newMaterialName,
                                           QUndoCommand* parent)
    : QUndoCommand(parent)
    , mTargets(std::move(targets))
    , mNewMaterialName(std::move(newMaterialName))
{
    for (const auto& t : mTargets) {
        std::string name;
        unsigned int index = 0;
        if (t.first && t.first->getParent()) {
            Ogre::Entity* e = t.first->getParent();
            name = e->getName();
            for (unsigned int i = 0; i < e->getNumSubEntities(); ++i)
                if (e->getSubEntity(i) == t.first) { index = i; break; }
        }
        mTargetIds.emplace_back(std::move(name), index);
    }
    setText(QObject::tr("Apply material '%1' to %n sub-entit%2(ies)", "",
                        static_cast<int>(mTargets.size()))
                .arg(QString::fromStdString(mNewMaterialName))
                .arg(mTargets.size() == 1 ? "y" : "ies"));
}

Ogre::SubEntity* ApplyMaterialCommand::resolve(size_t i) const
{
    const auto& [name, index] = mTargetIds[i];
    if (name.empty())
        return mTargets[i].first; // no owner at construction: keep the raw pointer
    Manager* mgr = Manager::getSingletonPtr();
    Ogre::SceneManager* sm = mgr ? mgr->getSceneMgr() : nullptr;
    if (!sm || !sm->hasEntity(name))
        return nullptr; // entity was replaced/destroyed
    Ogre::Entity* e = sm->getEntity(name);
    return index < e->getNumSubEntities() ? e->getSubEntity(index) : nullptr;
}

void ApplyMaterialCommand::redo()
{
    for (size_t i = 0; i < mTargets.size(); ++i)
        if (Ogre::SubEntity* sub = resolve(i)) sub->setMaterialName(mNewMaterialName);
}

void ApplyMaterialCommand::undo()
{
    for (size_t i = 0; i < mTargets.size(); ++i)
        if (Ogre::SubEntity* sub = resolve(i)) sub->setMaterialName(mTargets[i].second);
}
