#!/usr/bin/env python3
"""
Analyze CSV logs created with AudioVisualizerRT --log option.

Computes statistics on latency, dropout rates, and peak audio levels.
Generates plots for visualization of performance metrics.

Usage:
    python analyze_csv_log.py audio_log.csv [--output report.txt] [--plots]
"""

import argparse
import sys
from pathlib import Path
from typing import Optional

import numpy as np
import matplotlib.pyplot as plt


def load_csv_log(filepath: str) -> dict:
    """
    Load CSV log file into structured data.
    
    Expected columns:
        timestamp, framesSent, framesReceived, peakInput, peakOutput,
        inputUnderruns, outputUnderruns, latencyMs
    
    Args:
        filepath: Path to CSV log file
        
    Returns:
        Dictionary with numpy arrays for each column
    """
    data = {
        'timestamp': [],
        'framesSent': [],
        'framesReceived': [],
        'peakInput': [],
        'peakOutput': [],
        'inputUnderruns': [],
        'outputUnderruns': [],
        'latencyMs': []
    }
    
    with open(filepath, 'r') as f:
        header = f.readline().strip().split(',')
        
        # Validate header
        expected_cols = list(data.keys())
        if header != expected_cols:
            print(f"Warning: CSV header mismatch. Expected: {expected_cols}, Got: {header}")
        
        for line_num, line in enumerate(f, start=2):
            line = line.strip()
            if not line:
                continue
                
            parts = line.split(',')
            if len(parts) != len(expected_cols):
                print(f"Warning: Line {line_num} has {len(parts)} columns, expected {len(expected_cols)}")
                continue
            
            try:
                data['timestamp'].append(float(parts[0]))
                data['framesSent'].append(int(parts[1]))
                data['framesReceived'].append(int(parts[2]))
                data['peakInput'].append(float(parts[3]))
                data['peakOutput'].append(float(parts[4]))
                data['inputUnderruns'].append(int(parts[5]))
                data['outputUnderruns'].append(int(parts[6]))
                data['latencyMs'].append(float(parts[7]))
            except (ValueError, IndexError) as e:
                print(f"Warning: Could not parse line {line_num}: {e}")
                continue
    
    # Convert to numpy arrays
    for key in data:
        data[key] = np.array(data[key])
    
    return data


def compute_statistics(data: dict) -> dict:
    """
    Compute performance statistics from log data.
    
    Args:
        data: Dictionary of numpy arrays from load_csv_log
        
    Returns:
        Dictionary of computed statistics
    """
    stats = {}
    
    # Duration
    if len(data['timestamp']) > 1:
        stats['duration_sec'] = data['timestamp'][-1] - data['timestamp'][0]
    else:
        stats['duration_sec'] = 0.0
    
    stats['total_samples'] = len(data['timestamp'])
    
    # Latency statistics
    latency = data['latencyMs']
    if len(latency) > 0:
        stats['latency_mean'] = np.mean(latency)
        stats['latency_max'] = np.max(latency)
        stats['latency_min'] = np.min(latency)
        stats['latency_std'] = np.std(latency)
        stats['latency_p95'] = np.percentile(latency, 95)
        stats['latency_p99'] = np.percentile(latency, 99)
    else:
        stats['latency_mean'] = 0.0
        stats['latency_max'] = 0.0
        stats['latency_min'] = 0.0
        stats['latency_std'] = 0.0
        stats['latency_p95'] = 0.0
        stats['latency_p99'] = 0.0
    
    # Dropout/underrun statistics
    input_underruns = data['inputUnderruns']
    output_underruns = data['outputUnderruns']
    
    if len(input_underruns) > 1:
        # Count total underruns (differences in cumulative counter)
        stats['total_input_underruns'] = input_underruns[-1] - input_underruns[0]
        stats['total_output_underruns'] = output_underruns[-1] - output_underruns[0]
    else:
        stats['total_input_underruns'] = 0
        stats['total_output_underruns'] = 0
    
    # Dropout rate (underruns per second)
    if stats['duration_sec'] > 0:
        stats['input_underrun_rate'] = stats['total_input_underruns'] / stats['duration_sec']
        stats['output_underrun_rate'] = stats['total_output_underruns'] / stats['duration_sec']
    else:
        stats['input_underrun_rate'] = 0.0
        stats['output_underrun_rate'] = 0.0
    
    # Peak levels
    peak_input = data['peakInput']
    peak_output = data['peakOutput']
    
    if len(peak_input) > 0:
        stats['peak_input_max'] = np.max(peak_input)
        stats['peak_input_mean'] = np.mean(peak_input)
        stats['peak_output_max'] = np.max(peak_output)
        stats['peak_output_mean'] = np.mean(peak_output)
        
        # Check for clipping (values at or near 1.0)
        stats['input_clipping_samples'] = np.sum(peak_input >= 0.99)
        stats['output_clipping_samples'] = np.sum(peak_output >= 0.99)
    else:
        stats['peak_input_max'] = 0.0
        stats['peak_input_mean'] = 0.0
        stats['peak_output_max'] = 0.0
        stats['peak_output_mean'] = 0.0
        stats['input_clipping_samples'] = 0
        stats['output_clipping_samples'] = 0
    
    # Frame statistics
    frames_sent = data['framesSent']
    frames_received = data['framesReceived']
    
    if len(frames_sent) > 1:
        stats['total_frames_sent'] = frames_sent[-1] - frames_sent[0]
        stats['total_frames_received'] = frames_received[-1] - frames_received[0]
        
        if stats['total_frames_sent'] > 0:
            stats['frame_drop_rate'] = 1.0 - (stats['total_frames_received'] / stats['total_frames_sent'])
        else:
            stats['frame_drop_rate'] = 0.0
    else:
        stats['total_frames_sent'] = 0
        stats['total_frames_received'] = 0
        stats['frame_drop_rate'] = 0.0
    
    return stats


