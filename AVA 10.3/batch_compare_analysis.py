"""
AVA 10.3 — Batch Audio Comparison Analysis
============================================
Compares every NNN_A_source_*.wav with its corresponding NNN_B_result_*.wav
using AudioAnalyserCLI, then extracts and summarises key metrics for
assessing the audio→visual→audio roundtrip fidelity.

Usage:
    python batch_compare_analysis.py
"""

import os
import re
import subprocess
import sys
import json

# ── Paths ──────────────────────────────────────────────────────────────
SCRIPT_DIR  = os.path.dirname(os.path.abspath(__file__))
TEST_DIR    = os.path.join(SCRIPT_DIR, "build", "Release", "test_output")
CLI_EXE     = os.path.join(SCRIPT_DIR, "..", "build", "Release", "AudioAnalyserCLI.exe")
REPORT_PATH = os.path.join(SCRIPT_DIR, "batch_comparison_report.txt")


def parse_report(text: str) -> dict:
    """Extract key metrics from an AudioAnalyserCLI text report."""
    m = {}
    def grab(pattern, default=None, as_float=True):
        match = re.search(pattern, text)
        if match:
            val = match.group(1).strip()
            if as_float:
                try:
                    return float(val)
                except ValueError:
                    return default
            return val
        return default

    m["rms"]             = grab(r"Global RMS:\s+([\d.]+)")
    m["rms_db"]          = grab(r"Global RMS:\s+[\d.]+\s+\(([-\d.]+)\s*dBFS\)")
    m["peak"]            = grab(r"Global Peak:\s+([\d.]+)")
    m["peak_db"]         = grab(r"Global Peak:\s+[\d.]+\s+\(([-\d.]+)\s*dBFS\)")
    m["crest_factor"]    = grab(r"Crest Factor:\s+([\d.]+)")
    m["dynamic_range"]   = grab(r"Dynamic Range:\s+([\d.]+)")
    m["lufs"]            = grab(r"Integrated Loudness:\s+([-\d.]+)")
    m["phase_corr_avg"]  = grab(r"Average:\s+([-\d.]+)")
    m["phase_corr_min"]  = grab(r"Minimum:\s+([-\d.]+)")
    m["phase_anomalies"] = grab(r"Phase Anomalies Detected:\s+(\d+)")
    m["noise_floor"]     = grab(r"Estimated Noise Floor:\s+([-\d.]+)")
    m["snr"]             = grab(r"Signal-to-Noise Ratio:\s+([-\d.]+)")
    m["leakage_ratio"]   = grab(r"Average Leakage Ratio:\s+([\d.]+)")
    m["main_lobe_width"] = grab(r"Average Main Lobe Width:\s+([\d.]+)")
    m["side_lobe_level"] = grab(r"Average Side Lobe Level:\s+([\d.]+)")
    m["effective_bits"]  = grab(r"Effective Bit Depth:\s+([\d.]+)")
    m["dropout_count"]   = grab(r"Dropout Count:\s+(\d+)")
    m["click_pop_count"] = grab(r"Click/Pop Count:\s+(\d+)")
    m["spectral_centroid"] = grab(r"Average Spectral Centroid:\s+([\d.]+)")
    m["spectral_spread"]   = grab(r"Average Spectral Spread:\s+([\d.]+)")
    m["spectral_flatness"] = grab(r"Average Spectral Flatness:\s+([\d.]+)")
    m["spectral_rolloff"]  = grab(r"Average Spectral Rolloff:\s+([\d.]+)")
    m["spectral_flux"]     = grab(r"Average Spectral Flux:\s+([\d.]+)")
    m["zcr"]               = grab(r"Average Zero Crossing Rate:\s+([\d.]+)")
    m["duration"]          = grab(r"Duration:\s+([\d.]+)")

    # frequency band energies
    bands = {}
    for bm in re.finditer(r"(\w[\w_]+)\s*:\s+([-\d.]+)\s*dBFS", text):
        bands[bm.group(1)] = float(bm.group(2))
    m["bands"] = bands

    return m


def analyse_file(wav_path: str) -> dict:
    """Run AudioAnalyserCLI and return parsed metrics."""
    result = subprocess.run(
        [CLI_EXE, wav_path],
        capture_output=True, text=True, timeout=120
    )
    return parse_report(result.stdout)


