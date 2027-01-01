#include "Project.h"
#include "Blender.h"
#include "Session.h"
#include "Speech.h"
#include "Production.h"
#include "VideoModels.h"
#include <QFile>
#include <QDataStream>
#include <QTemporaryDir>
#include <QEventLoop>
#include <QTimer>
#include <gtest/gtest.h>

namespace {
using namespace Studio;

TEST(StudioBlender, ListsNamedClipsWithoutLoadingGeometry)
{
    QTemporaryDir tmp;
    QByteArray json = R"({"animations":[{"name":"walk"},{},{"name":"jump"},{"name":"walk"}]})";
    while (json.size() % 4) json += ' ';
    const QStringList names{"walk", "jump"};
    QFile gltf(tmp.filePath("clips.gltf"));
    ASSERT_TRUE(gltf.open(QIODevice::WriteOnly));
    ASSERT_EQ(gltf.write(json), json.size());
    gltf.close();
    EXPECT_EQ(gltfClips(gltf.fileName()), names);
    QFile glb(tmp.filePath("clips.glb"));
    ASSERT_TRUE(glb.open(QIODevice::WriteOnly));
    QDataStream out(&glb);
    out.setByteOrder(QDataStream::LittleEndian);
    out << quint32(0x46546c67) << quint32(2) << quint32(20 + json.size())
        << quint32(json.size()) << quint32(0x4e4f534a);
    ASSERT_EQ(glb.write(json), json.size());
    glb.close();
    EXPECT_EQ(gltfClips(glb.fileName()), names);
    ASSERT_TRUE(glb.resize(23));
    EXPECT_TRUE(gltfClips(glb.fileName()).isEmpty());
}

TEST(StudioRenderer, ReportsDeviceChanges)
{
    QString message;
    MediaProgress progress({"render-scene"},[&](const QString &text,double){ message=text; });
    progress.consume("QTMESH_TRACE_BACKEND Metal/");
    progress.consume("Apple M5\nQTMESH_FRAME 1 2\n");
    EXPECT_TRUE(message.contains("Metal/Apple M5"));
    progress.consume("QTMESH_TRACE_BACKEND cpu fallback\nQTMESH_FRAME 2 2\n");
    EXPECT_TRUE(message.contains("cpu fallback"));
}

TEST(StudioBlender, ParsesPartialFrameReportsAndRejectsUntrustedExecutable)
{
    QList<double> fractions;
    MediaProgress progress({"--background", "--python-exit-code", "1"}, [&](const QString &, double fraction) {
        fractions.append(fraction);
    });
    progress.consume("noise\nQTMESH_FRA");
    progress.consume("ME 1 4\nQTMESH_FRAME 1 4\nQTMESH_FRAME 7 4\nQTMESH_FRAME 4 4\n");
    EXPECT_EQ(fractions, (QList<double>{.25, 1.0}));
    using namespace QtMesh;
    const auto registry = localProviders({});
    EXPECT_EQ(registry.select(Media::Model, Media::Clip, "blender.cycles"), "blender.cycles");
    auto exec = worker([] { return false; }, [](const QString &, double) {});
    exec.run = [](const QString &, const QStringList &) { ADD_FAILURE(); return QString("unexpected"); };
    EXPECT_FALSE(registry.execute("blender.cycles", Media::Model, Media::Clip,
        {{"source", "file.py"}, {"binary", "untrusted"}}, "out.mp4", exec).isEmpty());
}

TEST(StudioStory, SanitizesDraftAndPreservesApprovedMaterial)
{
    QJsonArray draft;
    const StoryRequest request{"en-US", {}, 1};
    EXPECT_FALSE(parseStory("{}", request, draft).isEmpty());
    EXPECT_FALSE(parseStory(R"({"shots":[{"seconds":99}]})", request, draft).isEmpty());
    ASSERT_TRUE(parseStory(R"({"shots":[{"description":"Gate","prompt":"A gate","seconds":4,"narration":"Go!",
        "source":"/private","selected":"x","generation":{"provider":"unknown"}}]})", request, draft).isEmpty());
    auto doc = project("Test");
    auto original = shot();
    original["selected"] = "take";
    original["takes"] = QJsonArray{QJsonObject{{"id", "take"}, {"file", "take.mp4"}}};
    doc["shots"] = QJsonArray{original};
    const auto appended = withDraft(doc, request, draft);
    const auto shots = appended["shots"].toArray();
    ASSERT_EQ(shots.size(), 2);
    EXPECT_EQ(shots.first().toObject(), original);
    EXPECT_TRUE(shots.last().toObject()["source"].toString().isEmpty());
    EXPECT_TRUE(shots.last().toObject()["generation"].toObject().isEmpty());
    EXPECT_TRUE(validate(appended).isEmpty());

    const StoryRequest translation{"en-US", "pt-BR", 1};
    EXPECT_FALSE(parseStory(R"({"shots":[{"number":2,"narration":"","subtitle":""}]})", translation, draft).isEmpty());
    ASSERT_TRUE(parseStory(R"({"shots":[{"number":1,"narration":"Vamos","subtitle":"Vamos!"}]})", translation, draft).isEmpty());
    const auto translated = withDraft(doc, translation, draft)["shots"].toArray().first().toObject();
    EXPECT_EQ(translated["takes"], original["takes"]);
    EXPECT_EQ(translated["selected"], original["selected"]);
    EXPECT_EQ(translated["lines"].toObject()["pt-BR"].toObject()["subtitle"].toString(), "Vamos!");
}

