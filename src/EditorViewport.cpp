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

// LCOV_EXCL_START — wraps OgreWidget, requires Ogre render window + display

#include "EditorViewport.h"
#include "MaterialPreviewState.h"
#include "OgreWidget.h"
#include "mainwindow.h"

EditorViewport::EditorViewport(MainWindow* parent, int index)
    : QObject(parent), m_index(index), m_mainWindow(parent),
      m_surface(new OgreWidget(index, parent))
{
    QQmlEngine::setObjectOwnership(m_surface, QQmlEngine::CppOwnership);
    connect(MaterialPreviewState::instance(), &MaterialPreviewState::previewStateChanged,
            this, &EditorViewport::previewChanged);
}

EditorViewport::~EditorViewport()
{
    delete m_surface;
}

OgreWidget* EditorViewport::getOgreWidget() const { return m_surface; }
QWindow* EditorViewport::surface() const { return m_surface; }

bool EditorViewport::manualPreview() const
{
    return MaterialPreviewState::instance()->viewportIsManual(m_surface);
}

void EditorViewport::setManualPreview(bool manual)
{
    auto* state = MaterialPreviewState::instance();
    if (manual) {
        state->setViewportManual(m_surface, windowTitle());
        state->setEditViewport(m_surface);
    } else {
        state->setViewportFollow(m_surface);
    }
}

void EditorViewport::inheritPreview(EditorViewport* other)
{
    if (!other || other == this) return;
    auto* state = MaterialPreviewState::instance();
    state->inheritViewport(m_surface, windowTitle(), other->getOgreWidget());
    state->setEditViewport(m_surface);
}

// Keep the native surface parent stable. Reparenting through a transient
// WindowContainer delegate can invalidate Ogre's external NSView on macOS.
void EditorViewport::placeIn(QQuickItem* area)
{
    m_area = area;
    syncGeometry();
}

void EditorViewport::syncGeometry()
{
    if (!m_surface) return;
    const bool show = m_area && m_area->isVisible() && m_area->width() > 0
                      && m_area->height() > 0 && m_mainWindow->isVisible();
    if (show) {
        const QRect rect = m_area->mapRectToScene(m_area->boundingRect()).toRect();
        if (m_surface->geometry() != rect) m_surface->setGeometry(rect);
    }
    if (m_surface->isVisible() != show) m_surface->setVisible(show);
}
