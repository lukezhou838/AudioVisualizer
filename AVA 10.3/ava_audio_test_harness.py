"""
AVA 10.3 Audio Test Harness
============================
Plays test_input WAV files through a selected audio output device,
records from a selected audio input device simultaneously,
and saves the captured audio with a name linked to the source file.

Usage:
    python ava_audio_test_harness.py

Requirements:
    pip install sounddevice soundfile numpy
"""

import os
import sys
import glob
import time
import argparse
import numpy as np
import sounddevice as sd
import soundfile as sf


# ── Configuration ──────────────────────────────────────────────────────────────

DEFAULT_INPUT_DIR = os.path.join(
    os.path.dirname(os.path.abspath(__file__)),
    "build", "Release", "test_output"
)
DEFAULT_OUTPUT_DIR = os.path.join(
    os.path.dirname(os.path.abspath(__file__)),
    "build", "Release", "test_output", "ava_captured"
)

# Extra seconds of recording after playback ends (capture tail / reverb)
RECORD_TAIL_SECONDS = 1.0

# Pre-roll silence before playback starts (lets AVA settle)
PRE_ROLL_SECONDS = 0.5


# ── Device helpers ─────────────────────────────────────────────────────────────

def list_devices():
    """Return all audio devices reported by the system."""
    return sd.query_devices()


def get_input_devices():
    """Return list of (index, name, max_input_channels) for input-capable devices."""
    devices = list_devices()
    result = []
    for i, d in enumerate(devices):
        if d["max_input_channels"] > 0:
            result.append((i, d["name"], d["max_input_channels"]))
    return result


def get_output_devices():
    """Return list of (index, name, max_output_channels) for output-capable devices."""
    devices = list_devices()
    result = []
    for i, d in enumerate(devices):
        if d["max_output_channels"] > 0:
            result.append((i, d["name"], d["max_output_channels"]))
    return result


def choose_device(device_list, direction: str) -> int:
    """Interactive menu to pick a device. Returns the device index."""
    print(f"\n{'=' * 60}")
    print(f"  Available {direction.upper()} devices")
    print(f"{'=' * 60}")
    for idx, (dev_id, name, channels) in enumerate(device_list):
        print(f"  [{idx:2d}]  (ID {dev_id:3d})  {name}  ({channels} ch)")
    print(f"{'=' * 60}")

    while True:
        try:
            choice = input(f"Select {direction} device number [0-{len(device_list)-1}]: ").strip()
            choice_int = int(choice)
            if 0 <= choice_int < len(device_list):
                selected = device_list[choice_int]
                print(f"  -> Selected: {selected[1]}")
                return selected[0]  # return the actual device ID
        except (ValueError, IndexError):
            pass
        print("  Invalid choice, try again.")


# ── Core: play + record ───────────────────────────────────────────────────────

def play_and_record(wav_path: str, output_device: int, input_device: int,
                    record_channels: int = 2,
                    pre_roll: float = PRE_ROLL_SECONDS,
                    tail: float = RECORD_TAIL_SECONDS) -> tuple:
    """
    Play *wav_path* on *output_device* while simultaneously recording from
    *input_device*.  Returns (recorded_numpy_array, samplerate).
    """
    # Read source
    data, samplerate = sf.read(wav_path, dtype="float32")
    if data.ndim == 1:
        data = data.reshape(-1, 1)
    play_channels = data.shape[1]

    # Total recording length = pre_roll + playback + tail
    play_samples = data.shape[0]
    pre_samples = int(pre_roll * samplerate)
    tail_samples = int(tail * samplerate)
    total_rec_samples = pre_samples + play_samples + tail_samples

    # Pre-pad the playback data with silence so recording starts first
    padded_play = np.zeros((pre_samples + play_samples + tail_samples, play_channels), dtype="float32")
    padded_play[pre_samples:pre_samples + play_samples] = data

    recorded = np.zeros((total_rec_samples, record_channels), dtype="float32")
    rec_idx = [0]
    play_idx = [0]

    def callback(indata, outdata, frames, time_info, status):
        if status:
            print(f"  [stream status] {status}")
        # Record
        end_r = min(rec_idx[0] + frames, total_rec_samples)
        n = end_r - rec_idx[0]
        recorded[rec_idx[0]:end_r] = indata[:n, :record_channels]
        rec_idx[0] = end_r

        # Play
        end_p = min(play_idx[0] + frames, padded_play.shape[0])
        n_p = end_p - play_idx[0]
        outdata[:n_p] = padded_play[play_idx[0]:end_p]
        outdata[n_p:] = 0.0
        play_idx[0] = end_p

    with sd.Stream(samplerate=samplerate,
                   blocksize=1024,
                   device=(input_device, output_device),
                   channels=(record_channels, play_channels),
                   dtype="float32",
                   callback=callback):
        # Wait until playback + tail is done
        duration = total_rec_samples / samplerate
        # Poll so we can show a simple progress indicator
        start = time.time()
        while (time.time() - start) < duration + 0.5:
            elapsed = time.time() - start
            pct = min(100, int(elapsed / duration * 100))
            print(f"\r    Progress: {pct:3d}%  ({elapsed:.1f}s / {duration:.1f}s)", end="", flush=True)
            time.sleep(0.1)
        print()

    return recorded[:rec_idx[0]], samplerate


# ── Main ───────────────────────────────────────────────────────────────────────