TEST(StudioStory, LocalModelDraftAndTranslation)
{
    const auto host = qEnvironmentVariable("QTMESH_TEST_HOST");
    const auto model = qEnvironmentVariable("QTMESH_TEST_GGUF");
    auto doc = project("Private draft");
    doc["story"] = "A scout approaches an abandoned outpost. A hammer echoes across the valley.";
    doc["shots"] = QJsonArray{};
    const auto exec = worker([] { return false; }, [](const QString &, double) {});
    const StoryRequest story{"en-US", {}, 2}, translation{"en-US", "pt-BR", 2};
    QJsonArray proposal;
    if (host.isEmpty() && model.isEmpty()) {
        for (const auto &request : {story, translation}) {
            EXPECT_EQ(draftStory(host, model, doc, request, exec, proposal),
                      QStringLiteral("Choose a local GGUF language model"));
            EXPECT_TRUE(proposal.isEmpty());
        }
        return;
    }
    auto error = draftStory(host, model, doc, story, exec, proposal);
    ASSERT_TRUE(error.isEmpty()) << error.toStdString();
    doc = withDraft(doc, story, proposal);
    error = draftStory(host, model, doc, translation, exec, proposal);
    ASSERT_TRUE(error.isEmpty()) << error.toStdString();
    doc = withDraft(doc, translation, proposal);
    EXPECT_TRUE(validate(doc).isEmpty());
    if (qEnvironmentVariableIsSet("QTMESH_TEST_DRAFT")) {
        const auto path = qEnvironmentVariable("QTMESH_TEST_DRAFT");
        ASSERT_FALSE(QFileInfo::exists(path));
        ASSERT_TRUE(save(path, doc).isEmpty());
    }
}

TEST(StudioTimeline, SplitKeepsFullTakeAndSupportsUndo)
{
    QTemporaryDir tmp;
    Session session;
    ASSERT_TRUE(session.open(QUrl::fromLocalFile(tmp.filePath("cut.qtstudio")), true));
    const QJsonObject take{{"id","original"}, {"file","master.mp4"}, {"seconds",5}};
    session.edit("shots", 0, {{"takes", QJsonArray{take}}, {"selected","original"},
        {"lines", QJsonObject{{"en-US",QJsonObject{{"narration","Hello"}}}}}});
    const auto before = session.data();
    EXPECT_FALSE(session.split(0, 5));
    ASSERT_TRUE(session.split(0, 2));
    auto shots = QJsonObject::fromVariantMap(session.data())["shots"].toArray();
    ASSERT_EQ(shots.size(), 2);
    EXPECT_EQ(shots.first().toObject()["takes"].toArray().first().toObject(), take);
    EXPECT_EQ(selectedTake(shots.first().toObject())["seconds"].toInt(), 2);
    EXPECT_TRUE(shots.last().toObject()["lines"].toObject().isEmpty());
    EXPECT_EQ(selectedTake(shots.last().toObject())["clipIn"].toInt(), 2);
    ASSERT_TRUE(session.split(1, 1));
    shots = QJsonObject::fromVariantMap(session.data())["shots"].toArray();
    EXPECT_EQ(selectedTake(shots.last().toObject())["clipIn"].toInt(), 3);
    session.undo(false);
    session.undo(false);
    EXPECT_EQ(session.data(), before);
}

TEST(StudioSpeech, CharacterVoiceOnlyOverridesSelectedLanguage)
{
    auto doc = project("dialogue");
    auto person = character();
    person["voices"] = QJsonObject{{"en-US", QJsonObject{{"provider","espeak-ng"},{"voice","en-us+f5"}}}};
    doc["characters"] = QJsonArray{person};
    const auto id = person["id"].toString();
    EXPECT_EQ(speakerSettings(doc,"en-US",id)["voice"].toString(),"en-us+f5");
    EXPECT_EQ(speakerSettings(doc,"pt-BR",id)["voice"].toString(),"pt-br");
    EXPECT_TRUE(speakerSettings(doc,"en-US","missing").isEmpty());
}

TEST(StudioSubtitles, CueFollowsItsSpeechAndNeverPassesTheCut)
{
    // Line spoken 0.7-3.2 s into a 6 s shot starting at 12 s: shown from 12.7 to 15.6 s.
    EXPECT_EQ(subtitleCue(3, 12000, 6000, 700, 3200, "Linha."),
              "3\n00:00:12,700 --> 00:00:15,600\nLinha.\n\n");
    // A very short line still stays 1.2 s on screen.
    EXPECT_EQ(subtitleCue(1, 0, 6000, 500, 900, "Oi."), "1\n00:00:00,500 --> 00:00:01,700\nOi.\n\n");
    // Speech running to the end of the shot is cut with the shot.
    EXPECT_EQ(subtitleCue(2, 60000, 3000, 200, 2900, "Fim."), "2\n00:01:00,200 --> 00:01:03,000\nFim.\n\n");
    // No speech: the cue spans the shot.
    EXPECT_EQ(subtitleCue(4, 3600000, 2000, -1, -1, "Card"), "4\n01:00:00,000 --> 01:00:02,000\nCard\n\n");
}

