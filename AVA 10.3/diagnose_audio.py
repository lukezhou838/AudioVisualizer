"""
Diagnostic: test VB-Cable loopback and AVA audio paths independently.
1) Play 440Hz into CABLE Input, record from CABLE Output (VB-Cable loopback, no AVA)
2) If AVA is running, play into CABLE Input, record from Hi-Fi Cable Output (full pipeline)
"""
import sounddevice as sd, numpy as np, time

def find_ds(name_contains, name_excludes, kind):
    """Find DirectSound device by name, with optional exclusion."""
    for i, d in enumerate(sd.query_devices()):
        api = sd.query_hostapis(d['hostapi'])['name']
        if 'DirectSound' not in api:
            continue
        nm = d['name'].lower()
        if name_contains.lower() not in nm:
            continue
        if name_excludes and name_excludes.lower() in nm:
            continue
        if kind == 'out' and d['max_output_channels'] > 0:
            return i, d['name']
        if kind == 'in' and d['max_input_channels'] > 0:
            return i, d['name']
    return None, None

# Find all relevant devices
cable_in_idx, cable_in_name = find_ds('CABLE Input', 'Hi-Fi', 'out')
cable_out_idx, cable_out_name = find_ds('CABLE Output', 'Hi-Fi', 'in')
hifi_out_idx, hifi_out_name = find_ds('Hi-Fi Cable Output', '', 'in')

print("=== Device Map ===")
print(f"  CABLE Input  (play to):   [{cable_in_idx}] {cable_in_name}")
print(f"  CABLE Output (record):    [{cable_out_idx}] {cable_out_name}")
print(f"  Hi-Fi Cable Out (record): [{hifi_out_idx}] {hifi_out_name}")
print()

def play_and_record(play_dev, rec_dev, sr=48000, duration=2.0, label=""):
    """Play 440Hz sine into play_dev, record from rec_dev."""
    t = np.arange(int(sr * duration), dtype='float32') / sr
    tone = (0.5 * np.sin(2 * np.pi * 440 * t)).reshape(-1, 1)
    total = len(tone)
    
    rec = np.zeros((total, 2), dtype='float32')
    ri = [0]; pi = [0]
    
    def cb(indata, outdata, frames, ti, status):
        if status:
            print(f"    stream: {status}")
        n = min(frames, total - ri[0])
        if n > 0:
            rec[ri[0]:ri[0]+n] = indata[:n, :2]
        ri[0] += n
        np2 = min(frames, total - pi[0])
        outdata[:np2] = tone[pi[0]:pi[0]+np2]
        outdata[np2:] = 0.0
        pi[0] += np2
    
    try:
        with sd.Stream(samplerate=sr, blocksize=1024,
                       device=(rec_dev, play_dev),
                       channels=(2, 1), dtype='float32', callback=cb):
            time.sleep(duration + 0.5)
    except Exception as e:
        print(f"  ERROR: {e}")
        return 0.0, 0.0
    
    peak = float(np.max(np.abs(rec[:ri[0]])))
    rms = float(np.sqrt(np.mean(rec[:ri[0]]**2)))
    return peak, rms

# Test 1: VB-Cable loopback (CABLE Input -> CABLE Output, no AVA)
print("=== TEST 1: VB-Cable Loopback (no AVA needed) ===")
print(f"  Playing 440Hz -> CABLE Input [{cable_in_idx}]")
print(f"  Recording    <- CABLE Output [{cable_out_idx}]")
peak1, rms1 = play_and_record(cable_in_idx, cable_out_idx)
print(f"  Result: peak={peak1:.4f}  rms={rms1:.6f}")
if peak1 > 0.01:
    print("  PASS - VB-Cable is working!")
else:
    print("  FAIL - VB-Cable loopback broken. Check VB-Cable driver/settings.")
print()

# Test 2: Full pipeline (CABLE Input -> AVA -> Hi-Fi Cable Output)
print("=== TEST 2: Full Pipeline (requires AVA running) ===")
print(f"  Playing 440Hz -> CABLE Input [{cable_in_idx}]")
print(f"  Recording    <- Hi-Fi Cable Output [{hifi_out_idx}]")
peak2, rms2 = play_and_record(cable_in_idx, hifi_out_idx)
print(f"  Result: peak={peak2:.4f}  rms={rms2:.6f}")
if peak2 > 0.01:
    print("  PASS - Full pipeline working!")
else:
    print("  FAIL - No signal on Hi-Fi Cable Output.")
    if peak1 > 0.01:
        print("  -> VB-Cable works but AVA isn't forwarding audio to Hi-Fi Cable.")
    else:
        print("  -> VB-Cable itself isn't working, so audio never reaches AVA.")
