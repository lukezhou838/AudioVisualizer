# TouchDesigner Script: Export HSV Frames for Verification
# =========================================================
# FIXED VERSION - Corrects the 'timeCode' attribute error
#
# This script exports frames from TouchDesigner for verification against
# AudioVisualizerRT-Review's HSV encoding.
#
# The original error was: AttributeError: 'td.Project' object has no attribute 'timeCode'
# FIX: Use absTime.frame (absolute frame counter) or me.time.frame (local timeline frame)
#
# SETUP:
# 1. Create a Spout In TOP named 'spoutin1' connected to 'AudioVisualizerRT-Review'
# 2. Create an Execute DAT and paste this script
# 3. Enable the 'Frame Start' callback in the Execute DAT
# 4. Run this script

import os
import struct

# Configuration
OUTPUT_DIR = project.folder + '/hsv_export'
EXPORT_ENABLED = True
MAX_FRAMES = 300  # Stop after this many frames to avoid filling disk

def onFrameStart(frame):
    """Called at the start of each frame. Use this for frame export."""
    if not EXPORT_ENABLED:
        return
    
    # Get the Spout input TOP
    spout_top = op('spoutin1')
    if spout_top is None:
        print("Error: Cannot find 'spoutin1' TOP")
        return
    
    # Use absolute frame number (consistent across all nodes)
    frame_num = int(absTime.frame)
    
    # Alternative: use local timeline frame
    # frame_num = int(me.time.frame)
    
    # Limit export to avoid filling disk
    if frame_num > MAX_FRAMES:
        return
    
    # Create output directory if needed
    if not os.path.exists(OUTPUT_DIR):
        os.makedirs(OUTPUT_DIR)
    
    # Get pixel data from the TOP
    try:
        # Get numpy array of pixel data (requires numpy)
        # Format: RGBA float32
        pixels = spout_top.numpyArray()
        
        if pixels is not None:
            # Save as raw binary file
            output_path = f"{OUTPUT_DIR}/frame_{frame_num:06d}.raw"
            pixels.tofile(output_path)
            
            # Also save a reference CSV for first few frames
            if frame_num < 10:
                csv_path = f"{OUTPUT_DIR}/frame_{frame_num:06d}_sample.csv"
                with open(csv_path, 'w') as f:
                    f.write("x,y,r,g,b,a\n")
                    height, width = pixels.shape[0], pixels.shape[1]
                    # Sample a few pixels
                    for y in [0, height//4, height//2, 3*height//4, height-1]:
                        for x in [0, width//4, width//2, 3*width//4, width-1]:
                            if y < height and x < width:
                                r, g, b, a = pixels[y, x]
                                f.write(f"{x},{y},{r:.6f},{g:.6f},{b:.6f},{a:.6f}\n")
                
            if frame_num % 30 == 0:
                print(f"Exported frame {frame_num}")
    except Exception as e:
        print(f"Error exporting frame {frame_num}: {e}")


# Alternative simpler version using texturebuffer (no numpy required)
def export_frame_simple(frame_num):
    """Simpler export using texturebuffer - works without numpy."""
    spout_top = op('spoutin1')
    if spout_top is None:
        return
    
    # Create output directory if needed
    if not os.path.exists(OUTPUT_DIR):
        os.makedirs(OUTPUT_DIR)
    
    # Get texture buffer as bytes
    try:
        tex_buf = spout_top.texturebuffer()
        if tex_buf:
            output_path = f"{OUTPUT_DIR}/frame_{frame_num:06d}.bin"
            with open(output_path, 'wb') as f:
                f.write(tex_buf)
            if frame_num % 30 == 0:
                print(f"Exported frame {frame_num} (texture buffer)")
    except Exception as e:
        print(f"Error: {e}")


# ============================================================================
# EXECUTE DAT CALLBACKS
# Paste this script into an Execute DAT and enable 'Frame Start'
# ============================================================================

# The onFrameStart function above will be called automatically
# when 'Frame Start' is enabled in the Execute DAT parameters

# For manual testing, you can run:
# onFrameStart(int(absTime.frame))
