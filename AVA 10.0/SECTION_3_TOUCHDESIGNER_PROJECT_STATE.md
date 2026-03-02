# Section 3: Providing Full TouchDesigner Network State (.toe Project)

This document explains how to export or document a TouchDesigner `.toe` project for external analysis, enabling complete awareness of project state for modification assistance.

---

## 3.1 Export Methods

TouchDesigner projects are stored in binary `.toe` files. To make project state accessible for external analysis, several export methods are available:

### What Needs to be Exported

| Component | Description | Priority |
|-----------|-------------|----------|
| **Operators** | All TOPs, CHOPs, DATs, SOPs, COMPs, MATs | Critical |
| **Parameters** | All operator settings and values | Critical |
| **Connections** | Wire connections between operators | Critical |
| **Expressions** | Python expressions in parameters | High |
| **Scripts** | Execute DAT, Text DAT Python code | High |
| **GLSL Shaders** | GLSL TOP/MAT shader code | High |
| **Component Structure** | Nested component hierarchy | Medium |
| **Custom Parameters** | User-defined parameters on COMPs | High |
| **Spout Configuration** | Sender/receiver names and settings | Critical for this project |

---

## 3.2 Recommended Approaches

### Option 1: Text Export Methods

#### Using TDJSON (Built-in Module)

TouchDesigner includes the `TDJSON` module for JSON export:

```python
# In a Text DAT or Execute DAT
import TDJSON

# Export a single component to JSON
component = op('/project1')
json_data = TDJSON.opToJSONOp(component)

# Write to file
with open('C:/exports/project_export.json', 'w') as f:
    import json
    json.dump(json_data, f, indent=2)
```

#### Using tdu.fileWrite()

```python
import tdu

# Export operator info to text file
output = []
for o in root.findChildren(depth=100):
    output.append(f"{o.path} | {o.OPType} | {o.family}")

tdu.fileWrite('C:/exports/operator_list.txt', '\n'.join(output))
```

---

### Option 2: DAT-Based Export

#### Parameter Export to Table DAT

```python
# Run in a Script DAT or Execute DAT
# Exports all parameters to a Table DAT

target_dat = op('parameter_export')  # Create a Table DAT first
target_dat.clear()
target_dat.appendRow(['Operator Path', 'Parameter Name', 'Value', 'Expression', 'Mode'])

for o in root.findChildren(depth=100):
    for p in o.pars():
        expr = p.expr if p.mode == ParMode.EXPRESSION else ''
        target_dat.appendRow([
            o.path,
            p.name,
            str(p.eval()),
            expr,
            str(p.mode)
        ])
```

#### Connection Export

```python
# Export all connections between operators
target_dat = op('connections_export')
target_dat.clear()
target_dat.appendRow(['Source OP', 'Source Type', 'Target OP', 'Target Type', 'Input Index'])

for o in root.findChildren(depth=100):
    for i, inp in enumerate(o.inputConnectors):
        for connection in inp.connections:
            source = connection.owner
            target_dat.appendRow([
                source.path,
                source.OPType,
                o.path,
                o.OPType,
                i
            ])
```

---

### Option 3: Visual Documentation Methods

#### Network Screenshot Script

```python
# Capture network editor screenshots
import os

def captureNetworkScreenshots(base_path):
    """Capture screenshots of all component networks"""
    
    for comp in root.findChildren(type=COMP, depth=100):
        if len(list(comp.children)) > 0:
            # Create clean path for filename
            safe_name = comp.path.replace('/', '_').lstrip('_')
            filename = f"{base_path}/{safe_name}_network.png"
            
            # Use Container COMP's built-in screenshot
            # (Requires the component to be visible)
            print(f"Would capture: {comp.path} -> {filename}")

# For actual capture, use ui.panes[0].owner methods or 
# screenshot TOP with network background
```

#### Generate Mermaid Diagram

