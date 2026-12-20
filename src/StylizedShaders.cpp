#include "StylizedShaders.h"

#include <Ogre.h>
#include <OgreRTShaderSystem.h>
#include <OgreHighLevelGpuProgramManager.h>

#include <QHash>
#include <QDebug>
#include <cmath>

namespace StylizedShaders {

namespace {

constexpr const char* kLookKey = "stylized_look";
constexpr const char* kSourceKey = "stylized_source";
constexpr const char* kValueKeyPrefix = "stylized.";

// ── Program names ───────────────────────────────────────────────────────
constexpr const char* kVp        = "QtMesh/Stylized/VP";
constexpr const char* kOutlineVp = "QtMesh/Stylized/OutlineVP";
constexpr const char* kOutlineFp = "QtMesh/Stylized/OutlineFP";
constexpr const char* kToonFp    = "QtMesh/Stylized/ToonFP";
constexpr const char* kRimFp     = "QtMesh/Stylized/RimFP";
constexpr const char* kMatcapFp  = "QtMesh/Stylized/MatcapFP";
constexpr const char* kHoloFp    = "QtMesh/Stylized/HologramFP";
constexpr const char* kXRayFp    = "QtMesh/Stylized/XRayFP";
constexpr const char* kGoochFp   = "QtMesh/Stylized/GoochFP";
constexpr const char* kFlatFp    = "QtMesh/Stylized/FlatFP";
constexpr const char* kVColFp    = "QtMesh/Stylized/VertexColorFP";

// ── GLSL 150 sources ────────────────────────────────────────────────────
// One shared vertex program feeds every fragment program: view-space
// position/normal, uv0 and the vertex colour. Light DIRECTION drives the
// toon/rim/gooch looks (NPR does not use the light colour); with no scene
// light the fragment programs fall back to a fixed headlight-ish direction.

const char* kVertexSrc = R"GLSL(
ATTR vec4 vertex;
ATTR vec3 normal;
ATTR vec4 colour;
ATTR vec2 uv0;

uniform mat4 worldViewProj;
uniform mat4 worldView;
uniform mat4 normalMatrix;

VARY_OUT vec3 vNormal;
VARY_OUT vec3 vPos;
VARY_OUT vec2 vUv;
VARY_OUT vec4 vColour;

void main()
{
    gl_Position = worldViewProj * vertex;
    vPos = (worldView * vertex).xyz;
    vNormal = mat3(normalMatrix) * normal;
    vUv = uv0;
    vColour = colour;
}
)GLSL";

// Inverted hull with a constant on-screen width in PIXELS: each vertex is
// pushed along its view-space normal DIRECTION in clip space, so the outline
// thickness does not depend on the mesh scale or the camera distance (the
// epic's "outline width is mesh-scale dependent" note).
const char* kOutlineVertexSrc = R"GLSL(
ATTR vec4 vertex;
ATTR vec3 normal;

uniform mat4 worldViewProj;
uniform vec4 viewportSize;   // (w, h, 1/w, 1/h)
uniform mat4 normalMatrix;
uniform float outlineWidth;   // pixels

void main()
{
    vec4 clip = worldViewProj * vertex;
    vec3 nv = mat3(normalMatrix) * normal;
    float l = length(nv.xy);
    vec2 dir = l > 1e-5 ? nv.xy / l : vec2(0.0);
    // pixels -> NDC (2 units across the viewport), scaled by w so the
    // perspective divide leaves a constant on-screen width
    clip.xy += dir * outlineWidth * 2.0 * viewportSize.zw * clip.w;
    gl_Position = clip;
}
)GLSL";

const char* kFragmentHeader = R"GLSL(
VARY_IN vec3 vNormal;
VARY_IN vec3 vPos;
VARY_IN vec2 vUv;
VARY_IN vec4 vColour;

uniform vec4 lightPosView;
uniform float time;
uniform sampler2D diffuseMap;   // the submesh's ORIGINAL diffuse texture (variants only)
uniform float useTexture;       // 1 when diffuseMap is bound
uniform float textureAmount;    // 0 = flat tunable colour, 1 = the texture

vec3 albedo(vec3 base)
{
    if (useTexture > 0.5)
        return mix(base, TEX2D(diffuseMap, vUv).rgb, textureAmount);
    return base;
}

vec3 lightDir()
{
    vec3 L = lightPosView.xyz - vPos * lightPosView.w;
    float d = dot(L, L);
    if (d < 1e-6) return normalize(vec3(0.35, 0.65, 0.67));
    return L * inversesqrt(d);
}

vec3 surfaceNormal()
{
    vec3 N = normalize(vNormal);
    if (!gl_FrontFacing) N = -N;
    return N;
}

vec3 viewDir() { return normalize(-vPos); }
)GLSL";

const char* kOutlineFragmentSrc = R"GLSL(
uniform vec3 outlineColour;
void main() { fragColour = vec4(outlineColour, 1.0); }
)GLSL";

const char* kToonBody = R"GLSL(
uniform vec3 baseColour;
uniform vec3 shadowColour;
uniform float bands;
uniform float highlight;
uniform float softness;

