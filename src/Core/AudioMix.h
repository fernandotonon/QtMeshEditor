#pragma once
// Offline multitrack audio for QtMesh Studio and the cinematic renderer.
// Pure data: decoded 48 kHz float buffers in, one stereo buffer out. Every
// operation is sample-accurate and deterministic, so a take, a preview and
// the final export place every sound at the same sample.
#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace QtMesh::Audio {
constexpr int Rate = 48000;

struct Buffer {
    std::vector<float> left, right;
    size_t frames() const { return left.size(); }
    double seconds() const { return double(left.size()) / Rate; }
    void resize(size_t n) { left.resize(n, 0.f); right.resize(n, 0.f); }
};

// Volume automation: linear gain at a time in seconds, interpolated linearly
// between keys and held outside them. An empty list means unity.
struct Key {
    double time = 0, gain = 1;
};
double keyedGain(const std::vector<Key> &keys, double time);

struct Clip {
    std::shared_ptr<const Buffer> data;
    double start = 0;      // timeline position, seconds
    double in = 0;         // trim into the source, seconds
    double duration = -1;  // timeline length; negative = to the end of the source (or of the mix when looping)
    double gain = 1, fadeIn = 0, fadeOut = 0, pan = 0;
    double pitch = 1;      // playback-rate factor (1 = unchanged, 2 = one octave up)
    bool loop = false;     // repeat [in, end of source) seamlessly with a short crossfade
    double elapsed = 0;    // timeline seconds already played before `start` (a cue cut by a render
                           // window): keeps loop phase and fade progress without moving `in`
    std::vector<Key> keys; // relative to the timeline, not the clip
    std::vector<Key> panKeys; // optional pan automation (Key::gain holds the pan, -1..1)
};

struct Track {
    QString id;
    std::vector<Clip> clips;
    double gain = 1, pan = 0;
    bool mute = false;
    bool duck = false;     // attenuated while any dialogue track is speaking
    bool dialogue = false; // drives the ducking side chain
    std::vector<Key> keys;
};

struct Ducking {
    double depth = 0.35;     // linear gain applied to ducked tracks during speech
    double threshold = 0.012; // side-chain envelope that counts as speech
    double attack = 0.08, release = 0.6; // seconds
};

struct Master {
    double gain = 1;
    bool normalize = false;
    double loudness = -16;  // integrated LUFS target when normalizing
    double truePeak = -1;   // dBTP ceiling of the limiter
    bool limit = true;
};

struct Report {
    double loudness = -70, truePeak = -120, appliedGain = 1;
    int tracks = 0, clips = 0;
};

// Equal-power pan of a mono value, unity at the centre.
void panGains(double pan, float &left, float &right);
// Mixes every unmuted track into a buffer of exactly `seconds`.
Buffer mix(const std::vector<Track> &tracks, double seconds, const Ducking &ducking = {},
           const Master &master = {}, Report *report = nullptr);
// ITU-R BS.1770-4 integrated loudness (gated, K-weighted). -70 for silence.
double integratedLoudness(const Buffer &buffer);
// Inter-sample peak estimate with 4x oversampling, in dBTP.
double truePeak(const Buffer &buffer);
// Look-ahead peak limiter on the oversampled envelope.
void limit(Buffer &buffer, double ceilingDb);
// Signed 16-bit little-endian PCM at 48 kHz.
Buffer fromS16(const QByteArray &pcm, int channels);
QByteArray toS16Stereo(const Buffer &buffer);
QByteArray toF32Stereo(const Buffer &buffer);
Buffer fromF32Stereo(const QByteArray &pcm);
// Deterministic variation for a sound instance: a value in [-1, 1].
double jitter(std::uint32_t seed, std::uint32_t index, std::uint32_t salt);

// Parses a JSON clip or track (see docs/studio/audio.md). `resolve` maps a
// file reference to decoded audio; a null result is reported as an error.
using Loader = std::function<std::shared_ptr<const Buffer>(const QString &file, QString *error)>;
// Decodes any FFmpeg-readable file to 48 kHz stereo floats. Results are cached
// per path and modification time for the life of the process.
// Cached per file. `cancelled` is polled while FFmpeg runs; a cancelled or over-long
// (30 min) decode is an error and is never cached.
std::shared_ptr<const Buffer> decodeFile(const QString &path, QString *error = nullptr,
                                         const std::function<bool()> &cancelled = {});
QString parseTrack(const QJsonObject &json, const Loader &load, Track &track);
// Scene sound cues (as written by the cinematic renderer: time in scene
// seconds, absolute file, gain, pan, pitch, optional duration/loop/fades and
// gain/pan automation) placed on a track for the window [first, first+seconds).
bool cueTrack(const QJsonArray &cues, double first, double seconds, Track &track, QString *error,
              const Loader &load = {});
QString validateAudio(const QJsonObject &audio);
}