```python
# Generate a Mermaid flowchart of the network
def generateMermaidDiagram(container):
    """Generate Mermaid diagram syntax for operator connections"""
    
    lines = ["```mermaid", "flowchart LR"]
    
    # Node definitions
    for o in container.children:
        node_id = o.name.replace(' ', '_')
        label = f"{o.name}\\n({o.OPType})"
        lines.append(f'    {node_id}["{label}"]')
    
    # Connections
    for o in container.children:
        for i, inp in enumerate(o.inputConnectors):
            for conn in inp.connections:
                source = conn.owner
                if source.parent() == container:
                    src_id = source.name.replace(' ', '_')
                    dst_id = o.name.replace(' ', '_')
                    lines.append(f'    {src_id} --> {dst_id}')
    
    lines.append("```")
    return '\n'.join(lines)

# Usage:
# result = generateMermaidDiagram(op('/project1/container1'))
# op('mermaid_output').text = result
```

---

## 3.3 Comprehensive Export Script

The following Python script can be run inside TouchDesigner to perform a complete project export:

```python
"""
TouchDesigner Project State Exporter
=====================================
Run this script in a Text DAT and execute, or paste into the Textport.

Creates a comprehensive export of:
- All operators with types and families
- All parameter values and expressions
- All connections between operators
- All Python/GLSL scripts
- Spout sender/receiver configuration
"""

import json
import os
from datetime import datetime

# =============================================================================
# CONFIGURATION
# =============================================================================
EXPORT_PATH = 'C:/TouchDesigner_Exports'
PROJECT_NAME = project.name.replace('.toe', '') if hasattr(project, 'name') else 'project'
TIMESTAMP = datetime.now().strftime('%Y%m%d_%H%M%S')
EXPORT_DIR = f'{EXPORT_PATH}/{PROJECT_NAME}_{TIMESTAMP}'

# Create export directory
os.makedirs(EXPORT_DIR, exist_ok=True)

# =============================================================================
# OPERATOR COLLECTION
# =============================================================================
def collectOperators():
    """Collect all operator information"""
    operators = []
    
    for o in root.findChildren(depth=100):
        op_info = {
            'path': o.path,
            'name': o.name,
            'type': o.OPType,
            'family': o.family,
            'isComponent': isinstance(o, COMP),
            'isCooking': o.cooking,
            'isViewer': o.viewer,
            'nodeX': o.nodeX,
            'nodeY': o.nodeY,
            'nodeWidth': o.nodeWidth,
            'nodeHeight': o.nodeHeight,
            'comment': o.comment if hasattr(o, 'comment') else '',
            'tags': list(o.tags) if hasattr(o, 'tags') else [],
        }
        
        # Add bypass/lock status
        if hasattr(o, 'bypass'):
            op_info['bypass'] = o.bypass
        if hasattr(o, 'lock'):
            op_info['lock'] = o.lock
            
        operators.append(op_info)
    
    return operators

# =============================================================================
# PARAMETER COLLECTION
# =============================================================================
def collectParameters():
    """Collect all parameter values and expressions"""
    parameters = []
    
    for o in root.findChildren(depth=100):
        for p in o.pars():
            try:
                param_info = {
                    'opPath': o.path,
                    'name': p.name,
                    'label': p.label,
                    'page': p.page.name if hasattr(p, 'page') and p.page else 'default',
                    'value': None,
                    'default': None,
                    'expression': None,
                    'mode': str(p.mode),
                    'isCustom': p.isCustom if hasattr(p, 'isCustom') else False,
                    'isPulse': p.isPulse if hasattr(p, 'isPulse') else False,
                    'isMenu': p.isMenu if hasattr(p, 'isMenu') else False,
                }
                
                # Get value (handle different types)
                try:
                    val = p.eval()
                    if isinstance(val, (int, float, str, bool)):
                        param_info['value'] = val
                    else:
                        param_info['value'] = str(val)
                except:
                    param_info['value'] = '<error evaluating>'
                
                # Get default
                try:
                    param_info['default'] = p.default
                except:
                    pass
                
                # Get expression if present
                if p.mode == ParMode.EXPRESSION:
                    param_info['expression'] = p.expr
                elif p.mode == ParMode.BIND:
                    param_info['bindExpr'] = p.bindExpr if hasattr(p, 'bindExpr') else None
                
                # Menu items if applicable
                if param_info['isMenu']:
                    try:
                        param_info['menuItems'] = list(p.menuNames)
                        param_info['menuLabels'] = list(p.menuLabels)
                    except:
                        pass
                
                parameters.append(param_info)
                
            except Exception as e:
                parameters.append({
                    'opPath': o.path,
                    'name': p.name if hasattr(p, 'name') else 'unknown',
                    'error': str(e)
                })
    
    return parameters

