# manual_test.py - Run this in a Text DAT to test the listener manually
# Paste this into a NEW Text DAT and click Run Script

import os

PROJECT_FOLDER = r'C:\Users\HAL\Documents\Projects\- tools\- audio analyser\AVA 10.0'
build_script_path = os.path.join(PROJECT_FOLDER, 'build.py')

print("=" * 60)
print("MANUAL TEST")
print("=" * 60)

# Check if build.py exists
print(f"\n1. Checking build.py at:\n   {build_script_path}")
if os.path.exists(build_script_path):
    print("   EXISTS: YES")
else:
    print("   EXISTS: NO - This is the problem!")
    raise Exception("build.py not found")

# Read and execute it
print("\n2. Reading build.py from disk...")
with open(build_script_path, 'r') as f:
    script_content = f.read()
print(f"   Read {len(script_content)} characters")

# Show first few lines
print("\n3. First 5 lines of build.py:")
for i, line in enumerate(script_content.split('\n')[:5]):
    print(f"   {i+1}: {line}")

# Execute it
print("\n4. Executing build.py...")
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

exec(script_content, local_scope)

# Call edit()
print("\n5. Calling edit()...")
if 'edit' in local_scope:
    local_scope['edit']()
    print("\n   SUCCESS!")
else:
    print("   ERROR: edit() not found in build.py")

print("\n" + "=" * 60)
