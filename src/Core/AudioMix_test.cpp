#include "AudioMix.h"
#include <gtest/gtest.h>
#include <QJsonArray>
#include <cmath>

using namespace QtMesh::Audio;

namespace {
std::shared_ptr<const Buffer> tone(double seconds, double amplitude, double hz = 997, bool stereo = true)
{
    auto b = std::make_shared<Buffer>();
    const auto n = size_t(seconds * Rate);
    b->left.resize(n);
    if (stereo) b->right.resize(n);
    for (size_t i = 0; i < n; ++i) {
        const float v = float(amplitude * std::sin(2 * 3.14159265358979 * hz * double(i) / Rate));
        b->left[i] = v;
        if (stereo) b->right[i] = v;
    }
    return b;
}

std::shared_ptr<const Buffer> impulse(double seconds)
{
    auto b = std::make_shared<Buffer>();
    b->left.assign(size_t(seconds * Rate), 0.f);
    b->left[0] = 1.f;
    return b;
}

Track trackOf(Clip clip)
{
    Track t;
    t.clips.push_back(std::move(clip));
    return t;
}

Master raw()
{
    Master m;
    m.limit = false;
    return m;
}
}

TEST(AudioMix, KeyedGainInterpolatesAndHolds)
{
    const std::vector<Key> keys{{1, 0}, {3, 1}};
    EXPECT_DOUBLE_EQ(keyedGain({}, 5), 1);
    EXPECT_DOUBLE_EQ(keyedGain(keys, 0), 0);
    EXPECT_DOUBLE_EQ(keyedGain(keys, 2), 0.5);
    EXPECT_DOUBLE_EQ(keyedGain(keys, 9), 1);
}

TEST(AudioMix, ClipStartAndTrimAreSampleAccurate)
{
    Clip clip{impulse(0.2)};
    clip.start = 0.5;
    auto out = mix({trackOf(clip)}, 1, {}, raw());
    ASSERT_EQ(out.frames(), size_t(Rate));
    EXPECT_NEAR(out.left[24000], 1.f, 1e-6);
    EXPECT_NEAR(out.right[24000], 1.f, 1e-6); // mono at centre is unity on both sides
    EXPECT_NEAR(out.left[23999] + out.left[24001], 0.f, 1e-6);
    clip.in = 0.1; // trimming past the impulse leaves silence
    out = mix({trackOf(clip)}, 1, {}, raw());
    float energy = 0;
    for (float v : out.left) energy += std::abs(v);
    EXPECT_EQ(energy, 0.f);
}

TEST(AudioMix, FadesVolumeAndMute)
{
    Clip clip{tone(1, 0.5)};
    clip.fadeIn = 0.5;
    clip.gain = 2;
    auto out = mix({trackOf(clip)}, 1, {}, raw());
    float early = 0, late = 0;
    for (size_t i = 0; i < 2400; ++i) early = std::max(early, std::abs(out.left[i]));
    for (size_t i = 36000; i < 40000; ++i) late = std::max(late, std::abs(out.left[i]));
    EXPECT_NEAR(early, 0.1f, 0.01f); // linear fade: 10% of the way in
    EXPECT_NEAR(late, 1.0f, 0.01f);
    auto muted = trackOf(clip);
    muted.mute = true;
    out = mix({muted}, 1, {}, raw());
    EXPECT_EQ(out.left[30000], 0.f);
}

TEST(AudioMix, EqualPowerPanIsUnityAtCentre)
{
    float l, r;
    panGains(0, l, r);
    EXPECT_NEAR(l, 1, 1e-5);
    EXPECT_NEAR(r, 1, 1e-5);
    panGains(-1, l, r);
    EXPECT_NEAR(r, 0, 1e-5);
    EXPECT_GT(l, 1.4f);
}

TEST(AudioMix, LoopFillsTheWholeDurationWithoutGaps)
{
    Clip clip{tone(0.5, 0.3, 200)};
    clip.loop = true;
    clip.duration = 3;
    const auto out = mix({trackOf(clip)}, 3, {}, raw());
    // Every 10 ms window of the loop carries signal: no dropouts at the seams.
    for (size_t w = 0; w + 480 <= out.frames(); w += 480) {
        float peak = 0;
        for (size_t i = w; i < w + 480; ++i) peak = std::max(peak, std::abs(out.left[i]));
        ASSERT_GT(peak, 0.1f) << "gap at " << w;
    }
}

