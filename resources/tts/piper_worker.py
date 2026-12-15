import gc
import io
import struct
import sys
import wave
from pathlib import Path

from piper_tts import PiperVoice, SynthesisConfig

ROOT = Path(__file__).resolve().parent
VOICES = ROOT / "voices"
voice = None
voice_name = None

def write_result(data):
    sys.stdout.buffer.write(struct.pack("<I", len(data)))
    if data:
        sys.stdout.buffer.write(data)
    sys.stdout.buffer.flush()

for request in sys.stdin:
    request = request.rstrip("\r\n")
    if not request:
        continue
    try:
        gender, text = request.split("\t", 1)
        name = "ru_RU-irina-medium" if gender == "F" else "ru_RU-ruslan-medium"
        if voice_name != name:
            voice = None
            gc.collect()
            model = VOICES / (name + ".onnx")
            voice = PiperVoice.load(model, config_path=Path(str(model) + ".json"))
            voice_name = name

        buffer = io.BytesIO()
        with wave.open(buffer, "wb") as wav_file:
            voice.synthesize_wav(text, wav_file, SynthesisConfig())
        write_result(buffer.getvalue())
    except Exception:
        write_result(b"")
