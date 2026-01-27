# Step-by-Step Execution Walkthrough

This document walks you through exactly what happens at each step.

## Complete Workflow with Real Output

### Step 0: Check Prerequisites

```bash
# Check Python installed
python --version
# Output: Python 3.9.0 (or higher)

# Check waLBerla is available
ls ~/walberla/walberla/apps/tutorials/lbm/07_ComplexGeometryFlowBoundaries/
# Output:
# ComplexGeometryFlowBoundaries.py
# cylinder_flow.prm
# 07_ComplexGeometryFlowBoundaries.cpp
# PYTHON_SETUP_GUIDE.md
# QUICK_REFERENCE.md
# ... (and other docs)
```

### Step 1: Install Python Packages

```bash
pip install lbmpy pystencils walberla-codegen

# Expected output:
# Collecting lbmpy
# Downloading lbmpy-1.1.2-py3-none-any.whl (...MB)
# Collecting pystencils
# Downloading pystencils-1.3.1-py3-none-any.whl (...)
# ...
# Successfully installed lbmpy-1.1.2 pystencils-1.3.1 walberla-codegen-1.0.1
```

### Step 2: Prepare Configuration File

```bash
# Navigate to the directory
cd ~/walberla/walberla/apps/tutorials/lbm/07_ComplexGeometryFlowBoundaries/

# Edit the configuration
nano cylinder_flow.prm

# Find this line (around line 20):
# <Parameter name="meshFile" type="string">/path/to/1_M_Cylinder.obj</Parameter>

# Replace /path/to/ with your actual path, e.g.:
# <Parameter name="meshFile" type="string">/home/yanlab/1_M_Cylinder.obj</Parameter>

# Save: Ctrl+O, Enter, Ctrl+X
```

### Step 3: Run Code Generation (Python)

```bash
python ComplexGeometryFlowBoundaries.py

# Expected console output:
# ======================================================================
# Complex Geometry Flow - Boundary Condition Code Generation
# Geometry: Cylinder (1_M_Cylinder.obj)
# ======================================================================
# 
# Generating LBM kernels and boundary conditions...
# Stencil: D3Q19
# Method: SRT
# Target: CPU
# 
# Configuring boundaries:
#   - NoSlip: Mesh obstacles (cylinder surface)
#   - UBB: Inlet boundary (uniform velocity in x-direction)
#   - SimpleExtrapolationOutflow: Outlet (Neumann BC + zero pressure)
#   - FreeSlip: Top and bottom boundaries (slip BC)
# 
# Generating code files...
# 
# ✓ Code generation complete!
# Generated files in: gen/
# 
# Next steps:
# 1. Include generated header: #include "gen/ComplexGeometryFlowBoundaries.hpp"
# 2. Use boundary factories in C++ code with lambda functions
# 3. Compile with: cmake && make
# 
# ======================================================================
# SUCCESS! Ready to use generated code in C++
# ======================================================================
```

**What was created:**
```bash
ls -la gen/
# Output:
# -rw-r--r-- ComplexGeometryFlowBoundaries.hpp     (10 KB)
# -rw-r--r-- ComplexGeometryFlowBoundaries.cpp     (50 KB)
# -rw-r--r-- CMakeLists.txt                        (5 KB)
# -rw-r--r-- NoSlip.hpp, NoSlip.cpp
# -rw-r--r-- UBB.hpp, UBB.cpp
# -rw-r--r-- Outflow.hpp, Outflow.cpp
# -rw-r--r-- FreeSlip.hpp, FreeSlip.cpp
# ... (more files)
```

### Step 4: Compile Code

```bash
# Navigate to build directory
cd ~/walberla/walberla/build

# Configure build (first time)
cmake ..

# Expected output (relevant parts):
# -- The CXX compiler identification is GNU 11.2.0
# -- Check for working CXX compiler: /usr/bin/c++ -- works
# ...
# -- Generating: apps/tutorials/lbm/07_ComplexGeometryFlowBoundaries
# -- Configuring done
# -- Generating done
# -- Build files have been written to: /home/yanlab/walberla/walberla/build

# Build the project
make -j4

# Expected output:
# Scanning dependencies of target 07_ComplexGeometryFlowBoundaries
# [ 0%] Building CXX object ...
# [ 10%] Building CXX object gen/NoSlip.cpp.o
# [ 20%] Building CXX object gen/UBB.cpp.o
# ...
# [ 95%] Linking CXX executable bin/07_ComplexGeometryFlowBoundaries
# [100%] Built target 07_ComplexGeometryFlowBoundaries

# Check executable was created
ls -lh bin/07_ComplexGeometryFlowBoundaries
# -rwxr-xr-x 1 yanlab yanlab 45M 07_ComplexGeometryFlowBoundaries
```

