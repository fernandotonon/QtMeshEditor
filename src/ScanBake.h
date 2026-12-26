/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#pragma once

#include <QString>
#include <QStringList>
#include <functional>
#include <vector>

/// `qtmesh scan` x map baking (epic #821 follow-up): find `<name>_low` / `<name>_high` FILE pairs in the
/// scanned tree, report the ones whose baked maps are missing or older than their sources, and (with
/// `--bake`) bake them through MapBaker. Pairs INSIDE one file stay `qtmesh bake --scene`.
namespace ScanBake {

struct Settings {
    QStringList maps;          ///< map ids (MapBaker ids); empty = the bake pass is off
    QString outputDir;         ///< empty = beside the low-poly file
    int resolution = 1024;
    QString format = QStringLiteral("png"); ///< png | exr
    QString tangents = QStringLiteral("mikk"); ///< mikk | uv
    bool run = false;          ///< actually bake (else only report)
    bool dryRun = false;       ///< with run: report what would be baked, write nothing
    bool enabled() const { return !maps.isEmpty(); }
};

/// Empty when valid, else why not (unknown map / format / tangents, bad resolution).
QString validate(const Settings& s);

struct Pair {
    QString base;
    QStringList lowFiles, highFiles; ///< absolute paths; several lows/highs of one base merge into one bake
    QString outDir;
    QStringList stale;               ///< map ids that are missing or older than a source
};

struct Plan {
    std::vector<Pair> pairs;         ///< EVERY pair found (stale may be empty = up to date)
    QStringList unpaired;            ///< "dir/Base (no high)" / "(no low)"
};

/// Pair `files` by name, per directory. Pure (file times only), no rendering.
Plan planPairs(const QStringList& files, const Settings& s);

struct Outcome {
    QStringList written;
    int texelsCovered = 0, texelsHit = 0;
    QString error;
    bool ok() const { return error.isEmpty(); }
};

/// Bake the stale maps of `pair`. Each source is imported, read in WORLD space, then `clearScene` is called.
Outcome bakePair(const Pair& pair, const Settings& s, const std::function<void()>& clearScene);

} // namespace ScanBake