TEST(AudioMix, DialogueDucksMusicOnlyWhileSpeaking)
{
    Track music = trackOf(Clip{tone(4, 0.2, 300)});
    music.duck = true;
    Clip speech{tone(1, 0.3, 1000)};
    speech.start = 2;
    Track dialogue = trackOf(speech);
    dialogue.dialogue = true;
    Ducking ducking;
    ducking.depth = 0.25;
    const auto with = mix({dialogue, music}, 4, ducking, raw());
    const auto alone = mix({music}, 4, ducking, raw());
    // Before speech the music is untouched, during it about 12 dB down.
    EXPECT_NEAR(with.left[Rate], alone.left[Rate], 1e-4);
    // Subtract the dialogue to measure the ducked music on its own.
    const auto speechOnly = mix({dialogue}, 4, ducking, raw());
    double ducked = 0, reference = 0;
    for (size_t i = size_t(2.5 * Rate); i < size_t(2.9 * Rate); ++i) {
        ducked += std::abs(with.left[i] - speechOnly.left[i]);
        reference += std::abs(alone.left[i]);
    }
    EXPECT_NEAR(ducked / reference, 0.25, 0.05);
}

TEST(AudioMix, LoudnessMatchesReferenceSine)
{
    // BS.1770: a 997 Hz sine at -20 dBFS on both channels reads about -20 LUFS.
    Buffer b = *tone(5, 0.1);
    EXPECT_NEAR(integratedLoudness(b), -20.0, 0.5);
    Buffer silence;
    silence.resize(Rate * 2);
    EXPECT_EQ(integratedLoudness(silence), -70);
}

TEST(AudioMix, NormalizesToTargetAndLimitsTruePeak)
{
    Track loud = trackOf(Clip{tone(6, 0.9, 440)});
    Master master;
    master.normalize = true;
    master.loudness = -16;
    master.truePeak = -1;
    Report report;
    mix({loud}, 6, {}, master, &report);
    EXPECT_NEAR(report.loudness, -16, 1.0);
    EXPECT_LE(report.truePeak, -0.8);
    // A hot transient is caught by the limiter.
    auto spike = std::make_shared<Buffer>(*tone(1, 0.2));
    spike->left[24000] = spike->right[24000] = 1.5f;
    Report hot;
    Master limitOnly;
    mix({trackOf(Clip{spike})}, 1, {}, limitOnly, &hot);
    EXPECT_LE(hot.truePeak, -0.8);
}

TEST(AudioMix, JitterIsDeterministicAndBounded)
{
    for (std::uint32_t i = 0; i < 200; ++i) {
        const double v = jitter(7, i, 2);
        EXPECT_GE(v, -1);
        EXPECT_LE(v, 1);
        EXPECT_EQ(v, jitter(7, i, 2));
    }
    EXPECT_NE(jitter(7, 1, 2), jitter(8, 1, 2));
}

TEST(AudioMix, CueWindowKeepsTailsAndDropsLaterCues)
{
    QJsonArray cues{QJsonObject{{"time", 9.5}, {"file", "a"}, {"gain", 0.5}, {"pan", -0.2}},
                    QJsonObject{{"time", 10.25}, {"file", "a"}},
                    QJsonObject{{"time", 20.0}, {"file", "a"}}};
    Track track;
    QString error;
    const Loader load = [](const QString &, QString *) { return tone(1, 0.1); };
    ASSERT_TRUE(cueTrack(cues, 10, 5, track, &error, load)) << error.toStdString();
    ASSERT_EQ(track.clips.size(), size_t(2));
    EXPECT_DOUBLE_EQ(track.clips[0].start, 0);
    EXPECT_DOUBLE_EQ(track.clips[0].in, 0);        // the source bounds are kept
    EXPECT_DOUBLE_EQ(track.clips[0].elapsed, 0.5); // the half second already played is skipped
    EXPECT_DOUBLE_EQ(track.clips[1].start, 0.25);
    EXPECT_DOUBLE_EQ(track.clips[0].gain, 0.5);
}

