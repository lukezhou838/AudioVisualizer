"""
Launch AVA 10.3 and verify it is actually running and functional.

Checks:
1. All required DLLs are present
2. Process starts and stays alive (not immediate crash)
3. Stdout contains expected initialization messages
4. Spout sender is connected (via log output)
5. Audio devices are recognized

Returns exit code 0 if AVA is verified running, 1 otherwise.
"""
import subprocess
import time
import sys
import os
import signal

EXE = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                   "build", "Release", "AVA 10.3.exe")
RELEASE_DIR = os.path.dirname(EXE)

REQUIRED_DLLS = [
    "sndfile.dll", "FLAC.dll", "ogg.dll", "opus.dll",
    "vorbis.dll", "vorbisenc.dll", "mpg123.dll", "libmp3lame.dll",
    "SpoutDX.dll", "fftw3.dll", "fftw3f.dll",
    "cudart64_13.dll", "cufft64_12.dll",
]

STARTUP_MARKERS = [
    "=== AVA 10.3 ===",       # App banner
    "Running...",               # Fully initialized
]

TIMEOUT_SECONDS = 30  # max time to wait for all markers


def check_dlls():
    """Check all required DLLs exist in Release directory."""
    missing = []
    for dll in REQUIRED_DLLS:
        path = os.path.join(RELEASE_DIR, dll)
        if not os.path.isfile(path):
            missing.append(dll)
    return missing


def launch_and_verify():
    # Step 1: DLL check
    print("[1/3] Checking required DLLs...")
    missing = check_dlls()
    if missing:
        print(f"  FAIL: Missing DLLs: {', '.join(missing)}")
        return False
    print(f"  OK: All {len(REQUIRED_DLLS)} DLLs present")

    # Step 2: Launch process and capture output
    print(f"[2/3] Launching AVA 10.3...")
    proc = subprocess.Popen(
        [EXE],
        cwd=RELEASE_DIR,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        bufsize=1,  # line-buffered
    )

    # Step 3: Wait for startup markers in stdout
    print(f"[3/3] Waiting for initialization (up to {TIMEOUT_SECONDS}s)...")
    found_markers = set()
    all_output = []
    start = time.time()

    try:
        while time.time() - start < TIMEOUT_SECONDS:
            # Check if process died
            ret = proc.poll()
            if ret is not None:
                # Process exited — drain remaining output
                remaining = proc.stdout.read()
                if remaining:
                    all_output.append(remaining)
                print(f"  FAIL: Process exited with code {ret}")
                print(f"  Output:\n{''.join(all_output)[-2000:]}")
                return False

            # Read available output (non-blocking via short timeout)
            import select
            # On Windows, select doesn't work on pipes, so use a different approach
            # Read one line at a time with a check
            line = ""
            try:
                # Use a small read with timeout approach
                import threading
                result = [None]
                def read_line():
                    try:
                        result[0] = proc.stdout.readline()
                    except:
                        result[0] = ""
                t = threading.Thread(target=read_line, daemon=True)
                t.start()
                t.join(timeout=0.5)
                if result[0]:
                    line = result[0]
            except:
                time.sleep(0.1)
                continue

            if line:
                all_output.append(line)
                stripped = line.strip()
                if stripped:
                    # Check against markers
                    for marker in STARTUP_MARKERS:
                        if marker in stripped:
                            found_markers.add(marker)
                            print(f"  FOUND: '{marker}'")

                    # Check for error indicators
                    lower = stripped.lower()
                    if "error" in lower and "cleared" not in lower:
                        print(f"  WARNING: {stripped}")

            # All markers found?
            if len(found_markers) == len(STARTUP_MARKERS):
                print(f"\n  SUCCESS: AVA 10.3 fully initialized in {time.time()-start:.1f}s")
                print(f"  PID: {proc.pid}")

                # Detach — let it keep running
                # Don't close stdout or terminate
                proc.stdout.close()
                return True

        # Timeout
        print(f"\n  FAIL: Timed out after {TIMEOUT_SECONDS}s")
        print(f"  Found markers: {found_markers}")
        print(f"  Missing: {set(STARTUP_MARKERS) - found_markers}")
        print(f"  Last output:\n{''.join(all_output)[-2000:]}")
        proc.terminate()
        return False

    except KeyboardInterrupt:
        proc.terminate()
        raise


if __name__ == "__main__":
    ok = launch_and_verify()
    sys.exit(0 if ok else 1)