TEST(StudioSpeech, CharacterCanCloneItsOwnSampleInsteadOfTheNarrators)
{
    auto doc = project("dialogue");
    auto tracks = doc["tracks"].toObject();
    tracks["narrators"] = QJsonObject{{"pt-BR", QJsonObject{{"provider","qwen3-tts-1.7b-base"},{"voice","sample"},
                                                            {"sample","voices/narrator.wav"},{"sampleText","Narrador."}}}};
    doc["tracks"] = tracks;
    auto person = character();
    const QJsonObject own{{"provider","qwen3-tts-1.7b-base"},{"voice","sample"},
                          {"sample","voices/robot.wav"},{"sampleText","Robô."},{"effect","network"}};
    person["voices"] = QJsonObject{{"pt-BR", own}, {"en-US", QJsonObject{{"provider","qwen3-tts-1.7b-base"},
                                                                         {"sample","voices/robot.wav"}}}};
    doc["characters"] = QJsonArray{person};
    const auto id = person["id"].toString();
    const auto voice = speakerSettings(doc, "pt-BR", id);
    EXPECT_EQ(voice["sample"].toString(), "voices/robot.wav");
    EXPECT_EQ(voice["sampleText"].toString(), "Robô.");
    EXPECT_EQ(voice["effect"].toString(), "network");
    // A sample without its transcript is ignored: no narrator sample in en-US, so the narrator voice stays.
    EXPECT_FALSE(speakerSettings(doc, "en-US", id).contains("sample"));
}

TEST(StudioSpeech, ChoosesVoicePerLanguageAndRejectsInvalidOptions)
{
    const QJsonObject choice{{"provider", "espeak-ng"}, {"voice", "pt-br+f3"}, {"speed", 90}};
    const QJsonObject tracks{{"narrators", QJsonObject{{"pt-BR", choice}}}};
    const auto english = narratorSettings(tracks, "en-US");
    EXPECT_EQ(english["voice"].toString(), "en-us");
    EXPECT_EQ(english["speed"].toInt(), 100);
    auto portuguese = narratorSettings(tracks, "pt-BR");
    QTemporaryDir dir;
    const auto file = dir.filePath("Narrator test.wav");
    int calls = 0;
    auto execution = worker([] { return false; }, [](const QString &, double) {});
    execution.run = [&](const QString &program, const QStringList &args) {
        ++calls;
        EXPECT_EQ(program, "espeak-ng");
        EXPECT_EQ(args.value(args.indexOf("-v") + 1), "pt-br+f3");
        EXPECT_EQ(args.value(args.indexOf("-s") + 1), "142");
        EXPECT_FALSE(args.contains("Olá"));
        return QString();
    };
    const auto providers = localProviders({});
    ASSERT_TRUE(synthesize(portuguese, "Olá", file, execution, providers).isEmpty());
    portuguese["speed"] = 0;
    EXPECT_FALSE(synthesize(portuguese, "Olá", file, execution, providers).isEmpty());
    portuguese["speed"] = 90;
    portuguese["voice"] = "en-us";
    EXPECT_FALSE(synthesize(portuguese, "Olá", file, execution, providers).isEmpty());
    portuguese["provider"] = "missing";
    EXPECT_FALSE(synthesize(portuguese, "Olá", file, execution, providers).isEmpty());
    EXPECT_EQ(calls, 1);
}

TEST(StudioSpeech, PauseMarksSplitTheLineAndNeverReachSubtitles)
{
    auto parts = speechParts("Rukhar had a choice. [pause 0.8] Run, [PAUSE 0.35s] or defend the forge.");
    ASSERT_EQ(parts.size(), 3);
    EXPECT_EQ(parts[0].text, "Rukhar had a choice.");
    EXPECT_DOUBLE_EQ(parts[0].pauseAfter, .8);
    EXPECT_EQ(parts[1].text, "Run,");
    EXPECT_DOUBLE_EQ(parts[1].pauseAfter, .35);
    EXPECT_EQ(parts[2].text, "or defend the forge.");
    EXPECT_DOUBLE_EQ(parts[2].pauseAfter, 0);
    // A leading pause delays the first words; repeated marks add up.
    parts = speechParts("[pause 1] [pause .5] Then the furnace roared.");
    ASSERT_EQ(parts.size(), 2);
    EXPECT_TRUE(parts[0].text.isEmpty());
    EXPECT_DOUBLE_EQ(parts[0].pauseAfter, 1.5);
    EXPECT_EQ(parts[1].text, "Then the furnace roared.");
    EXPECT_EQ(speechParts("Plain line.").size(), 1);
    QString error;
    EXPECT_TRUE(speechParts("Too long [pause 12] wait", &error).isEmpty());
    EXPECT_FALSE(error.isEmpty());
    EXPECT_EQ(withoutPauseMarks("Run, [pause 0.3] or defend  the forge."), "Run, or defend the forge.");
}

