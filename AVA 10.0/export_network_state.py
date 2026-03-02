# export_network_state.py — Run this in TouchDesigner to export your network
# ============================================================================
# INSTRUCTIONS:
# 1. Create a Text DAT in TouchDesigner
# 2. Paste this entire script into it
# 3. Click "Run Script" or press Ctrl+R while the DAT is selected
# 4. The network state will be written to 'network_state.json' in the project folder
# ============================================================================

import json
import os

def safe_serialize(val):
    """Convert a value to something JSON-serializable."""
    try:
        json.dumps(val)
        return val
    except (TypeError, ValueError):
        return str(val)


def is_non_default(par):
    """
    Check if a parameter's value differs from its default.
    Handles type mismatches and edge cases robustly.
    """
    try:
        v = par.val
        d = par.default
        # Both None/empty
        if v is None and d is None:
            return False
        if v is None or d is None:
            return True
        # String comparison as fallback for type-mismatch cases
        if type(v) != type(d):
            return str(v) != str(d)
        return v != d
    except Exception:
        return True  # If we can't compare, include it to be safe


def export_parameter(par):
    """
    Export a single parameter with full detail, regardless of mode.
    Returns (key, value) or None if the parameter should be skipped.
    """
    try:
        # Skip read-only and pulse parameters
        if par.readOnly or par.isPulse:
            return None

        mode = par.mode

        # EXPRESSION mode — always include
        if mode == ParMode.EXPRESSION:
            result = {
                'value': safe_serialize(par.eval()),
                'expr': par.expr,
                'mode': 'expression'
            }
            return (par.name, result)

        # EXPORT mode — parameter is being driven by a CHOP export
        if mode == ParMode.EXPORT:
            result = {
                'value': safe_serialize(par.eval()),
                'mode': 'export'
            }
            # Method 1: par.exportSource — returns Channel, Cell, or None
            # Per TD docs: Channel has .owner (OP) and .name (str)
            #              Cell has .owner (DAT), .row, .col
            try:
                src = par.exportSource
                if src is not None:
                    # Channel objects (from CHOP exports) have .owner and .name
                    if hasattr(src, 'owner') and hasattr(src, 'name'):
                        result['export_source'] = f"{src.owner.name}:{src.name}"
                    elif hasattr(src, 'path'):
                        result['export_source'] = src.path
                    else:
                        result['export_source'] = repr(src)
            except Exception as e:
                result['_export_source_error'] = str(e)

            # Method 2: par.exportOP — the OP doing the export
            try:
                exp_op = par.exportOP
                if exp_op is not None:
                    result['export_op'] = exp_op.path
            except Exception as e:
                result['_export_op_error'] = str(e)

            return (par.name, result)

        # BIND mode — parameter is bound to another parameter
        if mode == ParMode.BIND:
            result = {
                'value': safe_serialize(par.eval()),
                'mode': 'bind'
            }
            try:
                result['bind_expr'] = par.bindExpr
            except Exception:
                pass
            return (par.name, result)

        # CONSTANT mode — include if value differs from default
        if mode == ParMode.CONSTANT:
            if is_non_default(par):
                return (par.name, safe_serialize(par.val))
            return None

        # Unknown/other mode — include it to be safe
        return (par.name, {
            'value': safe_serialize(par.eval()),
            'mode': str(mode)
        })

    except Exception as e:
        return (par.name, {'_error': str(e)})


