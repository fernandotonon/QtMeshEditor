# Studio audio timeline

A Studio export mixes every sound of a film in one pass: the localized voices, music,
ambience, effects, and the sounds each cinematic take produces (footsteps, clip markers,
scene sounds, impacts). The mix runs sample-accurately at 48 kHz in `QtMesh::Audio`
(`src/Core/AudioMix.{h,cpp}`). Dialogue ducks music and ambience, then the whole film is
normalized to a loudness target with a true-peak limit and encoded as AAC stereo.

A project without an `audio` block, and whose takes produce no sounds, exports exactly as
before (the legacy `tracks.soundtrack` / `tracks.effects` path).

## Project format

`audio` sits next to `tracks` in the `.qtstudio` document:

```json
"audio": {
  "master":  {"volume": 1.0, "normalize": true, "loudness": -16, "truePeak": -1},
  "ducking": {"depth": 0.4, "attack": 0.08, "release": 0.6, "threshold": 0.012},
  "dialogueVolume": 1.0,
  "sceneVolume": {"effects": 1.0, "ambience": 0.8, "foley": 0.9},
  "tracks": [
    {"id": "score", "kind": "music", "volume": 0.85, "pan": 0, "mute": false, "solo": false,
     "clips": [{"file": "audio/score.wav", "start": 0, "in": 0, "duration": 40,
                "volume": 1, "fadeIn": 0, "fadeOut": 0.4, "pan": 0, "pitch": 1, "loop": false,
                "keys": [{"time": 14.5, "volume": 1}, {"time": 14.6, "volume": 0}]}]},
    {"id": "yard", "kind": "ambience", "languages": ["en-US"], "clips": [...]}
  ]
}
```

- **Track**: `id` (unique), `kind` (`music`, `ambience`, `effects`, `dialogue`, `foley`),
  `volume` 0-4, `pan` -1..1, `mute`, `solo` (only soloed tracks and dialogue play),
  `duck` (default on for music and ambience), `keys` (track volume over film time),
  `languages` (limit a track to some exports, e.g. a localized sign or song).
- **Clip**: `file` (relative to the project), `start` (film seconds), `in` (trim into the
  file), `duration` (omit = the file's length; with `loop` it is how long the loop runs),
  `volume`, `fadeIn` / `fadeOut`, `pan`, `pitch` (resampling factor), `loop`, and
  `keys` (clip volume automation, film seconds). Loops crossfade each pass's head over the
  previous tail, so a seamless file stays seamless.
- **Master**: `volume`; with `normalize` (default on) the film is scaled to `loudness` LUFS
  (BS.1770-4 K-weighted, gated integrated loudness) and a look-ahead limiter keeps
  `truePeak` dBTP (4x oversampled peaks). AAC encoding overshoots limited PCM by up to
  ~0.7 dB, so the limiter aims `codecHeadroom` dB lower (default 1), which keeps the
  delivered file under the target. Both measured values are recorded in the export
  record (`mix.loudness`, `mix.truePeak`) and shown in the progress line.
- **Ducking**: dialogue drives a smoothed sidechain; tracks with `duck` drop to `depth`
  of their level while anyone speaks.

Shots can be left out of an export with `"enabled": false` (e.g. a title card that a
game shows itself); video, voices and timeline offsets all skip it consistently.

## Sounds from cinematic takes

The cinematic renderer writes `cues.json` next to a take's frames: every sound the scene
asked for, with its time, file, gain, pan and pitch already resolved from the camera.
The export cuts each take's cues to the shot's window (cue tails that started earlier are
kept and trimmed), moves them onto the film timeline, ends them at the cut with a short
fade, and mixes them on three buses (`effects`, `ambience`, `foley`; gains in
`sceneVolume`). The same cues are mixed into a take's own preview movie, so previews
and exports sound the same. The scene-side syntax is in
[cinematic.md](cinematic.md#sound).

## Voices

Narration and dialogue come from the existing speech providers (see [speech.md](speech.md)).
A character voice may add a fixed `effect` preset applied after synthesis:

| effect    | sound |
|-----------|-------|
| `network` | lowered pitch, narrow band, short metallic echo, light bit-crush: a synthetic network voice |
| `radio`   | band-passed and compressed |
| `helmet`  | short resonance of a closed helmet |

Unknown names are an error; project files never carry raw FFmpeg filter syntax.

## Export quality

`settings` accepts `crf` (0-40, default 17), `preset` (x264 preset, default `veryfast`),
`audioBitrate` (kbit/s, default 256) and `supersample` (1 or 2: offline 2x supersampling
of cinematic takes for final renders). Exports are H.264 (yuv420p) + AAC 48 kHz stereo;
frame times come from the frame index and audio is placed in samples, so sync does not
drift.

## Automation

Everything above lives in the project file, so the CLI (`qtmesh-studio-render
PROJECT.qtstudio [--approve-missing]`) and scripts drive it directly. Studio has no MCP
tools yet; the project file is the automation surface.

## Limits

- Waveform display, per-clip editing in the Studio window and live preview playback of
  the multitrack mix are not implemented; the mix exists at export time.
- Pitch is resampling (it changes length), not time-stretching.
- Spatial audio is stereo panning plus distance attenuation from the active camera;
  there is no HRTF, Doppler or occlusion.