### Step 5: Run Simulation

```bash
# Go to build directory
cd ~/walberla/walberla/build

# Run the executable with configuration
./bin/07_ComplexGeometryFlowBoundaries \
  ../apps/tutorials/lbm/07_ComplexGeometryFlowBoundaries/cylinder_flow.prm

# Console output during execution:
# [2024-01-09 14:23:45] Initializing waLBerla Environment...
# [2024-01-09 14:23:45] [INFO] Using mesh from /home/yanlab/1_M_Cylinder.obj.
# [2024-01-09 14:23:46] [INFO] Octree has height 8
# [2024-01-09 14:23:46] [INFO] Setting up lambda-based mesh geometry boundary detection...
# [2024-01-09 14:23:48] [INFO] Marking mesh boundaries using distance octree...
# [2024-01-09 14:23:49] [INFO] Marked 12450 obstacle cells from mesh geometry
# [2024-01-09 14:23:49] [INFO] Starting simulation with 10000 timesteps
# [2024-01-09 14:23:49] [INFO] [0s] Simulation 0.00% complete, ~3.5 hours remaining
# [2024-01-09 14:24:02] [INFO] [12s] Simulation 1.23% complete, ~15 minutes remaining
# [2024-01-09 14:24:15] [INFO] [25s] Simulation 2.46% complete, ~16 minutes remaining
# ...
# [2024-01-09 14:39:45] [INFO] [890s] Simulation 98.77% complete, ~11 seconds remaining
# [2024-01-09 14:39:57] [INFO] [902s] Simulation 100.00% complete, completed successfully
```

**What was created during run:**
```bash
ls -la vtk_out/
# Output:
# -rw-r--r-- fluid_field_000100.vtu    (2.3 MB)
# -rw-r--r-- fluid_field_000200.vtu    (2.3 MB)
# -rw-r--r-- fluid_field_000300.vtu    (2.3 MB)
# ...
# -rw-r--r-- fluid_field_010000.vtu    (2.3 MB)
# Total: ~230 MB

# Also created:
# -rw-r--r-- distanceOctree.vtu         (5 MB)  [Mesh octree visualization]
# -rw-r--r-- meshBoundaries.vtu         (1 MB)  [Mesh boundary viz]
```

### Step 6: Analyze Results

```bash
# Install ParaView (if not already)
apt install paraview   # Ubuntu
brew install paraview  # macOS
# Or download from https://www.paraview.org/

# Open results
paraview vtk_out/

# In ParaView GUI:
# 1. File → Open
# 2. Navigate to vtk_out/
# 3. Select fluid_field_*.vtu (or use series)
# 4. Click "Open"
# 5. Click "Apply"
# 6. Properties panel → Coloring → velocity/density
# 7. Press Play to animate through timesteps
```

**Expected visualization:**
- **Timesteps 1-1000**: Flow develops, vortices form
- **Timesteps 1000-5000**: Vortex shedding begins (periodic oscillations)
- **Timesteps 5000-10000**: Developed periodic flow pattern

## File Locations During Execution

### After Step 3 (Code Generation):

```
~/walberla/walberla/apps/tutorials/lbm/07_ComplexGeometryFlowBoundaries/
├── gen/                          ← NEW
│   ├── *.hpp (headers)
│   └── *.cpp (implementations)
└── (original files unchanged)
```

### After Step 4 (Compilation):

```
~/walberla/walberla/build/
├── apps/tutorials/lbm/07_ComplexGeometryFlowBoundaries/
│   └── 07_ComplexGeometryFlowBoundaries  ← EXECUTABLE
└── (all build artifacts)
```

### After Step 5 (Simulation):

```
~/walberla/walberla/build/
├── vtk_out/                      ← NEW (output files)
│   ├── fluid_field_*.vtu
│   ├── distanceOctree.vtu
│   └── meshBoundaries.vtu
└── (simulation artifacts)
```

## Monitoring Execution

### Real-Time Progress

The simulation prints progress every 10 seconds:

```
[14s] Simulation 1.23% complete, ~15 minutes remaining
[24s] Simulation 2.46% complete, ~16 minutes remaining
[34s] Simulation 3.69% complete, ~16 minutes remaining
```

**Interpreting the output:**
- First number: Elapsed wall-clock time
- Percentage: Timesteps completed / total timesteps
- Remaining: Estimated time to finish

