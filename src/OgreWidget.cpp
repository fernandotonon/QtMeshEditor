/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
-----------------------------------------------------------------------------------
*/

#include <QDebug>
#include <QTimer>
#include <QCoreApplication>
#include <QTimer>
#include <QNativeGestureEvent>
#include <QSettings>
#include <QPainter>

#include <Ogre.h>

#include "GlobalDefinitions.h"
#include "ViewportSettingsKeys.h"

#include "OgreWidget.h"
#include <cmath>
#include "Manager.h"
#include "SpaceCamera.h"
#include "EditorViewport.h"
#include "QtInputManager.h"
#include "EditModeController.h"
#include "SkinWeightController.h"
#include "TransformOperator.h"
#include "HDR/HdrViewportController.h"
#include "ShadowController.h"
#include "ViewportLightSoloController.h"
#include "MaterialPreviewState.h"
#include "SentryReporter.h"

namespace {

QCursor vertexPaintBrushCursor()
{
    static QCursor cached;
    static bool inited = false;
    if (!inited) {
        const int sizePx = 28;
        QPixmap pm(sizePx, sizePx);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor(40, 40, 40), 2));
        p.setBrush(QColor(120, 170, 255, 210));
        p.drawEllipse(2, 2, sizePx - 4, sizePx - 4);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(Qt::white, 1));
        p.drawEllipse(2, 2, sizePx - 4, sizePx - 4);
        p.end();
        cached = QCursor(pm, sizePx / 2, sizePx / 2);
        inited = true;
    }
    return cached;
}

void applyViewportCameraFromSettings(SpaceCamera* cam)
{
    if (!cam || !cam->getCamera())
        return;
    QSettings settings;
    const Ogre::Real speed = settings.value(
        ViewportSettingsKeys::cameraSpeed(),
        ViewportSettingsKeys::defaultCameraSpeed()).toReal();
    if (speed > 0) {
        cam->setCameraSpeed(speed);
        SentryReporter::addBreadcrumb(
            QStringLiteral("viewport.settings"),
            QStringLiteral("Apply camera speed: %1").arg(speed));
    }

    const double nearClip = settings.value(
        ViewportSettingsKeys::nearClip(),
        ViewportSettingsKeys::defaultNearClip()).toDouble();
    cam->getCamera()->setNearClipDistance(nearClip);
    SentryReporter::addBreadcrumb(
        QStringLiteral("viewport.settings"),
        QStringLiteral("Apply near clip: %1").arg(nearClip));

    const double farClip = settings.value(
        ViewportSettingsKeys::farClip(),
        ViewportSettingsKeys::defaultFarClip()).toDouble();
    cam->getCamera()->setFarClipDistance(farClip);
    SentryReporter::addBreadcrumb(
        QStringLiteral("viewport.settings"),
        QStringLiteral("Apply far clip: %1").arg(farClip));
}
}

/// True when a brush-style paint mode owns the cursor.
///
/// Vertex-colour painting (Edit Mode) and skin-weight painting (Animation Mode)
/// both want the round brush cursor. The condition is consulted from four
/// places — ctor signal, press, move, release — so it lives here rather than
/// being copied, which is how weight paint originally missed the cursor.
static bool brushCursorActive()
{
    auto* edit = EditModeController::instance();
    if (edit && edit->isEditModeActive() && edit->vertexPaintEnabled())
        return true;
    auto* weights = SkinWeightController::instance();
    return weights && weights->weightPaintEnabled();
}

OgreWidget::OgreWidget( QWidget *parent ):
    QWidget( parent )
{
    setAttribute( Qt::WA_PaintOnScreen );
    setAttribute( Qt::WA_OpaquePaintEvent );
    setMinimumSize(100,100);
    setMouseTracking(true);

    setFocusPolicy(Qt::ClickFocus); //one click to get focus

    auto applyBrushCursor = [this]() {
        if (brushCursorActive())
            QWidget::setCursor(vertexPaintBrushCursor());
        else
            QWidget::setCursor(Qt::ArrowCursor);
    };
    connect(EditModeController::instance(), &EditModeController::vertexPaintChanged,
            this, applyBrushCursor);
    connect(SkinWeightController::instance(), &SkinWeightController::weightPaintChanged,
            this, applyBrushCursor);

    initOgreWindow();
}