void main()
{
    vec3 N = surfaceNormal();
    vec3 L = lightDir();
    vec3 V = viewDir();

    float b = max(floor(bands + 0.5), 1.0);
    float ndl = dot(N, L) * 0.5 + 0.5;
    float t = 1.0;
    if (b > 1.5) {
        float x = ndl * b;
        float f = floor(x);
        float edge = smoothstep(0.0, max(softness, 0.001), x - f);
        t = clamp(f - 1.0 + edge, 0.0, b - 1.0) / (b - 1.0);
    }
    vec3 base = albedo(baseColour);
    vec3 col = mix(shadowColour * base, base, t);

    if (highlight < 0.999) {
        vec3 H = normalize(L + V);
        float s = smoothstep(highlight - max(softness, 0.001), highlight + max(softness, 0.001), dot(N, H));
        col += vec3(0.35) * s * step(0.001, ndl);
    }
    fragColour = vec4(col, 1.0);
}
)GLSL";

const char* kRimBody = R"GLSL(
uniform vec3 baseColour;
uniform vec3 shadowColour;
uniform vec3 rimColour;
uniform float rimPower;
uniform float rimStrength;

void main()
{
    vec3 N = surfaceNormal();
    vec3 L = lightDir();
    vec3 V = viewDir();
    float lit = dot(N, L) * 0.5 + 0.5;
    vec3 col = albedo(baseColour) * mix(shadowColour, vec3(1.0), lit);
    float rim = pow(1.0 - clamp(dot(N, V), 0.0, 1.0), max(rimPower, 0.1));
    col += rimColour * rim * rimStrength;
    fragColour = vec4(col, 1.0);
}
)GLSL";

// Procedural matcap: the shading is a function of the VIEW-SPACE normal only
// (what a sphere-map texture encodes), evaluated analytically so no texture
// asset has to ship. It ignores scene lights by definition.
const char* kMatcapBody = R"GLSL(
uniform vec3 baseColour;
uniform vec3 shadowColour;
uniform float highlight;
uniform float shininess;

void main()
{
    vec3 N = surfaceNormal();
    vec3 L0 = normalize(vec3(-0.35, 0.55, 0.75));
    float d = dot(N, L0) * 0.5 + 0.5;
    vec3 base = albedo(baseColour);
    vec3 col = mix(shadowColour, base, smoothstep(0.0, 1.0, d));
    vec3 H = normalize(L0 + vec3(0.0, 0.0, 1.0));
    col += vec3(1.0) * pow(max(dot(N, H), 0.0), max(shininess, 1.0)) * highlight;
    // soft bounce light from below so the dark side is not a flat disc
    col += base * 0.18 * pow(clamp(-N.y, 0.0, 1.0), 2.0);
    fragColour = vec4(col, 1.0);
}
)GLSL";

const char* kHologramBody = R"GLSL(
uniform vec3 holoColour;
uniform float scanlines;
uniform float scanStrength;
uniform float fresnelPower;
uniform float flicker;
uniform float opacity;

void main()
{
    vec3 N = surfaceNormal();
    vec3 V = viewDir();
    float fres = pow(1.0 - clamp(abs(dot(N, V)), 0.0, 1.0), max(fresnelPower, 0.1));
    float scan = 0.5 + 0.5 * sin(gl_FragCoord.y / 100.0 * scanlines * 6.2831853 + time * 5.0);
    float flick = 1.0 - flicker * (0.5 + 0.5 * sin(time * 37.0) * sin(time * 11.0));
    float a = (0.2 + fres * 1.1 + scan * scanStrength * 0.45) * opacity * flick;
    fragColour = vec4(holoColour * clamp(a, 0.0, 1.0) * 1.4, 1.0);   // additive blend
}
)GLSL";

const char* kXRayBody = R"GLSL(
uniform vec3 xrayColour;
uniform float power;
uniform float opacity;

void main()
{
    vec3 N = surfaceNormal();
    vec3 V = viewDir();
    float fres = pow(1.0 - clamp(abs(dot(N, V)), 0.0, 1.0), max(power, 0.1));
    float a = clamp((0.06 + fres) * opacity, 0.0, 1.0);
    fragColour = vec4(xrayColour * a, 1.0);                           // additive blend
}
)GLSL";

const char* kGoochBody = R"GLSL(
uniform vec3 baseColour;
uniform vec3 coolColour;
uniform vec3 warmColour;
uniform float edgeDarken;

void main()
{
    vec3 N = surfaceNormal();
    vec3 L = lightDir();
    vec3 V = viewDir();
    float t = dot(N, L) * 0.5 + 0.5;
    vec3 sc = albedo(baseColour);
    vec3 kCool = coolColour + 0.25 * sc;
    vec3 kWarm = warmColour + 0.5 * sc;
    vec3 col = mix(kCool, kWarm, t);
    vec3 R = reflect(-L, N);
    col = mix(col, vec3(1.0), pow(max(dot(R, V), 0.0), 32.0));
    float facing = clamp(dot(N, V), 0.0, 1.0);
    col *= mix(1.0, smoothstep(0.05, 0.45, facing), edgeDarken);
    fragColour = vec4(col, 1.0);
}
)GLSL";

// Faceted shading: the face normal comes from screen-space derivatives of the
// view-space position, so it works on any mesh (smooth-normal or not).
const char* kFlatBody = R"GLSL(
uniform vec3 baseColour;
uniform float ambientAmount;

