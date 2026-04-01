#!/usr/bin/env python3
"""
generate_pdf_manual.py - Convert PROFESSIONAL_MANUAL.md to HTML and PDF

This script converts the markdown manual to a styled HTML document,
and optionally to PDF using weasyprint or wkhtmltopdf.

Usage:
    python generate_pdf_manual.py                    # Generate HTML only
    python generate_pdf_manual.py --pdf              # Generate HTML and PDF
    python generate_pdf_manual.py --output custom    # Custom output name
"""

import argparse
import os
import re
import sys
from pathlib import Path

# Try to import optional PDF library
try:
    from weasyprint import HTML as WeasyHTML
    HAS_WEASYPRINT = True
except ImportError:
    HAS_WEASYPRINT = False

try:
    import markdown
    HAS_MARKDOWN = True
except ImportError:
    HAS_MARKDOWN = False


HTML_TEMPLATE = """<!DOCTYPE html>
<html lang="en">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>AudioVisualizerRT-Review Professional Manual</title>
    <style>
        @page {{
            size: A4;
            margin: 2cm;
            @top-right {{
                content: "AudioVisualizerRT-Review";
                font-size: 10pt;
                color: #666;
            }}
            @bottom-center {{
                content: counter(page);
                font-size: 10pt;
            }}
        }}

        :root {{
            --primary: #4a90d9;
            --code-bg: #f4f4f4;
            --border: #ddd;
        }}

        * {{
            box-sizing: border-box;
        }}

        body {{
            font-family: 'Segoe UI', 'Helvetica Neue', Arial, sans-serif;
            line-height: 1.7;
            color: #333;
            max-width: 900px;
            margin: 0 auto;
            padding: 20px;
            font-size: 11pt;
        }}

        h1 {{
            color: var(--primary);
            border-bottom: 3px solid var(--primary);
            padding-bottom: 15px;
            margin-top: 40px;
            page-break-after: avoid;
        }}

        h2 {{
            color: var(--primary);
            border-bottom: 1px solid var(--border);
            padding-bottom: 10px;
            margin-top: 30px;
            page-break-after: avoid;
        }}

        h3 {{
            color: #555;
            margin-top: 25px;
            page-break-after: avoid;
        }}

        h4 {{
            color: #666;
            margin-top: 20px;
        }}

        p {{
            margin: 12px 0;
            text-align: justify;
        }}

        code {{
            background: var(--code-bg);
            padding: 2px 6px;
            border-radius: 3px;
            font-family: 'Fira Code', 'Consolas', 'Monaco', monospace;
            font-size: 0.9em;
        }}

        pre {{
            background: #263238;
            color: #aed581;
            padding: 15px;
            border-radius: 6px;
            overflow-x: auto;
            font-size: 0.85em;
            page-break-inside: avoid;
        }}

        pre code {{
            background: transparent;
            padding: 0;
            color: inherit;
        }}

        table {{
            width: 100%;
            border-collapse: collapse;
            margin: 20px 0;
            font-size: 0.9em;
            page-break-inside: avoid;
        }}

        th, td {{
            border: 1px solid var(--border);
            padding: 10px 12px;
            text-align: left;
        }}

        th {{
            background: #f8f9fa;
            font-weight: 600;
        }}

        tr:nth-child(even) {{
            background: #fafafa;
        }}

        blockquote {{
            border-left: 4px solid var(--primary);
            margin: 20px 0;
            padding: 10px 20px;
            background: #f8f9fa;
            font-style: italic;
        }}

        ul, ol {{
            margin: 15px 0;
            padding-left: 30px;
        }}

        li {{
            margin: 8px 0;
        }}

        a {{
            color: var(--primary);
            text-decoration: none;
        }}

        a:hover {{
            text-decoration: underline;
        }}

        .toc {{
            background: #f8f9fa;
            border: 1px solid var(--border);
            border-radius: 6px;
            padding: 20px 30px;
            margin: 30px 0;
        }}

        .toc h2 {{
            margin-top: 0;
            border: none;
        }}

        .warning {{
            background: #fff3cd;
            border-left: 4px solid #ffc107;
            padding: 15px;
            margin: 20px 0;
            border-radius: 0 6px 6px 0;
        }}

        .tip {{
            background: #d4edda;
            border-left: 4px solid #28a745;
            padding: 15px;
            margin: 20px 0;
            border-radius: 0 6px 6px 0;
        }}

        img {{
            max-width: 100%;
            height: auto;
        }}

        .page-break {{
            page-break-after: always;
        }}

        /* Print-specific */
        @media print {{
            body {{
                font-size: 10pt;
            }}
            pre {{
                white-space: pre-wrap;
                word-wrap: break-word;
            }}
        }}
    </style>
</head>
<body>
{content}
</body>
</html>
"""


