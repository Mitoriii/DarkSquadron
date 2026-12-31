"""make.py MODEL VOICES [WORK [WORDS]] : speak every radio line of the missions into launcher/voices.

MODEL is onnx/model.onnx and VOICES an .npz of the voices/*.bin files (float32, n x 1 x 256) of
https://huggingface.co/onnx-community/Kokoro-82M-v1.0-ONNX (Kokoro 82M, Apache 2.0). Needs the
Python packages kokoro-onnx and soundfile, and ffmpeg. The voice is synthetic: no actor's."""
import os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
import soundfile as sf
from kokoro_onnx import Kokoro
from lines import lines, name

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', '..', 'launcher', 'voices')
model, voices = sys.argv[1:3]
work = sys.argv[3] if len(sys.argv) > 3 else '/tmp/voices'
os.makedirs(work, exist_ok=True); os.makedirs(OUT, exist_ok=True)
only = sys.argv[4] if len(sys.argv) > 4 else ''          # only the lines that contain this; --new = the lines without a file
k = Kokoro(model, voices)

def radio(n):
    subprocess.run(['bash', os.path.join(HERE, 'radio.sh'), f'{work}/{n}-dry.wav', f'{work}/{n}.wav'], check=True)
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', f'{work}/{n}.wav', '-ac', '1', '-ar', '22050', '-c:a', 'libvorbis', '-q:a', '4', f'{OUT}/{n}.ogg'], check=True)

with ThreadPoolExecutor(3) as pool:
    jobs = []
    for t in lines():
        if os.path.exists(f'{OUT}/{name(t)}.ogg') if only == '--new' else only not in t:
            continue
        a, rate = k.create(t, voice='bm_george', speed=1.28 if len(t) > 45 else 1.12, lang='en-gb', sentence_pause=0.10, clause_pause=0.03, trim=False)
        sf.write(f'{work}/{name(t)}-dry.wav', a, rate)
        jobs.append(pool.submit(radio, name(t)))
    for j in jobs:
        j.result()
print(len(jobs), 'lines')