void main()
{
    vec3 N = normalize(cross(dFdx(vPos), dFdy(vPos)));
    if (dot(N, -vPos) < 0.0) N = -N;
    // wrap lighting (half-lambert) so facets turned away from the key light
    // stay readable instead of collapsing to the ambient floor
    float d = dot(N, lightDir()) * 0.5 + 0.5;
    fragColour = vec4(albedo(baseColour) * (ambientAmount + (1.0 - ambientAmount) * d), 1.0);
}
)GLSL";

// A mesh without a colour attribute reads (0,0,0): treated as "unpainted" and
// shown neutral grey so the preset is usable on any mesh.
const char* kVertexColorBody = R"GLSL(
uniform float shadeAmount;

void main()
{
    vec3 c = vColour.rgb;
    if (c.r + c.g + c.b <= 0.0) c = vec3(0.7);
    vec3 N = surfaceNormal();
    float lit = dot(N, lightDir()) * 0.5 + 0.5;
    fragColour = vec4(c * (1.0 - shadeAmount + shadeAmount * lit), 1.0);
}
)GLSL";

// The viewport's GL context is GLSL 1.20 on macOS (legacy compatibility
// profile — `#version 150` is rejected there, in the GUI and headless) and
// 1.50+ on Linux/Windows. The sources are written once with ATTR / VARY_*
// macros and a preamble picks the dialect the render system supports.
QString preamble(bool glsl150, bool vertex)
{
    if (glsl150)
        return QStringLiteral("#version 150\n#define ATTR in\n#define VARY_OUT out\n#define VARY_IN in\n#define TEX2D texture\n")
               + (vertex ? QString() : QStringLiteral("out vec4 fragColour;\n"));
    return QStringLiteral("#version 120\n#define ATTR attribute\n#define VARY_OUT varying\n#define VARY_IN varying\n#define TEX2D texture2D\n")
           + (vertex ? QString() : QStringLiteral("#define fragColour gl_FragColor\n"));
}

struct ProgramSource {
    const char* name;
    bool vertex;
    QString source;
};

QString fragment(const char* body)
{
    return QString::fromLatin1(kFragmentHeader) + QString::fromLatin1(body);
}

const QVector<ProgramSource>& programSources()
{
    static const QVector<ProgramSource> kSources = {
        {kVp,        true,  QString::fromLatin1(kVertexSrc)},
        {kOutlineVp, true,  QString::fromLatin1(kOutlineVertexSrc)},
        {kOutlineFp, false, QString::fromLatin1(kOutlineFragmentSrc)},
        {kToonFp,    false, fragment(kToonBody)},
        {kRimFp,     false, fragment(kRimBody)},
        {kMatcapFp,  false, fragment(kMatcapBody)},
        {kHoloFp,    false, fragment(kHologramBody)},
        {kXRayFp,    false, fragment(kXRayBody)},
        {kGoochFp,   false, fragment(kGoochBody)},
        {kFlatFp,    false, fragment(kFlatBody)},
        {kVColFp,    false, fragment(kVertexColorBody)},
    };
    return kSources;
}

// ── Catalogue ───────────────────────────────────────────────────────────

struct LookInfo {
    Look look;
    const char* name;
    const char* description;
};

const QVector<LookInfo>& lookInfos()
{
    static const QVector<LookInfo> kInfos = {
        {Look::Toon,        "Toon",
         "Cel shading: quantized light bands with a stepped specular highlight."},
        {Look::ToonOutline, "Toon + Outline",
         "Cel shading plus a constant-width inverted-hull outline."},
        {Look::Outline,     "Outline",
         "Flat ink colour with a constant-width inverted-hull outline."},
        {Look::RimLight,    "Rim Light",
         "Soft diffuse shading with a Fresnel rim glow."},
        {Look::Matcap,      "Matcap",
         "Material-capture look: shading from the view-space normal only."},
        {Look::Hologram,    "Hologram",
         "Additive Fresnel hologram with scrolling scanlines and flicker."},
        {Look::XRay,        "X-Ray",
         "Translucent additive x-ray: bright silhouette edges, see-through core."},
        {Look::Gooch,       "Gooch",
         "Warm-to-cool technical illustration shading."},
        {Look::FlatShaded,  "Flat Shaded",
         "Faceted shading from true face normals (derivative based)."},
        {Look::VertexColor, "Vertex Color",
         "Displays the mesh's vertex colours with light shading."},
    };
    return kInfos;
}

Tunable colourT(const char* key, const char* label, float r, float g, float b)
{
    Tunable t;
    t.key = QLatin1String(key);
    t.label = QLatin1String(label);
    t.isColour = true;
    t.def = {{r, g, b}};
    t.minValue = 0.f;
    t.maxValue = 1.f;
    return t;
}

Tunable floatT(const char* key, const char* label, float def, float lo, float hi)
{
    Tunable t;
    t.key = QLatin1String(key);
    t.label = QLatin1String(label);
    t.isColour = false;
    t.def = {{def, 0.f, 0.f}};
    t.minValue = lo;
    t.maxValue = hi;
    return t;
}

QVector<Tunable> outlineTunables()
{
    return {colourT("outlineColour", "Outline colour", 0.04f, 0.04f, 0.06f),
            floatT("outlineWidth", "Outline width (px)", 2.0f, 0.0f, 16.0f)};
}

