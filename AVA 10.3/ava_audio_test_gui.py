"""
AVA 10.3 Audio Test Harness — GUI
===================================
Plays test_input WAV files through a selected output device,
records from a selected input device simultaneously,
and saves captured audio with names linked to the source files.

Requirements:
    pip install sounddevice soundfile numpy
"""

import os
import sys
import glob
import time
import threading
import tkinter as tk
from tkinter import ttk, filedialog, messagebox
import numpy as np
import sounddevice as sd
import soundfile as sf


# ── Defaults ───────────────────────────────────────────────────────────────────

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
DEFAULT_INPUT_DIR = os.path.join(SCRIPT_DIR, "build", "Release", "test_output")
DEFAULT_OUTPUT_DIR = os.path.join(SCRIPT_DIR, "build", "Release", "test_output", "ava_captured")


# ── Audio helpers ──────────────────────────────────────────────────────────────

def get_input_devices():
    devices = sd.query_devices()
    return [(i, d["name"], d["max_input_channels"])
            for i, d in enumerate(devices) if d["max_input_channels"] > 0]


def get_output_devices():
    devices = sd.query_devices()
    return [(i, d["name"], d["max_output_channels"])
            for i, d in enumerate(devices) if d["max_output_channels"] > 0]


def play_and_record(wav_path, output_device, input_device,
                    record_channels=2, pre_roll=0.5, tail=1.0,
                    progress_cb=None, cancel_flag=None):
    """Play wav_path and record simultaneously. Returns (array, samplerate)."""
    data, samplerate = sf.read(wav_path, dtype="float32")
    if data.ndim == 1:
        data = data.reshape(-1, 1)
    play_channels = data.shape[1]

    play_samples = data.shape[0]
    pre_samples = int(pre_roll * samplerate)
    tail_samples = int(tail * samplerate)
    total_rec_samples = pre_samples + play_samples + tail_samples

    padded = np.zeros((total_rec_samples, play_channels), dtype="float32")
    padded[pre_samples:pre_samples + play_samples] = data

    recorded = np.zeros((total_rec_samples, record_channels), dtype="float32")
    rec_idx = [0]
    play_idx = [0]

    def callback(indata, outdata, frames, time_info, status):
        end_r = min(rec_idx[0] + frames, total_rec_samples)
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
        duration = total_rec_samples / samplerate
        start = time.time()
        while (time.time() - start) < duration + 0.5:
            if cancel_flag and cancel_flag.is_set():
                break
            if progress_cb:
                elapsed = time.time() - start
                progress_cb(min(1.0, elapsed / duration))
            time.sleep(0.05)

    return recorded[:rec_idx[0]], samplerate


# ── GUI Application ───────────────────────────────────────────────────────────

