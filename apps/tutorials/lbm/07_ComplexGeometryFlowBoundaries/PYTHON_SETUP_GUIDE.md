# Complete Setup Guide: Cylinder Flow with Python Code Generation

## Your Boundary Condition Requirements (Implemented ✓)

✅ **Inlet**: Uniform flow velocity U in x-direction (UBB)  
✅ **Outlet**: Neumann BC (zero normal gradient) + pressure = 0 (SimpleExtrapolationOutflow)  
✅ **Top/Bottom**: Slip boundary condition (FreeSlip)  
✅ **Lateral (Spanwise)**: Periodic boundary condition (Periodic)  
✅ **Obstacle**: Non-slip boundary on mesh surface (NoSlip)  

---

## Quick Start (5 Steps)

### Step 1: Install Dependencies

```bash
# Install lbmpy and code generation tools
pip install lbmpy pystencils walberla-codegen

# Verify installation
python -c "import lbmpy; print('lbmpy OK')"
python -c "import pystencils_walberla; print('pystencils_walberla OK')"
```

### Step 2: Update Your Mesh Path

Edit `cylinder_flow.prm` and set the correct path to your mesh:

```xml
<Parameter name="meshFile" type="string">/path/to/1_M_Cylinder.obj</Parameter>
```

Replace `/path/to/1_M_Cylinder.obj` with your actual mesh file location.

### Step 3: Run Python Code Generation

```bash
cd /home/yanlab/walberla/walberla/apps/tutorials/lbm/07_ComplexGeometryFlowBoundaries/

python ComplexGeometryFlowBoundaries.py
```

**Output (expected):**
```
======================================================================
Complex Geometry Flow - Boundary Condition Code Generation
Geometry: Cylinder (1_M_Cylinder.obj)
======================================================================

Generating LBM kernels and boundary conditions...
Stencil: D3Q19
Method: SRT
Target: CPU

Configuring boundaries:
  - NoSlip: Mesh obstacles (cylinder surface)
  - UBB: Inlet boundary (uniform velocity in x-direction)
  - SimpleExtrapolationOutflow: Outlet (Neumann BC + zero pressure)
  - FreeSlip: Top and bottom boundaries (slip BC)

Generating code files...

✓ Code generation complete!
Generated files in: gen/
```

### Step 4: Compile C++ Code

```bash
# Navigate to your waLBerla build directory
cd /home/yanlab/walberla/walberla/build

# Run CMake to include generated code
cmake ..
make

# Build the specific executable
cd apps/tutorials/lbm/07_ComplexGeometryFlowBoundaries
make
```

### Step 5: Run the Simulation

```bash
# Run with your configuration
./07_ComplexGeometryFlowBoundaries ../cylinder_flow.prm

# Or with absolute path
/home/yanlab/walberla/walberla/build/apps/tutorials/lbm/07_ComplexGeometryFlowBoundaries/07_ComplexGeometryFlowBoundaries \
  /home/yanlab/walberla/walberla/apps/tutorials/lbm/07_ComplexGeometryFlowBoundaries/cylinder_flow.prm
```

**Output (expected):**
```
[INFO] Using mesh from /path/to/1_M_Cylinder.obj.
[INFO] Octree has height X
[INFO] Setting up lambda-based mesh geometry boundary detection...
[INFO] Marking mesh boundaries using distance octree...
[INFO] Marked XXXX obstacle cells from mesh geometry
[INFO] Starting simulation with 10000 timesteps
[INFO] [0s] Simulation 1.23% complete, ~12 minutes remaining
...
```

---

## What Each File Does

### 1. **ComplexGeometryFlowBoundaries.py** (Code Generator)

**Purpose**: Generates optimized C++ code for boundary conditions

**What it creates**:
- `gen/ComplexGeometryFlowBoundaries.hpp` - Header with boundary factory classes
- `gen/ComplexGeometryFlowBoundaries.cpp` - Implementation
- Includes: `gen::NoSlipFactory`, `gen::UBBFactory`, `gen::OutflowFactory`, `gen::FreeSlipFactory`