# =============================================================================
# CONNECTION COLLECTION
# =============================================================================
def collectConnections():
    """Collect all wire connections between operators"""
    connections = []
    
    for o in root.findChildren(depth=100):
        # Input connections
        for i, connector in enumerate(o.inputConnectors):
            for conn in connector.connections:
                connections.append({
                    'sourceOp': conn.owner.path,
                    'sourceType': conn.owner.OPType,
                    'targetOp': o.path,
                    'targetType': o.OPType,
                    'targetInputIndex': i,
                    'connectionType': 'wire'
                })
        
        # For COMPs, check parent connections
        if isinstance(o, COMP):
            if hasattr(o, 'inputCOMPConnectors'):
                for i, connector in enumerate(o.inputCOMPConnectors):
                    for conn in connector.connections:
                        connections.append({
                            'sourceOp': conn.owner.path,
                            'targetOp': o.path,
                            'targetInputIndex': i,
                            'connectionType': 'component'
                        })
    
    return connections

# =============================================================================
# SCRIPT COLLECTION (Python, GLSL, etc.)
# =============================================================================
def collectScripts():
    """Collect all embedded scripts"""
    scripts = []
    
    for o in root.findChildren(depth=100):
        # Text DATs (Python, GLSL, etc.)
        if o.OPType in ['textDAT', 'executeDAT', 'parameterexecuteDAT', 
                         'panelexecuteDAT', 'chopexecuteDAT', 'datexecuteDAT']:
            try:
                scripts.append({
                    'path': o.path,
                    'type': o.OPType,
                    'language': 'python',
                    'content': o.text if hasattr(o, 'text') else ''
                })
            except:
                pass
        
        # GLSL TOPs/MATs
        if o.OPType in ['glslTOP', 'glslmultiTOP', 'glslMAT']:
            try:
                glsl_info = {
                    'path': o.path,
                    'type': o.OPType,
                    'language': 'glsl',
                }
                # Get shader DAT references
                if hasattr(o.par, 'pixeldat'):
                    glsl_info['pixelShaderDAT'] = o.par.pixeldat.eval()
                if hasattr(o.par, 'vertexdat'):
                    glsl_info['vertexShaderDAT'] = o.par.vertexdat.eval()
                
                scripts.append(glsl_info)
            except:
                pass
        
        # Script SOP/CHOP
        if o.OPType in ['scriptSOP', 'scriptCHOP']:
            try:
                scripts.append({
                    'path': o.path,
                    'type': o.OPType,
                    'language': 'python',
                    'datReference': o.par.dat.eval() if hasattr(o.par, 'dat') else None
                })
            except:
                pass
    
    return scripts

# =============================================================================
# SPOUT CONFIGURATION COLLECTION
# =============================================================================
def collectSpoutConfig():
    """Collect Spout sender/receiver configuration"""
    spout_ops = []
    
    for o in root.findChildren(depth=100):
        # Spout In TOP (receiver)
        if o.OPType == 'spoutinTOP':
            try:
                spout_ops.append({
                    'path': o.path,
                    'type': 'receiver',
                    'senderName': o.par.sendername.eval() if hasattr(o.par, 'sendername') else '',
                    'active': o.par.active.eval() if hasattr(o.par, 'active') else True,
                    'format': o.par.format.eval() if hasattr(o.par, 'format') else '',
                })
            except Exception as e:
                spout_ops.append({'path': o.path, 'type': 'receiver', 'error': str(e)})
        
        # Spout Out TOP (sender)
        if o.OPType == 'spoutoutTOP':
            try:
                spout_ops.append({
                    'path': o.path,
                    'type': 'sender',
                    'senderName': o.par.sendername.eval() if hasattr(o.par, 'sendername') else '',
                    'active': o.par.active.eval() if hasattr(o.par, 'active') else True,
                })
            except Exception as e:
                spout_ops.append({'path': o.path, 'type': 'sender', 'error': str(e)})
    
    return spout_ops

