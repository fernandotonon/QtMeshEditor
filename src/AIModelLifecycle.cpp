#include "AIModelLifecycle.h"

#include <QHash>
#include <QJsonObject>

#if defined(Q_OS_MACOS)
#include <sys/sysctl.h>
#elif defined(Q_OS_WIN)
#include <windows.h>
#elif defined(Q_OS_LINUX)
#include <unistd.h>
#endif

namespace AIModelLifecycle {

MemoryPolicy MemoryPolicy::forPhysicalMemory(qint64 physicalMB, qint64 overrideMB)
{
    MemoryPolicy p;
    if (overrideMB > 0) { p.budgetMB = overrideMB; return p; }
    p.budgetMB = physicalMB > 0 ? qMax<qint64>(2048, physicalMB * 65 / 100) : 16384;
    return p;
}

qint64 specialistMemoryMB(const QString& tool)
{
    static const QHash<QString, qint64> table = {
        {"generate_mesh_from_image", 9000},   // FLUX.2 / TRELLIS.2 / TripoSG class
        {"generate_reference_image", 6000},   // FLUX.2-klein text->image
        {"generate_mesh_texture", 6000},
        {"generate_texture", 6000},
        {"compute_skin_weights", 3500},       // SkinTokens (Qwen3-0.6B + graphs)
        {"auto_rig", 2500},                   // UniRig decoder
        {"generate_motion", 9000},            // Kimodo (8B text encoder, int8)
        {"generate_lipsync", 1500},
        {"generate_lipsync_clip", 1500},
        {"add_arkit_blendshapes", 800},
        {"segment_mesh", 800},
        {"upscale_texture", 1500},
        {"generate_pbr_maps", 800},
        {"generate_body_from_photo", 6000},
        {"capture_body_from_video", 6000},
        {"retopologize", 600},
    };
    return table.value(tool, 0);
}

qint64 physicalMemoryMB()
{
#if defined(Q_OS_MACOS)
    qint64 bytes = 0;
    size_t len = sizeof(bytes);
    if (sysctlbyname("hw.memsize", &bytes, &len, nullptr, 0) == 0) return bytes / (1024 * 1024);
    return 0;
#elif defined(Q_OS_WIN)
    MEMORYSTATUSEX st;
    st.dwLength = sizeof(st);
    if (GlobalMemoryStatusEx(&st)) return static_cast<qint64>(st.ullTotalPhys / (1024 * 1024));
    return 0;
#elif defined(Q_OS_LINUX)
    const long pages = sysconf(_SC_PHYS_PAGES);
    const long size = sysconf(_SC_PAGE_SIZE);
    return (pages > 0 && size > 0) ? static_cast<qint64>(pages) * size / (1024 * 1024) : 0;
#else
    return 0;
#endif
}

Decision Coordinator::plan(const QString& tool) const
{
    Decision d;
    d.budgetMB = m_policy.budgetMB;
    d.specialistMB = specialistMemoryMB(tool);
    d.orchestratorMB = (m_host && m_host->orchestratorLoaded()) ? m_host->orchestratorMB() : 0;
    if (d.specialistMB <= 0) { d.reason = QStringLiteral("lightweight tool"); return d; }
    if (d.orchestratorMB <= 0) { d.reason = QStringLiteral("no orchestrator resident"); return d; }
    if (d.specialistMB + d.orchestratorMB <= d.budgetMB) {
        d.reason = QStringLiteral("fits next to the orchestrator (%1 + %2 <= %3 MB)")
                       .arg(d.specialistMB).arg(d.orchestratorMB).arg(d.budgetMB);
        return d;
    }
    if (m_externalHolds > 0) {
        d.blockedByExternal = true;
        d.reason = QStringLiteral("does not fit, but the chat model is in use by another feature — running without releasing it");
        return d;
    }
    d.release = true;
    d.reason = QStringLiteral("does not fit next to the orchestrator (%1 + %2 > %3 MB)")
                   .arg(d.specialistMB).arg(d.orchestratorMB).arg(d.budgetMB);
    return d;
}

QString Coordinator::begin(const QString& tool)
{
    if (m_released || !m_host) return {};
    const Decision d = plan(tool);
    if (!d.release) return {};
    const QString name = m_host->orchestratorName();
    // The host may refuse (another feature is generating): then nothing was released.
    if (!m_host->unloadOrchestrator()) return {};
    m_releasedName = name;
    m_released = true;
    ++m_swaps;
    m_lastNote = QStringLiteral("Temporarily releasing the AI chat model to run %1").arg(tool);
    return m_lastNote;
}

bool Coordinator::end(QString* note)
{
    if (!m_released) return true;
    m_released = false;
    const QString name = m_releasedName;
    m_releasedName.clear();
    const bool ok = m_host && m_host->reloadOrchestrator(name);
    if (note) *note = ok ? QStringLiteral("Restored the AI chat model (%1)").arg(name)
                         : QStringLiteral("Could not reload the AI chat model (%1) — load it again in AI Model Settings").arg(name);
    return ok;
}

QJsonObject Coordinator::diagnostics() const
{
    return {{"budgetMB", static_cast<double>(m_policy.budgetMB)},
            {"physicalMB", static_cast<double>(physicalMemoryMB())},
            {"orchestrator", m_host ? m_host->orchestratorName() : QString()},
            {"orchestratorMB", m_host ? static_cast<double>(m_host->orchestratorMB()) : 0.0},
            {"orchestratorLoaded", m_host ? m_host->orchestratorLoaded() : false},
            {"released", m_released}, {"swaps", m_swaps},
            {"externalHolds", m_externalHolds}, {"lastNote", m_lastNote}};
}

} // namespace AIModelLifecycle