def main():
    parser = argparse.ArgumentParser(description="AVA 10.3 Audio Test Harness")
    parser.add_argument("--input-dir", default=DEFAULT_INPUT_DIR,
                        help="Directory containing test_input_*.wav files")
    parser.add_argument("--output-dir", default=DEFAULT_OUTPUT_DIR,
                        help="Directory to save captured recordings")
    parser.add_argument("--pre-roll", type=float, default=PRE_ROLL_SECONDS,
                        help="Seconds of silence before playback starts")
    parser.add_argument("--tail", type=float, default=RECORD_TAIL_SECONDS,
                        help="Seconds of extra recording after playback ends")
    parser.add_argument("--channels", type=int, default=2,
                        help="Number of channels to record (default: 2)")
    parser.add_argument("--list-devices", action="store_true",
                        help="Just list audio devices and exit")
    args = parser.parse_args()

    # ── List-only mode ──
    if args.list_devices:
        print("\nAll audio devices:\n")
        print(sd.query_devices())
        return

    # ── Discover test files ──
    pattern = os.path.join(args.input_dir, "test_input_*.wav")
    wav_files = sorted(glob.glob(pattern))
    if not wav_files:
        print(f"ERROR: No test_input_*.wav files found in:\n  {args.input_dir}")
        sys.exit(1)

    print(f"\nFound {len(wav_files)} test input file(s) in:\n  {args.input_dir}\n")

    # ── Device selection ──
    out_devices = get_output_devices()
    in_devices = get_input_devices()

    if not out_devices:
        print("ERROR: No output audio devices found.")
        sys.exit(1)
    if not in_devices:
        print("ERROR: No input audio devices found.")
        sys.exit(1)

    print("\n--- SELECT THE OUTPUT DEVICE (plays audio INTO Ava) ---")
    output_dev = choose_device(out_devices, "output")

    print("\n--- SELECT THE INPUT DEVICE (records audio FROM Ava) ---")
    input_dev = choose_device(in_devices, "input")

    # ── Prepare output directory ──
    os.makedirs(args.output_dir, exist_ok=True)
    print(f"\nRecordings will be saved to:\n  {args.output_dir}\n")

    # ── Optional: quick test beep ──
    answer = input("Play a short test tone to verify routing? [y/N]: ").strip().lower()
    if answer == "y":
        print("  Playing 440 Hz test tone for 1 second on output device...")
        test_sr = 44100
        t = np.linspace(0, 1.0, test_sr, endpoint=False, dtype="float32")
        tone = 0.3 * np.sin(2 * np.pi * 440 * t).reshape(-1, 1)
        sd.play(tone, samplerate=test_sr, device=output_dev)
        sd.wait()
        print("  Done. Did you hear it through AVA's input?\n")
        cont = input("Continue with the full test run? [Y/n]: ").strip().lower()
        if cont == "n":
            print("Aborted.")
            return

    # ── Sequential test run ──
    print(f"\n{'=' * 60}")
    print(f"  Starting sequential test: {len(wav_files)} files")
    print(f"  Pre-roll: {args.pre_roll}s | Tail: {args.tail}s | Channels: {args.channels}")
    print(f"{'=' * 60}\n")

    results = []
    for i, wav_path in enumerate(wav_files):
        basename = os.path.basename(wav_path)
        # Build output name: test_input_XXXX.wav  ->  ava_captured_XXXX.wav
        out_name = basename.replace("test_input_", "ava_captured_")
        out_path = os.path.join(args.output_dir, out_name)

        print(f"[{i+1}/{len(wav_files)}] {basename}")
        print(f"    -> {out_name}")

        try:
            recorded, sr = play_and_record(
                wav_path, output_dev, input_dev,
                record_channels=args.channels,
                pre_roll=args.pre_roll,
                tail=args.tail
            )

            # Save captured audio
            sf.write(out_path, recorded, sr, subtype="PCM_24")

            peak = np.max(np.abs(recorded)) if recorded.size > 0 else 0.0
            results.append((basename, "OK", f"peak={peak:.4f}"))
            print(f"    Saved ({recorded.shape[0]} samples, peak={peak:.4f})\n")

        except Exception as e:
            results.append((basename, "FAIL", str(e)))
            print(f"    ERROR: {e}\n")

        # Small gap between files so AVA can reset
        time.sleep(0.3)

    # ── Summary ──
    print(f"\n{'=' * 60}")
    print(f"  TEST RUN COMPLETE")
    print(f"{'=' * 60}")
    ok_count = sum(1 for _, status, _ in results if status == "OK")
    fail_count = len(results) - ok_count
    print(f"  Passed: {ok_count}  |  Failed: {fail_count}  |  Total: {len(results)}")
    print()

    if fail_count > 0:
        print("  Failed files:")
        for name, status, detail in results:
            if status == "FAIL":
                print(f"    - {name}: {detail}")
        print()

    # Write summary log
    log_path = os.path.join(args.output_dir, "test_run_log.txt")
    with open(log_path, "w", encoding="utf-8") as f:
        f.write(f"AVA 10.3 Audio Test Run\n")
        f.write(f"Date: {time.strftime('%Y-%m-%d %H:%M:%S')}\n")
        f.write(f"Output device ID: {output_dev}\n")
        f.write(f"Input device ID: {input_dev}\n")
        f.write(f"Pre-roll: {args.pre_roll}s  Tail: {args.tail}s  Channels: {args.channels}\n")
        f.write(f"Total files: {len(results)}  OK: {ok_count}  FAIL: {fail_count}\n")
        f.write(f"\n{'File':<55} {'Status':<8} {'Detail'}\n")
        f.write(f"{'-'*80}\n")
        for name, status, detail in results:
            f.write(f"{name:<55} {status:<8} {detail}\n")

    print(f"  Log saved to: {log_path}")


if __name__ == "__main__":
    main()
