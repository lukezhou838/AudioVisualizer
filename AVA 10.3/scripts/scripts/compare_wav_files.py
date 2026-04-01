#!/usr/bin/env python3
"""
Compare input/output WAV files for quality assessment.

Computes SNR, RMS difference, correlation, and latency detection.
Generates comparison spectrograms for visual analysis.

Usage:
    python compare_wav_files.py input.wav output.wav [--output report.txt]
"""

import argparse
import sys
from pathlib import Path
from typing import Tuple, Optional

import numpy as np
import soundfile as sf
import matplotlib.pyplot as plt
from scipy import signal
from scipy.fft import fft, fftfreq


def load_wav(filepath: str) -> Tuple[np.ndarray, int]:
    """
    Load WAV file and return audio data and sample rate.
    
    Args:
        filepath: Path to WAV file
        
    Returns:
        Tuple of (audio_data, sample_rate)
        Audio data is converted to mono float32 in range [-1, 1]
    """
    data, sr = sf.read(filepath, dtype='float32')
    
    # Convert to mono if stereo
    if len(data.shape) > 1:
        data = np.mean(data, axis=1)
    
    return data, sr


def detect_latency(reference: np.ndarray, test: np.ndarray, sample_rate: int,
                   max_delay_ms: float = 500) -> Tuple[int, float]:
    """
    Detect latency/offset between two audio signals using cross-correlation.
    
    Args:
        reference: Reference audio signal
        test: Test audio signal
        sample_rate: Sample rate in Hz
        max_delay_ms: Maximum delay to search for in milliseconds
        
    Returns:
        Tuple of (offset_samples, offset_ms)
        Positive offset means test is delayed relative to reference
    """
    max_delay_samples = int(max_delay_ms * sample_rate / 1000)
    
    # Trim signals to same length for comparison
    min_len = min(len(reference), len(test))
    ref = reference[:min_len]
    tst = test[:min_len]
    
    # Cross-correlate
    # Use 'full' mode to get all possible offsets
    correlation = signal.correlate(tst, ref, mode='full')
    
    # Find the peak in the correlation
    # The center of the correlation is at len(ref) - 1 (zero lag)
    center = len(ref) - 1
    
    # Search only within max_delay range
    search_start = max(0, center - max_delay_samples)
    search_end = min(len(correlation), center + max_delay_samples)
    
    search_region = correlation[search_start:search_end]
    peak_idx_in_region = np.argmax(np.abs(search_region))
    
    # Convert back to actual correlation index
    peak_idx = search_start + peak_idx_in_region
    
    # Offset in samples (positive = test is delayed)
    offset_samples = peak_idx - center
    offset_ms = offset_samples * 1000 / sample_rate
    
    return offset_samples, offset_ms


def align_signals(reference: np.ndarray, test: np.ndarray, 
                  offset_samples: int) -> Tuple[np.ndarray, np.ndarray]:
    """
    Align two signals based on detected offset.
    
    Args:
        reference: Reference signal
        test: Test signal
        offset_samples: Offset in samples (positive = test is delayed)
        
    Returns:
        Tuple of aligned (reference, test) arrays with same length
    """
    if offset_samples > 0:
        # Test is delayed, trim start of test and end of reference
        test_aligned = test[offset_samples:]
        ref_aligned = reference[:len(test_aligned)]
    elif offset_samples < 0:
        # Reference is delayed, trim start of reference and end of test
        ref_aligned = reference[-offset_samples:]
        test_aligned = test[:len(ref_aligned)]
    else:
        ref_aligned = reference
        test_aligned = test
    
    # Make same length
    min_len = min(len(ref_aligned), len(test_aligned))
    return ref_aligned[:min_len], test_aligned[:min_len]


def compute_snr(reference: np.ndarray, test: np.ndarray) -> float:
    """
    Compute Signal-to-Noise Ratio between aligned signals.
    
    Treats the difference as noise.
    
    Args:
        reference: Reference signal
        test: Test signal (same length as reference)
        
    Returns:
        SNR in dB
    """
    signal_power = np.mean(reference ** 2)
    noise = test - reference
    noise_power = np.mean(noise ** 2)
    
    if noise_power < 1e-10:
        return float('inf')
    
    snr_db = 10 * np.log10(signal_power / noise_power)
    return snr_db


def compute_rms(signal: np.ndarray) -> float:
    """Compute RMS level of a signal."""
    return np.sqrt(np.mean(signal ** 2))


