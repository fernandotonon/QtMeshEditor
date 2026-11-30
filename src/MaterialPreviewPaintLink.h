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

#ifndef MATERIALPREVIEWPAINTLINK_H
#define MATERIALPREVIEWPAINTLINK_H

// Paint v2 <-> material preview (epic #610, Slice F #616).
//
// While the user paints a channel, isolate that channel in the preview ("paint
// roughness" -> roughness preview) and put the previous preview state back
// when painting ends. One session at a time:
//   * the pre-paint global state of every painted material is captured on the
//     first sync and restored by the last;
//   * switching channel re-applies the preset WITHOUT re-capturing;
//   * a manual preview edit on a painted material (checkbox, preset, MCP)
//     stops the hook for the rest of the session, and its state is then kept
//     on exit (the user chose it);
//   * the hook is a user preference (default ON).
// Pure logic over MaterialPreviewState: no paint-controller dependency, so it
// is testable by calling sync() directly.

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QHash>

#include "MaterialPreviewState.h"

namespace Ogre { class Entity; }

class MaterialPreviewPaintLink : public QObject
{
    Q_OBJECT
public:
    static MaterialPreviewPaintLink* instance();
    static void kill();

    /// "Auto-isolate channel when painting" (QSettings Paint/autoIsolateChannel, default true).
    bool enabled() const;
    void setEnabled(bool on);

    /// Idempotent. \p owner names the caller ("texture", "vertex"): only the
    /// owner that is driving the session can end it, and a new owner takes over.
    /// \p channelId is a PaintChannelNS::id() string. \p paintActive false ends it.
    void sync(const QString& owner, bool paintActive, const QString& channelId,
              const QStringList& materials);

    /// Put the real textures back WITHOUT ending the session (the next sync()
    /// re-applies the isolate). Paint code that reads the material's current
    /// textures (a channel switch creating a session, a bake) must run with the
    /// preview off, else it would capture a 1x1 neutral as the "original".
    void suspend();

    bool sessionActive() const { return m_active; }
    bool manualOverride() const { return m_manual; }
    QString appliedPreset() const { return m_preset; }

    /// Distinct material names of an entity's sub-entities.
    static QStringList materialsOf(Ogre::Entity* entity);

signals:
    void enabledChanged();

private:
    MaterialPreviewPaintLink() = default;
    void ensureConnected();
    void begin(const QStringList& materials);
    void end();
    void applyPreset(const QString& presetId, const QString& channelId);

    bool m_active = false;
    bool m_manual = false;
    bool m_applying = false;
    QString m_owner;
    QString m_preset;
    QStringList m_materials;
    QHash<QString, MaterialPreviewState::Snapshot> m_snapshots;   // pre-paint global state
    QPointer<MaterialPreviewState> m_connectedTo;
    QMetaObject::Connection m_conn;
    static MaterialPreviewPaintLink* s_instance;
};

#endif // MATERIALPREVIEWPAINTLINK_H
