#!/usr/bin/env python3
"""
Analyze exported HSV frame files from TouchDesigner.

Loads raw RGBA32F frames and verifies HSV encoding where:
    H = frequency mapping (0.0-1.0)
    S = amplitude (0.0-1.0)
    V = phase (0.0-1.0)

Detects issues like clipping, saturation, and value range violations.

Usage:
    python hsv_frame_analyzer.py frame_0001.raw [--expected-freq 1000]
    python hsv_frame_analyzer.py frame_*.raw --batch
"""

import argparse
import sys
from pathlib import Path
from typing import Tuple, Optional, List
import struct

import numpy as np
import matplotlib.pyplot as plt


def load_rgba32f_frame(filepath: str, width: int = 0, height: int = 0) -> Tuple[np.ndarray, Tuple[int, int]]:
    """
    Load raw RGBA32F frame from file.
    
    RGBA32F format: 4 channels, 32-bit float per channel = 16 bytes per pixel.
    
    Args:
        filepath: Path to raw frame file
        width: Expected width (0 to auto-detect assuming square)
        height: Expected height (0 to auto-detect)
        
    Returns:
        Tuple of (rgba_data, (width, height))
        rgba_data shape: (height, width, 4) as float32
    """
    with open(filepath, 'rb') as f:
        raw_data = f.read()
    
    # Each pixel is 16 bytes (4 floats * 4 bytes)
    bytes_per_pixel = 16
    total_pixels = len(raw_data) // bytes_per_pixel
    
    if total_pixels == 0:
        raise ValueError(f"Empty or invalid file: {filepath}")
    
    # Auto-detect dimensions
    if width == 0 or height == 0:
        # Try common dimensions
        common_sizes = [
            (1920, 1080), (1080, 1920),  # HD
            (1280, 720), (720, 1280),    # 720p
            (512, 512), (256, 256),      # Square
            (1024, 1024), (2048, 2048),  # Large square
            (640, 480), (480, 640),      # VGA
        ]
        
        detected = False
        for w, h in common_sizes:
            if w * h == total_pixels:
                width, height = w, h
                detected = True
                break
        
        if not detected:
            # Assume square
            side = int(np.sqrt(total_pixels))
            if side * side == total_pixels:
                width = height = side
            else:
                # Try to find factors
                for w in range(int(np.sqrt(total_pixels)), 0, -1):
                    if total_pixels % w == 0:
                        width = w
                        height = total_pixels // w
                        break
        
        print(f"Auto-detected dimensions: {width}x{height}")
    
    expected_bytes = width * height * bytes_per_pixel
    if len(raw_data) != expected_bytes:
        print(f"Warning: File size mismatch. Expected {expected_bytes} bytes, got {len(raw_data)}")
        print(f"  Expected {width}x{height} = {width*height} pixels")
        print(f"  Got {len(raw_data) // bytes_per_pixel} pixels")
    
    # Parse as float32
    num_floats = len(raw_data) // 4
    floats = struct.unpack(f'{num_floats}f', raw_data[:num_floats * 4])
    
    # Reshape to (height, width, 4)
    pixels = min(total_pixels, width * height)
    data = np.array(floats[:pixels * 4], dtype=np.float32)
    data = data.reshape((height, width, 4))
    
    return data, (width, height)


