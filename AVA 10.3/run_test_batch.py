"""
Non-interactive test runner for AVA 10.3.
Plays all test_input_*.wav through CABLE Input and records from Hi-Fi Cable Output.
"""
import os, sys, glob, time
import numpy as np
import sounddevice as sd
import soundfile as sf

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
TEST_DIR   = os.path.join(SCRIPT_DIR, "build", "Release", "test_output")

# Device IDs from sounddevice — look up by name to avoid stale indices
def find_device(substring, kind):
    """Find a sounddevice index by name substring. kind='input' or 'output'."""
    import sounddevice as sd
    for i, d in enumerate(sd.query_devices()):
        hostapi = sd.query_hostapis(d['hostapi'])['name']
        if 'DirectSound' not in hostapi:
            continue
        if substring.lower() in d['name'].lower():
            if kind == 'output' and d['max_output_channels'] > 0:
                return i
            if kind == 'input' and d['max_input_channels'] > 0:
                return i
    raise RuntimeError(f"Could not find DirectSound device matching '{substring}' ({kind})")

OUTPUT_DEV = find_device("CABLE Input", "output")   # Play into CABLE Input
INPUT_DEV  = find_device("Hi-Fi Cable Output", "input")  # Record from Hi-Fi Cable Output

PRE_ROLL = 0.5
TAIL     = 1.0


def play_and_record(wav_path, output_device, input_device,
                    record_channels=2, pre_roll=PRE_ROLL, tail=TAIL):
    data, samplerate = sf.read(wav_path, dtype="float32")
    if data.ndim == 1:
        data = data.reshape(-1, 1)
    play_channels = data.shape[1]

    play_samples = data.shape[0]
    pre_samples  = int(pre_roll * samplerate)
    tail_samples = int(tail * samplerate)
    total_rec    = pre_samples + play_samples + tail_samples

    padded = np.zeros((total_rec, play_channels), dtype="float32")
    padded[pre_samples:pre_samples + play_samples] = data

    recorded = np.zeros((total_rec, record_channels), dtype="float32")
    rec_idx  = [0]
    play_idx = [0]

    def callback(indata, outdata, frames, time_info, status):
        if status:
            print(f"  [stream] {status}")
        end_r = min(rec_idx[0] + frames, total_rec)
        n = end_r - rec_idx[0]
        recorded[rec_idx[0]:end_r] = indata[:n, :record_channels]
        rec_idx[0] = end_r
        end_p = min(play_idx[0] + frames, padded.shape[0])
        n_p = end_p - play_idx[0]
        outdata[:n_p] = padded[play_idx[0]:end_p]
        outdata[n_p:] = 0.0
        play_idx[0] = end_p

    with sd.Stream(samplerate=samplerate, blocksize=1024,
                   device=(input_device, output_device),
                   channels=(record_channels, play_channels),
                   dtype="float32", callback=callback):
        duration = total_rec / samplerate
        start = time.time()
        while (time.time() - start) < duration + 0.5:
            time.sleep(0.1)

    return recorded[:rec_idx[0]], samplerate


def main():
    # Verify devices
    devs = sd.query_devices()
    print(f"Output device [{OUTPUT_DEV}]: {devs[OUTPUT_DEV]['name']}")
    print(f"Input  device [{INPUT_DEV}]:  {devs[INPUT_DEV]['name']}")

    wav_files = sorted(glob.glob(os.path.join(TEST_DIR, "*_A_source_*.wav")))
    print(f"\nFound {len(wav_files)} test files")

    results = []
    for i, wav_path in enumerate(wav_files):
        basename = os.path.basename(wav_path)
        # e.g. 001_A_source_17746498694123570.wav -> 001_B_result_17746498694123570.wav
        out_name = basename.replace("_A_source_", "_B_result_")
        out_path = os.path.join(TEST_DIR, out_name)

        print(f"[{i+1}/{len(wav_files)}] {basename}", end=" ", flush=True)
        try:
            recorded, sr = play_and_record(wav_path, OUTPUT_DEV, INPUT_DEV)
            sf.write(out_path, recorded, sr, subtype="PCM_24")
            peak = np.max(np.abs(recorded)) if recorded.size > 0 else 0.0
            print(f"OK  peak={peak:.4f}  samples={recorded.shape[0]}")
            results.append((basename, "OK", peak))
        except Exception as e:
            print(f"FAIL: {e}")
            results.append((basename, "FAIL", 0))
        time.sleep(0.3)

    ok = sum(1 for _, s, _ in results if s == "OK")
    print(f"\nDone: {ok}/{len(results)} passed")


if __name__ == "__main__":
    main()