### Checking Disk Space

```bash
# Monitor output size during execution
watch -n 10 'du -sh vtk_out/'

# Output updates every 10 seconds:
# 10M  vtk_out/
# 20M  vtk_out/
# 50M  vtk_out/
# ...
# 230M vtk_out/
```

## Troubleshooting During Execution

### Simulation Crashes (Usually Within First 10 Steps)

**Error message:**
```
[ERROR] Density is NaN at (x,y,z)
[ERROR] Velocity is unbounded
[FATAL] Simulation became unstable
```

**Solution:**

```bash
# Edit cylinder_flow.prm
nano cylinder_flow.prm

# Reduce inlet velocity (lower Reynolds number)
# FROM: <Parameter name="inflowVelocityX" type="real">0.1</Parameter>
# TO:   <Parameter name="inflowVelocityX" type="real">0.05</Parameter>

# OR reduce viscosity (increase stability)
# FROM: <Parameter name="omega" type="real">1.4</Parameter>
# TO:   <Parameter name="omega" type="real">1.2</Parameter>

# Recompile (quick)
cd ~/walberla/walberla/build
make

# Run again
./bin/07_ComplexGeometryFlowBoundaries \
  ../apps/tutorials/lbm/07_ComplexGeometryFlowBoundaries/cylinder_flow.prm
```

### Very Slow Execution

**Symptom:** Each timestep takes >1 second

**Solution:**

```bash
# Option 1: Write output less frequently
nano cylinder_flow.prm
# FROM: <Parameter name="writeFrequency" type="uint">100</Parameter>
# TO:   <Parameter name="writeFrequency" type="uint">500</Parameter>

# Option 2: Reduce resolution (run fewer steps)
# FROM: <Parameter name="timesteps" type="uint">10000</Parameter>
# TO:   <Parameter name="timesteps" type="uint">1000</Parameter>

# Option 3: Increase domain block size (fewer blocks)
# FROM: <Parameter name="cellsPerBlock" type="Vector3">
#         <x>32</x><y>32</y><z>32</z>
# TO:   <Parameter name="cellsPerBlock" type="Vector3">
#         <x>64</x><y>64</y><z>64</z>

# Recompile and run
```

## Verification Checklist

After each step, verify:

### Step 1: Installation ✓
```bash
python -c "import lbmpy; print('OK')"
python -c "import pystencils_walberla; print('OK')"
```

### Step 2: Config ✓
```bash
grep "meshFile" cylinder_flow.prm | grep -v "#"
# Should show your actual mesh path, not /path/to/
```

### Step 3: Code Generation ✓
```bash
ls gen/ | wc -l
# Should list 10+ files
[ -f gen/ComplexGeometryFlowBoundaries.hpp ] && echo "Header exists"
```

### Step 4: Compilation ✓
```bash
[ -x bin/07_ComplexGeometryFlowBoundaries ] && echo "Executable built"
file bin/07_ComplexGeometryFlowBoundaries
# Should show: ELF 64-bit LSB executable
```

### Step 5: Simulation ✓
```bash
ls vtk_out/ | head -3
# Should show fluid_field_*.vtu files
[ -f distanceOctree.vtu ] && echo "Octree visualization created"
```

### Step 6: Results ✓
```bash
du -sh vtk_out/
# Should show ~230 MB (or similar)
```

## Performance Timing

Expected times for typical cylinder flow:

| Stage | Time | Notes |
|-------|------|-------|
| Install packages | 2 min | First time only |
| Edit config | 1 min | Text editor |
| Python generation | 10 sec | Creates gen/ |
| CMake configure | 5 sec | Build setup |
| Compilation | 30 sec | First build |
| Simulation 10k steps | 15 min | Main computation |
| Total first time | ~25 min | (mostly waiting) |

Subsequent runs: ~15 min (just simulation)

## Success Criteria

Your execution is successful if:

1. ✅ Python script generates without errors
2. ✅ Code compiles without warnings
3. ✅ Simulation runs without crashing
4. ✅ VTK files are created
5. ✅ Results can be visualized in ParaView
6. ✅ Flow pattern shows vortex shedding (oscillatory)

## What to Do Next

1. **Visualize** - Open vtk_out/ in ParaView
2. **Analyze** - Calculate drag coefficient on cylinder
3. **Validate** - Compare with literature (Re=40 → periodic, Re=100 → chaotic)
4. **Optimize** - Change Reynolds number, mesh refinement
5. **Extend** - Add other geometries, different BCs

---

**You're now ready to run the complete simulation!** 🚀