def extract_hsv_channels(rgba_data: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """
    Extract H, S, V, A channels from RGBA data.
    
    Assumes RGBA stores HSV+Alpha where:
        R = H (hue/frequency)
        G = S (saturation/amplitude)
        B = V (value/phase)
        A = Alpha
        
    Args:
        rgba_data: RGBA frame data, shape (H, W, 4)
        
    Returns:
        Tuple of (H, S, V, A) arrays, each shape (H, W)
    """
    h_channel = rgba_data[:, :, 0]
    s_channel = rgba_data[:, :, 1]
    v_channel = rgba_data[:, :, 2]
    a_channel = rgba_data[:, :, 3]
    
    return h_channel, s_channel, v_channel, a_channel


def analyze_channel(data: np.ndarray, name: str, expected_range: Tuple[float, float] = (0.0, 1.0)) -> dict:
    """
    Analyze a single channel for statistics and issues.
    
    Args:
        data: Channel data (2D array)
        name: Channel name for reporting
        expected_range: Expected value range (min, max)
        
    Returns:
        Dictionary of statistics and issues
    """
    stats = {
        'name': name,
        'shape': data.shape,
        'min': float(np.min(data)),
        'max': float(np.max(data)),
        'mean': float(np.mean(data)),
        'std': float(np.std(data)),
        'median': float(np.median(data)),
    }
    
    # Count issues
    below_range = np.sum(data < expected_range[0])
    above_range = np.sum(data > expected_range[1])
    total_pixels = data.size
    
    stats['below_range_count'] = int(below_range)
    stats['above_range_count'] = int(above_range)
    stats['below_range_pct'] = 100 * below_range / total_pixels
    stats['above_range_pct'] = 100 * above_range / total_pixels
    
    # Clipping detection (values at exactly 0 or 1)
    at_zero = np.sum(data == 0.0)
    at_one = np.sum(data == 1.0)
    near_one = np.sum(data >= 0.99)
    
    stats['at_zero_count'] = int(at_zero)
    stats['at_one_count'] = int(at_one)
    stats['near_one_count'] = int(near_one)
    
    # Check for NaN/Inf
    stats['nan_count'] = int(np.sum(np.isnan(data)))
    stats['inf_count'] = int(np.sum(np.isinf(data)))
    
    # Value distribution (histogram approximate)
    if stats['max'] > stats['min']:
        hist, edges = np.histogram(data.flatten(), bins=10, range=(0, 1))
        stats['histogram'] = hist.tolist()
    else:
        stats['histogram'] = [data.size] + [0] * 9
    
    return stats


def frequency_to_hue(frequency: float, min_freq: float = 20, max_freq: float = 20000) -> float:
    """
    Convert frequency to expected hue value (0-1).
    
    Uses logarithmic mapping matching typical audio visualizer conventions.
    
    Args:
        frequency: Frequency in Hz
        min_freq: Minimum frequency (maps to H=0)
        max_freq: Maximum frequency (maps to H=1)
        
    Returns:
        Expected hue value (0-1)
    """
    if frequency <= min_freq:
        return 0.0
    if frequency >= max_freq:
        return 1.0
    
    # Logarithmic mapping
    log_min = np.log10(min_freq)
    log_max = np.log10(max_freq)
    log_freq = np.log10(frequency)
    
    hue = (log_freq - log_min) / (log_max - log_min)
    return float(hue)


def analyze_frame(rgba_data: np.ndarray, expected_freq: Optional[float] = None) -> dict:
    """
    Perform complete analysis of an HSV frame.
    
    Args:
        rgba_data: RGBA frame data
        expected_freq: Expected frequency for H channel verification (optional)
        
    Returns:
        Dictionary of analysis results
    """
    h, s, v, a = extract_hsv_channels(rgba_data)
    
    results = {
        'dimensions': rgba_data.shape[:2],
        'total_pixels': rgba_data.shape[0] * rgba_data.shape[1],
        'channels': {}
    }
    
    # Analyze each channel
    results['channels']['H'] = analyze_channel(h, 'Hue (Frequency)')
    results['channels']['S'] = analyze_channel(s, 'Saturation (Amplitude)')
    results['channels']['V'] = analyze_channel(v, 'Value (Phase)')
    results['channels']['A'] = analyze_channel(a, 'Alpha')
    
    # Frequency verification if expected frequency provided
    if expected_freq is not None:
        expected_hue = frequency_to_hue(expected_freq)
        mean_hue = results['channels']['H']['mean']
        hue_error = abs(mean_hue - expected_hue)
        
        results['frequency_check'] = {
            'expected_freq': expected_freq,
            'expected_hue': expected_hue,
            'measured_hue': mean_hue,
            'hue_error': hue_error,
            'pass': hue_error < 0.1  # Allow 10% tolerance
        }
    
    # Overall quality assessment
    issues = []
    
    for ch_name, ch_stats in results['channels'].items():
        if ch_stats['nan_count'] > 0:
            issues.append(f"{ch_name}: Contains {ch_stats['nan_count']} NaN values")
        if ch_stats['inf_count'] > 0:
            issues.append(f"{ch_name}: Contains {ch_stats['inf_count']} Inf values")
        if ch_stats['above_range_pct'] > 1:
            issues.append(f"{ch_name}: {ch_stats['above_range_pct']:.1f}% pixels above 1.0")
        if ch_stats['below_range_pct'] > 1:
            issues.append(f"{ch_name}: {ch_stats['below_range_pct']:.1f}% pixels below 0.0")
    
    # Check saturation (amplitude) - all zeros might indicate no signal
    if results['channels']['S']['max'] < 0.01:
        issues.append("S channel (amplitude): All near-zero - possible no signal")
    
    # Check for saturation clipping
    if results['channels']['S']['near_one_count'] > results['total_pixels'] * 0.1:
        issues.append("S channel (amplitude): Significant clipping (>10% at max)")
    
    results['issues'] = issues
    results['status'] = 'PASS' if len(issues) == 0 else 'ISSUES DETECTED'
    
    return results


def format_report(results: dict, filepath: str) -> str:
    """Format analysis results as human-readable report."""
    lines = [
        "=" * 60,
        "HSV Frame Analysis Report",
        "=" * 60,
        f"File: {filepath}",
        f"Dimensions: {results['dimensions'][1]}x{results['dimensions'][0]}",
        f"Total pixels: {results['total_pixels']}",
        f"Status: {results['status']}",
        "",
    ]
    
    for ch_name in ['H', 'S', 'V', 'A']:
        ch = results['channels'][ch_name]
        lines.extend([
            f"--- {ch['name']} ({ch_name}) ---",
            f"  Range: [{ch['min']:.4f}, {ch['max']:.4f}]",
            f"  Mean: {ch['mean']:.4f}, Std: {ch['std']:.4f}",
            f"  Below 0: {ch['below_range_count']} ({ch['below_range_pct']:.2f}%)",
            f"  Above 1: {ch['above_range_count']} ({ch['above_range_pct']:.2f}%)",
            f"  Near clipping (>=0.99): {ch['near_one_count']}",
            f"  NaN: {ch['nan_count']}, Inf: {ch['inf_count']}",
            "",
        ])
    
    if 'frequency_check' in results:
        fc = results['frequency_check']
        lines.extend([
            "--- Frequency Verification ---",
            f"  Expected frequency: {fc['expected_freq']} Hz",
            f"  Expected hue: {fc['expected_hue']:.4f}",
            f"  Measured hue: {fc['measured_hue']:.4f}",
            f"  Hue error: {fc['hue_error']:.4f}",
            f"  Result: {'PASS' if fc['pass'] else 'FAIL'}",
            "",
        ])
    
    if results['issues']:
        lines.append("--- Issues Detected ---")
        for issue in results['issues']:
            lines.append(f"  ! {issue}")
    else:
        lines.append("--- Quality Check ---")
        lines.append("  All channels within expected ranges.")
    
    lines.append("=" * 60)
    
    return "\n".join(lines)


def plot_frame(rgba_data: np.ndarray, output_prefix: str = 'hsv_analysis'):
    """
    Generate visualization plots for the frame.
    
    Args:
        rgba_data: RGBA frame data
        output_prefix: Prefix for output PNG files
    """
    h, s, v, a = extract_hsv_channels(rgba_data)
    
    fig, axes = plt.subplots(2, 2, figsize=(12, 10))
    fig.suptitle('HSV Frame Analysis', fontsize=14)
    
    # H channel (Frequency)
    im0 = axes[0, 0].imshow(h, cmap='hsv', vmin=0, vmax=1)
    axes[0, 0].set_title('H - Hue (Frequency)')
    plt.colorbar(im0, ax=axes[0, 0])
    
    # S channel (Amplitude)
    im1 = axes[0, 1].imshow(s, cmap='hot', vmin=0, vmax=1)
    axes[0, 1].set_title('S - Saturation (Amplitude)')
    plt.colorbar(im1, ax=axes[0, 1])
    
    # V channel (Phase)
    im2 = axes[1, 0].imshow(v, cmap='twilight', vmin=0, vmax=1)
    axes[1, 0].set_title('V - Value (Phase)')
    plt.colorbar(im2, ax=axes[1, 0])
    
    # Alpha
    im3 = axes[1, 1].imshow(a, cmap='gray', vmin=0, vmax=1)
    axes[1, 1].set_title('A - Alpha')
    plt.colorbar(im3, ax=axes[1, 1])
    
    plt.tight_layout()
    
    channels_file = f"{output_prefix}_channels.png"
    plt.savefig(channels_file, dpi=150)
    print(f"Saved: {channels_file}")
    
    # Histogram plot
    fig2, axes2 = plt.subplots(2, 2, figsize=(12, 8))
    fig2.suptitle('Channel Histograms', fontsize=14)
    
    for idx, (channel, name, ax) in enumerate([
        (h, 'H (Frequency)', axes2[0, 0]),
        (s, 'S (Amplitude)', axes2[0, 1]),
        (v, 'V (Phase)', axes2[1, 0]),
        (a, 'A (Alpha)', axes2[1, 1]),
    ]):
        ax.hist(channel.flatten(), bins=50, edgecolor='black', alpha=0.7)
        ax.set_xlabel('Value')
        ax.set_ylabel('Count')
        ax.set_title(name)
        ax.set_xlim(-0.1, 1.1)
        ax.axvline(x=0, color='r', linestyle='--', alpha=0.5)
        ax.axvline(x=1, color='r', linestyle='--', alpha=0.5)
        ax.grid(True, alpha=0.3)
    
    plt.tight_layout()
    
    hist_file = f"{output_prefix}_histograms.png"
    plt.savefig(hist_file, dpi=150)
    print(f"Saved: {hist_file}")
    
    plt.show()


def main():
    parser = argparse.ArgumentParser(
        description='Analyze exported HSV frame files from TouchDesigner',
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="""
HSV Encoding Convention:
    R channel = H (Hue) = Frequency mapping (0-1)
    G channel = S (Saturation) = Amplitude (0-1)
    B channel = V (Value) = Phase (0-1)
    A channel = Alpha

File Format:
    Raw RGBA32F: 4 channels, 32-bit float each (16 bytes/pixel)
    
Examples:
    python hsv_frame_analyzer.py frame_0001.raw
    python hsv_frame_analyzer.py frame_0001.raw --expected-freq 1000
    python hsv_frame_analyzer.py frame_0001.raw --width 1920 --height 1080
    python hsv_frame_analyzer.py frames/*.raw --batch
        """
    )
    
    parser.add_argument('files', type=str, nargs='+',
                        help='Raw RGBA32F frame file(s) to analyze')
    parser.add_argument('--expected-freq', type=float, default=None,
                        help='Expected frequency in Hz for H channel verification')
    parser.add_argument('--width', '-W', type=int, default=0,
                        help='Frame width (0 for auto-detect)')
    parser.add_argument('--height', '-H', type=int, default=0,
                        help='Frame height (0 for auto-detect)')
    parser.add_argument('--output', '-o', type=str, default=None,
                        help='Output report to text file')
    parser.add_argument('--plots', '-p', action='store_true',
                        help='Generate visualization plots')
    parser.add_argument('--batch', '-b', action='store_true',
                        help='Batch process multiple files with summary')
    parser.add_argument('--min-freq', type=float, default=20,
                        help='Minimum frequency for H mapping (default: 20 Hz)')
    parser.add_argument('--max-freq', type=float, default=20000,
                        help='Maximum frequency for H mapping (default: 20000 Hz)')
    
    args = parser.parse_args()
    
    # Collect files
    files = []
    for pattern in args.files:
        p = Path(pattern)
        if p.exists():
            files.append(str(p))
        else:
            # Try glob
            matches = list(Path('.').glob(pattern))
            files.extend(str(m) for m in matches)
    
    if not files:
        print("Error: No files found")
        sys.exit(1)
    
    print(f"Processing {len(files)} file(s)...")
    
    all_results = []
    full_report = []
    
    for filepath in files:
        print(f"\nAnalyzing: {filepath}")
        
        if not Path(filepath).exists():
            print(f"  Error: File not found")
            continue
        
        try:
            rgba_data, dims = load_rgba32f_frame(filepath, args.width, args.height)
            results = analyze_frame(rgba_data, args.expected_freq)
            results['filepath'] = filepath
            all_results.append(results)
            
            report = format_report(results, filepath)
            full_report.append(report)
            
            if not args.batch:
                print(report)
            else:
                print(f"  Status: {results['status']}")
                print(f"  Dimensions: {dims[0]}x{dims[1]}")
                if results['issues']:
                    for issue in results['issues'][:3]:
                        print(f"    ! {issue}")
            
            if args.plots and not args.batch:
                prefix = Path(filepath).stem
                plot_frame(rgba_data, prefix)
                
        except Exception as e:
            print(f"  Error: {e}")
            import traceback
            traceback.print_exc()
    
    # Batch summary
    if args.batch and len(all_results) > 1:
        print("\n" + "=" * 60)
        print("BATCH SUMMARY")
        print("=" * 60)
        
        pass_count = sum(1 for r in all_results if r['status'] == 'PASS')
        fail_count = len(all_results) - pass_count
        
        print(f"Files processed: {len(all_results)}")
        print(f"  PASS: {pass_count}")
        print(f"  ISSUES: {fail_count}")
        
        if fail_count > 0:
            print("\nFiles with issues:")
            for r in all_results:
                if r['status'] != 'PASS':
                    print(f"  - {r['filepath']}")
                    for issue in r['issues'][:2]:
                        print(f"      {issue}")
    
    # Save report
    if args.output:
        with open(args.output, 'w') as f:
            f.write("\n\n".join(full_report))
        print(f"\nReport saved to: {args.output}")


if __name__ == '__main__':
    main()
