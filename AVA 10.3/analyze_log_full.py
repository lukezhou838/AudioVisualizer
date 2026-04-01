import csv, sys, statistics
from collections import defaultdict

path = r'c:\Users\HAL\Documents\Projects\- tools\- audio analyser\AVA 10.3\build\Release\diagnostic_log_20260321_231812.csv'

rows = []
with open(path, 'r') as f:
    reader = csv.DictReader(filter(lambda l: not l.startswith('#'), f))
    for row in reader:
        rows.append(row)

def fv(v):
    try: return float(v)
    except: return None

total = len(rows)
t0 = fv(rows[0]['timestamp_ms'])
t1 = fv(rows[-1]['timestamp_ms'])
duration_s = (t1 - t0) / 1000 if rows else 0
print("=== OVERVIEW ===")
print("Total rows: %d" % total)
print("Duration: %.1fs (%.1f min)" % (duration_s, duration_s/60))
print("Time range: %.0fms - %.0fms" % (t0, t1))
print()

# ---- Settings phases ----
phases = []
prev = None
for i, r in enumerate(rows):
    key = (r['fft_size'], r['hop_size'], r['bins_per_row'], r.get('image_width',''))
    if key != prev:
        ts = fv(r['timestamp_ms'])/1000
        phases.append((i, ts, key))
        prev = key

print("=== SETTINGS PHASES (%d) ===" % len(phases))
for idx, (pi, pts, pk) in enumerate(phases):
    end_i = phases[idx+1][0]-1 if idx+1 < len(phases) else total-1
    end_ts = fv(rows[end_i]['timestamp_ms'])/1000
    n = end_i - pi + 1
    hop_budget = int(pk[1]) / 48000.0 * 1000
    print("  Phase %d: t=%.1f-%.1fs  FFT=%s Hop=%s Bins=%s Img=%sx%s  hop_budget=%.1fms  rows=%d" % (
        idx+1, pts, end_ts, pk[0], pk[1], pk[2], pk[3], pk[3], hop_budget, n))
print()

# ---- Per-phase analysis ----
print("=== PER-PHASE ANALYSIS ===")
for idx, (pi, pts, pk) in enumerate(phases):
    end_i = phases[idx+1][0]-1 if idx+1 < len(phases) else total-1
    phase_rows = rows[pi:end_i+1]
    n = len(phase_rows)
    hop_budget = int(pk[1]) / 48000.0 * 1000

    transport = [fv(r['transport_time_ms']) for r in phase_rows if fv(r['transport_time_ms']) is not None]
    pipeline  = [fv(r['pipeline_total_ms'])  for r in phase_rows if fv(r['pipeline_total_ms'])  is not None]
    cb_dur    = [fv(r['callback_duration_ms']) for r in phase_rows if fv(r['callback_duration_ms']) is not None]
    underruns = [fv(r['underrun_count']) for r in phase_rows if fv(r['underrun_count']) is not None]
    or_pull   = [fv(r['output_ring_at_pull']) for r in phase_rows if fv(r['output_ring_at_pull']) is not None]
    tq        = [fv(r['transport_queue_depth']) for r in phase_rows if fv(r['transport_queue_depth']) is not None]
    bins_chg  = sum(1 for r in phase_rows if r.get('bins_changed','0').strip() == '1')

    tr_med = statistics.median(transport) if transport else 0
    tr_p99 = sorted(transport)[int(len(transport)*0.99)] if transport else 0
    tr_max = max(transport) if transport else 0
    tr_over = sum(1 for v in transport if v > hop_budget)

    pl_med = statistics.median(pipeline) if pipeline else 0
    pl_p99 = sorted(pipeline)[int(len(pipeline)*0.99)] if pipeline else 0
    pl_max = max(pipeline) if pipeline else 0

    ur_start = underruns[0] if underruns else 0
    ur_end   = underruns[-1] if underruns else 0
    new_ur   = ur_end - ur_start

    or_min = min(or_pull) if or_pull else 0
    or_med = statistics.median(or_pull) if or_pull else 0

    tq_max = max(tq) if tq else 0
    tq_backed = sum(1 for v in tq if v > 1)

    print("Phase %d (t=%.1f-%.1fs  FFT=%s Hop=%s Bins=%s  budget=%.1fms):" % (
        idx+1, pts, fv(rows[end_i]['timestamp_ms'])/1000, pk[0], pk[1], pk[2], hop_budget))
    print("  Transport: med=%.1fms  p99=%.1fms  max=%.1fms  over_budget=%d/%d (%.0f%%)" % (
        tr_med, tr_p99, tr_max, tr_over, len(transport), 100*tr_over/len(transport) if transport else 0))
    print("  Pipeline:  med=%.1fms  p99=%.1fms  max=%.1fms" % (pl_med, pl_p99, pl_max))
    print("  OutputRing@pull: min=%d  med=%.0f samples" % (or_min, or_med))
    print("  Underruns this phase: %d  (cumulative: %d->%d)" % (new_ur, ur_start, ur_end))
    print("  Transport queue backed up (>1): %d frames" % tq_backed)
    print("  bins_changed events: %d" % bins_chg)
    print()

