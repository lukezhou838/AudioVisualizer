#!/usr/bin/env python3
"""
Generate test WAV files for audio system testing.

Supports various signal types: sine sweep, single tone, impulse,
white/pink noise, and multi-tone.

Usage:
    python generate_test_signals.py --type sweep --duration 5 --output sweep.wav
    python generate_test_signals.py --type tone --frequency 1000 --output tone_1k.wav
"""

import argparse
import sys
from pathlib import Path
from typing import Tuple

import numpy as np
import soundfile as sf


def generate_sine_sweep(duration: float, sample_rate: int,
                        start_freq: float = 20, end_freq: float = 20000,
                        amplitude: float = 0.8) -> np.ndarray:
    """
    Generate logarithmic sine sweep from start_freq to end_freq.
    
    Args:
        duration: Duration in seconds
        sample_rate: Sample rate in Hz
        start_freq: Start frequency in Hz
        end_freq: End frequency in Hz
        amplitude: Peak amplitude (0-1)
        
    Returns:
        Audio signal as numpy array
    """
    num_samples = int(duration * sample_rate)
    t = np.linspace(0, duration, num_samples, dtype=np.float32)
    
    # Logarithmic sweep
    k = (end_freq / start_freq) ** (1 / duration)
    phase = 2 * np.pi * start_freq * (k ** t - 1) / np.log(k)
    
    signal = amplitude * np.sin(phase).astype(np.float32)
    
    # Apply fade in/out to avoid clicks
    fade_samples = min(int(0.01 * sample_rate), num_samples // 10)
    if fade_samples > 0:
        fade_in = np.linspace(0, 1, fade_samples, dtype=np.float32)
        fade_out = np.linspace(1, 0, fade_samples, dtype=np.float32)
        signal[:fade_samples] *= fade_in
        signal[-fade_samples:] *= fade_out
    
    return signal


def generate_tone(duration: float, sample_rate: int,
                  frequency: float = 1000, amplitude: float = 0.8) -> np.ndarray:
    """
    Generate single sine tone.
    
    Args:
        duration: Duration in seconds
        sample_rate: Sample rate in Hz
        frequency: Tone frequency in Hz
        amplitude: Peak amplitude (0-1)
        
    Returns:
        Audio signal as numpy array
    """
    num_samples = int(duration * sample_rate)
    t = np.linspace(0, duration, num_samples, dtype=np.float32)
    
    signal = amplitude * np.sin(2 * np.pi * frequency * t).astype(np.float32)
    
    # Apply fade in/out
    fade_samples = min(int(0.01 * sample_rate), num_samples // 10)
    if fade_samples > 0:
        fade_in = np.linspace(0, 1, fade_samples, dtype=np.float32)
        fade_out = np.linspace(1, 0, fade_samples, dtype=np.float32)
        signal[:fade_samples] *= fade_in
        signal[-fade_samples:] *= fade_out
    
    return signal


def generate_impulse(duration: float, sample_rate: int,
                     impulse_position: float = 0.5,
                     amplitude: float = 0.95) -> np.ndarray:
    """
    Generate impulse/click signal.
    
    Args:
        duration: Duration in seconds
        sample_rate: Sample rate in Hz
        impulse_position: Position of impulse (0-1, relative to duration)
        amplitude: Peak amplitude (0-1)
        
    Returns:
        Audio signal as numpy array
    """
    num_samples = int(duration * sample_rate)
    signal = np.zeros(num_samples, dtype=np.float32)
    
    # Position of impulse
    impulse_idx = int(impulse_position * num_samples)
    impulse_idx = max(0, min(impulse_idx, num_samples - 1))
    
    # Single sample impulse
    signal[impulse_idx] = amplitude
    
    return signal


def generate_multi_impulse(duration: float, sample_rate: int,
                           interval: float = 0.5,
                           amplitude: float = 0.95) -> np.ndarray:
    """
    Generate multiple impulses at regular intervals.
    
    Args:
        duration: Duration in seconds
        sample_rate: Sample rate in Hz
        interval: Interval between impulses in seconds
        amplitude: Peak amplitude (0-1)
        
    Returns:
        Audio signal as numpy array
    """
    num_samples = int(duration * sample_rate)
    signal = np.zeros(num_samples, dtype=np.float32)
    
    interval_samples = int(interval * sample_rate)
    
    for i in range(0, num_samples, interval_samples):
        signal[i] = amplitude
    
    return signal


def generate_white_noise(duration: float, sample_rate: int,
                         amplitude: float = 0.5) -> np.ndarray:
    """
    Generate white noise signal.
    
    Args:
        duration: Duration in seconds
        sample_rate: Sample rate in Hz
        amplitude: RMS amplitude (0-1)
        
    Returns:
        Audio signal as numpy array
    """
    num_samples = int(duration * sample_rate)
    
    # Generate Gaussian white noise
    signal = np.random.randn(num_samples).astype(np.float32)
    
    # Normalize to desired amplitude
    signal = amplitude * signal / np.max(np.abs(signal))
    
    # Apply fade in/out
    fade_samples = min(int(0.01 * sample_rate), num_samples // 10)
    if fade_samples > 0:
        fade_in = np.linspace(0, 1, fade_samples, dtype=np.float32)
        fade_out = np.linspace(1, 0, fade_samples, dtype=np.float32)
        signal[:fade_samples] *= fade_in
        signal[-fade_samples:] *= fade_out
    
    return signal


def generate_pink_noise(duration: float, sample_rate: int,
                        amplitude: float = 0.5) -> np.ndarray:
    """
    Generate pink noise (1/f noise) signal.
    
    Uses Voss-McCartney algorithm for efficient pink noise generation.
    
    Args:
        duration: Duration in seconds
        sample_rate: Sample rate in Hz
        amplitude: RMS amplitude (0-1)
        
    Returns:
        Audio signal as numpy array
    """
    num_samples = int(duration * sample_rate)
    
    # Voss-McCartney algorithm
    # Number of generators
    num_sources = 16
    
    # Initialize
    values = np.zeros(num_sources, dtype=np.float32)
    signal = np.zeros(num_samples, dtype=np.float32)
    
    for i in range(num_samples):
        # Determine which generator to update
        for j in range(num_sources):
            if i % (2 ** j) == 0:
                values[j] = np.random.randn()
        
        signal[i] = np.sum(values)
    
    # Normalize
    signal = amplitude * signal / np.max(np.abs(signal))
    
    # Apply fade in/out
    fade_samples = min(int(0.01 * sample_rate), num_samples // 10)
    if fade_samples > 0:
        fade_in = np.linspace(0, 1, fade_samples, dtype=np.float32)
        fade_out = np.linspace(1, 0, fade_samples, dtype=np.float32)
        signal[:fade_samples] *= fade_in
        signal[-fade_samples:] *= fade_out
    
    return signal.astype(np.float32)


def generate_multi_tone(duration: float, sample_rate: int,
                        frequencies: list = None,
                        amplitude: float = 0.8) -> np.ndarray:
    """
    Generate multi-tone signal (sum of sine waves).
    
    Args:
        duration: Duration in seconds
        sample_rate: Sample rate in Hz
        frequencies: List of frequencies in Hz (default: [100, 1000, 10000])
        amplitude: Total peak amplitude (0-1)
        
    Returns:
        Audio signal as numpy array
    """
    if frequencies is None:
        frequencies = [100, 1000, 10000]
    
    num_samples = int(duration * sample_rate)
    t = np.linspace(0, duration, num_samples, dtype=np.float32)
    
    signal = np.zeros(num_samples, dtype=np.float32)
    
    # Sum all tones with equal amplitude
    tone_amplitude = amplitude / len(frequencies)
    for freq in frequencies:
        signal += tone_amplitude * np.sin(2 * np.pi * freq * t).astype(np.float32)
    
    # Apply fade in/out
    fade_samples = min(int(0.01 * sample_rate), num_samples // 10)
    if fade_samples > 0:
        fade_in = np.linspace(0, 1, fade_samples, dtype=np.float32)
        fade_out = np.linspace(1, 0, fade_samples, dtype=np.float32)
        signal[:fade_samples] *= fade_in
        signal[-fade_samples:] *= fade_out
    
    return signal


def generate_square_wave(duration: float, sample_rate: int,
                         frequency: float = 1000,
                         amplitude: float = 0.8) -> np.ndarray:
    """
    Generate square wave signal.
    
    Args:
        duration: Duration in seconds
        sample_rate: Sample rate in Hz
        frequency: Fundamental frequency in Hz
        amplitude: Peak amplitude (0-1)
        
    Returns:
        Audio signal as numpy array
    """
    num_samples = int(duration * sample_rate)
    t = np.linspace(0, duration, num_samples, dtype=np.float32)
    
    signal = amplitude * np.sign(np.sin(2 * np.pi * frequency * t)).astype(np.float32)
    
    # Apply fade in/out
    fade_samples = min(int(0.01 * sample_rate), num_samples // 10)
    if fade_samples > 0:
        fade_in = np.linspace(0, 1, fade_samples, dtype=np.float32)
        fade_out = np.linspace(1, 0, fade_samples, dtype=np.float32)
        signal[:fade_samples] *= fade_in
        signal[-fade_samples:] *= fade_out
    
    return signal


def generate_silence(duration: float, sample_rate: int) -> np.ndarray:
    """
    Generate silence (zeros).
    
    Args:
        duration: Duration in seconds
        sample_rate: Sample rate in Hz
        
    Returns:
        Zero-filled audio array
    """
    num_samples = int(duration * sample_rate)
    return np.zeros(num_samples, dtype=np.float32)


SIGNAL_TYPES = {
    'sweep': generate_sine_sweep,
    'tone': generate_tone,
    'impulse': generate_impulse,
    'multi_impulse': generate_multi_impulse,
    'white': generate_white_noise,
    'pink': generate_pink_noise,
    'multi_tone': generate_multi_tone,
    'square': generate_square_wave,
    'silence': generate_silence,
}


def main():
    parser = argparse.ArgumentParser(
        description='Generate test WAV files for audio system testing',
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="""
Signal Types:
    sweep       - Logarithmic sine sweep (20Hz-20kHz default)
    tone        - Single sine tone
    impulse     - Single sample impulse
    multi_impulse - Multiple impulses at interval
    white       - White noise
    pink        - Pink noise (1/f)
    multi_tone  - Sum of multiple sine tones
    square      - Square wave
    silence     - Digital silence (zeros)

Examples:
    python generate_test_signals.py --type sweep --duration 5 --output sweep.wav
    python generate_test_signals.py --type tone --frequency 1000 --output tone_1k.wav
    python generate_test_signals.py --type pink --duration 10 --output pink_noise.wav
    python generate_test_signals.py --type multi_tone --frequencies 100,1000,5000 --output multi.wav
    python generate_test_signals.py --type sweep --start-freq 100 --end-freq 10000 --output sweep_100_10k.wav
        """
    )
    
    parser.add_argument('--type', '-t', type=str, required=True,
                        choices=list(SIGNAL_TYPES.keys()),
                        help='Type of test signal to generate')
    parser.add_argument('--output', '-o', type=str, required=True,
                        help='Output WAV file path')
    parser.add_argument('--duration', '-d', type=float, default=5.0,
                        help='Duration in seconds (default: 5.0)')
    parser.add_argument('--sample-rate', '-r', type=int, default=48000,
                        help='Sample rate in Hz (default: 48000)')
    parser.add_argument('--amplitude', '-a', type=float, default=0.8,
                        help='Peak amplitude 0-1 (default: 0.8)')
    
    # Signal-specific options
    parser.add_argument('--frequency', '-f', type=float, default=1000,
                        help='Frequency in Hz for tone/square (default: 1000)')
    parser.add_argument('--start-freq', type=float, default=20,
                        help='Start frequency for sweep (default: 20)')
    parser.add_argument('--end-freq', type=float, default=20000,
                        help='End frequency for sweep (default: 20000)')
    parser.add_argument('--frequencies', type=str, default=None,
                        help='Comma-separated frequencies for multi_tone (e.g., 100,1000,5000)')
    parser.add_argument('--interval', type=float, default=0.5,
                        help='Interval between impulses in seconds (default: 0.5)')
    parser.add_argument('--impulse-pos', type=float, default=0.5,
                        help='Position of single impulse 0-1 (default: 0.5)')
    parser.add_argument('--stereo', action='store_true',
                        help='Generate stereo output (duplicate to both channels)')
    parser.add_argument('--bit-depth', type=int, default=24, choices=[16, 24, 32],
                        help='Bit depth for output (default: 24)')
    
    args = parser.parse_args()
    
    # Validate amplitude
    if not 0 < args.amplitude <= 1.0:
        print(f"Error: Amplitude must be between 0 and 1, got {args.amplitude}")
        sys.exit(1)
    
    # Generate signal based on type
    signal_type = args.type
    print(f"Generating {signal_type} signal...")
    print(f"  Duration: {args.duration}s @ {args.sample_rate} Hz")
    
    if signal_type == 'sweep':
        signal = generate_sine_sweep(
            args.duration, args.sample_rate,
            args.start_freq, args.end_freq, args.amplitude
        )
        print(f"  Sweep: {args.start_freq} Hz -> {args.end_freq} Hz")
        
    elif signal_type == 'tone':
        signal = generate_tone(
            args.duration, args.sample_rate,
            args.frequency, args.amplitude
        )
        print(f"  Tone: {args.frequency} Hz")
        
    elif signal_type == 'impulse':
        signal = generate_impulse(
            args.duration, args.sample_rate,
            args.impulse_pos, args.amplitude
        )
        print(f"  Impulse at position: {args.impulse_pos}")
        
    elif signal_type == 'multi_impulse':
        signal = generate_multi_impulse(
            args.duration, args.sample_rate,
            args.interval, args.amplitude
        )
        print(f"  Impulse interval: {args.interval}s")
        
    elif signal_type == 'white':
        signal = generate_white_noise(
            args.duration, args.sample_rate, args.amplitude
        )
        
    elif signal_type == 'pink':
        signal = generate_pink_noise(
            args.duration, args.sample_rate, args.amplitude
        )
        
    elif signal_type == 'multi_tone':
        if args.frequencies:
            frequencies = [float(f.strip()) for f in args.frequencies.split(',')]
        else:
            frequencies = [100, 1000, 10000]
        signal = generate_multi_tone(
            args.duration, args.sample_rate,
            frequencies, args.amplitude
        )
        print(f"  Frequencies: {frequencies} Hz")
        
    elif signal_type == 'square':
        signal = generate_square_wave(
            args.duration, args.sample_rate,
            args.frequency, args.amplitude
        )
        print(f"  Square wave: {args.frequency} Hz")
        
    elif signal_type == 'silence':
        signal = generate_silence(args.duration, args.sample_rate)
    
    # Convert to stereo if requested
    if args.stereo:
        signal = np.column_stack((signal, signal))
        print("  Output: Stereo")
    else:
        print("  Output: Mono")
    
    # Determine subtype based on bit depth
    if args.bit_depth == 16:
        subtype = 'PCM_16'
    elif args.bit_depth == 24:
        subtype = 'PCM_24'
    else:
        subtype = 'FLOAT'
    
    # Save WAV file
    sf.write(args.output, signal, args.sample_rate, subtype=subtype)
    
    # Report file info
    file_size = Path(args.output).stat().st_size
    print(f"\nSaved: {args.output}")
    print(f"  Size: {file_size / 1024:.1f} KB")
    print(f"  Samples: {len(signal)}")
    print(f"  Bit depth: {args.bit_depth}")
    
    # Verify by reading back
    data, sr = sf.read(args.output)
    print(f"  Verified: {len(data)} samples @ {sr} Hz")


if __name__ == '__main__':
    main()