TEST(StudioSpeech, PausedLineIsVoicedPerPhraseAndJoinedWithSilence)
{
    QTemporaryDir dir;
    const auto file = dir.filePath("line.wav");
    QStringList spoken, joined;
    auto execution = worker([] { return false; }, [](const QString &, double) {});
    execution.run = [&](const QString &program, const QStringList &args) {
        if (program == "espeak-ng") {
            QFile script(args.value(args.indexOf("-f") + 1));
            if (script.open(QIODevice::ReadOnly)) spoken << QString::fromUtf8(script.readAll());
        } else if (program == "ffmpeg") {
            joined = args;
        }
        return QString();
    };
    const QJsonObject voice{{"provider", "espeak-ng"}, {"voice", "en-us"}, {"speed", 100}, {"language", "en-US"},
                            {"direction", "Grave"}};
    ASSERT_TRUE(synthesize(voice, "A choice. [pause 0.75] Run.", file, execution, localProviders({})).isEmpty());
    EXPECT_EQ(spoken, (QStringList{"A choice.", "Run."}));
    ASSERT_FALSE(joined.isEmpty());
    EXPECT_EQ(joined.last(), file);
    EXPECT_TRUE(joined.contains("0.750"));
    EXPECT_TRUE(joined.contains("anullsrc=r=48000:cl=mono"));
    EXPECT_TRUE(joined.join(' ').contains("concat=n=3:v=0:a=1"));
}

TEST(StudioSpeech, SpeaksEveryLanguageOfTheGameAndNeverOffersQwenForPolishOrTurkish)
{
    const auto list = speechLanguages();
    for (const auto *language : {"en-US", "pt-BR", "de", "ru", "fr", "pl", "tr", "es", "it"})
        EXPECT_TRUE(list.contains(language)) << language;
    for (const auto *language : {"pl", "tr"})
        for (const auto &choice : narratorChoices(language))
            EXPECT_FALSE(choice.toMap()["provider"].toString().startsWith("qwen")) << language;
    for (const auto *language : {"de", "fr", "ru"}) {
        EXPECT_FALSE(narratorSampleSentence(language).isEmpty()) << language;
        EXPECT_FALSE(narratorChoices(language).isEmpty()) << language; // eSpeak NG at least
    }
}

TEST(StudioSpeech, NarratorSampleIsResolvedFromTheProjectAndRequiresItsTranscript)
{
    QTemporaryDir dir;
    const auto document = dir.filePath("film.qtstudio");
    ASSERT_TRUE(QDir(dir.path()).mkpath("film.qtstudio.media/voices"));
    QFile sample(dir.filePath("film.qtstudio.media/voices/narrator.wav"));
    ASSERT_TRUE(sample.open(QIODevice::WriteOnly));
    sample.write("RIFF");
    sample.close();
    QJsonObject voice{{"provider", "qwen3-tts-1.7b-base"}, {"voice", "sample"}, {"language", "en-US"},
                      {"sample", "film.qtstudio.media/voices/narrator.wav"}, {"sampleText", "Long ago."}};
    resolveSample(voice, document);
    EXPECT_EQ(QFileInfo(voice["sample"].toString()).canonicalFilePath(), QFileInfo(sample).canonicalFilePath());
    QJsonObject plain{{"provider", "espeak-ng"}};
    resolveSample(plain, document);
    EXPECT_FALSE(plain.contains("sample"));
    EXPECT_FALSE(narratorSampleSentence("en-US").isEmpty());
    EXPECT_FALSE(narratorSampleSentence("pt-BR").isEmpty());
}

TEST(StudioSpeech, KeepsLanguagePreferencesAcrossUndoAndReopen)
{
    QTemporaryDir tmp;
    const auto path = QUrl::fromLocalFile(tmp.filePath("test.qtstudio"));
    Session session;
    ASSERT_TRUE(session.open(path, true));
    auto tracks = session.data()["tracks"].toJsonObject();
    const auto choice = session.voices("en-US").at(1).toMap();
    tracks["narrators"] = QJsonObject{{"en-US", QJsonObject::fromVariantMap(choice)}};
    session.edit("", 0, {{"tracks", tracks}});
    EXPECT_EQ(session.narrator("en-US")["voice"], choice["voice"]);
    session.undo(false);
    EXPECT_EQ(session.narrator("en-US")["voice"].toString(), "en-us");
    session.undo(true);
    session.shutdown();
    Session reopened;
    ASSERT_TRUE(reopened.open(path, false));
    EXPECT_EQ(reopened.narrator("en-US")["voice"], choice["voice"]);
    EXPECT_EQ(reopened.narrator("pt-BR")["voice"].toString(), "pt-br");
}

TEST(StudioSpeech, AuditionCreatesPlayableSampleWithoutChangingStoryboard)
{
    if (QtMesh::executable("espeak-ng").isEmpty()) GTEST_SKIP() << "No local eSpeak NG";
    QTemporaryDir tmp;
    Session session;
    ASSERT_TRUE(session.open(QUrl::fromLocalFile(tmp.filePath("preview.qtstudio")), true));
    const auto before = session.data();
    QUrl sample;
    QEventLoop wait;
    QObject::connect(&session, &Session::voiceReady, &wait, [&](QUrl file) {
        sample = file;
        wait.quit();
    });
    QTimer::singleShot(8000, &wait, &QEventLoop::quit);
    session.previewVoice("en-US", "Hear the hammer.");
    EXPECT_TRUE(session.busy());
    wait.exec();
    EXPECT_FALSE(session.busy());
    QFile audio(sample.toLocalFile());
    ASSERT_TRUE(audio.open(QIODevice::ReadOnly)) << session.status().toStdString();
    EXPECT_EQ(audio.read(4), QByteArray("RIFF"));
    EXPECT_GT(audio.size(), 44);
    EXPECT_EQ(before, session.data());
}

