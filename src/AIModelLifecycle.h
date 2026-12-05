#ifndef AIMODELLIFECYCLE_H
#define AIMODELLIFECYCLE_H

// Model lifecycle / memory-budget coordination for agent workflows (#1005).
//
// Policy: ONE orchestrator (the chat LLM/VLM) is resident at a time. Before a
// memory-heavy specialist (FLUX.2, TRELLIS/Tripo, SkinTokens, Kimodo ...) runs,
// the coordinator estimates whether orchestrator + specialist fit the memory
// budget; if not it asks the host to release the orchestrator, lets the
// specialist run, and restores the orchestrator afterwards. Task state lives in
// AIAgentManager, so nothing is lost across the swap. When memory is ample the
// orchestrator simply stays loaded (the pre-#1005 behaviour).
//
// Never unloads a model a NON-agent feature is using: external holders
// (`holdExternal`) are ref-counted and veto any release.
//
// Pure logic (Qt only): the host (LLMManager) is injected, so the low-memory
// unload/run/reload cycle is unit-tested with a fake.

#include <QJsonObject>
#include <QString>

namespace AIModelLifecycle {

struct Profile {
    QString id;
    qint64  residentMB = 0;
    bool    unloadable = true;
    bool    vision = false;
};

struct MemoryPolicy {
    qint64 budgetMB = 0;     ///< memory the AI stack may use in total
    /// 65 % of physical memory (the OS, the editor scene and the GPU mirror
    /// need the rest), at least 2 GB. `overrideMB` > 0 wins.
    static MemoryPolicy forPhysicalMemory(qint64 physicalMB, qint64 overrideMB = 0);
};

/// Approximate peak resident memory of the specialist behind an MCP tool
/// (0 = lightweight / not a model). Conservative round numbers; the policy
/// only needs "does it fit next to the orchestrator".
qint64 specialistMemoryMB(const QString& tool);
/// Total physical memory in MB (0 when unknown).
qint64 physicalMemoryMB();

class Host {
public:
    virtual ~Host() = default;
    virtual bool    orchestratorLoaded() const = 0;
    virtual QString orchestratorName() const = 0;
    virtual qint64  orchestratorMB() const = 0;
    /// Returns false when the host declined (model in use) — nothing was released.
    virtual bool    unloadOrchestrator() = 0;
    virtual bool    reloadOrchestrator(const QString& name) = 0;
};

struct Decision {
    bool    release = false;           ///< the orchestrator must be unloaded first
    bool    blockedByExternal = false; ///< wanted to release but a non-agent user holds it
    qint64  specialistMB = 0;
    qint64  orchestratorMB = 0;
    qint64  budgetMB = 0;
    QString reason;
};

class Coordinator {
public:
    void setHost(Host* host) { m_host = host; }
    void setPolicy(const MemoryPolicy& p) { m_policy = p; }
    const MemoryPolicy& policy() const { return m_policy; }

    /// Non-agent features that are using the orchestrator (ref-counted).
    void holdExternal() { ++m_externalHolds; }
    void releaseExternal() { if (m_externalHolds > 0) --m_externalHolds; }
    int  externalHolds() const { return m_externalHolds; }

    Decision plan(const QString& tool) const;
    /// Ensure `tool`'s specialist can run: releases the orchestrator when the
    /// plan says so. Returns a one-line note for the transcript ("" = nothing
    /// done). Pair every begin with end().
    QString begin(const QString& tool);
    /// Restore the orchestrator if begin() released it. Safe to call when
    /// nothing was released and after a cancel. Returns false only when a
    /// reload was needed and failed.
    bool end(QString* note = nullptr);

    bool released() const { return m_released; }
    int  swapCount() const { return m_swaps; }
    QJsonObject diagnostics() const;

private:
    Host* m_host = nullptr;
    MemoryPolicy m_policy;
    int m_externalHolds = 0;
    bool m_released = false;
    QString m_releasedName;
    int m_swaps = 0;
    QString m_lastNote;
};

} // namespace AIModelLifecycle

#endif // AIMODELLIFECYCLE_H