def delta(a, b, key):
    """Return b[key] - a[key] if both exist, else None."""
    va = a.get(key)
    vb = b.get(key)
    if va is not None and vb is not None:
        return vb - va
    return None


def main():
    # Discover file pairs by NNN_A_source / NNN_B_result naming
    pairs = []
    for f in sorted(os.listdir(TEST_DIR)):
        m = re.match(r"(\d+)_A_source_(\d+)\.wav$", f)
        if m:
            seq, ts = m.group(1), m.group(2)
            result_file = f"{seq}_B_result_{ts}.wav"
            result_path = os.path.join(TEST_DIR, result_file)
            if os.path.exists(result_path):
                pairs.append((seq, ts))

    print(f"Found {len(pairs)} matched file pairs.\n")
    if not pairs:
        print("ERROR: No matched pairs found.")
        sys.exit(1)

    all_results = []
    for i, (seq, ts) in enumerate(pairs):
        inp_path = os.path.join(TEST_DIR, f"{seq}_A_source_{ts}.wav")
        cap_path = os.path.join(TEST_DIR, f"{seq}_B_result_{ts}.wav")
        print(f"[{i+1}/{len(pairs)}] Analysing pair {seq} ({ts}) ...", end="", flush=True)

        inp_metrics = analyse_file(inp_path)
        cap_metrics = analyse_file(cap_path)

        pair = {
            "id": ts,
            "input": inp_metrics,
            "captured": cap_metrics,
        }
        all_results.append(pair)
        print(" done")

    # ── Build summary report ──────────────────────────────────────────
    lines = []
    lines.append("=" * 100)
    lines.append("  AVA 10.3 — BATCH AUDIO ROUNDTRIP COMPARISON REPORT")
    lines.append("=" * 100)
    lines.append(f"\nPairs analysed: {len(all_results)}\n")

    # Column headers
    hdr = (f"{'#':>3}  {'ID':>20}  {'In RMS dB':>10}  {'Out RMS dB':>10}  "
           f"{'dB Diff':>8}  {'In Peak dB':>10}  {'Out Peak dB':>10}  "
           f"{'Dropouts':>8}  {'Leakage':>8}  {'Centroid In':>11}  {'Centroid Out':>12}")
    lines.append(hdr)
    lines.append("-" * len(hdr))

    rms_diffs = []
    peak_diffs = []
    all_dropouts = []
    all_leakage = []
    centroid_diffs = []
    phase_anomaly_counts = []
    snr_diffs = []

    for i, pair in enumerate(all_results):
        inp = pair["input"]
        cap = pair["captured"]
        d_rms  = delta(inp, cap, "rms_db")
        d_peak = delta(inp, cap, "peak_db")
        d_cent = delta(inp, cap, "spectral_centroid")
        dropout = cap.get("dropout_count", 0) or 0
        leak    = cap.get("leakage_ratio", 0) or 0
        anomaly = cap.get("phase_anomalies", 0) or 0

        if d_rms is not None:  rms_diffs.append(d_rms)
        if d_peak is not None: peak_diffs.append(d_peak)
        if d_cent is not None: centroid_diffs.append(d_cent)
        all_dropouts.append(dropout)
        all_leakage.append(leak)
        phase_anomaly_counts.append(anomaly)
        snr_diffs.append(delta(inp, cap, "snr"))

        row = (f"{i+1:3d}  {pair['id']:>20}  "
               f"{inp.get('rms_db','?'):>10}  {cap.get('rms_db','?'):>10}  "
               f"{d_rms if d_rms is not None else '?':>8.2f}  "
               f"{inp.get('peak_db','?'):>10}  {cap.get('peak_db','?'):>10}  "
               f"{dropout:>8}  {leak:>8.2f}  "
               f"{inp.get('spectral_centroid','?'):>11}  {cap.get('spectral_centroid','?'):>12}")
        lines.append(row)

    lines.append("")
    lines.append("=" * 100)
    lines.append("  AGGREGATE STATISTICS")
    lines.append("=" * 100)

    def stat_line(label, vals):
        if not vals or all(v is None for v in vals):
            return f"  {label}: No data"
        fvals = [v for v in vals if v is not None]
        import statistics
        avg = statistics.mean(fvals)
        mn  = min(fvals)
        mx  = max(fvals)
        sd  = statistics.stdev(fvals) if len(fvals) > 1 else 0.0
        return f"  {label:40s}  mean={avg:+8.2f}  min={mn:+8.2f}  max={mx:+8.2f}  stdev={sd:6.2f}"

    lines.append(stat_line("RMS level difference (dB)", rms_diffs))
    lines.append(stat_line("Peak level difference (dB)", peak_diffs))
    lines.append(stat_line("Spectral centroid shift (Hz)", centroid_diffs))
    lines.append(stat_line("SNR difference (dB)", snr_diffs))

    total_dropouts = sum(all_dropouts)
    avg_dropouts = total_dropouts / len(all_dropouts) if all_dropouts else 0
    lines.append(f"\n  {'Total dropouts across all files':40s}  {total_dropouts}")
    lines.append(f"  {'Average dropouts per file':40s}  {avg_dropouts:.1f}")
    lines.append(f"  {'Files with >0 dropouts':40s}  {sum(1 for d in all_dropouts if d > 0)}/{len(all_dropouts)}")

    import statistics
    if all_leakage:
        fl = [l for l in all_leakage if l]
        if fl:
            lines.append(f"\n  {'Average spectral leakage ratio':40s}  {statistics.mean(fl):.3f}")
            lines.append(f"  {'Max spectral leakage ratio':40s}  {max(fl):.3f}")

    if phase_anomaly_counts:
        lines.append(f"\n  {'Total phase anomalies':40s}  {sum(phase_anomaly_counts)}")
        lines.append(f"  {'Average phase anomalies per file':40s}  {statistics.mean(phase_anomaly_counts):.1f}")

    # ── Diagnosis section ─────────────────────────────────────────────
    lines.append("")
    lines.append("=" * 100)
    lines.append("  DIAGNOSTIC ASSESSMENT")
    lines.append("=" * 100)

    avg_rms_diff = statistics.mean(rms_diffs) if rms_diffs else 0
    if abs(avg_rms_diff) > 3.0:
        lines.append(f"\n  [CRITICAL] Average level drop of {avg_rms_diff:+.2f} dB detected.")
        lines.append("    Possible causes:")
        lines.append("    - Limiter mode active (setLimiterMode) compressing output")
        lines.append("    - Amplitude scaling mismatch in additive synthesis (magMult)")
        lines.append("    - COLA/OLA window gain compensation error")
        lines.append("    - Amplitude normalization across bins")
    elif abs(avg_rms_diff) > 1.0:
        lines.append(f"\n  [WARNING] Average level change of {avg_rms_diff:+.2f} dB.")

    if total_dropouts > 10:
        lines.append(f"\n  [CRITICAL] {total_dropouts} dropouts detected across {len(all_results)} files.")
        lines.append("    Possible causes:")
        lines.append("    - Ring buffer underruns (Spout frames not arriving in time)")
        lines.append("    - repeatLastFrame() holding stale data during frame misses")
        lines.append("    - WASAPI buffer underruns during sustained operation")

    if all_leakage:
        avg_leak = statistics.mean([l for l in all_leakage if l])
        if avg_leak > 2.0:
            lines.append(f"\n  [WARNING] High spectral leakage ratio ({avg_leak:.2f}).")
            lines.append("    - Indicates energy spreading across bins")
            lines.append("    - May cause amplitude instability and perceived warbling")
            lines.append("    - Related to fmodf() on phase accumulator and sinusoid generation")

    if centroid_diffs:
        avg_cent = statistics.mean(centroid_diffs)
        if abs(avg_cent) > 200:
            lines.append(f"\n  [WARNING] Spectral centroid shifted by avg {avg_cent:+.0f} Hz.")
            lines.append("    - Frequency-dependent amplitude errors causing spectral tilt")
            lines.append("    - Possible bin-dependent normalization issue")

    report_text = "\n".join(lines)
    print("\n" + report_text)

    with open(REPORT_PATH, "w", encoding="utf-8") as f:
        f.write(report_text)
    print(f"\nReport saved to: {REPORT_PATH}")

    # Also save raw JSON for further processing
    json_path = os.path.join(SCRIPT_DIR, "batch_comparison_data.json")
    with open(json_path, "w", encoding="utf-8") as f:
        json.dump(all_results, f, indent=2, default=str)
    print(f"Raw data saved to: {json_path}")


if __name__ == "__main__":
    main()