TEST(StudioVideo, TracksSamplerDecoderAndEncoderAcrossProcessReads)
{
    QList<double> values;
    QStringList stages;
    auto report = [&](const QString &text, double fraction) {
        stages << text;
        values << fraction;
    };
    MediaProgress neural({"-M", "vid_gen", "--steps", "4"}, report);
    neural.consume("\r  |###| 1/4 - 22MB/s\r  |=> | 1/");
    EXPECT_TRUE(values.isEmpty());
    neural.consume("4 - 2.40s/it");
    ASSERT_EQ(values.size(), 1);
    EXPECT_EQ(values.last(), .25);
    neural.consume("\r|==>| 2/4 - 2it/s\r|====| 4/4 - 2.44s/it\n[V] Wan VAE tem");
    neural.consume("poral tile 1/3: latent frames [0, 1)\n[V] Wan VAE temporal tile 2/3: latent frames [1, 2)\n");
    EXPECT_EQ(values, QList<double>({.25, .5, -1, 0, 1.0/3}));
    EXPECT_TRUE(stages.last().contains("group 2 of 3"));
    MediaProgress encode({"-progress", "pipe:2", "-frames:v", "48"}, report);
    encode.consume("frame=2");
    encode.consume("4\nfps=0.00\nframe=48\nprogress=end\n");
    EXPECT_EQ(values.mid(5), QList<double>({.5, 1}));
}

TEST(StudioVideo, DecodeProgressContinuesAcrossSpatialRegions)
{
    QList<double> values;
    MediaProgress decoder({"-M", "vid_gen", "--steps", "20"},
        [&](const QString &, double value) { values << value; });
    decoder.consume("[V] processing 2 tiles --- tiling.cpp:201\n");
    for (int i = 0; i < 2; ++i) {
        decoder.consume("[V] Wan VAE temporal tile 1/2: latent frames [0,1)\n");
        decoder.consume("[V] Wan VAE temporal tile 2/2: latent frames [1,2)\n");
    }
    EXPECT_EQ(values, QList<double>({0, .25, .5, .75}));
}

TEST(StudioVideo, WanPresetsIncludeDetailAndOptionalAnchor)
{
    const auto &wan = videoModels().first();
    QJsonObject options{{"source", "frame.png"}, {"seconds", 1},
        {"settings", QJsonObject{{"width", 1920}, {"height", 1080}}}};
    auto params = videoParameters(wan, options);
    EXPECT_EQ(params["width"].toInt(), 832);
    EXPECT_EQ(params["steps"].toInt(), 36);
    const auto defaultArgs = videoArguments(wan, options, "clip.avi");
    ASSERT_TRUE(defaultArgs.contains("-n"));
    EXPECT_TRUE(defaultArgs.value(defaultArgs.indexOf("-n")+1).contains("blurry"));
    options["generation"] = QJsonObject{{"avoidArtifacts", false}};
    EXPECT_FALSE(videoArguments(wan, options, "clip.avi").contains("-n"));
    options["negativePrompt"] = "custom exclusion";
    EXPECT_EQ(videoParameters(wan, options)["negativePrompt"].toString(), "custom exclusion");
    options.remove("negativePrompt");
    options["generation"] = QJsonObject{{"size", 832}};
    params = videoParameters(wan, options);
    EXPECT_EQ(params["tileSize"].toString(), "448x272");
    EXPECT_EQ(params["width"].toInt(), 832);
    EXPECT_EQ(params["height"].toInt(), 480);
    EXPECT_EQ(params["steps"].toInt(), 36);
    EXPECT_FALSE(videoArguments(wan, options, "clip.avi").contains("--end-img"));
    options["generation"] = QJsonObject{{"anchor", true}, {"large", false}};
    EXPECT_EQ(videoParameters(wan, options)["width"].toInt(), 384);
    options["settings"] = QJsonObject{{"width", 720}, {"height", 1280}};
    options["generation"] = QJsonObject{{"anchor", true}, {"size", 640}, {"steps", 28}};
    auto args = videoArguments(wan, options, "clip.avi");
    EXPECT_TRUE(args.contains("--temporal-tiling"));
    EXPECT_EQ(args.value(args.indexOf("--vae-tile-size")+1), "352x352");
    EXPECT_EQ(args.value(args.indexOf("--params-backend")+1), "disk");
    EXPECT_FALSE(args.contains("--offload-to-cpu"));
    EXPECT_EQ(args.value(args.indexOf("--end-img")+1), "frame.png");
    EXPECT_EQ(args.value(args.indexOf("-W")+1), "352");
    EXPECT_EQ(args.value(args.indexOf("-H")+1), "640");
    EXPECT_EQ(args.value(args.indexOf("--steps")+1), "28");
    options.remove("source");
    EXPECT_FALSE(videoArguments(wan, options, "clip.avi").contains("--end-img"));
}

TEST(StudioVideo, DownloadManifestsArePinnedAndComplete)
{
    for (const auto &profile : videoModels()) {
        ASSERT_FALSE(profile.weights.isEmpty());
        QSet<QString> files;
        for (const auto &weight : profile.weights) {
            EXPECT_GT(weight.bytes, 0);
            EXPECT_EQ(weight.sha256.size(), 64);
            EXPECT_EQ(QByteArray::fromHex(weight.sha256.toLatin1()).toHex(), weight.sha256.toLatin1());
            EXPECT_TRUE(weight.url.startsWith("https://huggingface.co/"));
            EXPECT_EQ(weight.url.section("/resolve/", 1).section('/', 0, 0).size(), 40);
            EXPECT_TRUE(weight.url.endsWith("/" + weight.filename));
            EXPECT_EQ(QFileInfo(weight.filename).fileName(), weight.filename);
            EXPECT_FALSE(files.contains(weight.filename));
            files.insert(weight.filename);
        }
    }
}

