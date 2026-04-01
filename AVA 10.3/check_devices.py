import sounddevice as sd
devs = sd.query_devices()
print("=== CABLE and Hi-Fi devices ===")
for i, d in enumerate(devs):
    name = d['name']
    if 'cable' in name.lower() or 'hi-fi' in name.lower():
        hostapi = sd.query_hostapis(d['hostapi'])['name']
        print(f"  [{i:3d}] {name:<55s}  in={d['max_input_channels']} out={d['max_output_channels']}  ({hostapi})")
