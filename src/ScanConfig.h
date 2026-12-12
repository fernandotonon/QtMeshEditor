#ifndef SCANCONFIG_H
#define SCANCONFIG_H

#include <QString>
#include <QStringList>
#include <QJsonObject>
#include <QVariantMap>
#include <QList>

/// A scoped rule override — applies rule overrides to assets matching a path pattern.
struct ScanScope {
    QString pathPattern;    // glob pattern (e.g. "characters/**")
    QVariantMap rules;      // rule key-value overrides from YAML/JSON
};

struct ScanConfig {
    int version = 1;

    // scan section
    QStringList roots;
    /// Glob patterns; default ctor fills with Assimp import extensions plus Ogre `.mesh` / `.mesh.xml`
    /// and PlayStation `.tmd` / `.rsd` (same set the editor can import).
    QStringList includePatterns;
    QStringList excludePatterns = {
        "**/node_modules/**", "**/.git/**", "**/build/**", "**/Build/**",
        "**/dist/**", "**/out/**", "**/.next/**", "**/target/**", "**/.cache/**"
    };

    // rules section — existence checks
    QStringList allowedFormats;       // empty = all supported formats allowed
    QStringList forbiddenExtensions;
    double maxFileSizeMb = 0;         // 0 = no limit
    double minFileSizeMb = 0;         // 0 = no limit; catch stub/empty files
    int maxMeshCount = 0;             // 0 = no limit
    int minMeshCount = 0;
    int maxMaterialCount = 0;
    int minMaterialCount = 0;
    int maxVertexCount = 0;
    int minVertexCount = 0;
    // Phase 6 slice C: ACMR (Average Cache Miss Ratio) ceiling for vertex
    // cache friendliness. 0 = disabled. A typical post-T&L cache (32 entries)
    // hits ~0.6 on a well-ordered mesh and ~2.0-3.0 on a shuffled one.
    double maxAcmr = 0.0;
    bool requireSkeleton = false;     // true = error if no skeleton
    bool requireAnimations = false;   // true = error if no animations
    bool allowEmbeddedTextures = true;
    bool requireTexturesExist = false;
    bool allowMissingMaterials = true;
    QString fileNameCase;             // snake_case, kebab-case, camelCase, PascalCase, lowercase

    // rules section — animation/skeleton content validation
    int maxAnimKeyframes = 0;         // 0 = no limit; max keyframes per animation
    int minAnimKeyframes = 0;         // 0 = no limit; catch degenerate 1-keyframe anims
    double maxAnimDuration = 0;       // 0 = no limit; max duration in seconds
    double minAnimDuration = 0;       // 0 = no limit; catch too-short anims
    QStringList requireAnimationNames; // wildcard patterns: walk, run, "attack*", "dance_*"
    QStringList requireBoneNames;      // wildcard patterns: r_hand_attach, top_head

    // Redundant-keyframe detection. When enabled, the scanner analyzes each
    // animation's keyframes and warns if a meaningful share could be safely
    // removed via tolerance-based simplification.
    //
    // Opt-in: defaults to 0.0 (disabled). The simplify auto-fix is
    // destructive (it rewrites the FBX with a new keyframe distribution
    // and drops redundant samples), so the rule only fires — and the
    // `--fix` path only runs — when the user explicitly sets the
    // threshold in their `qtmesh.yml`/`.json` config. To restore the
    // previous behavior, set `redundant_keyframes_pct: 40` in the config.
    double redundantKeyframesPctThreshold = 0.0; // 0 = disabled; opt in via qtmesh.yml to warn / auto-simplify
    // Defaults are the "Conservative" preset since the --fix path that
    // consumes these tolerances is destructive (rewrites the asset in
    // place). Set `redundant_keyframes_*_tol` in qtmesh.yml or pass
    // explicit overrides to scan with Balanced (~1mm/0.5°) or Aggressive
    // (~1cm/1°) tolerances.
    double redundantKeyframesTranslationTol = 1e-4;  // Conservative preset (~0.1mm)
    double redundantKeyframesRotationDegTol = 0.05;
    double redundantKeyframesScaleTol = 1e-4;