OgreWidget::~OgreWidget()
{
    MaterialPreviewState::notifyViewportClosed(this);   // closing a viewport drops its override
    HdrViewportController::getSingleton()->unregisterWidget(this);
    ShadowController::instance()->unregisterViewport(this);
    ViewportLightSoloController::instance()->unregisterWidget(this);

    // Safely clean up OGRE resources
    // Order is important: remove listeners first, then destroy camera, then detach render target, then remove viewports
    
    if(mOgreRoot)
    {
        try {
            // Remove frame listener first
            mOgreRoot->removeFrameListener(this);
        } catch (...) {
            // Ignore exceptions during shutdown
        }
    }
    
    m_previewPass.reset();
    if (mOgreWindow) {
        try { mOgreWindow->removeListener(this); } catch (...) {}
    }

    // Destroy camera BEFORE removing viewports (viewport may reference camera)
    // This must happen before removing viewports
    mCamera.reset();
    
    if(mOgreWindow)
    {
        try {
            // Remove all viewports (they should be cleared after camera destruction)
            try {
                mOgreWindow->removeAllViewports();
            } catch (...) {
                // Ignore exceptions during shutdown
            }
            
            // Detach render target from root if root still exists
            if(mOgreRoot)
            {
                try {
                    mOgreRoot->detachRenderTarget(mOgreWindow);
                } catch (...) {
                    // Ignore exceptions during shutdown
                }
            }
            
            // Deactivate window
            try {
                mOgreWindow->setActive(false);
            } catch (...) {
                // Ignore exceptions during shutdown
            }
            
            mViewport = nullptr;
            mOgreWindow = nullptr;
        } catch (...) {
            // If something goes wrong, just nullify pointers
            mViewport = nullptr;
            mOgreWindow = nullptr;
        }
    }

    destroy();
}


int OgreWidget::getIndex() const
{
    return (qobject_cast<EditorViewport *>(parent()))->getIndex();
}

QColor OgreWidget::getBackgroundColor() const
{
    if(mViewport)
    {
        Ogre::ColourValue bgColour = mViewport->getBackgroundColour();
        return QColor::fromRgbF(bgColour.r, bgColour.g, bgColour.b);
    }
    else
        return QColor(Qt::black);
}

const Ogre::Viewport* OgreWidget::getViewport() const
{   return mViewport;   }

unsigned int OgreWidget::fsaaSamples() const
{
    return mOgreWindow ? mOgreWindow->getFSAA() : 0u;
}

void OgreWidget::pixelSizeForCameraPicking(int& outW, int& outH) const
{
    if (!mViewport) {
        outW = width();
        outH = height();
        return;
    }
#ifdef Q_OS_MACOS
    const int widthMod = 2;
#else
    const int widthMod = 1;
#endif
    outW = static_cast<int>(mViewport->getActualWidth()) / widthMod;
    outH = static_cast<int>(mViewport->getActualHeight()) / widthMod;
}

void OgreWidget::setBackgroundColor(const QColor& c)
{
    Ogre::ColourValue ogreColour;
    ogreColour.setAsARGB(c.rgba());

    if(mViewport)
        mViewport->setBackgroundColour(ogreColour);
}


void OgreWidget::initOgreWindow(void)
{
    mOgreRoot = Manager::getSingleton()->getRoot();

    // Get the parameters of the window QT created
    Ogre::String winHandle;
#ifdef WIN32
    // Windows code
    winHandle = Ogre::StringConverter::toString((unsigned long)(this->parentWidget()->winId()));
#else
    winHandle  = Ogre::StringConverter::toString(winId());
#endif

    Ogre::NameValuePairList params;

    params["externalWindowHandle"] = winHandle;
#ifdef Q_OS_MACOS
    params["macAPI"] = "cocoa";
    params["macAPICocoaUseNSView"] = "true";
#endif

    QSettings settings;
    const int requestedFsaa = settings.value(
        ViewportSettingsKeys::fsaaSamples(),
        ViewportSettingsKeys::defaultFsaaSamples()).toInt();
    if (requestedFsaa > 0) {
        params["FSAA"] = Ogre::StringConverter::toString(requestedFsaa);
        SentryReporter::addBreadcrumb(
            QStringLiteral("viewport.settings"),
            QStringLiteral("Apply FSAA samples: %1").arg(requestedFsaa));
    }

    QString name = "Viewport " + QString::number(getIndex());
    while (mOgreRoot->getRenderTarget(name.toStdString())) {
        name+=".";
    }

    mOgreWindow = mOgreRoot->createRenderWindow( name.toStdString(),
                           width(),
                           height(),
                           false,
                           &params );

    mOgreWindow->setActive(true);
    mOgreWindow->addListener(this);   // per-viewport material preview override (#615)

    mCamera = std::make_unique<SpaceCamera>(this);

    mViewport = mOgreWindow->addViewport( mCamera->getCamera() );
    mViewport->setBackgroundColour( Ogre::ColourValue( 0.118f, 0.118f, 0.118f ) );
    mViewport->setVisibilityMask(SCENE_VISIBILITY_FLAGS);
    mViewport->setMaterialScheme(Ogre::MSN_SHADERGEN);

    mOgreRoot->addFrameListener(this);

    if (mCamera)
        applyViewportCameraFromSettings(mCamera.get());

    HdrViewportController::getSingleton()->registerWidget(this);
    ShadowController::instance()->registerViewport(this);
    ViewportLightSoloController::instance()->registerWidget(this);
}

