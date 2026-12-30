#ifndef CHARACTERGEN_CHARACTERASSETS_H
#define CHARACTERGEN_CHARACTERASSETS_H

// Character generator: where the two asset bundles live and how they are fetched.
//
//   mhr_character.qmcb   the MHR body (Apache-2.0 data)        ~11 MB
//   ict_character.qmcb   the ICT-FaceKit head (MIT)             ~25 MB
//   LICENSE-MHR.txt, LICENSE-ICT-FaceKit.txt                    the licence texts travel with the data
//
// Built offline by scripts/build-character-assets.py and hosted on the
// character-assets-v1 GitHub release (HF character/ is the long-term mirror).
// Directory: QTMESH_CHARACTER_DIR, else <AppData>/ai_models/character. Downloads
// go through ModelFetch with the SHA-256 of each file pinned (default hosting
// only: a mirror may serve a different export); QTMESH_CHARACTER_MODEL_BASE_URL
// / QSettings ai/characterModelBaseUrl override the base URL,
// QTMESH_CHARACTER_NO_DOWNLOAD verifies what is on disk without fetching.

#include <QString>
#include <QStringList>

namespace CharacterGen {
namespace CharacterAssets {

QString dir();
/// Both bundles exist (not verified: see ensureBlocking).
bool present();

/// Names of the hairstyles in the optional hair bundle of `dir` (default dir()); empty when there is none. Cached per file modification time.
QStringList hairStyleNames(const QString& dir = QString());
/// Make sure every file is on disk and matches its pinned digest, fetching what is missing. Blocks (nested event loop) — call it
/// from the main thread. Empty `error` on success.
bool ensureBlocking(QString* error = nullptr);

/// The MPFB / MakeHuman body data (epic #1232): mpfb_body.qmcb + mpfb_assets.qmcb (+ licence) from the mpfb-assets-v1 release, same
/// rules as ensureBlocking (pinned digests for the default hosting; QTMESH_CHARACTER_MODEL_BASE_URL overrides, QTMESH_CHARACTER_NO_DOWNLOAD verifies only).
bool ensureMpfbBlocking(QString* error = nullptr);
bool mpfbPresent();

}  // namespace CharacterAssets
}  // namespace CharacterGen

#endif
