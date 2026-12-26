#pragma once
#include <QWindow>
#include <OgreRenderSystem.h>
#include <OgreStringConverter.h>
#include <OgreException.h>

namespace RenderCore {
// All QWindow hosts, including hidden CLI surfaces, must agree on the
// native handle type. In particular, Ogre Metal expects an NSWindow,
// whereas Qt's macOS winId() is an NSView.
inline Ogre::NameValuePairList windowParameters(Ogre::RenderSystem *system,QWindow &window)
{
    if (!system || system->getName().find("OpenGL")!=0)
        OGRE_EXCEPT(Ogre::Exception::ERR_RENDERINGAPI_ERROR,
                    "Missing native window adapter for this renderer", "RenderCore::windowParameters");
    Ogre::NameValuePairList params;
    params["externalWindowHandle"]=Ogre::StringConverter::toString(window.winId());
#ifdef Q_OS_MACOS
    params["macAPI"]="cocoa";
    params["macAPICocoaUseNSView"]="true";
#endif
    return params;
}
}