def format_report(stats: dict, filepath: str) -> str:
    """
    Format statistics as a human-readable report.
    
    Args:
        stats: Dictionary of computed statistics
        filepath: Original log file path (for header)
        
    Returns:
        Formatted report string
    """
    lines = [
        "=" * 60,
        "AudioVisualizerRT Log Analysis Report",
        "=" * 60,
        f"Log file: {filepath}",
        f"Duration: {stats['duration_sec']:.2f} seconds",
        f"Total samples: {stats['total_samples']}",
        "",
        "--- Latency Statistics ---",
        f"  Mean:   {stats['latency_mean']:.2f} ms",
        f"  Max:    {stats['latency_max']:.2f} ms",
        f"  Min:    {stats['latency_min']:.2f} ms",
        f"  StdDev: {stats['latency_std']:.2f} ms",
        f"  P95:    {stats['latency_p95']:.2f} ms",
        f"  P99:    {stats['latency_p99']:.2f} ms",
        "",
        "--- Dropout Statistics ---",
        f"  Input underruns:  {stats['total_input_underruns']} ({stats['input_underrun_rate']:.3f}/sec)",
        f"  Output underruns: {stats['total_output_underruns']} ({stats['output_underrun_rate']:.3f}/sec)",
        "",
        "--- Frame Statistics ---",
        f"  Frames sent:     {stats['total_frames_sent']}",
        f"  Frames received: {stats['total_frames_received']}",
        f"  Frame drop rate: {stats['frame_drop_rate']*100:.2f}%",
        "",
        "--- Peak Level Statistics ---",
        f"  Input peak max:  {stats['peak_input_max']:.4f} ({20*np.log10(max(stats['peak_input_max'], 1e-10)):.1f} dBFS)",
        f"  Input peak mean: {stats['peak_input_mean']:.4f} ({20*np.log10(max(stats['peak_input_mean'], 1e-10)):.1f} dBFS)",
        f"  Output peak max: {stats['peak_output_max']:.4f} ({20*np.log10(max(stats['peak_output_max'], 1e-10)):.1f} dBFS)",
        f"  Output peak mean:{stats['peak_output_mean']:.4f} ({20*np.log10(max(stats['peak_output_mean'], 1e-10)):.1f} dBFS)",
        f"  Input clipping samples:  {stats['input_clipping_samples']}",
        f"  Output clipping samples: {stats['output_clipping_samples']}",
        "",
        "--- Quality Assessment ---",
    ]
    
    # Add quality assessment
    issues = []
    
    if stats['latency_max'] > 50:
        issues.append(f"  WARNING: High max latency ({stats['latency_max']:.1f} ms)")
    if stats['latency_p99'] > 30:
        issues.append(f"  WARNING: High P99 latency ({stats['latency_p99']:.1f} ms)")
    if stats['total_input_underruns'] > 0:
        issues.append(f"  WARNING: {stats['total_input_underruns']} input buffer underruns detected")
    if stats['total_output_underruns'] > 0:
        issues.append(f"  WARNING: {stats['total_output_underruns']} output buffer underruns detected")
    if stats['input_clipping_samples'] > 0:
        issues.append(f"  WARNING: Input clipping detected ({stats['input_clipping_samples']} samples)")
    if stats['output_clipping_samples'] > 0:
        issues.append(f"  WARNING: Output clipping detected ({stats['output_clipping_samples']} samples)")
    if stats['frame_drop_rate'] > 0.01:
        issues.append(f"  WARNING: Frame drop rate is {stats['frame_drop_rate']*100:.2f}%")
    
    if issues:
        lines.extend(issues)
    else:
        lines.append("  All metrics within acceptable ranges.")
    
    lines.append("=" * 60)
    
    return "\n".join(lines)


