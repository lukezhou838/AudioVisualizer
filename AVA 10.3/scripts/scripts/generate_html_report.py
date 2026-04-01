#!/usr/bin/env python3
"""
generate_html_report.py - Generate HTML test reports for AudioVisualizerRT-Review

This script generates professional HTML reports from test results and CSV logs.
It includes embedded CSS styling and optionally encodes images as base64.

Usage:
    python generate_html_report.py --csv log.csv --output report.html
    python generate_html_report.py --json results.json --output report.html
    python generate_html_report.py --csv log.csv --wav-compare input.wav output.wav --output report.html
"""

import argparse
import base64
import datetime
import io
import json
import os
import sys
from pathlib import Path

# Optional imports with fallbacks
try:
    import numpy as np
    HAS_NUMPY = True
except ImportError:
    HAS_NUMPY = False

try:
    import matplotlib
    matplotlib.use('Agg')  # Non-interactive backend
    import matplotlib.pyplot as plt
    HAS_MATPLOTLIB = True
except ImportError:
    HAS_MATPLOTLIB = False


HTML_TEMPLATE = """<!DOCTYPE html>
<html lang="en">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>AudioVisualizerRT-Review Test Report</title>
    <style>
        :root {{
            --primary: #4a90d9;
            --success: #28a745;
            --warning: #ffc107;
            --danger: #dc3545;
            --dark: #343a40;
            --light: #f8f9fa;
            --border: #dee2e6;
        }}
        
        * {{
            box-sizing: border-box;
            margin: 0;
            padding: 0;
        }}
        
        body {{
            font-family: -apple-system, BlinkMacSystemFont, 'Segoe UI', Roboto, Oxygen, Ubuntu, sans-serif;
            line-height: 1.6;
            color: var(--dark);
            background: var(--light);
            padding: 20px;
        }}
        
        .container {{
            max-width: 1200px;
            margin: 0 auto;
            background: white;
            border-radius: 8px;
            box-shadow: 0 2px 10px rgba(0,0,0,0.1);
            overflow: hidden;
        }}
        
        header {{
            background: linear-gradient(135deg, var(--primary), #2c5aa0);
            color: white;
            padding: 30px;
        }}
        
        header h1 {{
            font-size: 2rem;
            margin-bottom: 10px;
        }}
        
        header .meta {{
            opacity: 0.9;
            font-size: 0.9rem;
        }}
        
        .content {{
            padding: 30px;
        }}
        
        .section {{
            margin-bottom: 30px;
        }}
        
        .section h2 {{
            color: var(--primary);
            border-bottom: 2px solid var(--border);
            padding-bottom: 10px;
            margin-bottom: 20px;
        }}
        
        .stats-grid {{
            display: grid;
            grid-template-columns: repeat(auto-fit, minmax(200px, 1fr));
            gap: 20px;
            margin-bottom: 20px;
        }}
        
        .stat-card {{
            background: var(--light);
            border-radius: 8px;
            padding: 20px;
            text-align: center;
        }}
        
        .stat-value {{
            font-size: 2rem;
            font-weight: bold;
            color: var(--primary);
        }}
        
        .stat-label {{
            color: #666;
            font-size: 0.9rem;
            margin-top: 5px;
        }}
        
        .stat-card.success .stat-value {{ color: var(--success); }}
        .stat-card.warning .stat-value {{ color: var(--warning); }}
        .stat-card.danger .stat-value {{ color: var(--danger); }}
        
        table {{
            width: 100%;
            border-collapse: collapse;
            margin-bottom: 20px;
        }}
        
        th, td {{
            padding: 12px 15px;
            text-align: left;
            border-bottom: 1px solid var(--border);
        }}
        
        th {{
            background: var(--light);
            font-weight: 600;
        }}
        
        tr:hover {{
            background: #f5f5f5;
        }}
        
        .status {{
            display: inline-block;
            padding: 4px 12px;
            border-radius: 20px;
            font-size: 0.85rem;
            font-weight: 500;
        }}
        
        .status.pass {{ background: #d4edda; color: #155724; }}
        .status.fail {{ background: #f8d7da; color: #721c24; }}
        .status.warn {{ background: #fff3cd; color: #856404; }}
        
        .chart-container {{
            margin: 20px 0;
            text-align: center;
        }}
        
        .chart-container img {{
            max-width: 100%;
            border: 1px solid var(--border);
            border-radius: 8px;
        }}
        
        .code-block {{
            background: #263238;
            color: #aed581;
            padding: 15px;
            border-radius: 6px;
            font-family: 'Fira Code', 'Consolas', monospace;
            font-size: 0.9rem;
            overflow-x: auto;
            white-space: pre;
        }}
        
        footer {{
            background: var(--light);
            padding: 20px 30px;
            text-align: center;
            color: #666;
            font-size: 0.85rem;
        }}
        
        @media print {{
            body {{ background: white; }}
            .container {{ box-shadow: none; }}
        }}
    </style>
</head>
<body>
    <div class="container">
        <header>
            <h1>🔊 AudioVisualizerRT-Review Test Report</h1>
            <div class="meta">
                Generated: {timestamp}<br>
                {subtitle}
            </div>
        </header>
        
        <div class="content">
            {content}
        </div>
        
        <footer>
            AudioVisualizerRT-Review &copy; {year} | Report generated automatically
        </footer>
    </div>
</body>
</html>
"""