class AvaTestApp:
    def __init__(self, root):
        self.root = root
        self.root.title("AVA 10.3 — Audio Test Harness")
        self.root.geometry("900x720")
        self.root.minsize(750, 600)

        self.cancel_flag = threading.Event()
        self.running = False
        self.wav_files = []

        # Device lists (id, name, channels)
        self.input_devs = get_input_devices()
        self.output_devs = get_output_devices()

        self._build_ui()
        self._scan_files()

    # ── UI construction ────────────────────────────────────────────────────

    def _build_ui(self):
        pad = dict(padx=8, pady=4)

        # ── Top frame: directories ──
        dir_frame = ttk.LabelFrame(self.root, text="Directories")
        dir_frame.pack(fill="x", **pad)

        ttk.Label(dir_frame, text="Input folder (test_input_*.wav):").grid(
            row=0, column=0, sticky="w", padx=4, pady=2)
        self.input_dir_var = tk.StringVar(value=DEFAULT_INPUT_DIR)
        ttk.Entry(dir_frame, textvariable=self.input_dir_var, width=70).grid(
            row=0, column=1, sticky="ew", padx=4, pady=2)
        ttk.Button(dir_frame, text="Browse…", command=self._browse_input).grid(
            row=0, column=2, padx=4, pady=2)

        ttk.Label(dir_frame, text="Output folder (saved recordings):").grid(
            row=1, column=0, sticky="w", padx=4, pady=2)
        self.output_dir_var = tk.StringVar(value=DEFAULT_OUTPUT_DIR)
        ttk.Entry(dir_frame, textvariable=self.output_dir_var, width=70).grid(
            row=1, column=1, sticky="ew", padx=4, pady=2)
        ttk.Button(dir_frame, text="Browse…", command=self._browse_output).grid(
            row=1, column=2, padx=4, pady=2)

        dir_frame.columnconfigure(1, weight=1)

        # ── Device selection ──
        dev_frame = ttk.LabelFrame(self.root, text="Audio Devices")
        dev_frame.pack(fill="x", **pad)

        # Output device (plays INTO Ava)
        ttk.Label(dev_frame, text="Output device (play INTO Ava):").grid(
            row=0, column=0, sticky="w", padx=4, pady=2)
        self.out_dev_var = tk.StringVar()
        self.out_dev_combo = ttk.Combobox(dev_frame, textvariable=self.out_dev_var,
                                          state="readonly", width=65)
        self.out_dev_combo["values"] = [
            f"[{i}] {name}  ({ch} ch)" for i, name, ch in self.output_devs
        ]
        if self.output_devs:
            self.out_dev_combo.current(0)
        self.out_dev_combo.grid(row=0, column=1, sticky="ew", padx=4, pady=2)

        # Input device (records FROM Ava)
        ttk.Label(dev_frame, text="Input device (record FROM Ava):").grid(
            row=1, column=0, sticky="w", padx=4, pady=2)
        self.in_dev_var = tk.StringVar()
        self.in_dev_combo = ttk.Combobox(dev_frame, textvariable=self.in_dev_var,
                                         state="readonly", width=65)
        self.in_dev_combo["values"] = [
            f"[{i}] {name}  ({ch} ch)" for i, name, ch in self.input_devs
        ]
        if self.input_devs:
            self.in_dev_combo.current(0)
        self.in_dev_combo.grid(row=1, column=1, sticky="ew", padx=4, pady=2)

        ttk.Button(dev_frame, text="Refresh", command=self._refresh_devices).grid(
            row=0, column=2, rowspan=2, padx=4, pady=2)

        dev_frame.columnconfigure(1, weight=1)

        # ── Settings ──
        settings_frame = ttk.LabelFrame(self.root, text="Settings")
        settings_frame.pack(fill="x", **pad)

        ttk.Label(settings_frame, text="Pre-roll (s):").grid(row=0, column=0, padx=4, pady=2)
        self.pre_roll_var = tk.DoubleVar(value=0.5)
        ttk.Spinbox(settings_frame, textvariable=self.pre_roll_var,
                     from_=0.0, to=5.0, increment=0.1, width=6).grid(
            row=0, column=1, padx=4, pady=2)

        ttk.Label(settings_frame, text="Tail (s):").grid(row=0, column=2, padx=4, pady=2)
        self.tail_var = tk.DoubleVar(value=1.0)
        ttk.Spinbox(settings_frame, textvariable=self.tail_var,
                     from_=0.0, to=10.0, increment=0.1, width=6).grid(
            row=0, column=3, padx=4, pady=2)

        ttk.Label(settings_frame, text="Record channels:").grid(row=0, column=4, padx=4, pady=2)
        self.channels_var = tk.IntVar(value=2)
        ttk.Spinbox(settings_frame, textvariable=self.channels_var,
                     from_=1, to=16, increment=1, width=4).grid(
            row=0, column=5, padx=4, pady=2)

        # ── File list ──
        files_frame = ttk.LabelFrame(self.root, text="Test Files")
        files_frame.pack(fill="both", expand=True, **pad)

        btn_row = ttk.Frame(files_frame)
        btn_row.pack(fill="x", padx=4, pady=2)
        ttk.Button(btn_row, text="Rescan Files", command=self._scan_files).pack(side="left", padx=2)
        ttk.Button(btn_row, text="Test Tone (440 Hz)", command=self._test_tone).pack(side="left", padx=2)
        self.file_count_label = ttk.Label(btn_row, text="0 files")
        self.file_count_label.pack(side="right", padx=4)

        cols = ("status", "filename", "peak", "detail")
        self.tree = ttk.Treeview(files_frame, columns=cols, show="headings", height=14)
        self.tree.heading("status", text="Status")
        self.tree.heading("filename", text="File")
        self.tree.heading("peak", text="Peak")
        self.tree.heading("detail", text="Detail")
        self.tree.column("status", width=70, anchor="center")
        self.tree.column("filename", width=360)
        self.tree.column("peak", width=80, anchor="center")
        self.tree.column("detail", width=280)

        scrollbar = ttk.Scrollbar(files_frame, orient="vertical", command=self.tree.yview)
        self.tree.configure(yscrollcommand=scrollbar.set)
        self.tree.pack(side="left", fill="both", expand=True, padx=(4, 0), pady=2)
        scrollbar.pack(side="right", fill="y", padx=(0, 4), pady=2)

        # ── Progress + controls ──
        ctrl_frame = ttk.Frame(self.root)
        ctrl_frame.pack(fill="x", **pad)

        self.progress_var = tk.DoubleVar(value=0.0)
        self.file_progress = ttk.Progressbar(ctrl_frame, variable=self.progress_var,
                                              maximum=1.0, length=300)
        self.file_progress.pack(side="left", padx=4, fill="x", expand=True)

        self.status_label = ttk.Label(ctrl_frame, text="Ready")
        self.status_label.pack(side="left", padx=8)

        self.stop_btn = ttk.Button(ctrl_frame, text="Stop", command=self._stop,
                                    state="disabled")
        self.stop_btn.pack(side="right", padx=4)

        self.start_btn = ttk.Button(ctrl_frame, text="Start Test Run",
                                     command=self._start)
        self.start_btn.pack(side="right", padx=4)

        # ── Overall progress ──
        overall_frame = ttk.Frame(self.root)
        overall_frame.pack(fill="x", padx=8, pady=(0, 8))

        self.overall_var = tk.DoubleVar(value=0.0)
        self.overall_progress = ttk.Progressbar(overall_frame, variable=self.overall_var,
                                                  maximum=1.0, length=300)
        self.overall_progress.pack(side="left", padx=4, fill="x", expand=True)

        self.overall_label = ttk.Label(overall_frame, text="Overall: 0 / 0")
        self.overall_label.pack(side="left", padx=8)

    # ── Directory browse ───────────────────────────────────────────────────

    def _browse_input(self):
        d = filedialog.askdirectory(initialdir=self.input_dir_var.get(),
                                    title="Select folder with test_input_*.wav files")
        if d:
            self.input_dir_var.set(d)
            self._scan_files()

    def _browse_output(self):
        d = filedialog.askdirectory(initialdir=self.output_dir_var.get(),
                                    title="Select folder to save captured audio")
        if d:
            self.output_dir_var.set(d)

    # ── Device refresh ─────────────────────────────────────────────────────

    def _refresh_devices(self):
        self.input_devs = get_input_devices()
        self.output_devs = get_output_devices()
        self.out_dev_combo["values"] = [
            f"[{i}] {name}  ({ch} ch)" for i, name, ch in self.output_devs
        ]
        self.in_dev_combo["values"] = [
            f"[{i}] {name}  ({ch} ch)" for i, name, ch in self.input_devs
        ]
        if self.output_devs:
            self.out_dev_combo.current(0)
        if self.input_devs:
            self.in_dev_combo.current(0)

    # ── File scanning ──────────────────────────────────────────────────────

    def _scan_files(self):
        self.tree.delete(*self.tree.get_children())
        pattern = os.path.join(self.input_dir_var.get(), "test_input_*.wav")
        self.wav_files = sorted(glob.glob(pattern))
        for f in self.wav_files:
            basename = os.path.basename(f)
            self.tree.insert("", "end", iid=basename,
                             values=("Pending", basename, "", ""))
        self.file_count_label.config(text=f"{len(self.wav_files)} files")

    # ── Test tone ──────────────────────────────────────────────────────────

    def _test_tone(self):
        idx = self.out_dev_combo.current()
        if idx < 0:
            messagebox.showwarning("No device", "Select an output device first.")
            return
        dev_id = self.output_devs[idx][0]
        sr = 44100
        t = np.linspace(0, 1.0, sr, endpoint=False, dtype="float32")
        tone = 0.3 * np.sin(2 * np.pi * 440 * t).reshape(-1, 1)
        try:
            sd.play(tone, samplerate=sr, device=dev_id)
            sd.wait()
            messagebox.showinfo("Test Tone", "440 Hz tone played for 1 second.\n"
                                "Did you hear it through AVA's input?")
        except Exception as e:
            messagebox.showerror("Error", f"Failed to play test tone:\n{e}")

    # ── Selected device IDs ────────────────────────────────────────────────

    def _get_output_device_id(self):
        idx = self.out_dev_combo.current()
        return self.output_devs[idx][0] if idx >= 0 else None

    def _get_input_device_id(self):
        idx = self.in_dev_combo.current()
        return self.input_devs[idx][0] if idx >= 0 else None

    # ── Start / Stop ───────────────────────────────────────────────────────

    def _start(self):
        if not self.wav_files:
            messagebox.showwarning("No files", "No test_input_*.wav files found.\n"
                                   "Check the input directory and rescan.")
            return

        out_dev = self._get_output_device_id()
        in_dev = self._get_input_device_id()
        if out_dev is None or in_dev is None:
            messagebox.showwarning("No device", "Select both input and output devices.")
            return

        self.cancel_flag.clear()
        self.running = True
        self.start_btn.config(state="disabled")
        self.stop_btn.config(state="normal")

        # Reset tree statuses
        for item in self.tree.get_children():
            self.tree.set(item, "status", "Pending")
            self.tree.set(item, "peak", "")
            self.tree.set(item, "detail", "")

        thread = threading.Thread(target=self._run_tests, daemon=True,
                                  args=(out_dev, in_dev))
        thread.start()

    def _stop(self):
        self.cancel_flag.set()
        self.status_label.config(text="Stopping…")

    # ── Test runner (background thread) ────────────────────────────────────

    def _run_tests(self, out_dev, in_dev):
        output_dir = self.output_dir_var.get()
        os.makedirs(output_dir, exist_ok=True)

        pre_roll = self.pre_roll_var.get()
        tail = self.tail_var.get()
        channels = self.channels_var.get()
        total = len(self.wav_files)
        ok_count = 0
        fail_count = 0
        results = []

        for i, wav_path in enumerate(self.wav_files):
            if self.cancel_flag.is_set():
                self._ui(lambda: self.status_label.config(text="Cancelled"))
                break

            basename = os.path.basename(wav_path)
            out_name = basename.replace("test_input_", "ava_captured_")
            out_path = os.path.join(output_dir, out_name)

            def set_active(bn=basename, idx=i):
                self.tree.set(bn, "status", "▶ Active")
                self.tree.see(bn)
                self.tree.selection_set(bn)
                self.status_label.config(text=f"[{idx+1}/{total}] {bn}")
                self.progress_var.set(0.0)
                self.overall_var.set(idx / total)
                self.overall_label.config(text=f"Overall: {idx} / {total}")

            self._ui(set_active)

            try:
                def progress_cb(pct):
                    self._ui(lambda p=pct: self.progress_var.set(p))

                recorded, sr = play_and_record(
                    wav_path, out_dev, in_dev,
                    record_channels=channels,
                    pre_roll=pre_roll, tail=tail,
                    progress_cb=progress_cb,
                    cancel_flag=self.cancel_flag
                )

                if self.cancel_flag.is_set():
                    self._ui(lambda bn=basename: self.tree.set(bn, "status", "Skipped"))
                    results.append((basename, "SKIP", "Cancelled"))
                    break

                sf.write(out_path, recorded, sr, subtype="PCM_24")
                peak = float(np.max(np.abs(recorded))) if recorded.size > 0 else 0.0
                ok_count += 1
                results.append((basename, "OK", f"peak={peak:.4f}"))

                def mark_ok(bn=basename, pk=peak, on=out_name):
                    self.tree.set(bn, "status", "OK")
                    self.tree.set(bn, "peak", f"{pk:.4f}")
                    self.tree.set(bn, "detail", on)

                self._ui(mark_ok)

            except Exception as e:
                fail_count += 1
                results.append((basename, "FAIL", str(e)))

                def mark_fail(bn=basename, err=str(e)):
                    self.tree.set(bn, "status", "FAIL")
                    self.tree.set(bn, "detail", err)

                self._ui(mark_fail)

            time.sleep(0.3)

        # Write summary log
        log_path = os.path.join(output_dir, "test_run_log.txt")
        with open(log_path, "w", encoding="utf-8") as f:
            f.write(f"AVA 10.3 Audio Test Run\n")
            f.write(f"Date: {time.strftime('%Y-%m-%d %H:%M:%S')}\n")
            f.write(f"Output device ID: {out_dev}\n")
            f.write(f"Input device ID: {in_dev}\n")
            f.write(f"Pre-roll: {pre_roll}s  Tail: {tail}s  Channels: {channels}\n")
            f.write(f"Total: {len(results)}  OK: {ok_count}  FAIL: {fail_count}\n\n")
            f.write(f"{'File':<55} {'Status':<8} {'Detail'}\n")
            f.write(f"{'-' * 90}\n")
            for name, status, detail in results:
                f.write(f"{name:<55} {status:<8} {detail}\n")

        def finish():
            self.progress_var.set(1.0)
            self.overall_var.set(1.0)
            self.overall_label.config(text=f"Overall: {total} / {total}")
            self.status_label.config(
                text=f"Done — OK: {ok_count}  FAIL: {fail_count}  |  Log: {os.path.basename(log_path)}")
            self.start_btn.config(state="normal")
            self.stop_btn.config(state="disabled")
            self.running = False
            messagebox.showinfo("Complete",
                                f"Test run finished.\n\n"
                                f"  OK: {ok_count}\n  Failed: {fail_count}\n\n"
                                f"Recordings saved to:\n{output_dir}\n\n"
                                f"Log: {log_path}")

        self._ui(finish)

    def _ui(self, func):
        """Schedule func on the main thread."""
        self.root.after(0, func)


# ── Entry point ────────────────────────────────────────────────────────────────

def main():
    root = tk.Tk()
    # Use a nicer theme if available
    style = ttk.Style(root)
    available_themes = style.theme_names()
    for preferred in ("vista", "clam", "winnative", "default"):
        if preferred in available_themes:
            style.theme_use(preferred)
            break
    app = AvaTestApp(root)
    root.mainloop()


if __name__ == "__main__":
    main()
