"""Quick diagnostic log analysis — finds dropout root cause."""
import csv, sys

log_path = r'C:\Users\HAL\Documents\Projects\- tools\- audio analyser\AVA 10.3\build\Release\diagnostic_log_20260327_180957.csv'

with open(log_path) as f:
    lines = [l for l in f if not l.startswith('#')]

reader = csv.DictReader(lines[:1] + lines[1:])
rows = list(reader)
print(f"Total rows: {len(rows)}")

# 1. Find rows where output ring is empty after startup
dropouts = [r for r in rows 
            if float(r.get('output_ring_at_pull', '1')) == 0 
            and float(r['timestamp_ms']) > 1000]
print(f"Rows with empty output ring (after 1s): {len(dropouts)}")
for r in dropouts[:15]:
    ts = r['timestamp_ms']
    recv = r['frames_recv']
    sent = r['frames_sent']
    pt = r.get('pipeline_total_ms', '?')
    tt = r['transport_time_ms']
    orap = r['output_ring_at_pull']
    oring = r.get('output_ring_used', '?')
    print(f"  t={ts}ms recv={recv} sent={sent} pipeline={pt}ms transport={tt}ms ring_at_pull={orap} ring_used={oring}")

# 2. Ring buffer stats during normal operation
nonzero_ring = [float(r['output_ring_at_pull']) for r in rows 
                if float(r['timestamp_ms']) > 2000 
                and float(r.get('output_ring_at_pull', '0')) > 0]
if nonzero_ring:
    print(f"\nRing stats (after 2s): min={min(nonzero_ring):.0f} max={max(nonzero_ring):.0f} avg={sum(nonzero_ring)/len(nonzero_ring):.0f}")
else:
    print("\nNo non-zero ring values after 2s!")

# 3. When does first frame get received?
for r in rows:
    recv = int(r.get('frames_recv', '0'))
    if recv > 0:
        ts = r['timestamp_ms']
        sent = r['frames_sent']
        print(f"\nFirst frame received at t={ts}ms (sent={sent})")
        break

# 4. Pipeline timing stats
pipeline_times = []
transport_times = []
for r in rows:
    pt = r.get('pipeline_total_ms', '0')
    tt = r.get('transport_time_ms', '0')
    if float(pt) > 0:
        pipeline_times.append(float(pt))
    if float(tt) > 0:
        transport_times.append(float(tt))

if pipeline_times:
    pipeline_times.sort()
    print(f"\nPipeline timing: min={min(pipeline_times):.1f}ms avg={sum(pipeline_times)/len(pipeline_times):.1f}ms "
          f"p95={pipeline_times[int(len(pipeline_times)*0.95)]:.1f}ms max={max(pipeline_times):.1f}ms")
if transport_times:
    transport_times.sort()
    print(f"Transport timing: min={min(transport_times):.1f}ms avg={sum(transport_times)/len(transport_times):.1f}ms "
          f"p95={transport_times[int(len(transport_times)*0.95)]:.1f}ms max={max(transport_times):.1f}ms")

# 5. Frame rate (frames sent vs time)
if len(rows) > 10:
    first_ts = float(rows[10]['timestamp_ms'])
    last_ts = float(rows[-1]['timestamp_ms'])
    first_sent = int(rows[10]['frames_sent'])
    last_sent = int(rows[-1]['frames_sent'])
    duration_s = (last_ts - first_ts) / 1000
    if duration_s > 0:
        fps_send = (last_sent - first_sent) / duration_s
        first_recv = int(rows[10].get('frames_recv', '0'))
        last_recv = int(rows[-1].get('frames_recv', '0'))
        fps_recv = (last_recv - first_recv) / duration_s
        print(f"\nFrame rates: send={fps_send:.1f}fps recv={fps_recv:.1f}fps over {duration_s:.1f}s")
        print(f"  ->Send/recv ratio: {fps_send/fps_recv:.2f}" if fps_recv > 0 else "  ->No frames received!")

# 6. Check for frame rate mismatch (produce vs consume)
# How much output is produced per iteration vs consumed?
print(f"\nHop size: {rows[0].get('hop_size', '?')}  FFT size: {rows[0].get('fft_size', '?')}")
print(f"At 48kHz, 1024 hop = {1024/48000*1000:.1f}ms per hop")
print(f"Audio callback period = {1024/48000*1000:.1f}ms (1024 frames @ 48kHz)")