void OgreWidget::teardownOgreWindow()
{
    if (mOgreRoot)
    {
        try {
            mOgreRoot->removeFrameListener(this);
        } catch (...) {
        }
    }

    mCamera.reset();
    m_previewPass.reset();

    if (mOgreWindow)
    {
        try {
            try { mOgreWindow->removeListener(this); } catch (...) {}
            try {
                mOgreWindow->removeAllViewports();
            } catch (...) {
            }

            if (mOgreRoot)
            {
                try {
                    mOgreRoot->detachRenderTarget(mOgreWindow);
                } catch (...) {
                }
            }

            try {
                mOgreWindow->setActive(false);
            } catch (...) {
            }

            mViewport = nullptr;
            mOgreWindow = nullptr;
        } catch (...) {
            mViewport = nullptr;
            mOgreWindow = nullptr;
        }
    }
}

void OgreWidget::rebuildRenderWindow()
{
    QColor bg = getBackgroundColor();
    uint visMask = SCENE_VISIBILITY_FLAGS;
    Ogre::Vector3 targetW, camW;
    Ogre::Quaternion orientW;
    bool restorePose = false;
    if (mCamera && mCamera->getCamera() && mViewport)
    {
        restorePose = true;
        mCamera->getViewportPose(targetW, camW, orientW);
        visMask = mViewport->getVisibilityMask();
    }

    HdrViewportController::getSingleton()->unregisterWidget(this);
    ShadowController::instance()->unregisterViewport(this);
    ViewportLightSoloController::instance()->unregisterWidget(this);

    teardownOgreWindow();
    initOgreWindow();

    HdrViewportController::getSingleton()->registerWidget(this);
    ViewportLightSoloController::instance()->registerWidget(this);

    setBackgroundColor(bg);
    if (mViewport)
        mViewport->setVisibilityMask(visMask);

    if (restorePose && mCamera)
        mCamera->applyViewportPose(targetW, camW, orientW);

    if (mOgreWindow)
    {
        mOgreWindow->resize(width(), height());
        mOgreWindow->windowMovedOrResized();
    }
    if (mCamera)
        mCamera->setAspectRatio((Ogre::Real)width() / (Ogre::Real)height());
    update();
}

bool OgreWidget::frameStarted(const Ogre::FrameEvent& e)
{
    HdrViewportController::getSingleton()->tickViewport(this);

    // Keep tool gizmos at a constant pixel size by scaling them against the
    // current camera distance each frame. The gizmos are shared editor
    // singletons, so only the ACTIVE viewport should tick them — otherwise
    // with multiple viewports, every camera rescales the same gizmo per
    // frame and the last-registered frame listener wins.
    auto* transform = TransformOperator::getSingleton();
    if (mCamera && mCamera->getCamera() && transform) {
        // Gate: tick when this viewport is the registered active one, OR
        // when no viewport has been activated yet (first render before
        // the user clicks anywhere). Without this fallback the gizmo
        // renders at its authored 1.0 scale for the first frame after
        // the user picks Translate/Rotate/Scale via the toolbar — they
        // see a tiny gizmo that pops to correct size only after their
        // first viewport click.
        //
        // Restrict the null-active fallback to a single deterministic
        // viewport (index 0) so multi-viewport layouts don't race N
        // cameras rescaling the shared gizmo singleton each frame.
        const auto* active = transform->getActiveWidget();
        const bool isInitialFallbackViewport = (active == nullptr && getIndex() == 0);
        if (active == this || isInitialFallbackViewport) {
            auto* camera = mCamera->getCamera();
            EditModeController::instance()->tickBevelGizmo(camera);
            transform->tickTransformGizmoScale(camera);
        }
    }
    return true;
}

void OgreWidget::preRenderTargetUpdate(const Ogre::RenderTargetEvent&)
{
    m_previewPass = std::make_shared<MaterialPreviewState::ViewportPass>(this);
}

void OgreWidget::postRenderTargetUpdate(const Ogre::RenderTargetEvent&)
{
    m_previewPass.reset();   // puts every material back for the next window
}

bool OgreWidget::frameRenderingQueued(const Ogre::FrameEvent &e)
{
    return true;
}

bool OgreWidget::frameEnded(const Ogre::FrameEvent& e)
{
    // Safety check: don't access window if widget is being destroyed
    if(mOgreWindow && mOgreRoot)
    {
        try {
            mOgreWindow->windowMovedOrResized();
            ViewportLightSoloController::instance()->beginRenderPass(this);
            mOgreWindow->update();
            ViewportLightSoloController::instance()->endRenderPass(this);
        } catch (...) {
            // Ignore exceptions during shutdown
            return false;
        }
    }

    return true;
}

