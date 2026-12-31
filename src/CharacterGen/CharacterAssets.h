#ifndef CHARACTERGEN_CHARACTERASSETS_H
#define CHARACTERGEN_CHARACTERASSETS_H

// Character generator: where the MPFB / MakeHuman data bundles live and how they are fetched (mpfb_body.qmcb, mpfb_assets.qmcb and the
// licence text, hosted on the mpfb-assets-v1 GitHub release with pinned SHA-256s). Directory: QTMESH_CHARACTER_DIR, else
// <AppData>/ai_models/character. QTMESH_CHARACTER_MODEL_BASE_URL / QSettings ai/characterModelBaseUrl override the base URL,
// QTMESH_CHARACTER_NO_DOWNLOAD verifies what is on disk without fetching.

#include <QString>

namespace CharacterGen {
namespace CharacterAssets {

QString dir();
/// The MPFB / MakeHuman body data (epic #1232): mpfb_body.qmcb + mpfb_assets.qmcb (+ licence) from the mpfb-assets-v1 release, same
/// rules as ensureBlocking (pinned digests for the default hosting; QTMESH_CHARACTER_MODEL_BASE_URL overrides, QTMESH_CHARACTER_NO_DOWNLOAD verifies only).
bool ensureMpfbBlocking(QString* error = nullptr);
bool mpfbPresent();

}  // namespace CharacterAssets
}  // namespace CharacterGen

#endif