def generate_plots(data: dict, output_prefix: str = "log_analysis"):
    """
    Generate matplotlib plots for visualization.
    
    Args:
        data: Dictionary of numpy arrays from load_csv_log
        output_prefix: Prefix for output PNG files
    """
    if len(data['timestamp']) == 0:
        print("No data to plot.")
        return
    
    # Normalize timestamps to start at 0
    time_sec = data['timestamp'] - data['timestamp'][0]
    
    # Create figure with subplots
    fig, axes = plt.subplots(3, 1, figsize=(12, 10), sharex=True)
    fig.suptitle('AudioVisualizerRT Log Analysis', fontsize=14)
    
    # Plot 1: Latency over time
    ax1 = axes[0]
    ax1.plot(time_sec, data['latencyMs'], 'b-', linewidth=0.5, label='Latency')
    ax1.axhline(y=np.mean(data['latencyMs']), color='r', linestyle='--', 
                label=f'Mean ({np.mean(data["latencyMs"]):.2f} ms)')
    ax1.set_ylabel('Latency (ms)')
    ax1.set_title('Latency Over Time')
    ax1.legend(loc='upper right')
    ax1.grid(True, alpha=0.3)
    
    # Plot 2: Buffer underruns (cumulative)
    ax2 = axes[1]
    ax2.plot(time_sec, data['inputUnderruns'], 'r-', label='Input Underruns')
    ax2.plot(time_sec, data['outputUnderruns'], 'b-', label='Output Underruns')
    ax2.set_ylabel('Cumulative Underruns')
    ax2.set_title('Buffer Underruns Over Time')
    ax2.legend(loc='upper left')
    ax2.grid(True, alpha=0.3)
    
    # Plot 3: Peak audio levels
    ax3 = axes[2]
    ax3.plot(time_sec, data['peakInput'], 'g-', linewidth=0.5, alpha=0.7, label='Input Peak')
    ax3.plot(time_sec, data['peakOutput'], 'b-', linewidth=0.5, alpha=0.7, label='Output Peak')
    ax3.axhline(y=0.99, color='r', linestyle='--', alpha=0.5, label='Clipping threshold')
    ax3.set_ylabel('Peak Level (0-1)')
    ax3.set_xlabel('Time (seconds)')
    ax3.set_title('Peak Audio Levels')
    ax3.legend(loc='upper right')
    ax3.grid(True, alpha=0.3)
    ax3.set_ylim(0, 1.1)
    
    plt.tight_layout()
    
    # Save plot
    plot_file = f"{output_prefix}_overview.png"
    plt.savefig(plot_file, dpi=150)
    print(f"Saved plot: {plot_file}")
    
    # Additional histogram plot for latency distribution
    fig2, ax = plt.subplots(figsize=(10, 6))
    ax.hist(data['latencyMs'], bins=50, edgecolor='black', alpha=0.7)
    ax.axvline(x=np.mean(data['latencyMs']), color='r', linestyle='--', 
               label=f'Mean: {np.mean(data["latencyMs"]):.2f} ms')
    ax.axvline(x=np.percentile(data['latencyMs'], 99), color='orange', linestyle='--',
               label=f'P99: {np.percentile(data["latencyMs"], 99):.2f} ms')
    ax.set_xlabel('Latency (ms)')
    ax.set_ylabel('Frequency')
    ax.set_title('Latency Distribution')
    ax.legend()
    ax.grid(True, alpha=0.3)
    
    hist_file = f"{output_prefix}_latency_histogram.png"
    plt.savefig(hist_file, dpi=150)
    print(f"Saved plot: {hist_file}")
    
    plt.show()


def main():
    parser = argparse.ArgumentParser(
        description='Analyze CSV logs from AudioVisualizerRT --log option',
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="""
Examples:
    python analyze_csv_log.py session.csv
    python analyze_csv_log.py session.csv --output report.txt
    python analyze_csv_log.py session.csv --plots
    python analyze_csv_log.py session.csv --output report.txt --plots
        """
    )
    
    parser.add_argument('csv_file', type=str, help='Path to CSV log file')
    parser.add_argument('--output', '-o', type=str, default=None,
                        help='Output report to text file')
    parser.add_argument('--plots', '-p', action='store_true',
                        help='Generate matplotlib plots')
    parser.add_argument('--plot-prefix', type=str, default=None,
                        help='Prefix for plot output files (default: derived from input)')
    
    args = parser.parse_args()
    
    # Validate input file
    if not Path(args.csv_file).exists():
        print(f"Error: File not found: {args.csv_file}")
        sys.exit(1)
    
    # Load data
    print(f"Loading: {args.csv_file}")
    data = load_csv_log(args.csv_file)
    
    if len(data['timestamp']) == 0:
        print("Error: No valid data found in CSV file.")
        sys.exit(1)
    
    print(f"Loaded {len(data['timestamp'])} samples")
    
    # Compute statistics
    stats = compute_statistics(data)
    
    # Generate report
    report = format_report(stats, args.csv_file)
    print("\n" + report)
    
    # Save report if requested
    if args.output:
        with open(args.output, 'w') as f:
            f.write(report)
        print(f"\nReport saved to: {args.output}")
    
    # Generate plots if requested
    if args.plots:
        prefix = args.plot_prefix or Path(args.csv_file).stem
        generate_plots(data, prefix)


if __name__ == '__main__':
    main()