QPaintEngine* OgreWidget:: paintEngine() const
{    return nullptr;  }

void OgreWidget::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);

    if(e->isAccepted())
    {
        const QSize &newSize = e->size();
        if(mOgreWindow)
        {
            mOgreWindow->resize(newSize.width(), newSize.height());
            mOgreWindow->windowMovedOrResized();
        }
        if(mCamera)
            mCamera->setAspectRatio((Ogre::Real)width()/(Ogre::Real)height());
        update();
    }
}

void OgreWidget::moveEvent(QMoveEvent *e)
{
    QWidget::moveEvent(e);

    if(e->isAccepted() && mOgreWindow)
    {
        mOgreWindow->windowMovedOrResized();
        update();
    }
}

////////////////////////////////////////////////////////////////////////////////////////
// Mouse & Keyboard event Widget level

void OgreWidget::keyPressEvent(QKeyEvent *e)
{
    mCamera->keyPressEvent(e);
    e->ignore();
}

void OgreWidget::keyReleaseEvent(QKeyEvent *e)
{   mCamera->keyReleaseEvent(e);  }

void OgreWidget::wheelEvent(QWheelEvent *e)
{
    // During an Edit Mode gizmo drag with proportional / soft selection on, the wheel resizes the falloff radius.
    if (auto* edit = EditModeController::instance(); edit && edit->liveDragActive()) {
        const double steps = e->angleDelta().y() / 120.0;
        if (steps != 0.0 && edit->adjustFalloffRadius(std::pow(1.1, steps))) { e->accept(); return; }
    }
    QtInputManager::getInstance().wheelEvent(e);
    mCamera->wheelEvent(e);
}

bool OgreWidget::event(QEvent *e)
{
    if (e->type() == QEvent::NativeGesture) {
        auto *gestureEvent = static_cast<QNativeGestureEvent*>(e);
        if (gestureEvent->gestureType() == Qt::ZoomNativeGesture) {
            // value() is typically ±0.01..0.1 per gesture event; scale to usable range
            Ogre::Real delta = static_cast<Ogre::Real>(gestureEvent->value() * 5.0);
            mCamera->zoomByDelta(delta);
            e->accept();
            return true;
        }
    }
    return QWidget::event(e);
}

void OgreWidget::mousePressEvent(QMouseEvent *e)
{
    QtInputManager::getInstance().mousePressEvent(e);

    mCamera->mousePressEvent(e);

    if(e->buttons().testFlag(Qt::MiddleButton))
    {
        QCursor cursor = this->cursor();
        cursor.setShape(Qt::SizeAllCursor);
        QWidget::setCursor(cursor);

        e->accept();

    }
    else if(e->buttons().testFlag(Qt::LeftButton))
    {
        if (brushCursorActive()) {
            QWidget::setCursor(vertexPaintBrushCursor());
        } else {
            QCursor cursor = this->cursor();
            cursor.setShape(Qt::ClosedHandCursor);
            QWidget::setCursor(cursor);
        }
        e->accept();
    }
    else
    {
        e->ignore();
    }
}

void OgreWidget::mouseMoveEvent(QMouseEvent *e)
{
    QtInputManager::getInstance().mouseMoveEvent(e);

    mCamera->mouseMoveEvent(e);

    if (e->buttons() == Qt::NoButton) {
        auto* edit = EditModeController::instance();
        if (edit->isEditModeActive() && edit->vertexPaintEnabled())
            edit->updateVertexPaintPreview(this, e->pos());
        if (brushCursorActive()) {
            QWidget::setCursor(vertexPaintBrushCursor());
        } else {
            QWidget::unsetCursor();
        }
    }
}

void OgreWidget::mouseReleaseEvent(QMouseEvent *e)
{
    QtInputManager::getInstance().mouseReleaseEvent(e);
    mCamera->mouseReleaseEvent(e);

    if (brushCursorActive()) {
        QWidget::setCursor(vertexPaintBrushCursor());
    } else {
        QCursor cursor = this->cursor();
        cursor.setShape(Qt::ArrowCursor);
        QWidget::setCursor(cursor);
    }
}

void OgreWidget::focusInEvent(QFocusEvent* e)
{

    emit focusOnWidget(this);
    parentWidget()->update(); //required to show the highlight on the DockWidget
    mViewport->setVisibilityMask(SCENE_VISIBILITY_FLAGS | GUI_VISIBILITY_FLAGS);
    e->accept();

}

void OgreWidget::focusOutEvent(QFocusEvent* e)
{

    parentWidget()->update(); //required to show the highlight on the DockWidget
    mViewport->setVisibilityMask(SCENE_VISIBILITY_FLAGS);
    e->accept();
}
