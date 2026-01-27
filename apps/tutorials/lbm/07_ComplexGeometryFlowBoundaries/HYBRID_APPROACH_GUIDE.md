# Hybrid Approach: Lambda-Based Mesh Geometry Boundaries

## Overview

This implementation creates a **hybrid approach** combining:
- **FlowAroundSphere's lambda-based boundary identification** (flexible, clear logic)
- **04_LBComplexGeometry's mesh-based geometry** (file-based, reusable)

## What Changed from Original 07_ComplexGeometryFlowBoundaries.cpp

### 1. **Added Lambda Functions for Boundary Detection**

```cpp
// Helper to check if cell is inside mesh
auto isCellInsideMesh = [&](const Cell& cell, IBlock* block) -> bool {
   Vector3<real_t> cellCenter = blocks->getBlockLocalCellCenter(*block, cell);
   real_t distance = distanceOctree->sqSignedDistance(cellCenter);
   return distance < real_c(0); // negative = inside
};

// Identify different boundary types
auto inflowLinks = [&](const Cell& cell, IBlock* block) -> bool { ... };
auto outflowLinks = [&](const Cell& cell, IBlock* block) -> bool { ... };
auto sideWallLinks = [&](const Cell& cell, IBlock* block) -> bool { ... };
```

### 2. **Removed Color-Based Boundary Mapping**

**Before:**
```cpp
mesh::ColorToBoundaryMapper<mesh::TriangleMesh> colorToBoundaryMapper(...);
colorToBoundaryMapper.set(mesh::TriangleMesh::Color(255, 255, 255), ...);
auto boundaryLocations = colorToBoundaryMapper.addBoundaryInfoToMesh(*mesh);
```

**After:**
```cpp
// Direct distance-based detection - no colors needed
if (isCellInsideMesh(cell, &block)) {
   boundaryHandling->forceBoundary(BHFactory::getNoSlipBoundaryUID(), cell);
}
```

### 3. **Added Communication Typedefs**

```cpp
using CommScheme = blockforest::communication::UniformBufferedScheme<LbStencil>;
using PdfsPackInfo = field::communication::StencilRestrictedPackInfo<PdfField_T, LbStencil>;
```

These prepare the code for potential code-generation usage.

### 4. **Simplified Mesh Processing**

- No need for `vertexToFaceColor()` function
- No need for vertex color requests
- Direct distance octree usage

## Consequences in Different Parts

### A. **Includes Section**
- **Added:** `stencil/all.h`, communication headers
- **Kept:** All mesh processing headers
- **Added (commented):** Space for code-generation includes

### B. **Type Definitions**
- **Added:** `ScalarField_T`, `VectorField_T` for future code-gen compatibility
- **Added:** `LbStencil`, `CommScheme`, `PdfsPackInfo`

### C. **Field Initialization**
- Currently still uses `lbm::addPdfFieldToStorage`
- **Future:** Can switch to separate `rho`, `u` fields + PDF initialization (like FlowAroundSphere)

### D. **Boundary Setup**
- **More explicit:** Lambda functions clearly show what each boundary does
- **More flexible:** Easy to add new boundary types or modify detection logic
- **Mesh-agnostic:** Works with any mesh file without requiring color setup

### E. **Timeloop**
- Currently uses traditional boundary handling
- **Future:** Can switch to direct boundary sweeps with code-gen factories

## How to Extend to Full Code-Generation (Like FlowAroundSphere)

### Step 1: Create Python Code Generation Script

Create `ComplexGeometryFlowBoundaries.py`:

```python
import lbmpy
from lbmpy import LBMConfig, LBMOptimisation, LBStencil
from pystencils_walberla import CodeGeneration, generate_sweep

# Define lattice configuration
lbm_config = LBMConfig(
    stencil=LBStencil.D3Q19,
    method='srt',
    relaxation_rate=omega,  # Will be parameter
    compressible=True
)

# Generate LBM kernels
generate_sweep(ctx, 'LBM', lbm_config)

# Generate boundary conditions
from lbmpy.boundaries import NoSlip, UBB, SimpleExtrapolationOutflow

ctx.generate_boundary('NoSlip', NoSlip())
ctx.generate_boundary('UBB', UBB(velocity))
ctx.generate_boundary('Outflow', SimpleExtrapolationOutflow())
```

### Step 2: Run Code Generation

```bash
python ComplexGeometryFlowBoundaries.py
# Generates: gen/ComplexGeometryFlowBoundaries.hpp
#            gen/ComplexGeometryFlowBoundaries.cpp
```

### Step 3: Modify C++ to Use Generated Code

