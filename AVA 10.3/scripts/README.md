# AudioVisualizerRT Analysis Scripts

Python analysis and testing tools for AudioVisualizerRT.

## Setup

Install dependencies:

```bash
pip install -r requirements.txt
```

Required packages:
- **numpy** - Numerical computing
- **scipy** - Signal processing and scientific computing
- **matplotlib** - Plotting and visualization
- **soundfile** - WAV file I/O

## Scripts

### 1. analyze_csv_log.py

Analyze CSV logs created with the `--log` option of AudioVisualizerRT.

**Features:**
- Parse CSV logs with performance metrics
- Compute statistics: mean/max latency, dropout rates, peak levels
- Generate plots: latency over time, buffer underruns, audio levels
- Quality assessment with warnings for potential issues

**Expected CSV columns:**
```
timestamp, framesSent, framesReceived, peakInput, peakOutput, inputUnderruns, outputUnderruns, latencyMs
```

**Usage:**
```bash
# Basic analysis
python analyze_csv_log.py session.csv

# Save report to file
python analyze_csv_log.py session.csv --output report.txt

# Generate plots
python analyze_csv_log.py session.csv --plots

# Full analysis with report and plots
python analyze_csv_log.py session.csv --output report.txt --plots
```

---

### 2. compare_wav_files.py

Compare input/output WAV files for quality assessment.

**Features:**
- Load and compare WAV files (mono/stereo, various bit depths)
- Automatic latency detection via cross-correlation
- Signal alignment for accurate comparison
- Compute: SNR, RMS difference, correlation coefficient
- Generate comparison spectrograms and waveform overlays

**Usage:**
```bash
# Basic comparison
python compare_wav_files.py original.wav processed.wav

# Save report
python compare_wav_files.py input.wav output.wav --output quality_report.txt

# Generate comparison plots
python compare_wav_files.py ref.wav test.wav --plots

# Custom latency search range (ms)
python compare_wav_files.py input.wav output.wav --max-delay 1000
```

**Output metrics:**
- Signal-to-Noise Ratio (SNR) in dB
- Correlation coefficient (0-1)
- RMS level difference in dB
- Detected latency in samples and milliseconds

---

### 3. generate_test_signals.py

Generate test WAV files for audio system testing.

**Signal types:**
- `sweep` - Logarithmic sine sweep (20Hz-20kHz)
- `tone` - Single sine tone (configurable frequency)
- `impulse` - Single sample impulse
- `multi_impulse` - Regular impulses at interval
- `white` - White noise
- `pink` - Pink noise (1/f)
- `multi_tone` - Sum of multiple sine tones
- `square` - Square wave
- `silence` - Digital silence

**Usage:**
```bash
# Generate 5-second sweep
python generate_test_signals.py --type sweep --duration 5 --output sweep.wav

# 1kHz test tone
python generate_test_signals.py --type tone --frequency 1000 --output tone_1k.wav

# Custom sweep range
python generate_test_signals.py --type sweep --start-freq 100 --end-freq 10000 --output sweep_100_10k.wav

# Pink noise for 10 seconds
python generate_test_signals.py --type pink --duration 10 --output pink_noise.wav

# Multi-tone test signal
python generate_test_signals.py --type multi_tone --frequencies 100,1000,5000 --output multi.wav

# Stereo output
python generate_test_signals.py --type tone --frequency 440 --stereo --output stereo_440.wav

# 16-bit output
python generate_test_signals.py --type sweep --bit-depth 16 --output sweep_16bit.wav
```

**Options:**
- `--duration`, `-d` - Duration in seconds (default: 5)
- `--sample-rate`, `-r` - Sample rate in Hz (default: 48000)
- `--amplitude`, `-a` - Peak amplitude 0-1 (default: 0.8)
- `--frequency`, `-f` - Frequency for tone/square (default: 1000)
- `--stereo` - Generate stereo output
- `--bit-depth` - Output bit depth: 16, 24, or 32 (default: 24)

---

### 4. hsv_frame_analyzer.py

Analyze exported HSV frame files from TouchDesigner.

**HSV Encoding Convention:**
- **R channel (H)** - Hue = Frequency mapping (0.0-1.0, logarithmic 20Hz-20kHz)
- **G channel (S)** - Saturation = Amplitude (0.0-1.0)
- **B channel (V)** - Value = Phase (0.0-1.0)
- **A channel** - Alpha

**File format:** Raw RGBA32F (4 channels × 32-bit float = 16 bytes per pixel)

**Features:**
- Load raw RGBA32F frames with auto dimension detection
- Analyze each channel: range, mean, std, clipping
- Detect issues: NaN, Inf, out-of-range values
- Verify expected frequency encoding
- Batch processing with summary

**Usage:**
```bash
# Analyze single frame
python hsv_frame_analyzer.py frame_0001.raw

# Verify expected tone frequency
python hsv_frame_analyzer.py frame_0001.raw --expected-freq 1000

# Specify dimensions
python hsv_frame_analyzer.py frame.raw --width 1920 --height 1080

# Generate visualization plots
python hsv_frame_analyzer.py frame_0001.raw --plots

# Batch process multiple frames
python hsv_frame_analyzer.py frame_*.raw --batch

# Save report
python hsv_frame_analyzer.py frame_0001.raw --output analysis.txt
```

**Quality checks:**
- Values within 0.0-1.0 range
- No NaN or Inf values
- Amplitude clipping detection
- Empty signal detection

---

## Example Workflow

### Testing Audio Passthrough Quality

1. **Generate test signal:**
   ```bash
   python generate_test_signals.py --type sweep --duration 10 --output test_sweep.wav
   ```

2. **Run AudioVisualizerRT with logging:**
   ```bash
   AudioVisualizerRT.exe --input test_sweep.wav --output recorded.wav --log session.csv
   ```

3. **Analyze performance log:**
   ```bash
   python analyze_csv_log.py session.csv --output performance.txt --plots
   ```

4. **Compare audio quality:**
   ```bash
   python compare_wav_files.py test_sweep.wav recorded.wav --output quality.txt --plots
   ```

### Verifying TouchDesigner HSV Output

1. **Export frames from TouchDesigner** (RGBA32F raw format)

2. **Analyze frames:**
   ```bash
   python hsv_frame_analyzer.py export/frame_*.raw --batch --output frames_report.txt
   ```

3. **Detailed single-frame analysis:**
   ```bash
   python hsv_frame_analyzer.py export/frame_0001.raw --expected-freq 1000 --plots
   ```

---

## Notes

- All scripts use argparse for CLI - use `--help` for full options
- WAV files are read/written using soundfile (supports many formats)
- Plots are saved as PNG and also displayed interactively
- Frame analyzer auto-detects common dimensions (1920x1080, 512x512, etc.)