# =============================================================================
# CUSTOM PARAMETERS ON COMPS
# =============================================================================
def collectCustomParameters():
    """Collect custom parameters defined on components"""
    custom_pars = []
    
    for o in root.findChildren(type=COMP, depth=100):
        comp_customs = []
        
        for p in o.customPars:
            try:
                comp_customs.append({
                    'name': p.name,
                    'label': p.label,
                    'page': p.page.name if p.page else 'Custom',
                    'value': p.eval(),
                    'default': p.default,
                    'style': str(p.style) if hasattr(p, 'style') else '',
                    'min': p.min if hasattr(p, 'min') else None,
                    'max': p.max if hasattr(p, 'max') else None,
                })
            except:
                pass
        
        if comp_customs:
            custom_pars.append({
                'component': o.path,
                'parameters': comp_customs
            })
    
    return custom_pars

# =============================================================================
# MAIN EXPORT FUNCTION
# =============================================================================
def exportProject():
    """Main export function - generates all export files"""
    
    print(f"Exporting project to: {EXPORT_DIR}")
    print("=" * 60)
    
    # Collect all data
    print("Collecting operators...")
    operators = collectOperators()
    
    print("Collecting parameters...")
    parameters = collectParameters()
    
    print("Collecting connections...")
    connections = collectConnections()
    
    print("Collecting scripts...")
    scripts = collectScripts()
    
    print("Collecting Spout configuration...")
    spout_config = collectSpoutConfig()
    
    print("Collecting custom parameters...")
    custom_params = collectCustomParameters()
    
    # Create comprehensive export
    export_data = {
        'exportInfo': {
            'projectName': PROJECT_NAME,
            'exportDate': TIMESTAMP,
            'touchDesignerBuild': app.build if hasattr(app, 'build') else 'unknown',
            'touchDesignerVersion': app.version if hasattr(app, 'version') else 'unknown',
        },
        'statistics': {
            'totalOperators': len(operators),
            'totalParameters': len(parameters),
            'totalConnections': len(connections),
            'totalScripts': len(scripts),
            'spoutOperators': len(spout_config),
        },
        'operators': operators,
        'parameters': parameters,
        'connections': connections,
        'scripts': scripts,
        'spoutConfiguration': spout_config,
        'customParameters': custom_params,
    }
    
    # Write JSON export
    json_path = f'{EXPORT_DIR}/project_state.json'
    with open(json_path, 'w', encoding='utf-8') as f:
        json.dump(export_data, f, indent=2, default=str)
    print(f"Written: {json_path}")
    
    # Write human-readable summary
    summary_path = f'{EXPORT_DIR}/project_summary.txt'
    with open(summary_path, 'w', encoding='utf-8') as f:
        f.write(f"TouchDesigner Project Export Summary\n")
        f.write(f"{'='*60}\n\n")
        f.write(f"Project: {PROJECT_NAME}\n")
        f.write(f"Exported: {TIMESTAMP}\n")
        f.write(f"TD Build: {export_data['exportInfo']['touchDesignerBuild']}\n\n")
        
        f.write(f"STATISTICS\n{'-'*40}\n")
        for key, val in export_data['statistics'].items():
            f.write(f"  {key}: {val}\n")
        
        f.write(f"\n\nOPERATOR HIERARCHY\n{'-'*40}\n")
        for op_info in sorted(operators, key=lambda x: x['path']):
            indent = '  ' * (op_info['path'].count('/') - 1)
            f.write(f"{indent}{op_info['name']} ({op_info['type']})\n")
        
        f.write(f"\n\nSPOUT CONFIGURATION\n{'-'*40}\n")
        for spout in spout_config:
            f.write(f"  {spout['path']}\n")
            f.write(f"    Type: {spout.get('type', 'unknown')}\n")
            f.write(f"    Sender Name: {spout.get('senderName', 'N/A')}\n")
            f.write(f"    Active: {spout.get('active', 'N/A')}\n\n")
        
        f.write(f"\n\nSCRIPTS\n{'-'*40}\n")
        for script in scripts:
            f.write(f"  {script['path']} ({script.get('language', 'unknown')})\n")
    
    print(f"Written: {summary_path}")
    
    # Write connections as CSV
    conn_path = f'{EXPORT_DIR}/connections.csv'
    with open(conn_path, 'w', encoding='utf-8') as f:
        f.write("source_op,source_type,target_op,target_type,input_index,connection_type\n")
        for conn in connections:
            f.write(f"{conn['sourceOp']},{conn.get('sourceType','')},{conn['targetOp']},{conn.get('targetType','')},{conn.get('targetInputIndex',0)},{conn.get('connectionType','wire')}\n")
    print(f"Written: {conn_path}")
    
    # Write individual script files
    scripts_dir = f'{EXPORT_DIR}/scripts'
    os.makedirs(scripts_dir, exist_ok=True)
    for script in scripts:
        if 'content' in script and script['content']:
            safe_name = script['path'].replace('/', '_').lstrip('_')
            ext = '.glsl' if script.get('language') == 'glsl' else '.py'
            script_file = f'{scripts_dir}/{safe_name}{ext}'
            with open(script_file, 'w', encoding='utf-8') as f:
                f.write(f"# Source: {script['path']}\n")
                f.write(f"# Type: {script['type']}\n\n")
                f.write(script['content'])
            print(f"Written: {script_file}")
    
    print("=" * 60)
    print(f"Export complete! Files saved to:\n{EXPORT_DIR}")
    
    return export_data