struct Hidden {
    const char* key;
    bool isColour;
    std::array<float, 3> v;
};

// Constants a look needs that the user does not tune (they pin the shared
// fragment program into the right mode).
QVector<Hidden> hiddenFor(Look look)
{
    switch (look) {
    case Look::Outline:
        return {{"bands", false, {{1.f, 0.f, 0.f}}},
                {"highlight", false, {{1.f, 0.f, 0.f}}},
                {"softness", false, {{0.02f, 0.f, 0.f}}},
                {"shadowColour", true, {{1.f, 1.f, 1.f}}}};
    default:
        return {};
    }
}

Ogre::ColourValue toColour(const std::array<float, 3>& v)
{
    return Ogre::ColourValue(v[0], v[1], v[2], 1.f);
}

const char* fragmentProgramFor(Look look)
{
    switch (look) {
    case Look::Toon:
    case Look::ToonOutline:
    case Look::Outline:      return kToonFp;
    case Look::RimLight:     return kRimFp;
    case Look::Matcap:       return kMatcapFp;
    case Look::Hologram:     return kHoloFp;
    case Look::XRay:         return kXRayFp;
    case Look::Gooch:        return kGoochFp;
    case Look::FlatShaded:   return kFlatFp;
    case Look::VertexColor:  return kVColFp;
    }
    return kToonFp;
}

bool hasOutlinePass(Look look)
{
    return look == Look::ToonOutline || look == Look::Outline;
}

bool isAdditive(Look look)
{
    return look == Look::Hologram || look == Look::XRay;
}

QString valueKey(const QString& key)
{
    return QLatin1String(kValueKeyPrefix) + key;
}

} // namespace

// ── Public catalogue ────────────────────────────────────────────────────

QStringList presetNames()
{
    QStringList out;
    for (const LookInfo& i : lookInfos()) out << QLatin1String(i.name);
    return out;
}

bool lookForName(const QString& name, Look* out)
{
    for (const LookInfo& i : lookInfos()) {
        if (name == QLatin1String(i.name)) {
            if (out) *out = i.look;
            return true;
        }
    }
    return false;
}

bool isStylizedPreset(const QString& name)
{
    return lookForName(name, nullptr);
}

QString nameForLook(Look look)
{
    for (const LookInfo& i : lookInfos())
        if (i.look == look) return QLatin1String(i.name);
    return {};
}

QString descriptionForLook(Look look)
{
    for (const LookInfo& i : lookInfos())
        if (i.look == look) return QLatin1String(i.description);
    return {};
}

QVector<Tunable> tunablesFor(Look look)
{
    QVector<Tunable> t;
    switch (look) {
    case Look::Toon:
    case Look::ToonOutline:
        t = {colourT("baseColour", "Base colour", 0.85f, 0.45f, 0.25f),
             colourT("shadowColour", "Shadow tint", 0.45f, 0.40f, 0.62f),
             floatT("bands", "Light bands", 3.f, 1.f, 8.f),
             floatT("softness", "Band softness", 0.02f, 0.001f, 0.5f),
             floatT("highlight", "Highlight (1 = off)", 0.96f, 0.8f, 1.f),
             floatT("textureAmount", "Texture amount", 1.f, 0.f, 1.f)};
        if (look == Look::ToonOutline) t += outlineTunables();
        break;
    case Look::Outline:
        t = {colourT("baseColour", "Ink fill colour", 0.92f, 0.90f, 0.84f),
             floatT("textureAmount", "Texture amount", 1.f, 0.f, 1.f)};
        t += outlineTunables();
        break;
    case Look::RimLight:
        t = {colourT("baseColour", "Base colour", 0.55f, 0.60f, 0.75f),
             colourT("shadowColour", "Shadow tint", 0.25f, 0.25f, 0.35f),
             colourT("rimColour", "Rim colour", 0.55f, 0.85f, 1.0f),
             floatT("rimPower", "Rim falloff", 3.0f, 0.5f, 8.f),
             floatT("rimStrength", "Rim strength", 1.0f, 0.f, 3.f),
             floatT("textureAmount", "Texture amount", 1.f, 0.f, 1.f)};
        break;
    case Look::Matcap:
        t = {colourT("baseColour", "Light colour", 0.88f, 0.78f, 0.70f),
             colourT("shadowColour", "Shadow colour", 0.18f, 0.14f, 0.16f),
             floatT("highlight", "Highlight", 0.6f, 0.f, 2.f),
             floatT("shininess", "Shininess", 40.f, 2.f, 200.f),
             floatT("textureAmount", "Texture amount", 1.f, 0.f, 1.f)};
        break;
    case Look::Hologram:
        t = {colourT("holoColour", "Hologram colour", 0.20f, 0.90f, 1.0f),
             floatT("scanlines", "Scanline density", 14.f, 1.f, 100.f),
             floatT("scanStrength", "Scanline strength", 0.6f, 0.f, 1.f),
             floatT("fresnelPower", "Edge falloff", 2.0f, 0.5f, 8.f),
             floatT("flicker", "Flicker", 0.12f, 0.f, 1.f),
             floatT("opacity", "Opacity", 0.9f, 0.f, 2.f)};
        break;
    case Look::XRay:
        t = {colourT("xrayColour", "X-ray colour", 0.45f, 0.80f, 1.0f),
             floatT("power", "Edge falloff", 1.6f, 0.5f, 8.f),
             floatT("opacity", "Opacity", 1.2f, 0.f, 3.f)};
        break;
    case Look::Gooch:
        t = {colourT("baseColour", "Surface colour", 0.75f, 0.65f, 0.55f),
             colourT("coolColour", "Cool tone", 0.0f, 0.0f, 0.55f),
             colourT("warmColour", "Warm tone", 0.6f, 0.6f, 0.0f),
             floatT("edgeDarken", "Edge darkening", 0.5f, 0.f, 1.f),
             floatT("textureAmount", "Texture amount", 1.f, 0.f, 1.f)};
        break;
    case Look::FlatShaded:
        t = {colourT("baseColour", "Base colour", 0.78f, 0.78f, 0.80f),
             floatT("ambientAmount", "Ambient", 0.25f, 0.f, 1.f),
             floatT("textureAmount", "Texture amount", 1.f, 0.f, 1.f)};
        break;
    case Look::VertexColor:
        t = {floatT("shadeAmount", "Shading", 0.35f, 0.f, 1.f)};
        break;
    }
    return t;
}