TEST(AudioMix, ValidatesTracks)
{
    EXPECT_TRUE(validateAudio(QJsonObject{}).isEmpty());
    const QJsonObject good{{"tracks", QJsonArray{QJsonObject{{"id", "m"}, {"kind", "music"},
        {"clips", QJsonArray{QJsonObject{{"file", "m.wav"}, {"start", 1}, {"fadeIn", 2}, {"loop", true}}}}}}},
        {"master", QJsonObject{{"loudness", -16}, {"truePeak", -1}}}};
    EXPECT_TRUE(validateAudio(good).isEmpty()) << validateAudio(good).toStdString();
    auto bad = good;
    bad["master"] = QJsonObject{{"loudness", 3}};
    EXPECT_FALSE(validateAudio(bad).isEmpty());
    bad = good;
    bad["tracks"] = QJsonArray{QJsonObject{{"id", "m"}, {"kind", "noise"}}};
    EXPECT_FALSE(validateAudio(bad).isEmpty());
    bad["tracks"] = QJsonArray{QJsonObject{{"id", "m"}, {"clips", QJsonArray{QJsonObject{{"file", "x"}, {"pitch", 9}}}}}};
    EXPECT_FALSE(validateAudio(bad).isEmpty());
    bad["tracks"] = QJsonArray{QJsonObject{{"id", "m"}, {"solo", "yes"}}};
    EXPECT_FALSE(validateAudio(bad).isEmpty());
    bad["tracks"] = QJsonArray{QJsonObject{{"id", "m"}, {"languages", "en-US"}}};
    EXPECT_FALSE(validateAudio(bad).isEmpty());
    EXPECT_FALSE(validateAudio(QJsonObject{{"sceneVolume", QJsonObject{{"foley", 9}}}}).isEmpty());
    bad["tracks"] = QJsonArray{QJsonObject{{"id", "m"}}, QJsonObject{{"id", "m"}}};
    EXPECT_FALSE(validateAudio(bad).isEmpty());
}

TEST(AudioMix, PcmRoundTrip)
{
    Buffer b = *tone(0.1, 0.5);
    const auto s16 = fromS16(toS16Stereo(b), 2);
    ASSERT_EQ(s16.frames(), b.frames());
    EXPECT_NEAR(s16.left[100], b.left[100], 1e-4);
    const auto f32 = fromF32Stereo(toF32Stereo(b));
    EXPECT_EQ(f32.right[77], b.right[77]);
}

namespace {
double peak(const Buffer &b, double from, double to)
{
    double p = 0;
    for (size_t i = size_t(from * Rate); i < size_t(to * Rate) && i < b.frames(); ++i) p = std::max(p, double(std::abs(b.left[i])));
    return p;
}
Buffer renderCue(const QJsonObject &cue, double first, double seconds, const std::shared_ptr<const Buffer> &source)
{
    Track track;
    QString error;
    const Loader load = [&](const QString &, QString *) { return source; };
    EXPECT_TRUE(cueTrack(QJsonArray{cue}, first, seconds, track, &error, load)) << error.toStdString();
    return mix({track}, seconds, {}, {});
}
}

TEST(AudioMix, LoopingCueKeepsPlayingLongAfterItStarted)
{
    // A one-second loop from scene time 0, rendered from 60 s: still playing, in phase.
    const auto source = tone(1, 0.5);
    const auto late = renderCue(QJsonObject{{"time", 0.0}, {"file", "a"}, {"loop", true}}, 60, 2, source);
    EXPECT_GT(peak(late, 0, 2), 0.3);
    const auto early = renderCue(QJsonObject{{"time", 0.0}, {"file", "a"}, {"loop", true}}, 2, 2, source);
    EXPECT_GT(peak(early, 0, 2), 0.3);
}

TEST(AudioMix, TrimmedCueKeepsItsFadeProgress)
{
    // A one-second fade-in already half done when the window opens starts near half gain.
    const auto source = tone(4, 0.8, 50);
    const auto cut = renderCue(QJsonObject{{"time", 0.0}, {"file", "a"}, {"fadeIn", 1.0}}, 0.5, 2, source);
    const double first = peak(cut, 0, 0.05);
    EXPECT_GT(first, 0.3);
    EXPECT_LT(first, 0.5);
}

TEST(AudioMix, LongOneShotStartedEarlierStillPlaysItsTail)
{
    // A 60-second sound started 40 s before the window: no fixed 30-second cutoff.
    const auto source = tone(60, 0.5, 100);
    const auto tail = renderCue(QJsonObject{{"time", 0.0}, {"file", "a"}}, 40, 5, source);
    EXPECT_GT(peak(tail, 0, 5), 0.3);
    // ...and a window after it ended is silent.
    Track after;
    QString error;
    const Loader load = [&](const QString &, QString *) { return source; };
    ASSERT_TRUE(cueTrack(QJsonArray{QJsonObject{{"time", 0.0}, {"file", "a"}}}, 61, 2, after, &error, load));
    EXPECT_TRUE(after.clips.empty());
}
