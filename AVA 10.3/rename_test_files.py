"""Rename test files so source and result interleave when sorted alphabetically.

OLD layout:
  test_output/test_input_<ID>.wav
  test_output/ava_captured/ava_captured_<ID>.wav

NEW layout (same folder):
  test_output/001_A_source_<ID>.wav
  test_output/001_B_result_<ID>.wav
"""
import os, glob, shutil

TEST_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                        "build", "Release", "test_output")
CAPTURED_DIR = os.path.join(TEST_DIR, "ava_captured")

# Gather source files sorted by name (preserves original ordering)
sources = sorted(glob.glob(os.path.join(TEST_DIR, "test_input_*.wav")))
print(f"Found {len(sources)} source files")

renamed = 0
for i, src_path in enumerate(sources):
    basename = os.path.basename(src_path)
    file_id = basename.replace("test_input_", "").replace(".wav", "")
    seq = f"{i+1:03d}"

    new_src_name = f"{seq}_A_source_{file_id}.wav"
    new_res_name = f"{seq}_B_result_{file_id}.wav"

    # Rename source
    new_src_path = os.path.join(TEST_DIR, new_src_name)
    os.rename(src_path, new_src_path)

    # Move+rename result if it exists
    old_res_path = os.path.join(CAPTURED_DIR, f"ava_captured_{file_id}.wav")
    if os.path.exists(old_res_path):
        new_res_path = os.path.join(TEST_DIR, new_res_name)
        shutil.move(old_res_path, new_res_path)
        renamed += 1
        print(f"  {seq}: {file_id}")
    else:
        print(f"  {seq}: {file_id}  (no result file)")

print(f"\nRenamed {len(sources)} source files and {renamed} result files")
print(f"All files now in: {TEST_DIR}")

# Clean up empty ava_captured dir
remaining = glob.glob(os.path.join(CAPTURED_DIR, "*.wav"))
if not remaining and os.path.isdir(CAPTURED_DIR):
    os.rmdir(CAPTURED_DIR)
    print("Removed empty ava_captured/ directory")