**Run when**:
- First time setup
- Changing boundary types
- Need to optimize for performance

### 2. **cylinder_flow.prm** (Configuration)

**Purpose**: Configures your simulation parameters

**Key sections**:
```xml
<Parameters>              ← Simulation settings (omega, timesteps)
<DomainSetup>            ← Mesh and domain (resolution, mesh file)
<BoundaryConditions>     ← Boundary velocities/pressures
<VTK>                    ← Output frequency
```

**Modify when**:
- Different Reynolds number (change `inflowVelocityX`)
- Different resolution (change `dx`)
- Different mesh file
- Want to save output more/less frequently

### 3. **07_ComplexGeometryFlowBoundaries.cpp** (Main Simulation)

**Purpose**: Runs the actual LBM simulation

**What it does**:
1. Reads `cylinder_flow.prm` configuration
2. Loads `1_M_Cylinder.obj` mesh
3. Creates distance octree for fast obstacle detection
4. Sets up boundaries using lambda functions and distance queries
5. Runs time loop with LBM stream-collide sweeps
6. Writes VTK output every N timesteps

**Includes generated code**: 
```cpp
#include "gen/ComplexGeometryFlowBoundaries.hpp"  // Add this when ready
```

---

## Boundary Condition Details

### Inlet (UBB - Velocity Bounce Back)

```
U = (0.1, 0, 0)  [uniform x-direction velocity]

Lambda detection:
  globalCell.x() <= domainCellBB.xMin()
```

**Physical interpretation**: Constant velocity fluid entering from the left side.

### Outlet (SimpleExtrapolationOutflow)

```
Condition: ∂u/∂x = 0  [zero normal gradient]
Pressure: p = 1.0     [reference value]

Lambda detection:
  globalCell.x() >= domainCellBB.xMax()
```

**Physical interpretation**: Fluid exits with smooth extrapolation, no backpressure.

### Top/Bottom (FreeSlip)

```
Condition: u_normal = 0,  τ = 0
           u_tangent ≠ 0  [can slide]

Axis: Y-direction
```

**Physical interpretation**: Walls that fluid can slide along (frictionless).

### Lateral (Periodic)

```
Condition: u(z=0) = u(z=L_z)
           p(z=0) = p(z=L_z)

Set in config:
  periodic.z = true
```

**Physical interpretation**: Left and right sides connected (infinite domain in z).

### Obstacle (NoSlip)

```
Condition: u = 0 on mesh surface
Distance-based detection:
  distanceOctree->sqSignedDistance(cellCenter) < 0
```

**Physical interpretation**: Cylinder surface is stationary, fluid velocity = 0.

---

## Troubleshooting

### Issue: "lbmpy not found"

```bash
pip install --upgrade lbmpy pystencils
```

### Issue: "No mesh file found"

```bash
# Check mesh file path
ls -la /path/to/1_M_Cylinder.obj

# Update in cylinder_flow.prm with correct path
```

### Issue: Simulation is unstable/blowing up

1. **Too high velocity**: Decrease `inflowVelocityX` in `.prm`
2. **Too low viscosity**: Decrease `omega` (closer to 1.0)
3. **Too coarse resolution**: Decrease `dx` (finer grid)

```xml
<!-- Before -->
<Parameter name="inflowVelocityX" type="real">0.1</Parameter>
<Parameter name="omega" type="real">1.4</Parameter>

<!-- After -->
<Parameter name="inflowVelocityX" type="real">0.05</Parameter>
<Parameter name="omega" type="real">1.2</Parameter>
```

### Issue: VTK files not generated

Check that `writeFrequency > 0` in `.prm`:

```xml
<Parameter name="writeFrequency" type="uint">100</Parameter>
```

### Issue: Simulation runs but very slowly

1. Increase `writeFrequency` (write less often)
2. Increase `cellsPerBlock` (fewer blocks, less communication)
3. Decrease `timesteps` (simulate fewer steps)
4. Use code-generated boundaries (after Python generation)

---

## Understanding the Configuration

