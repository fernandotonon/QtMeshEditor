#ifndef AIVISUALINSPECTION_H
#define AIVISUALINSPECTION_H

// Optional local visual inspection for the AI agent (#1004, epic #1000).
//
// A vision-language model (VLM) answers SEMANTIC questions about an image — a
// FLUX.2 reference ("is the whole subject in frame, on a plain background?")
// or a viewport screenshot ("any obvious render defect?"). Objective facts
// (triangles, UVs, skin coverage) stay in AIAgentVerifier; a VLM is never
// asked for what the application can compute. Everything degrades: with no
// vision model `available()` is false and callers skip the visual step.
//
// The Inspector interface keeps the backend swappable (today the llama.cpp
// mtmd captioner model; a loaded Qwen3-VL orchestrator can implement it
// later) and the prompt/verdict logic pure and unit-tested.

#include "AIAgentVerifier.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <functional>

namespace AIVisualInspection {

/// What a model can do, from its file/display name (no weights are opened).
struct ModelCapabilities {
    bool vision = false;
    bool toolCalling = false;
    int  contextTokens = 0;       ///< typical context, 0 = unknown
    int  estimatedMemoryMB = 0;   ///< 0 = unknown
    QString family;
    QJsonObject toJson() const;
    static ModelCapabilities fromModelName(const QString& name);
};

enum class VisualCheck {
    SubjectVisible,        ///< whole subject inside the frame, not cropped
    PlainBackground,       ///< background suitable for image-to-3D
    PoseSuitable,          ///< neutral / T- or A-pose, limbs separated
    ReferenceSuitability,  ///< all of the above, for a generated reference
    RenderDefects,         ///< holes, stretched textures, inside-out faces
    MaterialMismatch,      ///< materials do not match the requested look
    Composition            ///< scene composition matches the request
};

QString checkId(VisualCheck c);
bool    checkFromId(const QString& id, VisualCheck* out);
QStringList allCheckIds();
/// Compact constrained prompt: the model must answer one JSON object.
QString checkPrompt(VisualCheck c, const QString& context = QString());

struct Outcome {
    VisualCheck   check = VisualCheck::SubjectVisible;
    bool    answered = false;     ///< false = model reply could not be read
    bool    pass = false;
    QStringList issues;
    QString raw;
    QJsonObject toJson() const;
};

/// Reads {"pass": bool, "issues": [..]}; tolerates prose around the JSON and
/// a bare yes/no. `answered` is false for anything else.
Outcome parseOutcome(VisualCheck c, const QString& reply);

class Inspector {
public:
    virtual ~Inspector() = default;
    virtual bool    available() const = 0;
    /// One line for the UI: "Visual inspection: available (…)" / why not.
    virtual QString status() const = 0;
    /// Run `prompt` on the image; empty string = failure.
    virtual QString ask(const QString& imagePath, const QString& prompt) = 0;
};

QVector<Outcome> inspect(Inspector& inspector, const QString& imagePath,
                         const QVector<VisualCheck>& checks, const QString& context = QString());

/// Visual outcomes as a verifier result. A failed check is a RETRYABLE
/// failure (regenerate / re-render) for reference images, a Warning for
/// renders (`blocking` = false): a VLM must not fail a task on its own.
/// Unanswered checks are ignored.
AIAgentVerify::Result toVerifyResult(const QVector<Outcome>& outcomes, bool blocking);

/// The production backend: llama.cpp mtmd with the downloaded caption VLM.
/// `ask` can be injected for tests.
class CaptionerInspector : public Inspector {
public:
    using AskFn = std::function<QString(const QString& imagePath, const QString& prompt)>;
    CaptionerInspector() = default;
    explicit CaptionerInspector(AskFn fn, bool available) : m_ask(std::move(fn)), m_available(available), m_injected(true) {}
    bool    available() const override;
    QString status() const override;
    QString ask(const QString& imagePath, const QString& prompt) override;
private:
    AskFn m_ask;
    bool  m_available = false;
    bool  m_injected = false;
};

} // namespace AIVisualInspection

#endif // AIVISUALINSPECTION_H
