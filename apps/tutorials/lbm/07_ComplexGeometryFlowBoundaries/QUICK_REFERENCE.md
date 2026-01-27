# Quick Reference Cheat Sheet

## Installation (One-time)

```bash
pip install lbmpy pystencils walberla-codegen
```

## File Locations

```
~/walberla/walberla/apps/tutorials/lbm/07_ComplexGeometryFlowBoundaries/
├── ComplexGeometryFlowBoundaries.py      ← Run this
├── cylinder_flow.prm                      ← Edit this
└── 07_ComplexGeometryFlowBoundaries.cpp  ← Already configured
```

## Your Boundary Conditions (What Each Means)

| Boundary | Type | Condition | You Set |
|----------|------|-----------|---------|
| **Inlet** | UBB | Velocity = 0.1 m/s in X | `inflowVelocityX` |
| **Outlet** | Outflow | Zero gradient, P = 0 | `outflowPressure` |
| **Top/Bottom** | FreeSlip | No shear stress | Auto |
| **Lateral (Z)** | Periodic | Connected sides | `periodic.z = true` |
| **Cylinder** | NoSlip | Velocity = 0 | Auto (mesh) |

## Step-by-Step Execution

### 1️⃣ Prepare Mesh Path
```bash
# Edit this file:
nano cylinder_flow.prm

# Find this line and update path:
<Parameter name="meshFile" type="string">/path/to/1_M_Cylinder.obj</Parameter>
```

### 2️⃣ Generate Code
```bash
cd ~/walberla/walberla/apps/tutorials/lbm/07_ComplexGeometryFlowBoundaries/
python ComplexGeometryFlowBoundaries.py
```

### 3️⃣ Compile
```bash
cd ~/walberla/walberla/build
cmake ..
make
```

### 4️⃣ Run Simulation
```bash
./apps/tutorials/lbm/07_ComplexGeometryFlowBoundaries/07_ComplexGeometryFlowBoundaries \
  ../apps/tutorials/lbm/07_ComplexGeometryFlowBoundaries/cylinder_flow.prm
```

## Key Configuration Parameters

```xml
<!-- Control velocity (affects Reynolds number) -->
<Parameter name="inflowVelocityX" type="real">0.1</Parameter>

<!-- Control viscosity/stability -->
<Parameter name="omega" type="real">1.4</Parameter>
<!-- Lower omega = more viscous, more stable -->
<!-- Higher omega = less viscous, faster but unstable -->

<!-- Control resolution -->
<Parameter name="dx" type="real">0.01</Parameter>
<!-- Smaller dx = more cells = higher resolution -->

<!-- Control number of simulation steps -->
<Parameter name="timesteps" type="uint">10000</Parameter>

<!-- Control VTK output frequency -->
<Parameter name="writeFrequency" type="uint">100</Parameter>
<!-- 0 = no output, higher = save more often -->
```

## Typical Issues & Fixes

| Problem | Cause | Fix |
|---------|-------|-----|
| Simulation blows up | Too fast/viscous | ↓ `inflowVelocityX`, ↓ `omega` |
| Too viscous | omega too low | ↑ `omega` toward 1.9 |
| No VTK files | writeFrequency=0 | Set `writeFrequency > 0` |
| Mesh not found | Wrong path | Check `meshFile` path |
| Python fails | Missing package | `pip install lbmpy` |

## Reynolds Number Quick Formula

$$Re = \frac{U \cdot D}{\nu}$$

- U = 0.1 (inlet velocity)
- D = diameter of your cylinder
- ν related to omega

For typical settings:
- Re ≈ 40 → Vortex shedding begins
- Re ≈ 100 → Strong oscillations

**To increase Re**: ↑ `inflowVelocityX` or ↓ `dx`

## View Results

```bash
# Open VTK output with ParaView
paraview vtk_out/

# Or Python visualization
python -c "
import numpy as np
# Load and analyze vtk files from vtk_out/
"
```

## Output Locations

```
vtk_out/
├── fluid_field_*.vtu        ← Velocity and pressure data
└── simulation_step_*.txt     ← Step counter

distanceOctree.vtu           ← Mesh octree (for debugging)
meshBoundaries.vtu           ← Mesh visualization
```

## Performance Tips

```xml
<!-- For faster simulation, use larger blocks -->
<Parameter name="cellsPerBlock" type="Vector3">
   <x>64</x>    <!-- Increase from 32 -->
   <y>64</y>
   <z>64</z>
</Parameter>

<!-- And write less frequently -->
<Parameter name="writeFrequency" type="uint">500</Parameter>
```

## Emergency Restart Checklist

If something fails:

```bash
# 1. Clean everything
cd ~/walberla/walberla/build
make clean

# 2. Check mesh file exists
ls -la /path/to/1_M_Cylinder.obj

# 3. Regenerate code
cd ../apps/tutorials/lbm/07_ComplexGeometryFlowBoundaries/
python ComplexGeometryFlowBoundaries.py

# 4. Rebuild everything
cd ~/walberla/walberla/build
cmake ..
make -j4

# 5. Try again
./apps/tutorials/lbm/07_ComplexGeometryFlowBoundaries/07_ComplexGeometryFlowBoundaries \
  ../apps/tutorials/lbm/07_ComplexGeometryFlowBoundaries/cylinder_flow.prm
```

## One-Liner Execution (After Setup)

```bash
cd ~/walberla/walberla/build && \
./apps/tutorials/lbm/07_ComplexGeometryFlowBoundaries/07_ComplexGeometryFlowBoundaries \
../apps/tutorials/lbm/07_ComplexGeometryFlowBoundaries/cylinder_flow.prm
```

## File Modification Quick Reference

### To Change Inlet Velocity
```xml
<!-- In cylinder_flow.prm -->
<Parameter name="inflowVelocityX" type="real">0.15</Parameter>
```

### To Change Viscosity
```xml
<!-- In cylinder_flow.prm -->
<Parameter name="omega" type="real">1.5</Parameter>
```

### To Change Resolution
```xml
<!-- In cylinder_flow.prm -->
<Parameter name="dx" type="real">0.005</Parameter>
```

### To Change Duration
```xml
<!-- In cylinder_flow.prm -->
<Parameter name="timesteps" type="uint">50000</Parameter>
```

## Boolean Parameters Explained

```xml
<!-- Periodic boundary -->
<periodic>
   <x>false</x>  <!-- Wall at inlet/outlet -->
   <y>false</y>  <!-- Slip boundary at top/bottom -->
   <z>true</z>   <!-- Periodic at sides (your requirement) -->
</periodic>
```

## What Gets Generated

After running `python ComplexGeometryFlowBoundaries.py`:

```
gen/
├── gen::NoSlipFactory          ← Obstacle boundary
├── gen::UBBFactory             ← Inlet velocity
├── gen::OutflowFactory         ← Outlet
└── gen::FreeSlipFactory        ← Top/Bottom walls
```

These are optimized C++ factories ready to use in simulation.

## Expected Simulation Time

| Duration | Time/step | CPU | Parallel |
|----------|-----------|-----|----------|
| 10k steps (coarse) | 50ms | 8 min | 2 min |
| 10k steps (fine) | 500ms | 80 min | 20 min |

Start with `dx=0.02, timesteps=1000` to test.

---

**TL;DR**: Edit mesh path → Run Python → Compile → Run executable with `.prm` file → Check `vtk_out/` folder for results!