TEST(StudioVideo, CompatibleProfilesAndFrameCounts)
{
    using namespace QtMesh;
    const auto registry = localProviders({});
    EXPECT_EQ(registry.select(Media::Image, Media::Clip), "ffmpeg.motion");
    EXPECT_EQ(registry.select(Media::Clip, Media::Clip), "ffmpeg.trim");
    for (const auto &profile : videoModels()) {
        EXPECT_EQ(registry.select(Media::Text, Media::Clip, profile.id + ".t2v"), profile.id + ".t2v");
        EXPECT_EQ(registry.select(Media::Image, Media::Clip, profile.id + ".i2v"), profile.id + ".i2v");
        EXPECT_TRUE(registry.select(Media::Clip, Media::Clip, profile.id + ".i2v").isEmpty());
        const auto options = QJsonObject{{"prompt", "A moving camera"}, {"seconds", 2},
            {"settings", QJsonObject{{"width", 640}, {"height", 360}}},
            {"generation", QJsonObject{{"seed", 27}, {"steps", 9}}}};
        const auto args = videoArguments(profile, options, "/tmp/sample.avi");
        EXPECT_EQ(args.value(args.indexOf("-M") + 1), "vid_gen");
        EXPECT_EQ(args.value(args.indexOf("-p") + 1), "A moving camera");
        EXPECT_EQ(args.value(args.indexOf("-s") + 1), "27");
        EXPECT_EQ(args.value(args.indexOf("--steps") + 1), "9");
        EXPECT_EQ(args.value(args.indexOf("--video-frames") + 1), profile.id == "minimax-h3" ? "56" : "49");
        EXPECT_FALSE(args.contains("--init-img"));
        auto image = options;
        image["source"] = "/tmp/first frame.png";
        const auto conditioned = videoArguments(profile, image, "/tmp/sample.avi");
        EXPECT_EQ(conditioned.value(conditioned.indexOf("--init-img") + 1), "/tmp/first frame.png");
        for (const auto &weight : profile.weights)
            EXPECT_TRUE(args.value(args.indexOf(weight.flag) + 1).endsWith(weight.filename));
    }
}

TEST(StudioVideo, InvalidRequestsDoNotStartInference)
{
    using namespace QtMesh;
    const auto registry = localProviders({});
    Execution exec{[] { return false; }, [](const QString &) {},
        [](const QString &, const QStringList &) -> QString { ADD_FAILURE(); return "unexpected"; }};
    const auto id = "wan2.2-5b.t2v";
    QJsonObject options{{"seconds", 2}};
    EXPECT_TRUE(registry.execute(id, Media::Text, Media::Clip, options, {}, exec).contains("prompt"));
    options["prompt"] = "A running dog";
    options["seconds"] = 20;
    EXPECT_TRUE(registry.execute(id, Media::Text, Media::Clip, options, {}, exec).contains("seconds"));
    options["seconds"] = 2;
    options["source"] = "a.png";
    EXPECT_TRUE(registry.execute(id, Media::Text, Media::Clip, options, {}, exec).contains("Reference"));
}

TEST(StudioVideo, TextGenerationNeedsNoSourceAndPreservesApproval)
{
    using namespace QtMesh;
    QTemporaryDir tmp;
    Providers mock;
    ASSERT_TRUE(mock.add({"wan2.2-5b.t2v", "Fixture", Media::Text, Media::Clip, {}, "CPU", "MIT", {}},
        [](const QJsonObject &args, const QString &file, const Execution &) -> QString {
            EXPECT_TRUE(args["source"].toString().isEmpty());
            EXPECT_EQ(args["prompt"].toString(), "The test");
            QFile result(file);
            return result.open(QIODevice::WriteOnly) && result.write("fixture") == 7 ? QString() : "error";
        }));
    auto doc = project("Test");
    auto item = shot();
    item["prompt"] = "The test";
    item["generation"] = QJsonObject{{"provider", "wan2.2-5b.t2v"}, {"seed", 89}};
    doc["shots"] = QJsonArray{item};
    Request request{tmp.filePath("test.qtstudio"), {}, 0, {}, true};
    const auto exec = worker([] { return false; }, [](const QString &, double) {});
    ASSERT_TRUE(produce(request, doc, exec, mock).isEmpty());
    const auto original = selectedTake(doc["shots"].toArray().first().toObject());
    EXPECT_EQ(original["generation"].toObject()["seed"].toInt(), 89);
    request.approveMissing = false;
    ASSERT_TRUE(produce(request, doc, exec, mock).isEmpty());
    const auto after = doc["shots"].toArray().first().toObject();
    EXPECT_EQ(after["takes"].toArray().size(), 2);
    EXPECT_EQ(selectedTake(after), original);
}