float clampTunable(const Tunable& t, float v)
{
    if (!std::isfinite(v)) return t.isColour ? 0.f : t.def[0];
    return std::fmin(std::fmax(v, t.minValue), t.maxValue);
}

Swatch swatchFor(Look look)
{
    const QVector<Tunable> t = tunablesFor(look);
    auto colourOf = [&](const char* key, std::array<float, 3> fallback) {
        for (const Tunable& x : t)
            if (x.isColour && x.key == QLatin1String(key)) return x.def;
        return fallback;
    };
    Swatch s{{{0.7f, 0.7f, 0.7f}}, {{0.2f, 0.2f, 0.25f}}, {{1.f, 1.f, 1.f}}};
    switch (look) {
    case Look::Toon:
    case Look::ToonOutline:
        s.base = colourOf("baseColour", s.base);
        s.shade = colourOf("shadowColour", s.shade);
        s.accent = colourOf("outlineColour", {{0.04f, 0.04f, 0.06f}});
        break;
    case Look::Outline:
        s.base = colourOf("baseColour", s.base);
        s.shade = s.base;
        s.accent = colourOf("outlineColour", s.shade);
        break;
    case Look::RimLight:
        s.base = colourOf("baseColour", s.base);
        s.shade = colourOf("shadowColour", s.shade);
        s.accent = colourOf("rimColour", s.accent);
        break;
    case Look::Matcap:
        s.base = colourOf("baseColour", s.base);
        s.shade = colourOf("shadowColour", s.shade);
        break;
    case Look::Hologram:
        s.base = colourOf("holoColour", s.base);
        s.shade = {{0.02f, 0.08f, 0.10f}};
        s.accent = {{0.8f, 1.f, 1.f}};
        break;
    case Look::XRay:
        s.base = colourOf("xrayColour", s.base);
        s.shade = {{0.02f, 0.05f, 0.08f}};
        s.accent = {{0.9f, 1.f, 1.f}};
        break;
    case Look::Gooch:
        s.base = colourOf("warmColour", s.base);
        s.shade = colourOf("coolColour", s.shade);
        s.accent = {{1.f, 1.f, 1.f}};
        break;
    case Look::FlatShaded:
        s.base = colourOf("baseColour", s.base);
        s.shade = {{0.3f, 0.3f, 0.34f}};
        break;
    case Look::VertexColor:
        s.base = {{0.9f, 0.3f, 0.3f}};
        s.shade = {{0.2f, 0.4f, 0.9f}};
        s.accent = {{0.3f, 0.85f, 0.4f}};
        break;
    }
    return s;
}

// ── Ogre side ───────────────────────────────────────────────────────────

QStringList programNames()
{
    QStringList out;
    for (const ProgramSource& p : programSources()) out << QLatin1String(p.name);
    return out;
}

bool ensurePrograms(QString* error)
{
    auto* mgr = Ogre::HighLevelGpuProgramManager::getSingletonPtr();
    if (!mgr) {
        if (error) *error = QStringLiteral("GPU program manager not available");
        return false;
    }
    // Pick the GLSL dialect the active render system compiles.
    bool glsl150 = false;
    if (auto* rs = Ogre::Root::getSingletonPtr() ? Ogre::Root::getSingleton().getRenderSystem() : nullptr) {
        const auto* caps = rs->getCapabilities();
        glsl150 = caps->isShaderProfileSupported("glsl150");
        if (!glsl150 && !caps->isShaderProfileSupported("glsl120")) {
            if (error) *error = QStringLiteral("the render system supports neither GLSL 1.20 nor 1.50");
            return false;
        }
    }
    try {
        for (const ProgramSource& p : programSources()) {
            const std::string name = p.name;
            Ogre::HighLevelGpuProgramPtr prog = mgr->getByName(name);
            if (!prog) {
                prog = mgr->createProgram(
                    name, Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME, "glsl",
                    p.vertex ? Ogre::GPT_VERTEX_PROGRAM : Ogre::GPT_FRAGMENT_PROGRAM);
                prog->setSource((preamble(glsl150, p.vertex) + p.source).toStdString());
            }
            prog->load();
            if (prog->hasCompileError() || !prog->isSupported()) {
                if (error)
                    *error = QStringLiteral("GLSL program '%1' failed to compile or is "
                                            "unsupported by this render system (see the Ogre log)")
                                 .arg(QLatin1String(p.name));
                return false;
            }
        }
    } catch (const Ogre::Exception& e) {
        if (error) *error = QString::fromStdString(e.getDescription());
        return false;
    }
    return true;
}

