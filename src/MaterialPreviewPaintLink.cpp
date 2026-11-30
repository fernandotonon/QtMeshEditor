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

#include "MaterialPreviewPaintLink.h"
#include "MaterialPreviewPresets.h"
#include "SentryReporter.h"

#include <OgreEntity.h>
#include <OgreSubEntity.h>
#include <QSettings>

MaterialPreviewPaintLink* MaterialPreviewPaintLink::s_instance = nullptr;

MaterialPreviewPaintLink* MaterialPreviewPaintLink::instance()
{
    if (!s_instance) s_instance = new MaterialPreviewPaintLink();   // NOSONAR — singleton
    return s_instance;
}

void MaterialPreviewPaintLink::kill()
{
    delete s_instance;   // NOSONAR — singleton
    s_instance = nullptr;
}

bool MaterialPreviewPaintLink::enabled() const
{
    return QSettings().value(QStringLiteral("Paint/autoIsolateChannel"), true).toBool();
}

void MaterialPreviewPaintLink::setEnabled(bool on)
{
    if (enabled() == on) return;
    QSettings().setValue(QStringLiteral("Paint/autoIsolateChannel"), on);
    SentryReporter::addBreadcrumb("material.preview.auto_isolate",
                                  on ? QStringLiteral("preference on") : QStringLiteral("preference off"));
    if (!on) end();   // turning the hook off cleanly puts the user's state back
    emit enabledChanged();
}

QStringList MaterialPreviewPaintLink::materialsOf(Ogre::Entity* entity)
{
    QStringList out;
    if (!entity) return out;
    for (unsigned i = 0; i < entity->getNumSubEntities(); ++i) {
        const QString n = QString::fromStdString(entity->getSubEntity(i)->getMaterialName());
        if (!n.isEmpty() && !out.contains(n)) out << n;
    }
    out.sort();
    return out;
}

// A manual change to a painted material means the user is driving the preview
// now: stop fighting them for the rest of the session.
void MaterialPreviewPaintLink::ensureConnected()
{
    auto* st = MaterialPreviewState::instance();
    if (m_connectedTo == st) return;
    QObject::disconnect(m_conn);
    m_connectedTo = st;
    m_conn = connect(st, &MaterialPreviewState::previewStateChanged, this, [this](const QString& name) {
        if (m_applying || !m_active || name.isEmpty()) return;
        if (m_materials.contains(name)) {
            m_manual = true;
            SentryReporter::addBreadcrumb("material.preview.auto_isolate",
                                          QStringLiteral("manual change on %1: hook off for this session").arg(name));
        }
    });
}

void MaterialPreviewPaintLink::begin(const QStringList& materials)
{
    auto* st = MaterialPreviewState::instance();
    m_snapshots.clear();
    for (const QString& m : materials) m_snapshots.insert(m, st->snapshotGlobal(m));
    m_materials = materials;
    m_active = true;
    m_manual = false;
    m_preset.clear();
}

void MaterialPreviewPaintLink::applyPreset(const QString& presetId, const QString& channelId)
{
    auto* st = MaterialPreviewState::instance();
    m_applying = true;
    for (const QString& m : std::as_const(m_materials)) st->applyPresetGlobal(m, presetId);
    m_applying = false;
    m_preset = presetId;
    SentryReporter::addBreadcrumb("material.preview.auto_isolate",
                                  QStringLiteral("%1 -> %2").arg(channelId, presetId));
}

void MaterialPreviewPaintLink::suspend()
{
    if (!m_active || m_manual || m_preset.isEmpty()) return;
    auto* st = MaterialPreviewState::instance();
    m_applying = true;
    for (auto it = m_snapshots.cbegin(); it != m_snapshots.cend(); ++it)
        st->restoreGlobal(it.key(), it.value());
    m_applying = false;
    m_preset.clear();   // sync() sees "nothing applied" and isolates again
}

void MaterialPreviewPaintLink::end()
{
    if (!m_active) return;
    auto* st = MaterialPreviewState::instance();
    if (!m_manual) {   // a state the user set by hand during the session is kept
        m_applying = true;
        for (auto it = m_snapshots.cbegin(); it != m_snapshots.cend(); ++it)
            st->restoreGlobal(it.key(), it.value());
        m_applying = false;
        SentryReporter::addBreadcrumb("material.preview.auto_isolate", QStringLiteral("restore"));
    }
    m_snapshots.clear();
    m_materials.clear();
    m_preset.clear();
    m_owner.clear();
    m_active = false;
    m_manual = false;
}

void MaterialPreviewPaintLink::sync(const QString& owner, bool paintActive, const QString& channelId,
                                    const QStringList& materials)
{
    if (!paintActive) {
        if (m_active && m_owner == owner) end();
        return;
    }
    const QString preset = MaterialPreview::presetIdForPaintChannel(channelId);
    if (!enabled() || preset.isEmpty() || materials.isEmpty()) {
        // Not a channel-routed tool (or the hook is off): put the state back.
        if (m_active && m_owner == owner) end();
        return;
    }
    ensureConnected();
    if (m_active && (m_owner != owner || m_materials != materials)) end();
    if (!m_active) {
        begin(materials);
        m_owner = owner;
    }
    if (m_manual) return;
    if (preset != m_preset) applyPreset(preset, channelId);
}
