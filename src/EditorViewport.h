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

#ifndef EDITOR_VIEWPORT_H
#define EDITOR_VIEWPORT_H

#include <QObject>
#include <QWindow>
#include <QQuickItem>
#include <QPointer>

class OgreWidget;
class MainWindow;

class EditorViewport : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QWindow* surface READ surface CONSTANT)
    Q_PROPERTY(QString title READ windowTitle CONSTANT)
    Q_PROPERTY(bool manualPreview READ manualPreview NOTIFY previewChanged)
public:
    EditorViewport(MainWindow* parent, int index);
    ~EditorViewport() override;
    int getIndex() const { return m_index; }
    QString windowTitle() const { return tr("Viewport %1").arg(m_index); }
    OgreWidget* getOgreWidget() const;
    MainWindow* getMainWindow() const { return m_mainWindow; }
    QWindow* surface() const;
    Q_INVOKABLE void placeIn(QQuickItem* area);
    void syncGeometry();
    bool manualPreview() const;
    Q_INVOKABLE void setManualPreview(bool manual);
    Q_INVOKABLE void inheritPreview(EditorViewport* other);
    Q_INVOKABLE void close() { emit widgetAboutToClose(this); }

signals:
    void widgetAboutToClose(EditorViewport* viewport);
    void previewChanged();

private:
    QPointer<QQuickItem> m_area;
    int m_index;
    MainWindow* m_mainWindow;
    QPointer<OgreWidget> m_surface;
};
#endif