TEST(StudioProject, AtomicRoundTripAndRejectUnknownVersions)
{
    QTemporaryDir tmp;
    const auto path = tmp.filePath("story.qtstudio");
    auto doc = project("One");
    doc["characters"] = QJsonArray{character()};
    ASSERT_TRUE(save(path, doc).isEmpty());
    auto invalid = doc;
    invalid["version"] = 2;
    EXPECT_FALSE(save(path, invalid).isEmpty());
    QJsonObject copy;
    ASSERT_TRUE(read(path, copy).isEmpty());
    EXPECT_EQ(doc, copy);
    auto shots = copy["shots"].toArray();
    shots.append(shots.first().toObject());
    copy["shots"] = shots;
    EXPECT_FALSE(validate(copy).isEmpty());
    EXPECT_EQ(QtMesh::reference(path, tmp.filePath("poster.png")), "poster.png");
    EXPECT_EQ(QtMesh::resolve(path, "poster.png"), tmp.filePath("poster.png"));
}

TEST(StudioSession, StoryboardEditsSurviveReopenAndLock)
{
    QTemporaryDir tmp;
    auto url = QUrl::fromLocalFile(tmp.filePath("episode.qtstudio"));
    Session other;
    {
        Session session;
        ASSERT_TRUE(session.open(url, true));
        EXPECT_FALSE(other.open(url, false));
        session.edit("shots", 0, {{"description", "First"}});
        EXPECT_EQ(session.arrange("duplicate", 0), 1);
        session.edit("shots", 1, {{"description", "Second"}});
        EXPECT_EQ(session.arrange("left", 1), 0);
        session.arrange("delete", 1);
        session.undo(false);
        session.undo(true);
        session.undo(false);
        session.arrange("character", 0);
        session.edit("characters", 0, {{"name", "Jo"}, {"image", "portrait.png"}});
    }
    ASSERT_TRUE(other.open(url, false));
    auto shots = other.data()["shots"].toList();
    ASSERT_EQ(shots.size(), 2);
    EXPECT_EQ(shots.first().toMap()["description"].toString(), "Second");
    EXPECT_EQ(other.data()["characters"].toList().first().toMap()["image"].toString(), "portrait.png");
}

TEST(StudioProduction, OrbitUsesOgreEvenWhenBlenderIsRegistered)
{
    QTemporaryDir tmp;
    QFile model(tmp.filePath("model.glb"));
    ASSERT_TRUE(model.open(QIODevice::WriteOnly));
    model.close();
    auto doc = project("Orbit");
    auto card = shot();
    card["source"] = "model.glb";
    card["motion"] = "Orbit";
    doc["shots"] = QJsonArray{card};
    auto exec = worker([] { return false; }, [](const QString &, double) {});
    exec.run = [](const QString &program, const QStringList &args) {
        EXPECT_EQ(program, "editor");
        EXPECT_EQ(args.value(0), "turntable");
        return QString("Reached Ogre");
    };
    Request request{tmp.filePath("orbit.qtstudio"), {}, 0, {}};
    EXPECT_EQ(produce(request, doc, exec, localProviders("editor")), "Reached Ogre");
}

TEST(StudioProduction, TypedMockGenerationCancellationAndApproval)
{
    using namespace QtMesh;
    QTemporaryDir tmp;
    auto doc = project("Mock");
    auto item = shot();
    item["source"] = "fake.png";
    QFile still(tmp.filePath("fake.png"));
    ASSERT_TRUE(still.open(QIODevice::WriteOnly));
    still.close();
    doc["shots"] = QJsonArray{item};
    Providers mock;
    auto operation = [](const QJsonObject &, const QString &file, const Execution &) -> QString {
        QFile result(file);
        return result.open(QIODevice::WriteOnly) && result.write("take") == 4 ? QString() : "write failed";
    };
    Provider spec{"test-only", "Mock", Media::Image, Media::Clip, {}, "CPU", "MIT", {}};
    ASSERT_TRUE(mock.add(spec, operation));
    EXPECT_FALSE(mock.add(spec, operation));
    EXPECT_EQ(mock.select(Media::Image, Media::Clip), spec.id);
    EXPECT_TRUE(mock.select(Media::Image, Media::Clip, "absent").isEmpty());
    bool cancel = true;
    auto exec = worker([&] { return cancel; }, [](const QString &, double) {});
    Request request{tmp.filePath("mock.qtstudio"), {}, 0, {}};
    EXPECT_EQ(produce(request, doc, exec, mock), "Cancelled");
    cancel = false;
    EXPECT_FALSE(mock.execute(spec.id, Media::Text, Media::Clip, {}, {}, exec).isEmpty());
    ASSERT_TRUE(produce(request, doc, exec, mock).isEmpty());
    auto generated = doc["shots"].toArray().first().toObject();
    EXPECT_TRUE(selectedTake(generated).isEmpty());
    ASSERT_EQ(generated["takes"].toArray().size(), 1);
    request.shotIndex = -1;
    request.languages = QStringList{"en-US"};
    EXPECT_TRUE(produce(request, doc, exec, mock).contains("Approve"));
    QJsonObject stored;
    ASSERT_TRUE(read(request.document, stored).isEmpty());
    EXPECT_EQ(stored["shots"], doc["shots"]);
    EXPECT_EQ(stored["jobs"].toArray().last().toObject()["status"].toString(), "Failed");
}
}