def fig_to_base64(fig):
    """Convert matplotlib figure to base64 encoded string."""
    buf = io.BytesIO()
    fig.savefig(buf, format='png', dpi=100, bbox_inches='tight')
    buf.seek(0)
    return base64.b64encode(buf.read()).decode('utf-8')


def parse_csv_log(csv_path):
    """Parse CSV log file and return statistics."""
    if not HAS_NUMPY:
        return None, "NumPy not available"
    
    try:
        with open(csv_path, 'r') as f:
            lines = f.readlines()
        
        if len(lines) < 2:
            return None, "CSV file is empty or has no data"
        
        headers = [h.strip() for h in lines[0].split(',')]
        data = {h: [] for h in headers}
        
        for line in lines[1:]:
            values = line.strip().split(',')
            for i, h in enumerate(headers):
                if i < len(values):
                    try:
                        data[h].append(float(values[i]) if h != 'timestamp' else values[i])
                    except ValueError:
                        data[h].append(values[i])
        
        return data, None
    except Exception as e:
        return None, str(e)


def generate_csv_stats_html(data):
    """Generate HTML content from CSV log data."""
    html_parts = []
    
    # Summary statistics
    stats = {}
    for key in ['latencyMs', 'peakInput', 'peakOutput', 'inputUnderruns', 'outputUnderruns']:
        if key in data and len(data[key]) > 0:
            values = [v for v in data[key] if isinstance(v, (int, float))]
            if values:
                stats[key] = {
                    'mean': np.mean(values),
                    'max': np.max(values),
                    'min': np.min(values),
                    'std': np.std(values)
                }
    
    # Compute derived stats
    frames_sent = data.get('framesSent', [0])[-1] if 'framesSent' in data else 0
    frames_recv = data.get('framesReceived', [0])[-1] if 'framesReceived' in data else 0
    drop_rate = (1 - frames_recv / max(frames_sent, 1)) * 100 if frames_sent > 0 else 0
    total_underruns = sum(data.get('inputUnderruns', [0])) + sum(data.get('outputUnderruns', [0]))
    
    # Stats cards
    html_parts.append('<div class="section"><h2>📊 Summary Statistics</h2>')
    html_parts.append('<div class="stats-grid">')
    
    latency_class = 'success' if stats.get('latencyMs', {}).get('mean', 999) < 100 else 'warning'
    html_parts.append(f'''
        <div class="stat-card {latency_class}">
            <div class="stat-value">{stats.get('latencyMs', {}).get('mean', 0):.1f} ms</div>
            <div class="stat-label">Mean Latency</div>
        </div>
    ''')
    
    drop_class = 'success' if drop_rate < 0.1 else ('warning' if drop_rate < 1 else 'danger')
    html_parts.append(f'''
        <div class="stat-card {drop_class}">
            <div class="stat-value">{drop_rate:.2f}%</div>
            <div class="stat-label">Frame Drop Rate</div>
        </div>
    ''')
    
    underrun_class = 'success' if total_underruns == 0 else ('warning' if total_underruns < 10 else 'danger')
    html_parts.append(f'''
        <div class="stat-card {underrun_class}">
            <div class="stat-value">{total_underruns}</div>
            <div class="stat-label">Total Underruns</div>
        </div>
    ''')
    
    peak = max(stats.get('peakInput', {}).get('max', 0), stats.get('peakOutput', {}).get('max', 0))
    peak_class = 'success' if peak < 0.9 else ('warning' if peak < 1.0 else 'danger')
    html_parts.append(f'''
        <div class="stat-card {peak_class}">
            <div class="stat-value">{peak:.3f}</div>
            <div class="stat-label">Peak Level</div>
        </div>
    ''')
    
    html_parts.append('</div></div>')
    
    # Detailed stats table
    html_parts.append('<div class="section"><h2>📋 Detailed Metrics</h2>')
    html_parts.append('<table><thead><tr><th>Metric</th><th>Min</th><th>Max</th><th>Mean</th><th>Std Dev</th></tr></thead><tbody>')
    
    for key, s in stats.items():
        html_parts.append(f"<tr><td>{key}</td><td>{s['min']:.3f}</td><td>{s['max']:.3f}</td><td>{s['mean']:.3f}</td><td>{s['std']:.3f}</td></tr>")
    
    html_parts.append('</tbody></table></div>')
    
    # Generate charts if matplotlib available
    if HAS_MATPLOTLIB and 'latencyMs' in data:
        html_parts.append('<div class="section"><h2>📈 Latency Over Time</h2>')
        
        fig, ax = plt.subplots(figsize=(10, 4))
        ax.plot(data['latencyMs'], color='#4a90d9', linewidth=1)
        ax.axhline(y=stats['latencyMs']['mean'], color='#28a745', linestyle='--', label=f"Mean: {stats['latencyMs']['mean']:.1f} ms")
        ax.set_xlabel('Sample')
        ax.set_ylabel('Latency (ms)')
        ax.set_title('End-to-End Latency')
        ax.legend()
        ax.grid(True, alpha=0.3)
        
        img_data = fig_to_base64(fig)
        plt.close(fig)
        
        html_parts.append(f'<div class="chart-container"><img src="data:image/png;base64,{img_data}" alt="Latency Chart"></div>')
        html_parts.append('</div>')
    
    return '\n'.join(html_parts)