def compute_correlation(reference: np.ndarray, test: np.ndarray) -> float:
    """
    Compute Pearson correlation coefficient between signals.
    
    Args:
        reference: Reference signal
        test: Test signal
        
    Returns:
        Correlation coefficient (-1 to 1)
    """
    if len(reference) != len(test):
        min_len = min(len(reference), len(test))
        reference = reference[:min_len]
        test = test[:min_len]
    
    # Normalize by removing mean
    ref_norm = reference - np.mean(reference)
    test_norm = test - np.mean(test)
    
    # Compute correlation
    numerator = np.sum(ref_norm * test_norm)
    denominator = np.sqrt(np.sum(ref_norm ** 2) * np.sum(test_norm ** 2))
    
    if denominator < 1e-10:
        return 0.0
    
    return numerator / denominator


def generate_spectrogram(signal: np.ndarray, sample_rate: int, 
                         title: str = 'Spectrogram') -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """
    Generate spectrogram data for a signal.
    
    Args:
        signal: Audio signal
        sample_rate: Sample rate in Hz
        title: Title for plot
        
    Returns:
        Tuple of (frequencies, times, spectrogram_dB)
    """
    # Compute spectrogram
    nperseg = min(2048, len(signal) // 8)
    noverlap = nperseg // 2
    
    f, t, Sxx = signal.spectrogram(signal, fs=sample_rate, 
                                    nperseg=nperseg, noverlap=noverlap,
                                    scaling='density')
    
    # Convert to dB
    Sxx_dB = 10 * np.log10(Sxx + 1e-10)
    
    return f, t, Sxx_dB


def plot_comparison(reference: np.ndarray, test: np.ndarray, 
                    sample_rate: int, output_prefix: str = 'comparison'):
    """
    Generate comparison plots between reference and test signals.
    
    Args:
        reference: Reference audio signal
        test: Test audio signal
        sample_rate: Sample rate in Hz
        output_prefix: Prefix for output files
    """
    # Create time axis
    duration = len(reference) / sample_rate
    time_ref = np.linspace(0, len(reference) / sample_rate, len(reference))
    time_test = np.linspace(0, len(test) / sample_rate, len(test))
    
    # Figure 1: Waveform comparison
    fig1, axes = plt.subplots(3, 1, figsize=(14, 10))
    
    # Reference waveform
    ax1 = axes[0]
    ax1.plot(time_ref, reference, 'b-', linewidth=0.3)
    ax1.set_ylabel('Amplitude')
    ax1.set_title('Reference Signal')
    ax1.set_xlim(0, max(time_ref[-1], time_test[-1]))
    ax1.grid(True, alpha=0.3)
    
    # Test waveform
    ax2 = axes[1]
    ax2.plot(time_test, test, 'r-', linewidth=0.3)
    ax2.set_ylabel('Amplitude')
    ax2.set_title('Test Signal')
    ax2.set_xlim(0, max(time_ref[-1], time_test[-1]))
    ax2.grid(True, alpha=0.3)
    
    # Overlay (if similar length)
    ax3 = axes[2]
    min_len = min(len(reference), len(test))
    time_overlay = np.linspace(0, min_len / sample_rate, min_len)
    ax3.plot(time_overlay, reference[:min_len], 'b-', linewidth=0.3, alpha=0.7, label='Reference')
    ax3.plot(time_overlay, test[:min_len], 'r-', linewidth=0.3, alpha=0.7, label='Test')
    ax3.set_ylabel('Amplitude')
    ax3.set_xlabel('Time (seconds)')
    ax3.set_title('Overlay Comparison')
    ax3.legend(loc='upper right')
    ax3.grid(True, alpha=0.3)
    
    plt.tight_layout()
    wave_file = f"{output_prefix}_waveforms.png"
    plt.savefig(wave_file, dpi=150)
    print(f"Saved: {wave_file}")
    
    # Figure 2: Spectrograms
    fig2, axes = plt.subplots(2, 1, figsize=(14, 8))
    
    # Compute spectrograms
    nperseg = min(2048, min(len(reference), len(test)) // 8)
    noverlap = nperseg // 2
    
    f1, t1, Sxx1 = signal.spectrogram(reference, fs=sample_rate, 
                                       nperseg=nperseg, noverlap=noverlap)
    f2, t2, Sxx2 = signal.spectrogram(test, fs=sample_rate,
                                       nperseg=nperseg, noverlap=noverlap)
    
    # Convert to dB
    Sxx1_dB = 10 * np.log10(Sxx1 + 1e-10)
    Sxx2_dB = 10 * np.log10(Sxx2 + 1e-10)
    
    # Common scale
    vmin = min(Sxx1_dB.min(), Sxx2_dB.min())
    vmax = max(Sxx1_dB.max(), Sxx2_dB.max())
    
    ax1 = axes[0]
    im1 = ax1.pcolormesh(t1, f1, Sxx1_dB, shading='gouraud', vmin=vmin, vmax=vmax, cmap='viridis')
    ax1.set_ylabel('Frequency (Hz)')
    ax1.set_title('Reference Spectrogram')
    ax1.set_ylim(0, min(sample_rate / 2, 20000))
    plt.colorbar(im1, ax=ax1, label='Power (dB)')
    
    ax2 = axes[1]
    im2 = ax2.pcolormesh(t2, f2, Sxx2_dB, shading='gouraud', vmin=vmin, vmax=vmax, cmap='viridis')
    ax2.set_ylabel('Frequency (Hz)')
    ax2.set_xlabel('Time (seconds)')
    ax2.set_title('Test Spectrogram')
    ax2.set_ylim(0, min(sample_rate / 2, 20000))
    plt.colorbar(im2, ax=ax2, label='Power (dB)')
    
    plt.tight_layout()
    spec_file = f"{output_prefix}_spectrograms.png"
    plt.savefig(spec_file, dpi=150)
    print(f"Saved: {spec_file}")
    
    # Figure 3: Difference analysis (aligned signals)
    min_len = min(len(reference), len(test))
    diff = test[:min_len] - reference[:min_len]
    
    fig3, axes = plt.subplots(2, 1, figsize=(14, 8))
    
    ax1 = axes[0]
    time_diff = np.linspace(0, min_len / sample_rate, min_len)
    ax1.plot(time_diff, diff, 'g-', linewidth=0.3)
    ax1.set_ylabel('Difference')
    ax1.set_title('Sample-by-Sample Difference (Test - Reference)')
    ax1.grid(True, alpha=0.3)
    
    ax2 = axes[1]
    # Difference spectrum
    if min_len > 4096:
        diff_fft = np.abs(fft(diff))[:min_len // 2]
        freqs = fftfreq(min_len, 1/sample_rate)[:min_len // 2]
        ax2.semilogx(freqs[1:], 20 * np.log10(diff_fft[1:] + 1e-10), 'g-', linewidth=0.5)
        ax2.set_xlabel('Frequency (Hz)')
        ax2.set_ylabel('Magnitude (dB)')
        ax2.set_title('Difference Spectrum')
        ax2.set_xlim(20, sample_rate / 2)
        ax2.grid(True, alpha=0.3)
    
    plt.tight_layout()
    diff_file = f"{output_prefix}_difference.png"
    plt.savefig(diff_file, dpi=150)
    print(f"Saved: {diff_file}")
    
    plt.show()


def format_report(input_file: str, output_file: str, stats: dict) -> str:
    """
    Format comparison results as a human-readable report.
    """
    lines = [
        "=" * 60,
        "WAV File Comparison Report",
        "=" * 60,
        f"Reference file: {input_file}",
        f"Test file:      {output_file}",
        "",
        "--- File Properties ---",
        f"Reference: {stats['ref_duration']:.3f}s @ {stats['ref_sr']} Hz, {stats['ref_samples']} samples",
        f"Test:      {stats['test_duration']:.3f}s @ {stats['test_sr']} Hz, {stats['test_samples']} samples",
        "",
        "--- Level Analysis ---",
        f"Reference RMS: {stats['ref_rms']:.6f} ({stats['ref_rms_db']:.1f} dBFS)",
        f"Test RMS:      {stats['test_rms']:.6f} ({stats['test_rms_db']:.1f} dBFS)",
        f"RMS difference: {stats['rms_diff_db']:.2f} dB",
        "",
        "--- Timing Analysis ---",
        f"Detected latency: {stats['latency_samples']} samples ({stats['latency_ms']:.3f} ms)",
        "",
        "--- Quality Metrics (aligned signals) ---",
        f"Signal-to-Noise Ratio: {stats['snr_db']:.2f} dB",
        f"Correlation coefficient: {stats['correlation']:.6f}",
        f"Analysis duration: {stats['analysis_duration']:.3f}s ({stats['analysis_samples']} samples)",
        "",
        "--- Quality Assessment ---",
    ]
    
    # Add quality assessment
    issues = []
    
    if stats['snr_db'] < 40:
        issues.append(f"  WARNING: Low SNR ({stats['snr_db']:.1f} dB) - significant signal degradation")
    elif stats['snr_db'] < 60:
        issues.append(f"  NOTE: Moderate SNR ({stats['snr_db']:.1f} dB)")
    
    if stats['correlation'] < 0.99:
        issues.append(f"  WARNING: Correlation below 0.99 ({stats['correlation']:.4f})")
    
    if abs(stats['latency_ms']) > 50:
        issues.append(f"  WARNING: High latency detected ({stats['latency_ms']:.1f} ms)")
    
    if abs(stats['rms_diff_db']) > 3:
        issues.append(f"  WARNING: Significant level difference ({stats['rms_diff_db']:.1f} dB)")
    
    if stats['ref_sr'] != stats['test_sr']:
        issues.append(f"  WARNING: Sample rate mismatch ({stats['ref_sr']} vs {stats['test_sr']} Hz)")
    
    if issues:
        lines.extend(issues)
    else:
        lines.append("  Excellent: All quality metrics within acceptable ranges")
    
    lines.append("=" * 60)
    
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(
        description='Compare input/output WAV files for quality assessment',
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="""
Examples:
    python compare_wav_files.py original.wav processed.wav
    python compare_wav_files.py input.wav output.wav --output report.txt
    python compare_wav_files.py ref.wav test.wav --plots
        """
    )
    
    parser.add_argument('input_wav', type=str, help='Reference/input WAV file')
    parser.add_argument('output_wav', type=str, help='Test/output WAV file to compare')
    parser.add_argument('--output', '-o', type=str, default=None,
                        help='Output report to text file')
    parser.add_argument('--plots', '-p', action='store_true',
                        help='Generate comparison plots')
    parser.add_argument('--plot-prefix', type=str, default=None,
                        help='Prefix for plot output files')
    parser.add_argument('--max-delay', type=float, default=500,
                        help='Maximum latency to search for in ms (default: 500)')
    
    args = parser.parse_args()
    
    # Validate input files
    if not Path(args.input_wav).exists():
        print(f"Error: Reference file not found: {args.input_wav}")
        sys.exit(1)
    if not Path(args.output_wav).exists():
        print(f"Error: Test file not found: {args.output_wav}")
        sys.exit(1)
    
    # Load files
    print(f"Loading reference: {args.input_wav}")
    ref_data, ref_sr = load_wav(args.input_wav)
    print(f"  {len(ref_data)} samples @ {ref_sr} Hz ({len(ref_data)/ref_sr:.3f}s)")
    
    print(f"Loading test: {args.output_wav}")
    test_data, test_sr = load_wav(args.output_wav)
    print(f"  {len(test_data)} samples @ {test_sr} Hz ({len(test_data)/test_sr:.3f}s)")
    
    # Check sample rate match
    if ref_sr != test_sr:
        print(f"Warning: Sample rates differ ({ref_sr} vs {test_sr} Hz)")
        print("  Results may be less accurate. Consider resampling first.")
    
    # Detect latency
    print("Detecting latency...")
    latency_samples, latency_ms = detect_latency(ref_data, test_data, ref_sr, args.max_delay)
    print(f"  Detected: {latency_samples} samples ({latency_ms:.3f} ms)")
    
    # Align signals
    print("Aligning signals...")
    ref_aligned, test_aligned = align_signals(ref_data, test_data, latency_samples)
    print(f"  Aligned length: {len(ref_aligned)} samples")
    
    # Compute metrics
    print("Computing quality metrics...")
    snr_db = compute_snr(ref_aligned, test_aligned)
    correlation = compute_correlation(ref_aligned, test_aligned)
    ref_rms = compute_rms(ref_data)
    test_rms = compute_rms(test_data)
    
    # Compile statistics
    stats = {
        'ref_sr': ref_sr,
        'test_sr': test_sr,
        'ref_samples': len(ref_data),
        'test_samples': len(test_data),
        'ref_duration': len(ref_data) / ref_sr,
        'test_duration': len(test_data) / test_sr,
        'ref_rms': ref_rms,
        'test_rms': test_rms,
        'ref_rms_db': 20 * np.log10(max(ref_rms, 1e-10)),
        'test_rms_db': 20 * np.log10(max(test_rms, 1e-10)),
        'rms_diff_db': 20 * np.log10(max(test_rms, 1e-10)) - 20 * np.log10(max(ref_rms, 1e-10)),
        'latency_samples': latency_samples,
        'latency_ms': latency_ms,
        'snr_db': snr_db,
        'correlation': correlation,
        'analysis_samples': len(ref_aligned),
        'analysis_duration': len(ref_aligned) / ref_sr,
    }
    
    # Generate report
    report = format_report(args.input_wav, args.output_wav, stats)
    print("\n" + report)
    
    # Save report if requested
    if args.output:
        with open(args.output, 'w') as f:
            f.write(report)
        print(f"\nReport saved to: {args.output}")
    
    # Generate plots if requested
    if args.plots:
        prefix = args.plot_prefix or f"{Path(args.input_wav).stem}_vs_{Path(args.output_wav).stem}"
        plot_comparison(ref_aligned, test_aligned, ref_sr, prefix)


if __name__ == '__main__':
    main()
