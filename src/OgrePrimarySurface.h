#pragma once

#include "Manager.h"
#include <QWindow>

// Ogre shares GL resources with its first render window. Keep that context
// alive until Root shuts down, even when the user closes or rebuilds every
// editor viewport. Manager destroys Root before its QObject children.
class OgrePrimarySurface final : public QObject
{
public:
    static void ensure(Manager* manager, const Ogre::String& name)
    {
        auto* root = manager->getRoot();
        for (const char* existing : {"EditorHidden", "CLIHidden", "ScanHidden", "TestHidden"})
            if (root->getRenderTarget(existing)) return;

        auto* host = new OgrePrimarySurface(manager);
        Ogre::NameValuePairList params;
        params["externalWindowHandle"] = Ogre::StringConverter::toString(host->window.winId());
#ifdef Q_OS_MACOS
        params["macAPI"] = "cocoa";
        params["macAPICocoaUseNSView"] = "true";
#endif
        auto* primary = root->createRenderWindow(name, 1, 1, false, &params);
        primary->setAutoUpdated(false);
        primary->setActive(false);
    }

private:
    explicit OgrePrimarySurface(Manager* manager) : QObject(manager)
    {
        window.resize(1, 1);
        window.create();
    }

    QWindow window;
};