def generate_json_results_html(json_path):
    """Generate HTML content from JSON test results."""
    try:
        with open(json_path, 'r') as f:
            results = json.load(f)
    except Exception as e:
        return f'<div class="section"><h2>Error</h2><p>Failed to parse JSON: {e}</p></div>'
    
    html_parts = []
    
    # Summary
    tests = results.get('tests', [])
    passed = sum(1 for t in tests if t.get('passed', False))
    failed = len(tests) - passed
    
    html_parts.append('<div class="section"><h2>🧪 Test Results Summary</h2>')
    html_parts.append('<div class="stats-grid">')
    html_parts.append(f'''
        <div class="stat-card success">
            <div class="stat-value">{passed}</div>
            <div class="stat-label">Passed</div>
        </div>
        <div class="stat-card danger">
            <div class="stat-value">{failed}</div>
            <div class="stat-label">Failed</div>
        </div>
        <div class="stat-card">
            <div class="stat-value">{len(tests)}</div>
            <div class="stat-label">Total Tests</div>
        </div>
    ''')
    html_parts.append('</div></div>')
    
    # Individual test results
    html_parts.append('<div class="section"><h2>📋 Individual Test Results</h2>')
    html_parts.append('<table><thead><tr><th>Test Name</th><th>Status</th><th>SNR (dB)</th><th>Correlation</th><th>Details</th></tr></thead><tbody>')
    
    for test in tests:
        status_class = 'pass' if test.get('passed', False) else 'fail'
        status_text = '✓ PASS' if test.get('passed', False) else '✗ FAIL'
        html_parts.append(f'''
            <tr>
                <td>{test.get('name', 'Unknown')}</td>
                <td><span class="status {status_class}">{status_text}</span></td>
                <td>{test.get('snrDb', 0):.1f}</td>
                <td>{test.get('correlation', 0):.4f}</td>
                <td>{test.get('message', '')}</td>
            </tr>
        ''')
    
    html_parts.append('</tbody></table></div>')
    
    return '\n'.join(html_parts)


def generate_report(args):
    """Generate HTML report from inputs."""
    content_parts = []
    subtitle_parts = []
    
    # Parse CSV if provided
    if args.csv:
        data, error = parse_csv_log(args.csv)
        if error:
            content_parts.append(f'<div class="section"><h2>CSV Log Error</h2><p>{error}</p></div>')
        else:
            content_parts.append(generate_csv_stats_html(data))
            subtitle_parts.append(f"CSV Log: {args.csv}")
    
    # Parse JSON if provided
    if args.json:
        content_parts.append(generate_json_results_html(args.json))
        subtitle_parts.append(f"JSON Results: {args.json}")
    
    # If no inputs, show instructions
    if not content_parts:
        content_parts.append('''
            <div class="section">
                <h2>No Data Provided</h2>
                <p>Please provide a CSV log (--csv) or JSON results file (--json) to generate a report.</p>
                <div class="code-block">python generate_html_report.py --csv audio_log.csv --output report.html
python generate_html_report.py --json test_results.json --output report.html</div>
            </div>
        ''')
    
    # Generate final HTML
    html = HTML_TEMPLATE.format(
        timestamp=datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S"),
        subtitle=' | '.join(subtitle_parts) if subtitle_parts else 'No data sources specified',
        content='\n'.join(content_parts),
        year=datetime.datetime.now().year
    )
    
    # Write output
    output_path = args.output or 'report.html'
    with open(output_path, 'w', encoding='utf-8') as f:
        f.write(html)
    
    print(f"Report generated: {output_path}")
    return output_path


def main():
    parser = argparse.ArgumentParser(
        description='Generate HTML test reports for AudioVisualizerRT-Review',
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="""
Examples:
  python generate_html_report.py --csv audio_log.csv --output report.html
  python generate_html_report.py --json test_results.json --output report.html
  python generate_html_report.py --csv log.csv --json results.json --output combined.html
        """
    )
    
    parser.add_argument('--csv', '-c', help='CSV log file from --log option')
    parser.add_argument('--json', '-j', help='JSON results file from --json option')
    parser.add_argument('--output', '-o', default='report.html', help='Output HTML file (default: report.html)')
    parser.add_argument('--title', '-t', help='Custom report title')
    
    args = parser.parse_args()
    
    if not args.csv and not args.json:
        print("Warning: No input files specified. Use --csv or --json to provide data.")
    
    generate_report(args)


if __name__ == '__main__':
    main()
