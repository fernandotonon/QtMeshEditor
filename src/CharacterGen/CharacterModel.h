#ifndef CHARACTERGEN_CHARACTERMODEL_H
#define CHARACTERGEN_CHARACTERMODEL_H

// Character generator (pure data, no Ogre): an MHR body (Apache-2.0) with an ICT-FaceKit head (MIT) attached as separate
// parts, built as a `Dna::Rig` so the existing DNA scene importer turns it into a skinned entity with morph targets.
//
//   * body  : mean shape + 45 identity shape vectors; MHR's own skeleton, UVs and skin weights; the MHR head is removed at
//             the neck.
//   * head  : ICT neutral + 100 PCA identity modes (face variety); the 51 ARKit expression shapes become morph targets.
//             Split into material groups (skin / mouth / teeth / sclera / iris / lashes). Rigidly skinned to the head joint,
//             with the neck rows taking the nearest body vertex's weights so the seam deforms with the body.
//
// The two are separate meshes on purpose (a swappable head; no neck weld). Everything here is deterministic and unit-testable
// against a synthetic asset set.

#include "../DNA/DnaReader.h"
#include "QmcBundle.h"
#include "HairFitting.h"
#include "ProceduralHair.h"

#include <QImage>
#include <QString>
#include <QStringList>

#include <array>
#include <cstdint>
#include <vector>

namespace CharacterGen {

struct IctPart {
    QString name;
    int v0 = 0, v1 = -1;   ///< vertex index range (inclusive)
    int p0 = 0, p1 = -1;   ///< polygon index range (inclusive)
};

/// One hairstyle of the optional hair bundle (MakeHuman CC0 hair, converted by scripts/build-hair-assets.py): every vertex is bound
/// to a triangle of the MHR body (barycentric weights + an offset in the triangle's frame: first edge, bitangent, normal; cm), so the
/// style follows the shaped body, plus the card polygons / UVs and the diffuse texture (PNG with alpha).
struct HairStyle {
    QString name;
    std::vector<int32_t> tri;       ///< N*3 MHR vertex indices
    std::vector<float> bary;        ///< N*3
    std::vector<float> offset;      ///< N*3, cm
    std::vector<float> uv;          ///< M*2
    std::vector<int32_t> polySize;
    std::vector<int32_t> polyVertex;   ///< concatenated corner vertex indices
    std::vector<int32_t> polyUv;       ///< concatenated corner uv indices
    QByteArray texturePng;
};

/// Everything read from the two bundles.
struct Assets {
    // MHR body
    int mhrVertices = 0;
    int mhrShapes = 0;
    std::vector<float> mhrBase;              ///< V*3, cm
    std::vector<float> mhrShapeVectors;      ///< S*V*3, cm
    std::vector<int32_t> mhrFaces;           ///< F*3 position indices
    std::vector<int32_t> mhrTexFaces;        ///< F*3 texcoord indices
    std::vector<float> mhrTexcoords;         ///< T*2
    std::vector<int32_t> jointParents;
    std::vector<float> jointOffsets;         ///< J*3, cm, parent-relative at the zero pose
    std::vector<float> jointPrerot;          ///< J*4 (x,y,z,w), parent-relative at the zero pose
    QStringList jointNames;
    std::vector<int32_t> skinCount;          ///< per vertex
    std::vector<int32_t> skinJoint;          ///< concatenated, vertex order
    std::vector<float> skinWeight;
    std::vector<uint32_t> skinStart;         ///< V+1 prefix sums over skinCount (filled by loadAssets)
    std::vector<int32_t> landmarkEyeL, landmarkEyeR, landmarkLip;   ///< optional MHR vertices on the eyelid layer / lip sheet (the eyeballs and mouth follow them)
    std::vector<uint8_t> mhrEyeDrop;         ///< optional: one flag per MHR triangle, the lid skin cut away when the eyes are opened
    std::vector<float> mhrEyeOpen;           ///< optional: V*3 cm, opens the lids of the (shut) MHR neutral so the eyeballs show
    std::vector<float> mhrArkit;             ///< optional: E*V*3 cm, the 51 ARKit shapes expressed on the MHR head (empty in old bundles)
    // ICT head
    int ictVertices = 0;
    int ictIdentities = 0;
    int ictExpressions = 0;
    std::vector<float> ictNeutral;           ///< V*3, cm
    std::vector<float> ictTexcoords;         ///< T*2
    std::vector<int32_t> polySize;
    std::vector<int32_t> polyVertex;         ///< concatenated corner position indices
    std::vector<int32_t> polyTexcoord;       ///< concatenated corner texcoord indices
    std::vector<uint32_t> polyStart;         ///< P+1 prefix sums over polySize (filled by loadAssets)
    std::vector<float> ictIdentity;          ///< I*V*3, cm
    std::vector<float> ictExpression;        ///< E*V*3, cm
    QStringList expressionNames;
    std::vector<IctPart> parts;
    // optional hair bundle
    std::vector<HairStyle> hairStyles;