    // Phase 6 slice C4 — quality rules driven by the Ogre scene walk.
    //
    // max_texture_resolution: maximum width OR height of any bound texture in
    // pixels. 0 = disabled. 2048 is a sensible mobile / web cap; 4096 keeps
    // desktop builds out of the VRAM red zone.
    int maxTextureResolution = 0;
    // require_uv_channels: minimum number of UV sets required per submesh.
    // 0 = disabled. 1 = require base UV0 (any texturing). 2 = require UV0 +
    // UV1 (lightmap workflows). Counts UV sets actually present in the
    // vertex declaration, not just declared in the material.
    int requireUvChannels = 0;
    // detect_zero_weight_bones: when true, report skeletons where bones
    // exist in the hierarchy but no vertex weight references them. Common
    // Mixamo waste — armatures carry hand / finger / eye bones that never
    // get rigged. Emits an Info finding with count + sample names.
    bool detectZeroWeightBones = false;
    // detect_overlapping_uvs: percent of triangles whose UV0 AABB overlaps
    // with another triangle's AABB at which to flag. 0 = disabled. 5.0 is
    // the conservative lightmap-quality default. AABB overlap is an upper
    // bound — true UV overlap requires SAT and is a follow-up.
    double detectOverlappingUvsPct = 0.0;
    // detect_non_manifold_edges: percent of edges that fail the
    // exactly-two-incident-faces test at which to flag. 0 = disabled.
    // Boolean operations, fluid sims, 3D printing all expect manifold
    // input; 1% is the conservative starting point.
    double detectNonManifoldEdgesPct = 0.0;
    // ps1-rip-zero-area (#428): percent of triangles with ~zero cross-product
    // area at which to flag. PS1 captures produce collinear/duplicate-vertex
    // slivers; the "Clean PS1 Capture" pipeline removes them. 0 = disabled.
    double ps1RipZeroAreaPct = 0.0;
    // ps1-rip-degenerate-uv (#428): percent of triangles whose UV0 triangle has
    // ~zero area (all three UVs coincident/collinear) at which to flag. Common
    // on PS1 flat-shaded/untextured prims; harmless for solid colour but breaks
    // texture-atlas and lightmap workflows. 0 = disabled.
    double ps1RipDegenerateUvPct = 0.0;

    // Mesh-buffer quality (#678). ON by default: these are warnings only;
    // nothing is rewritten unless a mesh fix is asked for (see meshFixes).
    //
    // The three ordering rules compare the file's buffers with what
    // meshoptimizer reaches on the same mesh and fire when the fix would
    // gain at least this many percent. An absolute ceiling would flag
    // meshes whose shape alone forces overdraw / misses. 0 = disabled.
    double detectAcmrGainPct = 25.0;          // detect_acmr_gain_pct
    double detectOverdrawGainPct = 25.0;      // detect_overdraw_gain_pct
    double detectVertexFetchGainPct = 25.0;   // detect_vertex_fetch_gain_pct
    // Share of vertices that are exact duplicates (every attribute, skin
    // weights and morph deltas included) of another vertex. 0 = disabled.
    double detectRedundantVertsPct = 5.0;     // detect_redundant_verts_pct
    // Share of zero-area / repeated-index triangles. 0 = disabled.
    double detectDegenerateTrisPct = 0.1;     // detect_degenerate_tris_pct
    // Per-submesh (glTF primitive) triangle budget. 0 = disabled (budgets
    // are project specific, so there is no default).
    int maxTrianglesPerSubmesh = 0;           // max_triangles_per_submesh
    // The ordering rules ignore primitives smaller than this: reordering a
    // 12-triangle crate is a large percentage of nothing.
    int meshQualityMinTriangles = 500;        // mesh_quality_min_triangles

    // inspect (issue #364) — enabled via platform profile metadata `inspect_textures: true`
    bool probeTextureFiles = false;