### Reynolds Number (Re)

For cylinder flow, the characteristic Reynolds number is:

$$Re = \frac{U \cdot D}{\nu}$$

Where:
- $U$ = inlet velocity (0.1)
- $D$ = cylinder diameter (from your mesh)
- $\nu$ = kinematic viscosity = $(1/3) \cdot (1/\omega - 0.5) \cdot dx^2 / dt$

**Flow regimes**:
- Re < 1: Stokes flow (very viscous)
- Re = 40: Transition to vortex shedding
- Re = 100-150: Periodic oscillations
- Re > 150: Complex 3D behavior

### Omega (Relaxation Parameter)

```
omega = 1 / (3*nu + 0.5)
```

- omega = 1.0 → High viscosity (very stable, slow)
- omega = 1.4 → Moderate viscosity (default, stable)
- omega = 1.9 → Low viscosity (fast, less stable)
- omega = 2.0 → Unstable (avoid!)

### Domain Resolution (dx)

```
Total domain cells = (domain_size) / dx
```

- **Smaller dx** = More cells, higher Re, finer details, slower
- **Larger dx** = Fewer cells, lower Re, coarser, faster

---

## Advanced: Customizing Boundary Lambdas

If you want different boundary logic, edit the C++ file:

```cpp
// In 07_ComplexGeometryFlowBoundaries.cpp

// Example: Partial inflow (only bottom half)
auto partialInflow = [&](const Cell& cell, IBlock* block) -> bool {
   Cell globalCell = cell;
   blocks->transformBlockLocalToGlobalCell(globalCell, block);
   Vector3<real_t> cellCenter = blocks->getCellCenter(globalCell);
   
   return (globalCell.x() <= blocks->getDomainCellBB().xMin()) &&
          (cellCenter.z() < domainAABB.zMax() / 2.0);  // Only bottom half
};
```

See `LAMBDA_EXAMPLES.md` for more advanced patterns.

---

## Expected Output Structure

After running, you should see:

```
/home/yanlab/walberla/walberla/apps/tutorials/lbm/07_ComplexGeometryFlowBoundaries/
├── ComplexGeometryFlowBoundaries.py      ← Python code generation script
├── cylinder_flow.prm                      ← Configuration file
├── 07_ComplexGeometryFlowBoundaries.cpp  ← Main simulation code
├── gen/                                   ← Generated code (after running Python)
│   ├── ComplexGeometryFlowBoundaries.hpp
│   └── ComplexGeometryFlowBoundaries.cpp
├── vtk_out/                              ← VTK output (after running simulation)
│   ├── fluid_field_000100.vtu
│   ├── fluid_field_000200.vtu
│   └── ...
└── distanceOctree.vtu                    ← Octree visualization (diagnostic)
```

---

## Performance Expectations

For a typical cylinder flow:

| Resolution | Cells | Time/1000ts | Memory | Stability |
|-----------|-------|-------------|--------|-----------|
| dx=0.02   | 125K  | ~5 min      | 512MB  | Good      |
| dx=0.01   | 1M    | ~50 min     | 4GB    | Good      |
| dx=0.005  | 8M    | ~400 min    | 32GB   | Good      |

Start with `dx=0.02` and adjust based on results.

---

## Next Steps

1. ✅ **Install dependencies** (`pip install lbmpy`)
2. ✅ **Update mesh path** in `cylinder_flow.prm`
3. ✅ **Run code generation** (`python ComplexGeometryFlowBoundaries.py`)
4. ✅ **Compile** (`cmake .. && make`)
5. ✅ **Run simulation** (`./07_ComplexGeometryFlowBoundaries cylinder_flow.prm`)
6. ✅ **Analyze results** (open VTK files in Paraview)

---

## Questions?

Refer to:
- **Boundary logic**: See `LAMBDA_EXAMPLES.md`
- **Code generation**: See `HYBRID_APPROACH_GUIDE.md`
- **waLBerla docs**: https://doc.walberla.io/
- **lbmpy docs**: https://lbmpy.readthedocs.io/