namespace {

// Apply one named constant to a parameter set (missing uniforms — optimised
// out by the GLSL compiler — are ignored by setIgnoreMissingParams).
void setConstant(const Ogre::GpuProgramParametersPtr& params, const QString& key,
                 bool isColour, const std::array<float, 3>& v)
{
    if (!params) return;
    params->setIgnoreMissingParams(true);
    const std::string k = key.toStdString();
    if (isColour)
        params->setNamedConstant(k, Ogre::Vector3(v[0], v[1], v[2]));
    else
        params->setNamedConstant(k, static_cast<Ogre::Real>(v[0]));
}

void applyToPass(Ogre::Pass* pass, const QString& key, bool isColour,
                 const std::array<float, 3>& v)
{
    if (pass->hasVertexProgram())
        setConstant(pass->getVertexProgramParameters(), key, isColour, v);
    if (pass->hasFragmentProgram())
        setConstant(pass->getFragmentProgramParameters(), key, isColour, v);
}

void storeValue(Ogre::Pass* pass, const QString& key, const std::array<float, 3>& v)
{
    pass->getUserObjectBindings().setUserAny(
        valueKey(key).toStdString(), Ogre::Any(Ogre::Vector3(v[0], v[1], v[2])));
}

void addAutoConstants(const Ogre::GpuProgramParametersPtr& vp, const Ogre::GpuProgramParametersPtr& fp,
                      bool outline)
{
    using P = Ogre::GpuProgramParameters;
    vp->setIgnoreMissingParams(true);
    vp->setNamedAutoConstant("worldViewProj", P::ACT_WORLDVIEWPROJ_MATRIX);
    vp->setNamedAutoConstant("normalMatrix", P::ACT_INVERSE_TRANSPOSE_WORLDVIEW_MATRIX);
    if (outline) {
        vp->setNamedAutoConstant("viewportSize", P::ACT_VIEWPORT_SIZE);
    } else {
        vp->setNamedAutoConstant("worldView", P::ACT_WORLDVIEW_MATRIX);
    }
    fp->setIgnoreMissingParams(true);
    fp->setNamedAutoConstant("lightPosView", P::ACT_LIGHT_POSITION_VIEW_SPACE, 0);
    fp->setNamedAutoConstant("time", P::ACT_TIME, 1.0f);
}

Ogre::Pass* addProgramPass(Ogre::Technique* tech, Look look, bool outline)
{
    Ogre::Pass* pass = tech->createPass();
    pass->setVertexProgram(outline ? kOutlineVp : kVp);
    pass->setFragmentProgram(outline ? kOutlineFp : fragmentProgramFor(look));
    addAutoConstants(pass->getVertexProgramParameters(), pass->getFragmentProgramParameters(),
                     outline);
    if (outline) {
        // Back faces only: the hull shows around the silhouette of the base pass.
        pass->setCullingMode(Ogre::CULL_ANTICLOCKWISE);
        pass->setLightingEnabled(false);
        // a little behind the base surface so the hull only shows past the
        // silhouette (and through thin gaps), not as z-fighting patches
        pass->setDepthBias(2.0f, 2.0f);
    } else if (isAdditive(look)) {
        pass->setSceneBlending(Ogre::SBT_ADD);
        pass->setDepthWriteEnabled(false);
        pass->setCullingMode(Ogre::CULL_NONE);
        pass->setLightingEnabled(false);
    }
    return pass;
}

void buildTechnique(Ogre::Technique* tech, Look look)
{
    addProgramPass(tech, look, false);
    if (hasOutlinePass(look))
        addProgramPass(tech, look, true);
}

void applyDefaults(Ogre::Technique* tech, Look look)
{
    for (const Hidden& h : hiddenFor(look))
        for (unsigned i = 0; i < tech->getNumPasses(); ++i)
            applyToPass(tech->getPass(static_cast<unsigned short>(i)),
                        QLatin1String(h.key), h.isColour, h.v);
    for (const Tunable& t : tunablesFor(look)) {
        for (unsigned i = 0; i < tech->getNumPasses(); ++i) {
            Ogre::Pass* p = tech->getPass(static_cast<unsigned short>(i));
            applyToPass(p, t.key, t.isColour, t.def);
            storeValue(p, t.key, t.def);
        }
    }
}

void buildFallback(Ogre::MaterialPtr& mat, Look look)
{
    mat->removeAllTechniques();
    Ogre::Technique* tech = mat->createTechnique();
    Ogre::Pass* pass = tech->createPass();
    const Swatch sw = swatchFor(look);
    pass->setLightingEnabled(!isAdditive(look));
    pass->setDiffuse(toColour(sw.base));
    pass->setAmbient(toColour(sw.base) * 0.4f);
    if (isAdditive(look)) {
        pass->setSceneBlending(Ogre::SBT_TRANSPARENT_ALPHA);
        pass->setDepthWriteEnabled(false);
        pass->setDiffuse(Ogre::ColourValue(sw.base[0], sw.base[1], sw.base[2], 0.45f));
    }
}

} // namespace