# =============================================================================
# RUN EXPORT
# =============================================================================
if __name__ == '__main__':
    exportProject()
```

### Quick One-Liner for Textport

For a quick operator list, paste this in the Textport:

```python
for o in root.findChildren(depth=100): print(f"{o.path} | {o.OPType}")
```

---

## 3.4 What Information is Most Useful

For assisting with modifications, prioritize this information:

### Priority 1: Critical (Always Include)

| Information | Why It's Needed |
|-------------|-----------------|
| **Network Topology** | Understanding data flow between operators |
| **Spout Configuration** | Sender/receiver names must match external applications |
| **Key Parameters** | Resolution, format, color space settings |
| **Input/Output Operators** | How data enters and leaves TouchDesigner |

### Priority 2: High (Include When Possible)

| Information | Why It's Needed |
|-------------|-----------------|
| **Custom Scripts** | Understanding any custom logic |
| **Expressions** | Dynamic parameter relationships |
| **GLSL Shaders** | Custom visual processing logic |
| **Custom Parameters** | User-defined control interfaces |

### Priority 3: Medium (Include if Relevant)

| Information | Why It's Needed |
|-------------|-----------------|
| **Component Hierarchy** | Understanding project organization |
| **Comments/Tags** | Developer intent and documentation |
| **Bypass/Lock State** | What's active vs disabled |

---

## 3.5 Minimal Export for Spout Integration

For specifically assisting with Spout sender/receiver configuration (as used by AudioVisualizerRT), use this focused script:

```python
"""
Minimal Spout Configuration Export
Run in TouchDesigner Textport or Text DAT
"""

print("\n" + "="*60)
print("SPOUT CONFIGURATION EXPORT")
print("="*60 + "\n")

# Find all Spout operators
spout_in_ops = root.findChildren(type=spoutinTOP, depth=100)
spout_out_ops = root.findChildren(type=spoutoutTOP, depth=100)

print("SPOUT RECEIVERS (spoutinTOP):")
print("-" * 40)
for op in spout_in_ops:
    print(f"  Path: {op.path}")
    print(f"    Sender Name: {op.par.sendername.eval()}")
    print(f"    Resolution: {op.width}x{op.height}")
    print(f"    Active: {op.par.active.eval()}")
    print()

print("\nSPOUT SENDERS (spoutoutTOP):")
print("-" * 40)
for op in spout_out_ops:
    print(f"  Path: {op.path}")
    print(f"    Sender Name: {op.par.sendername.eval()}")
    print(f"    Active: {op.par.active.eval()}")
    print()

print("="*60)
print("Copy this output and provide it for analysis")
print("="*60)
```

---

## 3.6 Exporting to Table DAT for Copy/Paste

For easy copy-paste to external documentation:

```python
"""
Export to Table DAT - Create a simple table that can be exported as CSV
"""

# Create or get the export table
table = op('export_table') if op('export_table') else parent().create(tableDAT, 'export_table')
table.clear()

# Header
table.appendRow(['Path', 'Type', 'Family', 'Key Parameters'])

