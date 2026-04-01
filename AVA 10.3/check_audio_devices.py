"""System audio device diagnostics."""
import sounddevice as sd

print("=== ALL AUDIO DEVICES ===")
devices = sd.query_devices()
keywords = ['VB', 'Hi-Fi', 'Cable', 'Senary', 'NVIDIA', 'Intel', 'Nahimic', 'ASIO', 'NDI']
for i, d in enumerate(devices):
    name = d['name']
    if any(k in name for k in keywords):
        sr = d['default_samplerate']
        ic = d['max_input_channels']
        oc = d['max_output_channels']
        lat_in = d.get('default_low_input_latency', 0)
        lat_out = d.get('default_low_output_latency', 0)
        hlat_in = d.get('default_high_input_latency', 0)
        hlat_out = d.get('default_high_output_latency', 0)
        hostapi = sd.query_hostapis(d['hostapi'])['name']
        print(f"  [{i:2d}] {name}")
        print(f"        API={hostapi} SR={sr:.0f} In={ic} Out={oc}")
        print(f"        LowLat: in={lat_in*1000:.1f}ms out={lat_out*1000:.1f}ms")
        print(f"        HighLat: in={hlat_in*1000:.1f}ms out={hlat_out*1000:.1f}ms")

print()
di, do = sd.default.device
if di >= 0:
    print(f"Default input:  [{di}] {devices[di]['name']}")
if do >= 0:
    print(f"Default output: [{do}] {devices[do]['name']}")

print("\n=== HOST APIs ===")
for i, api in enumerate(sd.query_hostapis()):
    print(f"  [{i}] {api['name']} (devices: {len(api['devices'])})")