    int joint(const QString& name) const { return jointNames.indexOf(name); }
    const IctPart* part(const QString& name) const;
    const HairStyle* hairStyle(const QString& name) const;
    QStringList hairStyleNames() const;
};

/// Parse both bundles (already opened). Validates every size against the others; on any inconsistency returns false with
/// `error` and leaves `out` unspecified.
bool loadAssets(const QmcBundle& mhr, const QmcBundle& ict, Assets& out, QString* error = nullptr);
/// Open `<dir>/mhr_character.qmcb` + `<dir>/ict_character.qmcb`.
/// Parse the optional hair bundle into `a.hairStyles` (the body assets must be loaded: every binding is checked against the MHR
/// vertex count). False + `error` when malformed; a missing bundle is not an error (call this only for a file that exists).
bool loadHairBundle(const QmcBundle& hair, Assets& a, QString* error = nullptr);

bool loadAssetsFromDir(const QString& dir, Assets& out, QString* error = nullptr);

/// Where the optional textured eye lives: `eye.obj` + `iris_<colour>.png` (QTMESH_CHARACTER_EYE_DIR, else
/// `<AppData>/character_eye`). No eye asset ships with the editor; when the folder or the files are missing the ICT eyeballs are used.
QString characterEyeDir();

using Rgb = std::array<float, 3>;   ///< linear-ish 0..1 colour

/// Body proportions on top of the identity modes (scale factors; 1 = the mean body). See Proportions.h.
struct Proportions {
    float height = 1.0f;      ///< the whole body (scaled about the floor)
    float legs = 1.0f;        ///< each leg, scaled about its hip
    float arms = 1.0f;        ///< each arm and hand, scaled about its shoulder joint
    float torso = 1.0f;       ///< length of the spine (the bones between the pelvis and the neck)
    float shoulders = 1.0f;   ///< the distance of the shoulders from the spine
    float head = 1.0f;        ///< the head, scaled about the neck
    bool isDefault() const { return height == 1.0f && legs == 1.0f && arms == 1.0f && torso == 1.0f && shoulders == 1.0f && head == 1.0f; }
    bool operator==(const Proportions& o) const { return height == o.height && legs == o.legs && arms == o.arms && torso == o.torso && shoulders == o.shoulders && head == o.head; }
    /// Clamp every factor to 0.6 .. 1.6 (a body out of that range is not a person).
    void clamp();
};

struct Params {
    std::vector<float> bodyShape;       ///< MHR identity coefficients (45; shorter = rest zero). 0 = the mean body.
    Proportions proportions;            ///< height, leg / arm / torso length, shoulders, head size (the identity modes barely change these)
    std::vector<float> faceIdentity;    ///< ICT PCA coefficients (100; shorter = rest zero). 0 = the mean face.
    Rgb skin{0.80f, 0.60f, 0.48f};
    Rgb eye{0.22f, 0.36f, 0.55f};
    Rgb lip{0.62f, 0.32f, 0.32f};
    Rgb lash{0.05f, 0.04f, 0.04f};
    /// Name of a hairstyle of the hair bundle (empty = bald). Native head only.
    QString hairStyle;
    /// Hair Studio: "proc:<preset id>" builds `hairProcedural` as native hair cards, "lib:<id>" fits an imported library hairstyle
    /// (`hairFit` is its manual correction). Any other name is a style of the hair bundle.
    Hair::Params hairProcedural;
    Hair::FitAdjust hairFit;
    /// Procedural clothes (see Clothing.h): a style id ("none", "tshirt", "longsleeve", "tank" / "none", "shorts", "pants") and a colour each.
    QString topStyle = QStringLiteral("tshirt");
    QString bottomStyle = QStringLiteral("shorts");
    Rgb topColour{0.80f, 0.80f, 0.78f};
    Rgb bottomColour{0.24f, 0.31f, 0.47f};
    /// Rest the lids lower than the sculpted "open" shape (the old default looked too wide open) and make the blink shapes close the eye
    /// completely: the base pose becomes the old open pose plus the old eyeBlink delta, eyeBlink then goes the rest of the way (to the
    /// lower margin) and eyeWide is re-based so it still reaches the old open pose. Native head with open eyes only.
    bool relaxedLids = true;
    /// Eyelashes: a curved alpha-card strip along each lid margin (native head with open eyes only), in the `lash` colour.
    bool eyelashes = true;
    /// Colour of the hair's mid tones (the texture is a shading map tinted with it, see HairTint.h). Default: brown.
    Rgb hairColour{0.239f, 0.145f, 0.090f};
    /// Bake a procedural skin texture (tone variation, blush, freckles, pores) for the body's own UVs instead of a flat colour.
    /// Only for the native head (the ICT head has a different UV layout).
    bool skinTexture = true;
    int skinTextureSize = 1024;
    /// 0..1 amount of body hair painted into the skin texture (arms, legs, chest, abdomen; sparse on hands and feet). 0 = none.
    float bodyHair = 0.5f;
    /// > 0: keep only the part of the body this many metres below the neck cut and above (head + shoulders; previews/thumbnails).
    float bustDepth = 0.0f;
    /// Keep the MHR body's own head (no neck cut, no ICT head): the expression shapes are MHR's native ones fitted to the ARKit set.
    bool nativeHead = false;
    /// Cut an almond opening through the MHR lids and part them so the eyeballs show. Off: the MHR lids stay as sculpted (eyes shut).
    bool openEyes = false;
    /// Build the skeleton with identity bone orientations (same joint positions): the convention the animation tools assume.
    /// Keep only the standard-named (Mixamo-style) joints: ~52 bones, the skeleton every animation tool expects. Implies identity
    /// bone orientations and standard names. When false the full 127-joint MHR rig is built (with the options below).
    bool standardSkeleton = true;
    bool identityBones = true;
    /// Name the main bones like a Mixamo rig (Hips, Spine, LeftArm, LeftHandIndex1, ...).
    bool standardNames = true;
    /// Fold the procedurally driven helper joints ("_proc" twist joints, "_null") into their real ancestor.
    bool foldHelperJoints = true;
    bool facePlusZ = false;             ///< false = the editor's -Z facing (a turn of 180 degrees about Y)
    /// ICT-space height (cm) where the head's neck is cut. ICT's neck is a short cylinder that flares into shoulders below about
    /// y=-12; cutting above the flare keeps the head's neck a clean ring that can meet the body's own neck.
    float neckRimIct = -11.0f;
    /// How far the head's neck reaches below the cut (m), covering the body's cut ring.
    float neckOverlap = 0.003f;
    /// Body vertices inside the head's neck ring enlarged by this factor (an ellipse around it) count as neck; beyond it they
    /// are shoulders and stay as they are.
    float neckRadiusRatio = 1.0f;
};

/// Deterministic random coefficients: N(0, sigma) per mode (clamped to +-3 sigma), the first `modes` of them only (the leading
/// modes carry the large, readable differences; a long tail of tiny noise only adds weight).
std::vector<float> randomCoefficients(uint32_t seed, int count, float sigma, int modes);

/// "0=1.2,3=-0.5" -> coefficient list (resized to `limit`, untouched entries 0). False + `error` on a malformed or out-of-range item.
bool parseCoefficients(const QString& text, std::vector<float>& out, int limit, QString* error = nullptr);

enum class ColourKind { Skin, Eye };
/// A colour name (skin: pale light tan brown dark; eye: blue green brown hazel grey dark) or any QColor spelling (#rrggbb ...).
bool parseColour(const QString& text, ColourKind kind, Rgb* out);
/// The named colours of a kind, for pickers.
QStringList colourNames(ColourKind kind);

/// Where the lips are on the built body (final coordinates, metres): the centre of the lip seam, the half width of the mouth and
/// which way the face looks (+1 / -1 along z). Valid only for the native head (it comes from the lip landmarks).
struct LipFrame {
    bool valid = false;
    std::array<float, 3> centre{};
    float halfWidth = 0.0f;
    float forward = 1.0f;
};

/// Where the eyebrows go (final coordinates, metres): the centre of each eye's lid layer, the half width of an eye and which way the
/// face looks. Valid only for the native head with open eyes (it comes from the eyelid-layer landmarks).
struct BrowFrame {
    bool valid = false;
    std::array<std::array<float, 3>, 2> eye{};
    float halfWidth = 0.0f;
    float forward = 1.0f;
};

/// Where the nipples go (final coordinates, metres): the centre of each (left, right = the character's sides), the spacing scale
/// (the distance between them relative to the mean body's) and which way the chest faces. Found from the mean body's vertex
/// neighbourhoods at an anatomical position, so it follows every body shape.
struct NippleFrame {
    bool valid = false;
    std::array<std::array<float, 3>, 2> centre{};
    float scale = 1.0f;
    float forward = 1.0f;
};

struct BuildReport {
    int bodyVertices = 0, bodyTriangles = 0;
    int headVertices = 0, headTriangles = 0;
    int joints = 0;
    int seamTriangles = 0;           ///< triangles of the strip that stitches the head's neck to the body
    int morphTargets = 0;
    int mouthDeltasRepaired = 0;        ///< (channel, vertex) mouth-corner deltas replaced by repairMouthMorphs
    int mouthHolesCapped = 0;           ///< triangles closing the slits beside the mouth corners
    int mouthBridgeTriangles = 0;       ///< the strip joining the lips to the mouth lining (native head)
    float neckCutY = 0.0f;           ///< world y (m) of the neck cut
    float headScale = 1.0f;
    LipFrame lips;
    BrowFrame brows;
    NippleFrame nipples;
    QString hairStyle;               ///< the hairstyle that was built (empty = none)
    QByteArray hairTexturePng;       ///< its diffuse texture
    QByteArray lashTexturePng;       ///< the eyelash strand texture (empty: no lashes were built)
    QByteArray eyeTexturePng;        ///< the procedural eye's texture (empty: no procedural eye, or a user-supplied eye mesh is used)
    std::vector<float> bodyHair;     ///< 0..1 body-hair density per body vertex (from the skin weights); empty = none
    std::vector<float> scalp;        ///< 0..1 per body vertex: scalp (where the hair grows, soft at the hairline) - painted into the skin; empty = no hair
    QStringList meshNames;
    QStringList warnings;
};

/// A hairstyle placed on a (shaped) body mesh (positions in metres, skin rows per vertex): the mesh "head_hair". Exposed for tests.
Dna::Mesh hairMeshOnBody(const HairStyle& style, const Dna::Mesh& body);
/// Body-hair density (0..1) of the region a joint drives: forearms and shins are hairy, upper arms and thighs less so, chest and
/// abdomen moderately, hands, feet, shoulders, neck and head hardly or not at all. Matched on the (Mixamo-style) joint name.
float bodyHairDensityOfJoint(const QString& jointName);

/// Build the character. `names` of the produced meshes: "body", "head_skin", "head_mouth", "head_teeth", "head_sclera",
/// "head_iris", "head_lashes". Returns an empty rig (and sets `error`) when the assets are unusable.
Dna::Rig buildRig(const Assets& assets, const Params& params, BuildReport* report = nullptr, QString* error = nullptr);

/// Which material a built mesh takes (by its name) — the scene layer maps this to a tint.
enum class Surface { Skin, Mouth, Teeth, Sclera, Iris, Lashes, Eye, Hair, ClothTop, ClothBottom };
bool surfaceForMesh(const QString& meshName, Surface* out);

}  // namespace CharacterGen

#endif  // CHARACTERGEN_CHARACTERMODEL_H