**Change field initialization:**
```cpp
// Use separate fields
BlockDataID pdfFieldId = field::addToStorage<PdfField_T>(blocks, "pdfs", real_c(0.0), field::fzyx, 1);
BlockDataID rhoId = field::addToStorage<ScalarField_T>(blocks, "rho", real_c(1.0), field::fzyx, 0);
BlockDataID uId = field::addToStorage<VectorField_T>(blocks, "u", real_c(0.0), field::fzyx, 0);
```

**Replace boundary handling:**
```cpp
// Instead of DefaultBoundaryHandlingFactory
auto noSlip = gen::NoSlipFactory{blocks, pdfFieldId}.selectLinks([&](auto link) {
    Cell cell = link.cell();
    return isCellInsideMesh(cell, link.block());
});

auto inflow = gen::UBBFactory{blocks, pdfFieldId, inflowVelocity}.selectLinks([&](auto link) {
    return inflowLinks(link.cell(), link.block());
});

auto outflow = gen::OutflowFactory{blocks, pdfFieldId}.selectLinks([&](auto link) {
    return outflowLinks(link.cell(), link.block());
});
```

**Change timeloop:**
```cpp
auto streamCollide = std::make_shared<gen::LBM::StreamCollide>(pdfFieldId, rhoId, uId, omega);

loop.add() << Sweep(makeSharedSweep(streamCollide)) << AfterFunction(comm);
loop.add() << Sweep(noSlip);
loop.add() << Sweep(inflow);
loop.add() << Sweep(outflow);
```

## Advantages of This Hybrid Approach

### 1. **Flexibility**
- Works with **any mesh file** (STL, OBJ, PLY, etc.)
- No need to color-code mesh vertices
- Easy to swap geometries without code changes

### 2. **Clarity**
- **Lambda functions** make boundary logic explicit
- Easy to understand what each boundary does
- Easy to debug boundary detection

### 3. **Extensibility**
- Easy to add new boundary types
- Can customize detection criteria per boundary
- Smooth path to code-generation if needed

### 4. **Performance**
- Distance octree is efficient for complex geometries
- No vertex color processing overhead
- Ready for code-gen optimization

### 5. **Reusability**
- Same code works for different geometries
- Just change mesh file in config
- No code modification needed for new shapes

## Configuration File Example

```json
{
  "DomainSetup": {
    "meshFile": "path/to/your/geometry.stl",
    "dx": 0.01,
    "cellsPerBlock": [32, 32, 32],
    "domainScaling": [1, 1, 1],
    "periodic": [false, false, false]
  },
  
  "BoundaryConditions": {
    "inflowVelocityX": 0.1,
    "inflowVelocityY": 0.0,
    "inflowVelocityZ": 0.0,
    "outflowPressure": 1.0,
    
    "// Domain boundaries": "Set via geometry::initBoundaryHandling",
    "Border": {
      "direction": "W",
      "walldistance": -1,
      "flag": "UBB"
    }
  }
}
```

## Testing Different Geometries

This hybrid approach makes it trivial to test different geometries:

```bash
# Flow around sphere
./07_ComplexGeometryFlowBoundaries sphere.stl

# Flow around cylinder
./07_ComplexGeometryFlowBoundaries cylinder.stl

# Flow around airfoil
./07_ComplexGeometryFlowBoundaries NACA0012.stl

# Flow around building
./07_ComplexGeometryFlowBoundaries building.stl
```

No code changes needed - just swap the mesh file!

## Comparison Matrix

| Feature | 04_LBComplexGeometry | FlowAroundSphere | This Hybrid |
|---------|---------------------|------------------|-------------|
| **Geometry Source** | Mesh file | Analytical | **Mesh file** |
| **Boundary Logic** | Color mapping | Lambdas | **Lambdas** |
| **Reusability** | High | Low | **High** |
| **Clarity** | Medium | High | **High** |
| **Flexibility** | High | Low | **High** |
| **Code-gen Ready** | No | Yes | **Yes** |
| **Complexity** | Medium | Low | **Medium** |

## Future Enhancements

1. **Multi-material meshes**: Extend lambdas to detect different materials
2. **Moving boundaries**: Add time-dependent lambda logic
3. **Adaptive boundaries**: Change boundary types based on flow conditions
4. **Parallel efficiency**: Optimize distance queries for large meshes

## Conclusion

This hybrid approach gives you:
- ✅ **File-based flexibility** of mesh geometries
- ✅ **Lambda-based clarity** of boundary logic  
- ✅ **Code-gen readiness** for performance
- ✅ **Reusability** across different geometries

You get the best of both worlds!