bool buildMaterial(Ogre::MaterialPtr& mat, Look look, QString* error)
{
    if (!mat) return false;
    QString err;
    if (!ensurePrograms(&err)) {
        qWarning() << "Stylized shader programs unavailable:" << err;
        if (error) *error = err;
        buildFallback(mat, look);
        mat->compile(false);
        return false;
    }

    try {
        mat->removeAllTechniques();
        // Default-scheme technique (non-RTSS viewports, CLI export paths) ...
        Ogre::Technique* def = mat->createTechnique();
        buildTechnique(def, look);
        applyDefaults(def, look);
        // ... and a copy tagged with the RTSS scheme: the viewport renders in
        // MSN_SHADERGEN, and a technique already present for that scheme is
        // used as-is, so RTSS never tries to regenerate (and clobber) our
        // programs.
        Ogre::Technique* rtss = mat->createTechnique();
        rtss->setSchemeName(Ogre::MSN_SHADERGEN);
        buildTechnique(rtss, look);
        applyDefaults(rtss, look);

        // Export-friendly fixed-function values (sidecar .material / glTF
        // export read the pass colours, and a black diffuse would export dark).
        const Swatch sw = swatchFor(look);
        for (Ogre::Technique* t : {def, rtss}) {
            Ogre::Pass* p0 = t->getPass(0);
            p0->setDiffuse(toColour(sw.base));
            p0->setAmbient(toColour(sw.base) * 0.4f);
        }
        def->getPass(0)->getUserObjectBindings().setUserAny(
            kLookKey, Ogre::Any(Ogre::String(nameForLook(look).toStdString())));

        mat->compile(/*autoManageTextureUnits=*/false);
        return true;
    } catch (const Ogre::Exception& e) {
        const QString msg = QString::fromStdString(e.getDescription());
        qWarning() << "Stylized material build failed:" << msg;
        if (error) *error = msg;
        buildFallback(mat, look);
        mat->compile(false);
        return false;
    }
}

bool setBaseTexture(Ogre::Material* mat, const Ogre::TexturePtr& tex, const QString& texName)
{
    if (!mat || (!tex && texName.isEmpty())) return false;
    try {
        for (unsigned ti = 0; ti < mat->getNumTechniques(); ++ti) {
            Ogre::Technique* tech = mat->getTechnique(static_cast<unsigned short>(ti));
            if (tech->getNumPasses() == 0) continue;
            Ogre::Pass* pass = tech->getPass(0);
            while (pass->getNumTextureUnitStates() > 0) pass->removeTextureUnitState(0);
            Ogre::TextureUnitState* tus = pass->createTextureUnitState();
            tus->setName("diffuse_map");
            if (tex) tus->_setTexturePtr(tex);
            else tus->setTextureName(texName.toStdString());
            Ogre::RTShader::ShaderGenerator::_markNonFFP(tus);   // RTSS must not fold it in
            if (pass->hasFragmentProgram()) {
                auto fp = pass->getFragmentProgramParameters();
                fp->setIgnoreMissingParams(true);
                fp->setNamedConstant("diffuseMap", 0);
                fp->setNamedConstant("useTexture", 1.0f);
            }
        }
    } catch (const Ogre::Exception&) {
        return false;
    }
    return true;
}

void setSourceMaterial(Ogre::Material* mat, const QString& sourceName)
{
    if (!mat || mat->getNumTechniques() == 0 || mat->getTechnique(0)->getNumPasses() == 0) return;
    mat->getTechnique(0)->getPass(0)->getUserObjectBindings().setUserAny(
        kSourceKey, Ogre::Any(Ogre::String(sourceName.toStdString())));
}

QString sourceMaterialOf(const Ogre::Material* mat)
{
    if (!mat || mat->getNumTechniques() == 0 || mat->getTechnique(0)->getNumPasses() == 0) return {};
    const auto& b = mat->getTechnique(0)->getPass(0)->getUserObjectBindings();
    const Ogre::Any& a = b.getUserAny(kSourceKey);
    return a.has_value() ? QString::fromStdString(Ogre::any_cast<Ogre::String>(a)) : QString();
}

namespace {
// Read a tunable's value back from a pass's GPU parameters (script-loaded materials).
bool readConstant(Ogre::Pass* pass, const Tunable& t, std::array<float, 3>* out)
{
    for (int stage = 0; stage < 2; ++stage) {
        const bool vertex = stage == 0;
        if (vertex ? !pass->hasVertexProgram() : !pass->hasFragmentProgram()) continue;
        auto params = vertex ? pass->getVertexProgramParameters()
                             : pass->getFragmentProgramParameters();
        if (!params || !params->hasNamedParameters()) continue;
        const auto* def = params->_findNamedConstantDefinition(t.key.toStdString(), false);
        if (!def) continue;
        const float* f = params->getFloatPointer(def->physicalIndex);
        (*out)[0] = f[0];
        if (t.isColour) { (*out)[1] = f[1]; (*out)[2] = f[2]; }
        return true;
    }
    return false;
}
} // namespace

