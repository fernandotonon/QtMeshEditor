#include "AudioMix.h"
#include <QDateTime>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QProcess>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <functional>

namespace QtMesh::Audio {
namespace {
constexpr double Pi = 3.14159265358979323846;

double dbToGain(double db) { return std::pow(10.0, db / 20.0); }

// Reads the source at a fractional frame with linear interpolation.
float at(const std::vector<float> &v, double position)
{
    if (position < 0) return 0.f;
    const auto i = size_t(position);
    if (i + 1 >= v.size()) return i < v.size() ? v[i] : 0.f;
    const float f = float(position - double(i));
    return v[i] + (v[i + 1] - v[i]) * f;
}

struct Biquad {
    double b0, b1, b2, a1, a2, z1 = 0, z2 = 0;
    double run(double x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

// BS.1770 K-weighting at 48 kHz: a high shelf and the RLB high pass.
std::vector<double> kWeighted(const std::vector<float> &x)
{
    Biquad shelf{1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585};
    Biquad pass{1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621};
    std::vector<double> y(x.size());
    for (size_t i = 0; i < x.size(); ++i) y[i] = pass.run(shelf.run(x[i]));
    return y;
}

// 4x polyphase interpolation with a Hann-windowed sinc (12 taps per phase).
template <typename F>
void oversampled(const std::vector<float> &x, F &&visit)
{
    constexpr int Factor = 4, Taps = 12;
    static const auto table = [] {
        std::vector<double> h(Factor * Taps);
        for (int p = 0; p < Factor; ++p)
            for (int k = 0; k < Taps; ++k) {
                const double t = (k - Taps / 2 + 1) - double(p) / Factor;
                const double sinc = std::abs(t) < 1e-9 ? 1.0 : std::sin(Pi * t) / (Pi * t);
                const double w = 0.5 + 0.5 * std::cos(Pi * t / (Taps / 2.0));
                h[p * Taps + k] = sinc * w;
            }
        return h;
    }();
    const long n = long(x.size());
    for (long i = 0; i < n; ++i)
        for (int p = 0; p < Factor; ++p) {
            double s = 0;
            for (int k = 0; k < Taps; ++k) {
                const long j = i + k - Taps / 2 + 1;
                if (j >= 0 && j < n) s += x[size_t(j)] * table[p * Taps + k];
            }
            visit(i, s);
        }
}
}

double keyedGain(const std::vector<Key> &keys, double time)
{
    if (keys.empty()) return 1;
    if (time <= keys.front().time) return keys.front().gain;
    for (size_t i = 1; i < keys.size(); ++i) {
        if (time <= keys[i].time) {
            const auto &a = keys[i - 1], &b = keys[i];
            const double u = b.time > a.time ? (time - a.time) / (b.time - a.time) : 1;
            return a.gain + (b.gain - a.gain) * u;
        }
    }
    return keys.back().gain;
}

void panGains(double pan, float &left, float &right)
{
    const double theta = (std::clamp(pan, -1.0, 1.0) + 1) * Pi / 4;
    left = float(std::cos(theta) * std::sqrt(2.0));
    right = float(std::sin(theta) * std::sqrt(2.0));
}

double jitter(std::uint32_t seed, std::uint32_t index, std::uint32_t salt)
{
    // A small integer hash (lowbias32): stable across platforms and compilers.
    std::uint32_t x = seed * 0x9E3779B1u ^ (index + 0x7F4A7C15u) * 0x85EBCA6Bu ^ salt * 0xC2B2AE35u;
    x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; x ^= x >> 16;
    return double(x) / 2147483647.5 - 1.0;
}

namespace {
void renderClip(const Clip &clip, double trackPan, Buffer &out, double seconds)
{
    if (!clip.data || clip.data->frames() == 0 || clip.pitch <= 0) return;
    const auto &src = *clip.data;
    const double inFrame = std::max(0.0, clip.in) * Rate;
    const double available = double(src.frames()) - inFrame;
    if (available <= 1) return;
    // Timeline frames the clip occupies.
    const double elapsed = std::max(0.0, clip.elapsed) * Rate;
    double length = clip.duration >= 0 ? clip.duration * Rate
                  : clip.loop ? (seconds - clip.start) * Rate : available / clip.pitch - elapsed;
    const long first = long(std::llround(clip.start * Rate));
    const long count = long(std::llround(length));
    float pl, pr;
    panGains(std::clamp(clip.pan + trackPan, -1.0, 1.0), pl, pr);
    const bool mono = src.right.empty();
    // Seamless loop: the last `blend` frames of each pass crossfade into the head.
    const double loopLength = available;
    const double blend = std::min(0.05 * Rate, loopLength / 4);
    const double fadeIn = clip.fadeIn * Rate, fadeOut = clip.fadeOut * Rate;
    for (long i = 0; i < count; ++i) {
        const long t = first + i;
        if (t < 0) continue;
        if (size_t(t) >= out.frames()) break;
        double p = (i + elapsed) * clip.pitch;
        float l, r;
        if (clip.loop) {
            // Pass k plays source [0, cycle); its first `blend` frames fade in
            // over the previous pass's tail [cycle, cycle+blend).
            const double cycle = loopLength - blend;
            const double q = std::fmod(p, cycle);
            const double tail = q + cycle;
            const bool blending = p >= cycle && q < blend;
            const double w = blending ? q / blend : 1.0;
            auto sample = [&](const std::vector<float> &v) {
                const float head = at(v, inFrame + q);
                return blending ? float(head * w + at(v, inFrame + tail) * (1 - w)) : head;
            };
            l = sample(src.left);
            r = mono ? l : sample(src.right);
        } else {
            if (p >= available) break;
            l = at(src.left, inFrame + p);
            r = mono ? l : at(src.right, inFrame + p);
        }
        double g = clip.gain * keyedGain(clip.keys, double(t) / Rate);
        if (!clip.panKeys.empty() && (i & 255) == 0)
            panGains(std::clamp(keyedGain(clip.panKeys, double(t) / Rate) + trackPan, -1.0, 1.0), pl, pr);
        if (fadeIn > 0 && i + elapsed < fadeIn) g *= (i + elapsed) / fadeIn;
        if (fadeOut > 0 && count - i < fadeOut) g *= double(count - i) / fadeOut;
        out.left[size_t(t)] += float(l * g * pl);
        out.right[size_t(t)] += float(r * g * pr);
    }
}

std::vector<float> envelope(const Buffer &b, double attack, double release)
{
    std::vector<float> env(b.frames());
    const double a = std::exp(-1.0 / (std::max(1e-4, attack) * Rate));
    const double r = std::exp(-1.0 / (std::max(1e-4, release) * Rate));
    double e = 0;
    for (size_t i = 0; i < env.size(); ++i) {
        const double x = std::max(std::abs(b.left[i]), std::abs(b.right[i]));
        e = x > e ? a * e + (1 - a) * x : r * e + (1 - r) * x;
        env[i] = float(e);
    }
    return env;
}
}

Buffer mix(const std::vector<Track> &tracks, double seconds, const Ducking &ducking,
           const Master &master, Report *report)
{
    const auto frames = size_t(std::max(0.0, std::llround(seconds * Rate) * 1.0));
    Buffer dialogue, music, out;
    dialogue.resize(frames);
    music.resize(frames);
    out.resize(frames);
    int clips = 0, used = 0;
    // Dialogue first: it keys the ducking of the others.
    for (int pass = 0; pass < 2; ++pass)
        for (const auto &track : tracks) {
            if (track.mute || track.dialogue != (pass == 0)) continue;
            Buffer bus;
            bus.resize(frames);
            for (const auto &clip : track.clips) { renderClip(clip, track.pan, bus, seconds); ++clips; }
            ++used;
            for (size_t i = 0; i < frames; ++i) {
                const float g = float(track.gain * keyedGain(track.keys, double(i) / Rate));
                bus.left[i] *= g;
                bus.right[i] *= g;
            }
            if (pass == 0) {
                for (size_t i = 0; i < frames; ++i) { dialogue.left[i] += bus.left[i]; dialogue.right[i] += bus.right[i]; }
                continue;
            }
            auto &target = track.duck ? music : out;
            for (size_t i = 0; i < frames; ++i) { target.left[i] += bus.left[i]; target.right[i] += bus.right[i]; }
        }
    // Smoothed side-chain gain: speech pulls the ducked bus down to `depth`.
    const auto env = envelope(dialogue, 0.01, 0.15);
    const double down = std::exp(-1.0 / (std::max(1e-4, ducking.attack) * Rate));
    const double up = std::exp(-1.0 / (std::max(1e-4, ducking.release) * Rate));
    double g = 1;
    for (size_t i = 0; i < frames; ++i) {
        const double target = env[i] > ducking.threshold ? ducking.depth : 1.0;
        const double c = target < g ? down : up;
        g = c * g + (1 - c) * target;
        out.left[i] += float(music.left[i] * g) + dialogue.left[i];
        out.right[i] += float(music.right[i] * g) + dialogue.right[i];
    }
    double gain = master.gain;
    if (master.normalize) {
        const double measured = integratedLoudness(out);
        if (measured > -69) gain *= dbToGain(master.loudness - measured);
    }
    if (gain != 1)
        for (size_t i = 0; i < frames; ++i) { out.left[i] *= float(gain); out.right[i] *= float(gain); }
    if (master.limit) limit(out, master.truePeak);
    if (report) {
        report->loudness = integratedLoudness(out);
        report->truePeak = truePeak(out);
        report->appliedGain = gain;
        report->tracks = used;
        report->clips = clips;
    }
    return out;
}

double integratedLoudness(const Buffer &b)
{
    if (b.frames() < size_t(Rate) * 4 / 10) return -70;
    const auto l = kWeighted(b.left), r = kWeighted(b.right);
    const size_t block = Rate * 4 / 10, hop = block / 4;
    std::vector<double> power;
    for (size_t s = 0; s + block <= b.frames(); s += hop) {
        double sum = 0;
        for (size_t i = s; i < s + block; ++i) sum += l[i] * l[i] + r[i] * r[i];
        power.push_back(sum / block);
    }
    auto loudness = [](double p) { return -0.691 + 10 * std::log10(std::max(p, 1e-20)); };
    double sum = 0;
    int n = 0;
    for (double p : power) if (loudness(p) > -70) { sum += p; ++n; }
    if (!n) return -70;
    const double relative = loudness(sum / n) - 10;
    sum = 0;
    n = 0;
    for (double p : power) if (loudness(p) > -70 && loudness(p) > relative) { sum += p; ++n; }
    return n ? loudness(sum / n) : -70;
}

double truePeak(const Buffer &b)
{
    double peak = 0;
    for (const auto *channel : {&b.left, &b.right})
        oversampled(*channel, [&](long, double s) { peak = std::max(peak, std::abs(s)); });
    return peak > 0 ? 20 * std::log10(peak) : -120;
}

void limit(Buffer &b, double ceilingDb)
{
    const size_t n = b.frames();
    if (!n) return;
    const double ceiling = dbToGain(ceilingDb) * 0.985; // margin for the interpolator
    std::vector<float> peak(n, 0.f);
    for (const auto *channel : {&b.left, &b.right})
        oversampled(*channel, [&](long i, double s) { peak[size_t(i)] = std::max(peak[size_t(i)], float(std::abs(s))); });
    std::vector<float> want(n);
    for (size_t i = 0; i < n; ++i) want[i] = peak[i] > ceiling ? float(ceiling / peak[i]) : 1.f;
    // Hold the minimum over the look-ahead window, then ramp into it so the
    // gain reaches its floor exactly at the peak and recovers smoothly.
    const size_t ahead = Rate / 200; // 5 ms
    std::vector<float> held(n);
    std::vector<size_t> window; // monotonic deque of indices
    size_t head = 0;
    for (size_t i = n; i-- > 0;) {
        while (window.size() > head && want[window.back()] >= want[i]) window.pop_back();
        window.push_back(i);
        while (window[head] > i + ahead) ++head;
        held[i] = want[window[head]];
    }
    std::vector<float> gain(n);
    double acc = 0;
    for (size_t i = 0; i < n; ++i) {
        acc += held[i];
        if (i >= ahead) acc -= held[i - ahead];
        gain[i] = std::min(held[i], float(acc / std::min(i + 1, ahead)));
    }
    const double release = std::exp(-1.0 / (0.12 * Rate));
    double g = 1;
    for (size_t i = 0; i < n; ++i) {
        g = gain[i] < g ? gain[i] : release * g + (1 - release) * gain[i];
        b.left[i] *= float(g);
        b.right[i] *= float(g);
    }
}

Buffer fromS16(const QByteArray &pcm, int channels)
{
    Buffer b;
    if (channels < 1 || channels > 2) return b;
    const auto frames = size_t(pcm.size() / (2 * channels));
    b.left.resize(frames);
    if (channels == 2) b.right.resize(frames);
    const auto *data = pcm.constData();
    for (size_t i = 0; i < frames; ++i) {
        b.left[i] = qFromLittleEndian<qint16>(data + 2 * channels * i) / 32768.f;
        if (channels == 2) b.right[i] = qFromLittleEndian<qint16>(data + 2 * channels * i + 2) / 32768.f;
    }
    return b;
}

QByteArray toS16Stereo(const Buffer &b)
{
    QByteArray out(qsizetype(b.frames() * 4), 0);
    auto *data = out.data();
    for (size_t i = 0; i < b.frames(); ++i) {
        const float r = b.right.empty() ? b.left[i] : b.right[i];
        auto q = [](float x) { return qint16(std::lround(std::clamp(x, -1.f, 1.f) * 32767.f)); };
        qToLittleEndian<qint16>(q(b.left[i]), data + 4 * i);
        qToLittleEndian<qint16>(q(r), data + 4 * i + 2);
    }
    return out;
}

QByteArray toF32Stereo(const Buffer &b)
{
    QByteArray out(qsizetype(b.frames() * 8), 0);
    auto *data = out.data();
    for (size_t i = 0; i < b.frames(); ++i) {
        qToLittleEndian<float>(b.left[i], data + 8 * i);
        qToLittleEndian<float>(b.right.empty() ? b.left[i] : b.right[i], data + 8 * i + 4);
    }
    return out;
}

Buffer fromF32Stereo(const QByteArray &pcm)
{
    Buffer b;
    const auto frames = size_t(pcm.size() / 8);
    b.resize(frames);
    for (size_t i = 0; i < frames; ++i) {
        b.left[i] = qFromLittleEndian<float>(pcm.constData() + 8 * i);
        b.right[i] = qFromLittleEndian<float>(pcm.constData() + 8 * i + 4);
    }
    return b;
}

std::shared_ptr<const Buffer> decodeFile(const QString &path, QString *error, const std::function<bool()> &cancelled)
{
    static QMutex mutex;
    static QHash<QString, std::shared_ptr<const Buffer>> cache;
    const QFileInfo info(path);
    if (!info.isFile()) {
        if (error) *error = "Missing audio file " + path;
        return {};
    }
    const auto key = info.absoluteFilePath() + "|" + QString::number(info.lastModified().toMSecsSinceEpoch());
    {
        QMutexLocker lock(&mutex);
        if (cache.contains(key)) return cache.value(key);
    }
    QProcess ffmpeg;
    ffmpeg.start("ffmpeg", {"-nostdin", "-v", "error", "-protocol_whitelist", "file", "-i", info.absoluteFilePath(),
                            "-f", "f32le", "-ac", "2", "-ar", "48000", "-"});
    if (!ffmpeg.waitForStarted(5000)) {
        if (error) *error = "Install FFmpeg to decode " + path;
        return {};
    }
    QByteArray pcm;
    auto stop = [&](const QString &why) {
        ffmpeg.kill();
        ffmpeg.waitForFinished();
        if (error) *error = why;
        return std::shared_ptr<const Buffer>{};
    };
    while (ffmpeg.state() != QProcess::NotRunning) {
        ffmpeg.waitForReadyRead(200);
        pcm += ffmpeg.readAllStandardOutput();
        if (cancelled && cancelled()) return stop("Cancelled");
        if (pcm.size() > qsizetype(Rate) * 8 * 1800) return stop(path + " is longer than 30 minutes");
    }
    pcm += ffmpeg.readAllStandardOutput();
    if (ffmpeg.exitStatus() != QProcess::NormalExit || ffmpeg.exitCode() != 0 || pcm.isEmpty()) {
        if (error) *error = "Cannot decode " + path + ": " + QString::fromUtf8(ffmpeg.readAllStandardError()).trimmed();
        return {};
    }
    auto buffer = std::make_shared<Buffer>(fromF32Stereo(pcm));
    QMutexLocker lock(&mutex);
    cache.insert(key, buffer);
    return buffer;
}

namespace {
bool number(const QJsonObject &o, const char *key, double lo, double hi)
{
    if (!o.contains(key)) return true;
    const auto v = o[key];
    return v.isDouble() && v.toDouble() >= lo && v.toDouble() <= hi;
}

QString keysError(const QJsonValue &value, const QString &where)
{
    if (value.isUndefined()) return {};
    if (!value.isArray()) return where + ": volume keys must be a list";
    double last = -1;
    for (const auto &entry : value.toArray()) {
        const auto k = entry.toObject();
        if (!k["time"].isDouble() || k["time"].toDouble() < last || k["time"].toDouble() > 86400)
            return where + ": volume keys must be in time order";
        if (!k["volume"].isDouble() || k["volume"].toDouble() < 0 || k["volume"].toDouble() > 4)
            return where + ": key volume must be between 0 and 4";
        last = k["time"].toDouble();
    }
    return {};
}

std::vector<Key> parseKeys(const QJsonArray &array)
{
    std::vector<Key> keys;
    for (const auto &entry : array)
        keys.push_back({entry.toObject()["time"].toDouble(), entry.toObject()["volume"].toDouble(1)});
    return keys;
}
}

QString validateAudio(const QJsonObject &audio)
{
    static const QStringList kinds{"music", "ambience", "effects", "dialogue", "foley"};
    if (audio.contains("tracks") && !audio["tracks"].isArray()) return "Audio tracks must be a list";
    if (audio["tracks"].toArray().size() > 64) return "Use at most 64 audio tracks";
    const auto master = audio["master"].toObject();
    if (!number(master, "volume", 0, 4) || !number(master, "loudness", -40, -6) || !number(master, "truePeak", -12, 0))
        return "Invalid master volume, loudness (-40 to -6 LUFS) or true peak (-12 to 0 dBTP)";
    if (!number(master, "codecHeadroom", 0, 3)) return "Codec headroom is 0 to 3 dB";
    const auto duck = audio["ducking"].toObject();
    if (!number(duck, "depth", 0, 1) || !number(duck, "attack", 0.001, 5) || !number(duck, "release", 0.001, 10)
        || !number(duck, "threshold", 0.0001, 1))
        return "Invalid ducking settings";
    if (!number(audio, "dialogueVolume", 0, 4)) return "Invalid dialogue volume";
    for (const auto *bus : {"effects", "ambience", "foley"})
        if (!number(audio["sceneVolume"].toObject(), bus, 0, 4)) return "Invalid scene sound volume";
    QStringList ids;
    for (const auto &entry : audio["tracks"].toArray()) {
        const auto t = entry.toObject();
        const auto id = t["id"].toString();
        if (id.trimmed().isEmpty() || ids.contains(id)) return "Missing or duplicate audio track ID";
        ids << id;
        if (t.contains("kind") && !kinds.contains(t["kind"].toString())) return id + ": unknown track kind";
        if (!number(t, "volume", 0, 4) || !number(t, "pan", -1, 1)) return id + ": invalid volume or pan";
        for (const auto *flag : {"mute", "solo", "duck"})
            if (t.contains(flag) && !t[flag].isBool()) return id + ": " + flag + " must be a boolean";
        if (t.contains("languages")) {
            if (!t["languages"].isArray()) return id + ": languages must be a list";
            for (const auto &l : t["languages"].toArray())
                if (!l.isString()) return id + ": languages must be language codes";
        }
        if (auto e = keysError(t["keys"], id); !e.isEmpty()) return e;
        if (t["clips"].toArray().size() > 512) return id + ": too many clips";
        for (const auto &c : t["clips"].toArray()) {
            const auto clip = c.toObject();
            if (clip["file"].toString().isEmpty()) return id + ": a clip needs a file";
            if (!number(clip, "start", 0, 86400) || !number(clip, "in", 0, 86400) || !number(clip, "duration", 0, 86400)
                || !number(clip, "volume", 0, 4) || !number(clip, "fadeIn", 0, 600) || !number(clip, "fadeOut", 0, 600)
                || !number(clip, "pan", -1, 1) || !number(clip, "pitch", 0.25, 4))
                return id + ": invalid clip timing, volume, pan or pitch";
            if (clip.contains("loop") && !clip["loop"].isBool()) return id + ": loop must be a boolean";
            if (auto e = keysError(clip["keys"], id); !e.isEmpty()) return e;
        }
    }
    return {};
}

bool cueTrack(const QJsonArray &cues, double first, double seconds, Track &track, QString *error, const Loader &load)
{
    for (const auto &entry : cues) {
        const auto cue = entry.toObject();
        const double at = cue["time"].toDouble() - first;
        const double length = cue["duration"].toDouble(-1);
        const double pitch = cue["pitch"].toDouble(1);
        if (at >= seconds) continue;
        // A cue starting before the window still contributes what is left of it.
        if (at < 0 && length >= 0 && at + length <= 0) continue;
        Clip clip;
        clip.data = load ? load(cue["file"].toString(), error) : decodeFile(cue["file"].toString(), error);
        if (!clip.data) return false;
        // A one-shot with no duration ends with its source; a loop has no end.
        if (at < 0 && length < 0 && !cue["loop"].toBool() && -at * pitch * Rate >= double(clip.data->frames()))
            continue;
        clip.start = std::max(0.0, at);
        clip.elapsed = std::max(0.0, -at);
        clip.duration = length >= 0 ? length + std::min(0.0, at) : -1;
        clip.gain = cue["gain"].toDouble(1);
        clip.pan = cue["pan"].toDouble();
        clip.pitch = pitch;
        clip.loop = cue["loop"].toBool();
        clip.fadeIn = cue["fadeIn"].toDouble();
        clip.fadeOut = cue["fadeOut"].toDouble();
        for (const auto &k : cue["keys"].toArray())
            clip.keys.push_back({k.toObject()["time"].toDouble() - first, k.toObject()["volume"].toDouble(1)});
        for (const auto &k : cue["panKeys"].toArray())
            clip.panKeys.push_back({k.toObject()["time"].toDouble() - first, k.toObject()["volume"].toDouble()});
        track.clips.push_back(clip);
    }
    return true;
}

QString parseTrack(const QJsonObject &json, const Loader &load, Track &track)
{
    track.id = json["id"].toString();
    track.gain = json["volume"].toDouble(1);
    track.pan = json["pan"].toDouble();
    track.mute = json["mute"].toBool();
    const auto kind = json["kind"].toString("effects");
    track.dialogue = kind == "dialogue";
    track.duck = json["duck"].toBool(kind == "music" || kind == "ambience");
    track.keys = parseKeys(json["keys"].toArray());
    for (const auto &entry : json["clips"].toArray()) {
        const auto c = entry.toObject();
        Clip clip;
        QString error;
        clip.data = load(c["file"].toString(), &error);
        if (!clip.data) return track.id + ": " + (error.isEmpty() ? "cannot decode " + c["file"].toString() : error);
        clip.start = c["start"].toDouble();
        clip.in = c["in"].toDouble();
        clip.duration = c.contains("duration") ? c["duration"].toDouble() : -1;
        clip.gain = c["volume"].toDouble(1);
        clip.fadeIn = c["fadeIn"].toDouble();
        clip.fadeOut = c["fadeOut"].toDouble();
        clip.pan = c["pan"].toDouble();
        clip.pitch = c["pitch"].toDouble(1);
        clip.loop = c["loop"].toBool();
        clip.keys = parseKeys(c["keys"].toArray());
        track.clips.push_back(clip);
    }
    return {};
}
}
