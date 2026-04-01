import sounddevice as sd

def find_device(substring, kind):
    for i, d in enumerate(sd.query_devices()):
        hostapi = sd.query_hostapis(d['hostapi'])['name']
        if 'DirectSound' not in hostapi:
            continue
        if substring.lower() in d['name'].lower():
            if kind == 'output' and d['max_output_channels'] > 0:
                return i
            if kind == 'input' and d['max_input_channels'] > 0:
                return i
    raise RuntimeError(f"Could not find device '{substring}' ({kind})")

out_dev = find_device("CABLE Input", "output")
in_dev = find_device("Hi-Fi Cable Output", "input")
devs = sd.query_devices()
print(f"OUTPUT_DEV = {out_dev}: {devs[out_dev]['name']}")
print(f"INPUT_DEV  = {in_dev}: {devs[in_dev]['name']}")
