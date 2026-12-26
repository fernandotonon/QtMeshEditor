#pragma once
#include "DepthCapture.h"
#include <QtGui/qopengl.h>
#include <OgreRenderSystem.h>

namespace RenderCore {
inline DepthReader depthReader(Ogre::RenderSystem *system) {
    if (!system || system->getName().find("OpenGL")!=0) return nullptr;
    // The Ogre render target remains bound only during the frame callback.
    return [](int width,int height,float *out) {
        glReadPixels(0,0,width,height,GL_DEPTH_COMPONENT,GL_FLOAT,out);
        return out[0]>=0;
    };
}
}