# Collect operators
for o in root.findChildren(depth=100):
    # Build key parameters string
    key_pars = []
    for par_name in ['sendername', 'resolution', 'format', 'file', 'rate']:
        if hasattr(o.par, par_name):
            p = getattr(o.par, par_name)
            key_pars.append(f"{par_name}={p.eval()}")
    
    table.appendRow([
        o.path,
        o.OPType,
        o.family,
        '; '.join(key_pars)
    ])

print(f"Exported {table.numRows-1} operators to {table.path}")
print("Right-click the Table DAT -> Export Table... to save as CSV")
```

---

## 3.7 Network Visualization Helper

Generate a text-based network diagram:

```python
"""
ASCII Network Diagram Generator
Shows operator connections in text format
"""

def generateASCII(container):
    """Generate ASCII representation of a container's network"""
    
    ops = list(container.children)
    if not ops:
        return "Empty container"
    
    # Group by Y position (rows)
    rows = {}
    for o in ops:
        row_key = round(o.nodeY / 100)  # Group operators by ~100px rows
        if row_key not in rows:
            rows[row_key] = []
        rows[row_key].append(o)
    
    output = []
    output.append(f"Network: {container.path}")
    output.append("=" * 60)
    
    for row_key in sorted(rows.keys()):
        row_ops = sorted(rows[row_key], key=lambda x: x.nodeX)
        row_str = ""
        for o in row_ops:
            # Output connections
            outputs = []
            for conn in o.outputConnectors[0].connections if o.outputConnectors else []:
                outputs.append(conn.owner.name)
            
            output_str = f" -> {', '.join(outputs)}" if outputs else ""
            row_str += f"[{o.name}:{o.OPType}]{output_str}  "
        
        output.append(row_str)
    
    return '\n'.join(output)

# Usage: Print network of current container
result = generateASCII(op('/project1'))
print(result)
```

---

## 3.8 Best Practices for Sharing Project State

### When Asking for Modification Help

1. **Run the comprehensive export script** (Section 3.3)
2. **Share these files:**
   - `project_state.json` - Complete machine-readable export
   - `project_summary.txt` - Human-readable overview
   - `connections.csv` - Network topology

3. **Additionally provide:**
   - Screenshot of the main network(s)
   - Description of what you're trying to achieve
   - Current behavior vs expected behavior

### Quick Checklist

```markdown
## Project State Checklist

- [ ] Exported project_state.json
- [ ] Exported connections.csv
- [ ] Listed all Spout senders/receivers with names
- [ ] Included any custom Python scripts (text content)
- [ ] Included any GLSL shaders (text content)
- [ ] Noted resolution and format settings
- [ ] Described the data flow (what goes in, what comes out)
```

---

## 3.9 Integration with AudioVisualizerRT

For projects integrating with AudioVisualizerRT via Spout, ensure you export:

| Configuration Item | Expected Value | Where to Find |
|--------------------|----------------|---------------|
| **Spout Receiver Name** | `SpectralVisualizer` (default) | spoutinTOP → Sender Name parameter |
| **Expected Resolution** | 1024x512 (default) or as configured | spoutinTOP output resolution |
| **Pixel Format** | RGBA 8-bit or 32-bit float | spoutinTOP → Format parameter |
| **Frame Sync** | Enabled/Disabled | spoutinTOP → Active parameter |

### Example Minimal Configuration Report

```
AudioVisualizerRT Integration Configuration
============================================
Spout Receiver: /project1/spectral_input (spoutinTOP)
  - Sender Name: "SpectralVisualizer"
  - Expected Resolution: 1024x512
  - Format: RGBA 8-bit
  - Active: True

Data Flow:
  spectral_input -> analyze -> visualize -> composite -> spout_output

Spout Sender: /project1/composite_output (spoutoutTOP)  
  - Sender Name: "TouchDesignerOutput"
  - Active: True
```

---

## Summary

| Method | Best For | Output Format |
|--------|----------|---------------|
| **Comprehensive Script (3.3)** | Full project analysis | JSON + TXT + CSV |
| **TDJSON** | Component-level export | JSON |
| **Table DAT Export** | Quick parameter lists | CSV |
| **Minimal Spout Script (3.5)** | Spout integration debugging | Text |
| **Network Diagram (3.7)** | Understanding topology | ASCII/Text |

For the best results when requesting modification assistance, use the **Comprehensive Export Script** and share both the JSON and human-readable summary files along with any custom scripts embedded in the project.
