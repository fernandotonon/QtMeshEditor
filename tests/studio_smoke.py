"""Opt-in end-to-end check using real local tools. No inference downloads."""

import json
from pathlib import Path
from subprocess import check_output
import sys
from tempfile import TemporaryDirectory


def run(*args):
    return check_output(args, text=True, timeout=90)


def check_movie(file):
    streams = json.loads(run("ffprobe", "-v", "error", "-show_streams", "-of", "json", file))["streams"]
    assert [s["codec_name"] for s in streams] == ["h264", "aac", "mov_text"]
    assert int(streams[0]["nb_frames"]) == 96
    assert all(abs(float(s["duration"]) - 4) < .05 for s in streams)
    assert file.with_suffix(".srt").read_text(encoding="utf-8").count("-->") == 2
    return run("ffmpeg", "-v", "error", "-xerror", "-i", file, "-map", "0:v", "-map", "0:a",
               "-f", "streamhash", "-hash", "sha256", "-").splitlines()


def main(renderer, folder):
    run("ffmpeg", "-loglevel", "error", "-f", "lavfi", "-i", "testsrc=size=320x180",
        "-frames:v", "1", folder / "still.png")
    run("ffmpeg", "-loglevel", "error", "-f", "lavfi", "-i", "testsrc2=size=320x180",
        "-t", "3", "-c:v", "libx264", folder / "clip.mp4")
    shots = []
    for file, motion, trim in [("still.png", "Push in", 0), ("clip.mp4", "Fit", 1)]:
        shots.append(dict(id=file, source=file, seconds=2, motion=motion, trim=trim, characterIds=[],
                          lines={"en-US": {"narration": "Hello."}, "pt-BR": {"narration": "Olá."}},
                          takes=[], selected=""))
    project = folder / "story.qtstudio"
    project.write_text(json.dumps(dict(version=1, id="demo", shots=shots, settings=dict(width=320, height=180, fps=24),
                                       languages=["en-US", "pt-BR"], characters=[], exports=[], jobs=[],
                                       tracks=dict(subtitles=True, speech=True, volume=100))), encoding="utf-8")
    run(renderer, project, "--approve-missing")
    run(renderer, project)
    saved = json.loads(project.read_text(encoding="utf-8"))
    assert len(saved["exports"]) == 2
    assert all(len(s["takes"]) == 1 for s in saved["shots"])
    for export in saved["exports"]:
        english, portuguese = [check_movie(folder / m["file"]) for m in export["movies"]]
        assert english[0] == portuguese[0] and english[1] != portuguese[1]
    run("ffmpeg", "-loglevel", "error", "-f", "lavfi", "-i", "sine=frequency=220",
        "-t", "1", "-ac", "2", folder / "score.wav")
    saved["tracks"].update(soundtrack="score.wav", soundtrackVolume=40, narrators={
        "en-US": dict(provider="espeak-ng", voice="en-us+m3", speed=90),
        "pt-BR": dict(provider="espeak-ng", voice="pt-br+f3", speed=110)})
    project.write_text(json.dumps(saved), encoding="utf-8")
    run(renderer, project)
    movies = json.loads(project.read_text(encoding="utf-8"))["exports"][-1]["movies"]
    assert [(m["voice"], m["speed"]) for m in movies] == [("en-us+m3", 90), ("pt-br+f3", 110)]
    for m, previous in zip(movies, (english, portuguese)):
        file = folder / m["file"]
        current = check_movie(file)
        assert previous[0] == current[0] and previous[1] != current[1]
        assert run("ffprobe", "-v", "error", "-select_streams", "a", "-show_entries",
                   "stream=channels", "-of", "csv=p=0", file).strip() == "2"
    saved = json.loads(project.read_text(encoding="utf-8"))
    saved["characters"] = [dict(id="hero", name="Speaker", voices={"en-US": {"voice": "en-us+f5"}})]
    saved["tracks"].update(effects="score.wav", effectsVolume=15, duck=True)
    saved["shots"][0]["lines"]["en-US"].update(narration="", speaker="hero", dialogue="Hello", delayMs=100)
    saved["shots"][1]["lines"]["en-US"].update(recording="score.wav", delayMs=200)
    saved["shots"][1]["fadeOut"] = True
    project.write_text(json.dumps(saved), encoding="utf-8")
    run(renderer, project)
    movie = json.loads(project.read_text(encoding="utf-8"))["exports"][-1]["movies"][0]
    assert movie["speakers"][0]["voice"]["voice"] == "en-us+f5"
    video, sound = check_movie(folder / movie["file"])
    assert video != english[0] and sound != english[1]
    print("Passed trim, bilingual export, reuse, narration, dialogue, recording, music, ducking, effects and fades")


if __name__ == "__main__":
    with TemporaryDirectory(prefix="Studio smoke ") as work:
        main(Path(sys.argv[1]).resolve(), Path(work))
