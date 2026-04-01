"""Quick single-file roundtrip test to verify audio path."""
import sounddevice as sd, numpy as np, soundfile as sf, time, glob, os

def find_ds_device(name_must_contain, name_must_not_contain, kind):
    for i, d in enumerate(sd.query_devices()):
        hostapi = sd.query_hostapis(d['hostapi'])['name']
        if 'DirectSound' not in hostapi:
            continue
        nm = d['name'].lower()
        if name_must_contain.lower() in nm:
            if name_must_not_contain and name_must_not_contain.lower() in nm:
                continue
            if kind == 'output' and d['max_output_channels'] > 0:
                return i
            if kind == 'input' and d['max_input_channels'] > 0:
                return i
    raise RuntimeError(f'Not found: {name_must_contain}')

out_dev = find_ds_device('CABLE Input', 'Hi-Fi', 'output')
in_dev = find_ds_device('Hi-Fi Cable Output', '', 'input')
devs = sd.query_devices()
print(f"Play -> dev {out_dev} ({devs[out_dev]['name']})")
print(f"Record <- dev {in_dev} ({devs[in_dev]['name']})")

# Use first test file
test_dir = os.path.join('build', 'Release', 'test_output')
wavs = sorted(glob.glob(os.path.join(test_dir, 'test_input_*.wav')))
if not wavs:
    print('No test files found!')
    exit(1)
wav = wavs[0]
print(f"Playing: {os.path.basename(wav)}")
data, sr = sf.read(wav, dtype='float32')
if data.ndim == 1:
    data = data.reshape(-1, 1)
ch = data.shape[1]

pre = int(0.5 * sr)
tail = int(1.0 * sr)
total = pre + data.shape[0] + tail
padded = np.zeros((total, ch), dtype='float32')
padded[pre:pre + data.shape[0]] = data

rec = np.zeros((total, 2), dtype='float32')
ri = [0]
pi = [0]

def cb(ind, outd, frames, ti, st):
    if st:
        print(f"  stream status: {st}")
    n = min(frames, total - ri[0])
    rec[ri[0]:ri[0] + n] = ind[:n, :2]
    ri[0] += n
    np2 = min(frames, padded.shape[0] - pi[0])
    outd[:np2] = padded[pi[0]:pi[0] + np2]
    outd[np2:] = 0.0
    pi[0] += np2

with sd.Stream(samplerate=sr, blocksize=1024, device=(in_dev, out_dev),
               channels=(2, ch), dtype='float32', callback=cb):
    time.sleep(total / sr + 1.0)

peak = np.max(np.abs(rec[:ri[0]]))
rms = np.sqrt(np.mean(rec[:ri[0]] ** 2))
print(f"Recorded {ri[0]} samples at {sr}Hz ({ri[0]/sr:.2f}s)")
print(f"Peak: {peak:.4f}  RMS: {rms:.6f}")
if peak > 0.01:
    print("SUCCESS - Audio is flowing through AVA!")
else:
    print("FAIL - No signal on Hi-Fi Cable Output")