# ---- Global extremes ----
print("=== GLOBAL EXTREMES ===")
all_transport = [(fv(r['transport_time_ms']), fv(r['timestamp_ms'])/1000, i) for i,r in enumerate(rows) if fv(r['transport_time_ms']) is not None]
all_transport.sort(reverse=True)
print("Top 10 worst transport_time_ms:")
for v, ts, i in all_transport[:10]:
    r = rows[i]
    print("  %.1fms  t=%.1fs  hop=%s bins=%s pipeline=%.1fms" % (
        v, ts, r['hop_size'], r['bins_per_row'], fv(r['pipeline_total_ms']) or 0))

print()
all_pipeline = [(fv(r['pipeline_total_ms']), fv(r['timestamp_ms'])/1000, i) for i,r in enumerate(rows) if fv(r['pipeline_total_ms']) is not None]
all_pipeline.sort(reverse=True)
print("Top 10 worst pipeline_total_ms:")
for v, ts, i in all_pipeline[:10]:
    r = rows[i]
    print("  %.1fms  t=%.1fs  hop=%s bins=%s transport=%.1fms" % (
        v, ts, r['hop_size'], r['bins_per_row'], fv(r['transport_time_ms']) or 0))

print()
# Underrun events (count increasing)
print("=== UNDERRUN TIMELINE ===")
last_ur = None
events = []
for i, r in enumerate(rows):
    v = fv(r['underrun_count'])
    if v is None: continue
    if last_ur is not None and v > last_ur:
        ts = fv(r['timestamp_ms'])/1000
        events.append((ts, v, last_ur, i))
    last_ur = v
print("Total underrun increment events: %d" % len(events))
if events:
    print("First 30 underrun events:")
    for ts, v, prev_v, i in events[:30]:
        r = rows[i]
        print("  t=%.1fs  count=%d (+%d)  transport=%.1fms  pipeline=%.1fms  or@pull=%s  bins=%s hop=%s" % (
            ts, v, v-prev_v, fv(r['transport_time_ms']) or 0, fv(r['pipeline_total_ms']) or 0,
            r.get('output_ring_at_pull','?'), r['bins_per_row'], r['hop_size']))

print()
# Output ring empty pulls
or_empty = [(fv(r['timestamp_ms'])/1000, fv(r['output_ring_at_pull']), i)
            for i,r in enumerate(rows) if fv(r['output_ring_at_pull']) is not None and fv(r['output_ring_at_pull']) == 0]
print("=== OUTPUT RING EMPTY AT PULL ===")
print("Frames where output_ring_at_pull==0: %d / %d (%.1f%%)" % (
    len(or_empty), total, 100*len(or_empty)/total if total else 0))
if or_empty:
    print("First 10:")
    for ts, v, i in or_empty[:10]:
        r = rows[i]
        print("  t=%.1fs  transport=%.1fms  pipeline=%.1fms  hop=%s bins=%s" % (
            ts, fv(r['transport_time_ms']) or 0, fv(r['pipeline_total_ms']) or 0,
            r['hop_size'], r['bins_per_row']))

print()
# bins_changed spikes
bins_change_rows = [(fv(r['timestamp_ms'])/1000, i) for i,r in enumerate(rows) if r.get('bins_changed','0').strip()=='1']
print("=== BINS_CHANGED EVENTS (%d) ===" % len(bins_change_rows))
for ts, i in bins_change_rows[:20]:
    r = rows[i]
    print("  t=%.1fs  bins=%s->?  transport=%.1fms  pipeline=%.1fms" % (
        ts, r['bins_per_row'], fv(r['transport_time_ms']) or 0, fv(r['pipeline_total_ms']) or 0))

print()
# CPU load summary
cpu = [fv(r['cpu_load']) for r in rows if fv(r['cpu_load']) is not None and fv(r['cpu_load']) > 0]
if cpu:
    print("=== CPU LOAD ===")
    print("  med=%.1f%%  p99=%.1f%%  max=%.1f%%" % (
        statistics.median(cpu), sorted(cpu)[int(len(cpu)*0.99)], max(cpu)))

print()
# Callback duration vs hop budget
print("=== CALLBACK DURATION vs HOP BUDGET ===")
for idx, (pi, pts, pk) in enumerate(phases):
    end_i = phases[idx+1][0]-1 if idx+1 < len(phases) else total-1
    phase_rows = rows[pi:end_i+1]
    hop_budget = int(pk[1]) / 48000.0 * 1000
    cb = [fv(r['callback_duration_ms']) for r in phase_rows if fv(r['callback_duration_ms']) is not None and fv(r['callback_duration_ms']) > 0]
    if cb:
        over = sum(1 for v in cb if v > hop_budget)
        print("  Phase %d Hop=%s budget=%.1fms: cb_med=%.3fms  cb_p99=%.3fms  cb_max=%.3fms  over_budget=%d" % (
            idx+1, pk[1], hop_budget, statistics.median(cb), sorted(cb)[int(len(cb)*0.99)], max(cb), over))