bool adoptLoadedMaterial(Ogre::Material* mat)
{
    if (!mat || mat->getNumTechniques() == 0 || mat->getTechnique(0)->getNumPasses() == 0)
        return false;
    const QString name = QString::fromStdString(mat->getName());
    if (!name.startsWith(QStringLiteral("Preset/"))) return false;
    const QStringList parts = name.mid(7).split(QLatin1Char('/'));
    Look look;
    if (parts.isEmpty() || !lookForName(parts.first(), &look)) return false;
    Ogre::Pass* p0 = mat->getTechnique(0)->getPass(0);
    const std::string fp = p0->hasFragmentProgram() ? p0->getFragmentProgramName() : "";
    if (fp.rfind("QtMesh/Stylized/", 0) != 0) return false;   // plain fallback: leave untagged
    for (unsigned ti = 0; ti < mat->getNumTechniques(); ++ti) {
        Ogre::Technique* tech = mat->getTechnique(static_cast<unsigned short>(ti));
        for (unsigned pi = 0; pi < tech->getNumPasses(); ++pi) {
            Ogre::Pass* p = tech->getPass(static_cast<unsigned short>(pi));
            for (const Tunable& t : tunablesFor(look)) {
                std::array<float, 3> v = t.def;
                if (readConstant(p, t, &v)) storeValue(p, t.key, v);
            }
        }
    }
    p0->getUserObjectBindings().setUserAny(
        kLookKey, Ogre::Any(Ogre::String(nameForLook(look).toStdString())));
    if (parts.size() > 1)
        setSourceMaterial(mat, name.mid(7 + parts.first().size() + 1));
    return true;
}

int adoptAllLoadedMaterials()
{
    auto* mgr = Ogre::MaterialManager::getSingletonPtr();
    if (!mgr) return 0;
    int n = 0;
    for (auto& kv : mgr->getResourceIterator()) {
        auto* m = static_cast<Ogre::Material*>(kv.second.get());
        if (m->getName().rfind("Preset/", 0) == 0 && adoptLoadedMaterial(m)) ++n;
    }
    return n;
}

bool lookOfMaterial(const Ogre::Material* mat, Look* out)
{
    if (!mat || mat->getNumTechniques() == 0 || mat->getTechnique(0)->getNumPasses() == 0)
        return false;
    const auto& bindings = mat->getTechnique(0)->getPass(0)->getUserObjectBindings();
    if (!bindings.getUserAny(kLookKey).has_value()) return false;
    const QString name = QString::fromStdString(
        Ogre::any_cast<Ogre::String>(bindings.getUserAny(kLookKey)));
    return lookForName(name, out);
}

bool setTunable(Ogre::Material* mat, Look look, const QString& key,
                const std::array<float, 3>& v)
{
    if (!mat) return false;
    for (const Tunable& t : tunablesFor(look)) {
        if (t.key != key) continue;
        std::array<float, 3> c = v;
        if (t.isColour) {
            for (float& f : c) f = clampTunable(t, f);
        } else {
            c[0] = clampTunable(t, v[0]);
        }
        try {
            // The main colour tunable also drives the export-friendly fixed-function
            // diffuse (glTF/FBX export reads pass colours), so exports follow edits.
            const bool mainColour = t.isColour && (t.key == QLatin1String("baseColour")
                                                   || t.key == QLatin1String("holoColour")
                                                   || t.key == QLatin1String("xrayColour"));
            for (unsigned ti = 0; ti < mat->getNumTechniques(); ++ti) {
                Ogre::Technique* tech = mat->getTechnique(static_cast<unsigned short>(ti));
                for (unsigned pi = 0; pi < tech->getNumPasses(); ++pi) {
                    Ogre::Pass* p = tech->getPass(static_cast<unsigned short>(pi));
                    applyToPass(p, t.key, t.isColour, c);
                    storeValue(p, t.key, c);
                    if (mainColour && pi == 0) {
                        p->setDiffuse(toColour(c));
                        p->setAmbient(toColour(c) * 0.4f);
                    }
                }
            }
        } catch (const Ogre::Exception&) {
            return false;
        }
        return true;
    }
    return false;
}

bool getTunable(const Ogre::Material* mat, Look look, const QString& key,
                std::array<float, 3>* out)
{
    for (const Tunable& t : tunablesFor(look)) {
        if (t.key != key) continue;
        std::array<float, 3> v = t.def;
        if (mat && mat->getNumTechniques() > 0 && mat->getTechnique(0)->getNumPasses() > 0) {
            // The outline tunables live on the outline pass, the rest on pass 0;
            // every pass is written on set, so pass 0 is always authoritative.
            const auto& b = mat->getTechnique(0)->getPass(0)->getUserObjectBindings();
            const std::string vk = valueKey(key).toStdString();
            if (b.getUserAny(vk).has_value()) {
                const Ogre::Vector3 s = Ogre::any_cast<Ogre::Vector3>(b.getUserAny(vk));
                v = {{s.x, s.y, s.z}};
            }
        }
        if (out) *out = v;
        return true;
    }
    return false;
}

} // namespace StylizedShaders