    // Budget rules (issue #365) — retro / platform profile triangle, bone, texture, draw-call limits.
    int maxTriangleCount = 0;         // 0 = disabled; file-level tri count
    int maxTrianglesPerMesh = 0;      // 0 = disabled; worst single mesh/entity
    int maxBoneCount = 0;             // 0 = disabled
    int maxSubmeshCount = 0;          // 0 = disabled; draw-call proxy (material splits)
    int maxDrawCalls = 0;             // 0 = disabled; estimated SubEntity draw calls
    bool requireTexturePowerOfTwo = false;
    QStringList allowedTextureFormats;    // empty = any (e.g. png, jpg)
    QStringList disallowedTextureFormats; // e.g. tga, bmp — checked when textureStats populated

    // scoped rules — path-specific overrides
    QList<ScanScope> scopes;

    // fix section
    bool fixEnabled = false;
    bool dryRun = false;
    // `optimize_meshes: true` asks for every lossless mesh fix (the same as
    // `mesh_fixes: [all]`); `mesh_fixes` / CLI `--fix-mesh` pick them one by
    // one: degenerates, weld, vertex-cache, overdraw, vertex-fetch, simplify
    // (`simplify` is destructive and never part of `all`). Only glTF / GLB
    // files are rewritten (#678).
    bool optimizeMeshes = false;
    QStringList meshFixes;
    // Triangle target for the `simplify` fix; 0 = max_triangles_per_submesh.
    int simplifyTargetTris = 0;
    bool renameAnimations = false;
    QString convertToFormat;
    QString outputDir;

    // bake section (#821): `<name>_low` / `<name>_high` file pairs -> baked maps. Off while bakeMaps is empty.
    QStringList bakeMaps;             // MapBaker ids or `all`
    QString bakeDir;                  // empty = beside the low-poly file
    int bakeResolution = 1024;
    QString bakeFormat = "png";       // png | exr
    QString bakeTangents = "mikk";    // mikk | uv
    bool bakeRun = false;             // true = bake the stale pairs (else only report them)

    // report section
    QString reportFormat = "text";    // text, json, both
    QString reportOutput;
    QString sarifOutput;
    QString failOn = "error";         // info, warning, error, never

    ScanConfig();

    /// `**/*.<ext>` for every file extension registered by Assimp importers, plus `mesh` / `mesh.xml`,
    /// and PlayStation `tmd` / `rsd` (not Assimp-registered).
    static QStringList defaultIncludePatternsForAssimpImports();

    static ScanConfig defaults();
    static ScanConfig loadFromFile(const QString& path);
    static ScanConfig fromVariantMap(const QVariantMap& map);
    static ScanConfig fromJson(const QJsonObject& obj);

    /// Load qtmesh.yml / qtmesh.json project file as a QVariantMap (empty on failure).
    static QVariantMap loadProjectMapFromFile(const QString& path);

    /// Merge project config (`scan`, `rules`, `scopes`, `fix`, `report`) onto @p config.
    /// Does not read `profile:` — apply a platform profile before calling this.
    static void applyProjectConfig(ScanConfig& config, const QVariantMap& root);

    /// Return a copy with scope overrides applied for the given relative path.
    /// Scopes are matched in order; later scopes override earlier ones.
    ScanConfig withScopeOverrides(const QString& relativePath) const;

    /// Apply rule overrides from a QVariantMap (used by scope merging).
    void applyRuleOverrides(const QVariantMap& rules);

    /// Mesh fix ids accepted by `mesh_fixes` / `--fix-mesh`.
    static QStringList meshFixIds();
    /// Normalise a `--fix-mesh` / `mesh_fixes` list ("all" expands to the
    /// lossless fixes, '_' and '-' are interchangeable). Unknown ids are
    /// returned in @p unknown and left out.
    static QStringList normalizeMeshFixes(const QStringList& requested, QStringList* unknown = nullptr);
    /// The fixes in effect: meshFixes, plus every lossless one when
    /// optimizeMeshes is set.
    QStringList effectiveMeshFixes() const;
};

/// Minimal YAML parser for the qtmesh.yml config schema.
/// Handles scalars, inline lists [a, b], block lists (- item),
/// and two levels of section nesting (for scopes).
/// Not a general-purpose YAML parser.
QVariantMap parseSimpleYaml(const QString& content);

#endif // SCANCONFIG_H