def simple_markdown_to_html(md_text):
    """Simple markdown to HTML converter (fallback if markdown library not available)."""
    html = md_text
    
    # Escape HTML (but not our tags we'll add)
    html = html.replace('&', '&amp;')
    html = html.replace('<', '&lt;')
    html = html.replace('>', '&gt;')
    
    # Code blocks (must be done before other processing)
    html = re.sub(r'```(\w+)?\n(.*?)```', 
                  lambda m: f'<pre><code class="language-{m.group(1) or ""}">{m.group(2)}</code></pre>',
                  html, flags=re.DOTALL)
    
    # Inline code
    html = re.sub(r'`([^`]+)`', r'<code>\1</code>', html)
    
    # Headers
    html = re.sub(r'^###### (.+)$', r'<h6>\1</h6>', html, flags=re.MULTILINE)
    html = re.sub(r'^##### (.+)$', r'<h5>\1</h5>', html, flags=re.MULTILINE)
    html = re.sub(r'^#### (.+)$', r'<h4>\1</h4>', html, flags=re.MULTILINE)
    html = re.sub(r'^### (.+)$', r'<h3>\1</h3>', html, flags=re.MULTILINE)
    html = re.sub(r'^## (.+)$', r'<h2>\1</h2>', html, flags=re.MULTILINE)
    html = re.sub(r'^# (.+)$', r'<h1>\1</h1>', html, flags=re.MULTILINE)
    
    # Bold and italic
    html = re.sub(r'\*\*\*(.+?)\*\*\*', r'<strong><em>\1</em></strong>', html)
    html = re.sub(r'\*\*(.+?)\*\*', r'<strong>\1</strong>', html)
    html = re.sub(r'\*(.+?)\*', r'<em>\1</em>', html)
    
    # Links
    html = re.sub(r'\[([^\]]+)\]\(([^)]+)\)', r'<a href="\2">\1</a>', html)
    
    # Tables (basic support)
    lines = html.split('\n')
    in_table = False
    table_html = []
    result_lines = []
    
    for line in lines:
        if '|' in line and not line.strip().startswith('<'):
            if not in_table:
                in_table = True
                table_html = ['<table>']
            
            cells = [c.strip() for c in line.split('|')]
            cells = [c for c in cells if c]  # Remove empty cells from edges
            
            if all(set(c) <= set('-: ') for c in cells):
                # This is a separator row, make previous row header
                if len(table_html) > 1:
                    table_html[1] = table_html[1].replace('<tr>', '<thead><tr>').replace('</tr>', '</tr></thead><tbody>')
                continue
            
            row = '<tr>' + ''.join(f'<td>{c}</td>' for c in cells) + '</tr>'
            table_html.append(row)
        else:
            if in_table:
                table_html.append('</tbody></table>')
                result_lines.append('\n'.join(table_html))
                table_html = []
                in_table = False
            result_lines.append(line)
    
    if in_table:
        table_html.append('</tbody></table>')
        result_lines.append('\n'.join(table_html))
    
    html = '\n'.join(result_lines)
    
    # Lists (basic)
    html = re.sub(r'^- (.+)$', r'<li>\1</li>', html, flags=re.MULTILINE)
    html = re.sub(r'(<li>.*</li>\n?)+', r'<ul>\g<0></ul>', html)
    
    # Paragraphs (wrap remaining text blocks)
    paragraphs = html.split('\n\n')
    for i, p in enumerate(paragraphs):
        p = p.strip()
        if p and not p.startswith('<') and not p.startswith('|'):
            paragraphs[i] = f'<p>{p}</p>'
    
    html = '\n\n'.join(paragraphs)
    
    # Restore angle brackets in code blocks
    html = html.replace('&lt;', '<').replace('&gt;', '>')
    
    return html


def convert_markdown_to_html(md_path, output_path=None):
    """Convert markdown file to styled HTML."""
    with open(md_path, 'r', encoding='utf-8') as f:
        md_content = f.read()
    
    # Convert markdown to HTML
    if HAS_MARKDOWN:
        md = markdown.Markdown(extensions=['tables', 'fenced_code', 'toc'])
        html_content = md.convert(md_content)
    else:
        print("Warning: 'markdown' library not found, using simple converter")
        html_content = simple_markdown_to_html(md_content)
    
    # Wrap in template
    full_html = HTML_TEMPLATE.format(content=html_content)
    
    # Determine output path
    if output_path is None:
        output_path = Path(md_path).with_suffix('.html')
    
    with open(output_path, 'w', encoding='utf-8') as f:
        f.write(full_html)
    
    print(f"HTML generated: {output_path}")
    return output_path


def convert_html_to_pdf(html_path, pdf_path=None):
    """Convert HTML to PDF using weasyprint."""
    if not HAS_WEASYPRINT:
        print("Error: weasyprint not available. Install with: pip install weasyprint")
        print("Note: On Windows, you may also need GTK3 runtime.")
        return None
    
    if pdf_path is None:
        pdf_path = Path(html_path).with_suffix('.pdf')
    
    WeasyHTML(filename=str(html_path)).write_pdf(str(pdf_path))
    print(f"PDF generated: {pdf_path}")
    return pdf_path


def main():
    parser = argparse.ArgumentParser(
        description='Convert PROFESSIONAL_MANUAL.md to HTML and PDF'
    )
    
    parser.add_argument('input', nargs='?', 
                        default='../PROFESSIONAL_MANUAL.md',
                        help='Input markdown file (default: ../PROFESSIONAL_MANUAL.md)')
    parser.add_argument('--output', '-o', 
                        help='Output base name (without extension)')
    parser.add_argument('--pdf', action='store_true',
                        help='Also generate PDF (requires weasyprint)')
    
    args = parser.parse_args()
    
    # Resolve paths
    script_dir = Path(__file__).parent
    input_path = Path(args.input)
    
    if not input_path.is_absolute():
        input_path = script_dir / input_path
    
    if not input_path.exists():
        # Try relative to project root
        input_path = script_dir.parent / 'PROFESSIONAL_MANUAL.md'
    
    if not input_path.exists():
        print(f"Error: Input file not found: {input_path}")
        sys.exit(1)
    
    # Determine output paths
    if args.output:
        output_base = Path(args.output)
    else:
        output_base = script_dir / 'PROFESSIONAL_MANUAL'
    
    html_path = output_base.with_suffix('.html')
    pdf_path = output_base.with_suffix('.pdf')
    
    # Generate HTML
    convert_markdown_to_html(input_path, html_path)
    
    # Generate PDF if requested
    if args.pdf:
        convert_html_to_pdf(html_path, pdf_path)


if __name__ == '__main__':
    main()