def export_network_state(container_path='/project1', recursive=True):
    """
    Export the FULL current network state as JSON for AI context.
    Includes: operator names, types, ALL non-default parameters (across all
    modes: CONSTANT, EXPRESSION, EXPORT, BIND), connections, positions,
    parent paths, errors, warnings, display flags, scripts, and custom
    parameters on COMPs.
    """
    state = {
        'container': container_path,
        'export_info': {
            'project_name': project.name if hasattr(project, 'name') else 'unknown',
            'project_folder': project.folder if hasattr(project, 'folder') else '',
        },
        'operators': [],
        'connections': [],
        'scripts': [],
        'custom_parameters': []
    }
    
    try:
        container = op(container_path)
        if container is None:
            print(f"ERROR: Container '{container_path}' not found")
            return state
        
        children = container.findChildren(depth=None) if recursive else container.children
        print(f"Found {len(list(children))} operators to export...")
        
        # Reset iterator
        children = container.findChildren(depth=None) if recursive else container.children
        
        for child in children:
            op_data = {
                'name': child.name,
                'path': child.path,
                'type': child.OPType,
                'family': child.family,
                'nodeX': child.nodeX,
                'nodeY': child.nodeY,
                'parameters': {}
            }

            # Parent path
            try:
                if child.parent() is not None:
                    op_data['parent'] = child.parent().path
            except Exception:
                pass

            # Display flags
            try:
                flags = {}
                if hasattr(child, 'viewer'):
                    flags['viewer'] = child.viewer
                if hasattr(child, 'display'):
                    flags['display'] = child.display
                if hasattr(child, 'render'):
                    flags['render'] = child.render
                if hasattr(child, 'bypass'):
                    flags['bypass'] = child.bypass
                if hasattr(child, 'lock'):
                    flags['lock'] = child.lock
                # Only include if any flag is non-default (True for bypass/lock, 
                # or True for viewer/display/render which vary)
                if any(v for v in flags.values()):
                    op_data['flags'] = flags
            except Exception:
                pass

            # Errors and warnings
            try:
                errs = child.errors() if callable(child.errors) else child.errors
                if errs:
                    op_data['errors'] = [errs] if isinstance(errs, str) else list(errs)
            except Exception:
                pass
            try:
                warns = child.warnings() if callable(child.warnings) else child.warnings
                if warns:
                    op_data['warnings'] = [warns] if isinstance(warns, str) else list(warns)
            except Exception:
                pass

            # Cooking state
            try:
                if hasattr(child, 'cooking'):
                    if not child.cooking:
                        op_data['cooking'] = False
            except Exception:
                pass

            # Export ALL non-default parameters across ALL modes
            try:
                for par in child.pars():
                    result = export_parameter(par)
                    if result is not None:
                        key, val = result
                        op_data['parameters'][key] = val
            except Exception as e:
                op_data['parameters']['_error'] = str(e)
            
            state['operators'].append(op_data)
            
            # Export connections (inputs)
            try:
                for i, connector in enumerate(child.inputConnectors):
                    for connection in connector.connections:
                        state['connections'].append({
                            'from': connection.owner.path,
                            'to': child.path,
                            'input_index': i
                        })
            except Exception:
                pass
            
            # Export scripts from Text DATs and Execute DATs
            if child.family == 'DAT':
                try:
                    if child.OPType in ['textDAT', 'chopexecuteDAT', 'datexecuteDAT', 
                                        'panelexecuteDAT', 'parameterexecuteDAT',
                                        'opexecuteDAT', 'scriptDAT']:
                        script_content = child.text if hasattr(child, 'text') else None
                        if script_content and len(script_content.strip()) > 0:
                            state['scripts'].append({
                                'path': child.path,
                                'type': child.OPType,
                                'content': script_content[:10000]
                            })
                except Exception:
                    pass

            # Export table data from Table DATs (for export tables etc.)
            if child.family == 'DAT' and child.OPType == 'tableDAT':
                try:
                    if child.numRows > 0 and child.numCols > 0:
                        table_data = []
                        for row in range(child.numRows):
                            row_data = []
                            for col in range(child.numCols):
                                row_data.append(child[row, col].val)
                            table_data.append(row_data)
                        if table_data:
                            op_data['table_data'] = table_data
                except Exception:
                    pass
            
            # Export custom parameters from COMPs
            if child.family == 'COMP' and hasattr(child, 'customPages'):
                try:
                    custom_pars = []
                    for page in child.customPages:
                        for par in page.pars:
                            par_data = {
                                'page': page.name,
                                'name': par.name,
                                'label': par.label,
                                'value': str(par.eval()),
                                'default': str(par.default) if par.default is not None else None
                            }
                            if par.mode == ParMode.EXPRESSION:
                                par_data['expr'] = par.expr
                                par_data['mode'] = 'expression'
                            elif par.mode == ParMode.BIND:
                                par_data['mode'] = 'bind'
                                try:
                                    par_data['bind_expr'] = par.bindExpr
                                except Exception:
                                    pass
                            elif par.mode == ParMode.EXPORT:
                                par_data['mode'] = 'export'
                            custom_pars.append(par_data)
                    if custom_pars:
                        state['custom_parameters'].append({
                            'path': child.path,
                            'parameters': custom_pars
                        })
                except Exception:
                    pass
    
    except Exception as e:
        state['error'] = str(e)
        import traceback
        state['traceback'] = traceback.format_exc()
    
    return state


# === MAIN EXECUTION ===
print("=" * 60)
print("TouchDesigner Network State Export")
print("=" * 60)

# Export the network
network_state = export_network_state('/project1', recursive=True)

# FIXED OUTPUT PATH - always write to AVA 10.0 folder
OUTPUT_FOLDER = r'C:\Users\HAL\Documents\Projects\- tools\- audio analyser\AVA 10.0'
output_path = os.path.join(OUTPUT_FOLDER, 'network_state.json')

# Write to file
try:
    with open(output_path, 'w', encoding='utf-8') as f:
        json.dump(network_state, f, indent=2, ensure_ascii=False)
    print(f"\nSUCCESS: Network state exported to:")
    print(f"  {output_path}")
    print(f"\nExported:")
    print(f"  - {len(network_state['operators'])} operators")
    print(f"  - {len(network_state['connections'])} connections")
    print(f"  - {len(network_state['scripts'])} scripts")
    print(f"  - {len(network_state['custom_parameters'])} components with custom parameters")
except Exception as e:
    print(f"\nERROR writing file: {e}")
    print("Trying alternative location...")
    alt_path = 'C:/temp/network_state.json'
    os.makedirs('C:/temp', exist_ok=True)
    with open(alt_path, 'w', encoding='utf-8') as f:
        json.dump(network_state, f, indent=2, ensure_ascii=False)
    print(f"Written to: {alt_path}")

print("\n" + "=" * 60)
print("Copy the network_state.json file content to the AI assistant")
print("=" * 60)
