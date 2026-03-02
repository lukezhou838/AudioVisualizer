# td_listener.py
# ----------------------------------------------------------------------------
# SETUP INSTRUCTIONS FOR TOUCHDESIGNER:
# 1. Create a Text DAT and name it 'build_script'.
# 2. Set the 'File' parameter of 'build_script' to:
#    C:\Users\HAL\Documents\Projects\- tools\- audio analyser\AVA 10.0\build.py
# 3. Once the path is set, turn ON the 'Sync to File' parameter on 'build_script'.
# 4. Create a "DAT Execute DAT" (Search for "DAT Execute", NOT just "Execute").
# 5. Drag 'build_script' onto the 'DAT' parameter of the DAT Execute DAT.
# 6. Paste the content of this file into the DAT Execute DAT.
# 7. Ensure the 'Table Change' toggle is ON in the DAT Execute DAT parameters.
# ----------------------------------------------------------------------------

import traceback
import os

# Configuration - HARDCODED to AVA 10.0 folder
PROJECT_FOLDER = r'C:\Users\HAL\Documents\Projects\- tools\- audio analyser\AVA 10.0'
LOG_FILENAME = 'log.txt'

def onTableChange(dat):
    """
    Called when the monitored DAT's content changes.
    """
    log_path = os.path.join(PROJECT_FOLDER, LOG_FILENAME)
    build_script_path = os.path.join(PROJECT_FOLDER, 'build.py')
    
    try:
        # FORCE READ FROM DISK to bypass TouchDesigner DAT Sync issues
        if not os.path.exists(build_script_path):
             raise FileNotFoundError(f"Could not find build.py at {build_script_path}")

        with open(build_script_path, 'r') as f:
            script_content = f.read()
        
        # Create a local scope with necessary TD globals
        local_scope = {
            'op': op, 
            'project': project, 
            'ui': ui, 
            'absTime': absTime, 
            'mod': mod,
            'me': me,
            'root': root,
            'td': td,
            'ParMode': ParMode,
        }
        
        # Execute the script content
        exec(script_content, local_scope)
        
        # Check for edit() first (incremental), then build() (full rebuild)
        if 'edit' in local_scope:
            local_scope['edit']()
            with open(log_path, 'w') as f:
                f.write("SUCCESS - edit()")
            print(f"Edit successful. Logged to {log_path}")
        elif 'build' in local_scope:
            local_scope['build']()
            with open(log_path, 'w') as f:
                f.write("SUCCESS - build()")
            print(f"Build successful. Logged to {log_path}")
        else:
            raise AttributeError("Neither 'edit()' nor 'build()' was found in the script.")
            
    except Exception:
        error_msg = traceback.format_exc()
        with open(log_path, 'w') as f:
            f.write(error_msg)
        print(f"Build/Edit failed. Error logged to {log_path}")
        print(error_msg)

def onSizeChange(dat):
    return

def onRowChange(dat, rows):
    return

def onColChange(dat, cols):
    return

def onCellChange(dat, cells, prev):
    return