TEST(StudioCinematic, ProviderHonorsCameraRangeAndProgress)
{
    using namespace QtMesh;
    const auto providers = Studio::localProviders("renderer");
    EXPECT_EQ(providers.select(Media::Scene,Media::Clip),"qtmesh.cinematic");
    auto exec = Studio::worker([] {return false;}, [](const QString &, double) {});
    QStringList args;
    exec.run = [&](const QString &binary,const QStringList &arguments) {
        EXPECT_EQ(binary,"renderer");
        args=arguments;
        return QString();
    };
    QJsonObject options{{"source","forge.qmscene"},{"seconds",5},
        {"settings",QJsonObject{{"fps",24},{"width",1920},{"height",1080}}},
        {"generation",QJsonObject{{"sceneCamera","Wide"},{"firstFrame",12}}}};
    EXPECT_TRUE(providers.execute("qtmesh.cinematic", Media::Scene,Media::Clip,options,"take.mp4",exec).isEmpty());
    EXPECT_EQ(args.value(0),"render-scene");
    EXPECT_EQ(args.value(args.indexOf("--end")+1),"132");
    EXPECT_EQ(args.value(args.indexOf("--camera")+1),"Wide");
    EXPECT_FALSE(args.contains("--passes"));
    options["generation"]=QJsonObject{{"conditioning",true}};
    EXPECT_TRUE(providers.execute("qtmesh.cinematic",Media::Scene,Media::Clip,options,"take.mp4",exec).isEmpty());
    EXPECT_EQ(args.value(args.indexOf("--passes")+1),"all");
    double fraction = 0;
    Studio::MediaProgress progress(args,[&](const QString &, double v){fraction=v;});
    progress.consume("QTMESH_FRA");
    progress.consume("ME 60 120\n");
    EXPECT_DOUBLE_EQ(fraction,.5);
}

#include <QSettings>
#include <QScopeGuard>

TEST(StudioSession, RecentProjectsArePersistentUniqueAndLimitedToTen)
{
    QSettings settings;
    const auto key = "Studio/recentProjects";
    const auto before = settings.value(key);
    auto reset = qScopeGuard([&] {
        if (before.isValid()) settings.setValue(key, before);
        else settings.remove(key);
    });
    settings.remove(key);
    QTemporaryDir dir;
    const auto url = [&](int i) { return QUrl::fromLocalFile(dir.filePath(QString("Cut %1.qtstudio").arg(i))); };
    {
        Studio::Session session;
        for (int i = 0; i < 11; ++i) ASSERT_TRUE(session.open(url(i), true));
        ASSERT_TRUE(session.open(url(4), false));
        EXPECT_FALSE(session.open(url(23), false));
    }
    Studio::Session reopened;
    const auto recent = reopened.recentProjects();
    ASSERT_EQ(recent.size(), 10);
    EXPECT_EQ(recent.first().toMap()["url"].toUrl(), url(4));
    EXPECT_EQ(recent.at(1).toMap()["url"].toUrl(), url(10));
    EXPECT_EQ(recent.last().toMap()["url"].toUrl(), url(1));
    ASSERT_TRUE(QFile::remove(url(4).toLocalFile()));
    EXPECT_EQ(reopened.recentProjects().size(), 9);
}

TEST(StudioProject, AcceptsAudioTimelineAndExportQuality)
{
    auto doc = project("Audio");
    auto settings = doc["settings"].toObject();
    settings["crf"] = 17;
    settings["preset"] = "slow";
    settings["audioBitrate"] = 256;
    settings["supersample"] = 2;
    doc["settings"] = settings;
    doc["audio"] = QJsonObject{{"master", QJsonObject{{"loudness", -16}, {"truePeak", -1}}},
        {"tracks", QJsonArray{QJsonObject{{"id", "music"}, {"kind", "music"},
            {"clips", QJsonArray{QJsonObject{{"file", "music.wav"}, {"fadeOut", 2}}}}}}}};
    EXPECT_TRUE(validate(doc).isEmpty()) << validate(doc).toStdString();
    // Documents written before the audio timeline still validate unchanged.
    EXPECT_TRUE(validate(project("Legacy")).isEmpty());
}

TEST(StudioProject, RejectsInvalidExportAndShotFields)
{
    auto bad = [](const QString &key, const QJsonValue &value) {
        auto doc = project("Bad");
        auto settings = doc["settings"].toObject();
        settings[key] = value;
        doc["settings"] = settings;
        return validate(doc);
    };
    EXPECT_FALSE(bad("crf", 52).isEmpty());
    EXPECT_FALSE(bad("preset", "placebo-ish").isEmpty());
    EXPECT_FALSE(bad("supersample", 3).isEmpty());
    auto doc = project("Disabled");
    doc["audio"] = QJsonObject{{"tracks", QJsonArray{QJsonObject{{"id", "x"}, {"kind", "noise"}}}}};
    EXPECT_FALSE(validate(doc).isEmpty());
}

TEST(StudioSpeech, VoiceEffectsAreFixedPresets)
{
    QString error;
    EXPECT_TRUE(voiceEffectFilter("", &error).isEmpty());
    EXPECT_TRUE(error.isEmpty());
    for (const auto &name : voiceEffects()) {
        EXPECT_FALSE(voiceEffectFilter(name, &error).isEmpty()) << name.toStdString();
        EXPECT_TRUE(error.isEmpty());
    }
    EXPECT_TRUE(voiceEffectFilter("volume=10,afftfilt", &error).isEmpty());
    EXPECT_FALSE(error.isEmpty());
}
