# Application 07: Mesh-Based Geometry with Flexible Boundary Conditions

## Overview

**07_LBMeshBoundaryCondition** combines the capabilities of two existing tutorials:
- **04_LBComplexGeometry.cpp**: Mesh ingestion, voxelization, and distance octree handling
- **06_LBBoundaryCondition.cpp**: Flexible boundary condition selection (wall, inflow, outflow types)

This merged application allows users to simulate LBM flows around complex mesh-defined obstacles while choosing from a rich palette of boundary conditions at domain boundaries.

---

## Files Created

1. **07_LBMeshBoundaryCondition.cpp** (source)
   - ~650 lines of combined code
   - Mesh processing: color allocation, distance octree, voxelization
   - Custom boundary handling functor supporting 12 boundary types
   - Automatic configuration parsing and setup

2. **07_LBMeshBoundaryCondition.prm** (parameter file)
   - **Parameters**: omega, initialVelocity, timesteps, logging frequency
   - **DomainSetup**: meshFile, domainScaling, dx, cellsPerBlock, periodicity
   - **Boundaries**: wallType, inflowType, outflowType, velocities, pressures, period, parser (optional)
   - **StabilityChecker**: frequency and output options
   - **VTK**: fluid_field, flag_field, domain_decomposition output settings

---

## Workflow Implementation

### 1. **Mesh Ingestion**
- Load OBJ mesh file via `mesh::readAndBroadcast()`
- Allocate vertex colors via `mesh->request_vertex_colors()`
- Propagate vertex colors to faces (default white for uncolored meshes)
- Build triangle distance structure and distance octree for signed-distance queries

### 2. **Block Forest Creation**
- Compute mesh AABB and apply optional domain scaling/centering
- Use `ComplexGeometryStructuredBlockforestCreator` with distance octree exclusion
- Create structured blocks respecting periodicity settings

### 3. **Custom Boundary Setup**
- Parse boundary types from config (wallType, inflowType, outflowType)
- Instantiate all 12 boundary types in `BoundaryHandling_T`
- Custom functor `MyBoundaryHandling` sets channel-style boundaries (west/east/south/north)
- Support for:
  - **Wall boundaries**: NoSlip, FreeSlip
  - **Inflow**: SimpleUBB, UBB (parabolic profile), DynamicUBB (time-varying), ParserUBB (expression-based)
  - **Outflow**: SimplePressure, Pressure (spatially-varying), Outlet, SimplePAB

### 4. **Mesh Obstacle Voxelization**
- Color-to-boundary mapping: white mesh faces → NoSlip boundary
- `BoundarySetup` voxelizes mesh interior and marks with obstacle UID
- Channel boundaries are set last to maintain priority over mesh overlaps

### 5. **LBM Simulation**
- Stream & collide sweep with flagged domain cells
- Communication for ghost layers
- TimeTracker for dynamic/parser boundary conditions
- Stability checker and VTK output

---

## Key Features

✓ **Mesh Color Handling**: Automatically allocates vertex colors before reading; defaults to white for uncolored meshes  
✓ **Flexible Boundaries**: Choose any combination of 3 wall × 4 inflow × 4 outflow types  
✓ **Priority System**: Channel boundaries override mesh overlaps  
✓ **Parser Support**: Time-dependent velocity expressions via ParserUBB  
✓ **VTK Verification**: Outputs mesh boundaries, flag field, octree, and domain decomposition  
✓ **Stability Checking**: Built-in divergence detection  
✓ **Periodicity**: Configurable per-axis (useful for 2D/3D hybrid setups)  

---

## Configuration Tips

### Example: Channel Flow Around Cylinder
```
DomainSetup {
	meshFile       1M_Cylinder.obj;
	domainScaling  < 40, 30, 1 >;
	dx             0.025;
	cellsPerBlock  < 16, 16, 1 >;
	periodic       < 0, 0, 1 >;   // periodic in z
}

Boundaries {
	wallType       NoSlip;
	inflowType     SimpleUBB;      // constant velocity inflow
	outflowType    SimplePressure; // fixed pressure outflow
	inflowVelocity < 0.1, 0, 0 >;
	outflowPressure 1.0;
}
```

### Example: Dynamic Inflow
```
Boundaries {
	inflowType     DynamicUBB;
	period         125;            // timesteps per oscillation
	inflowVelocity < 0.1, 0, 0 >;
}
```

### Example: Expression-Based Inflow
```
Boundaries {
	inflowType     ParserUBB;
	period         150;
	Parser {
		x       0.1 * 4 / 80 / 80 * y * (80 - y) * 0.5 * (1 - cos(2 * 3.1415926538 * t / 150));
		y       0;
		z       0;
	}
}
```

---

## Compilation

Ensure waLBerla is built with mesh support. Update **CMakeLists.txt** in tutorials/lbm/ (if needed):

```cmake
waLBerla_executable( NAME 07_LBMeshBoundaryCondition
                     FILES 07_LBMeshBoundaryCondition.cpp
                     DEPENDS blockforest core domain_decomposition field lbm mesh_common mesh timeloop )
```

---

## Validation & Testing

1. **Mesh VTK**: Check `meshBoundaries.vtk` for correct boundary markings
2. **Flag Field**: Inspect `flagField.vtk` to verify channel vs. obstacle boundaries are correctly placed
3. **Distance Octree**: Review `distanceOctree.vtk` for mesh coverage
4. **Velocity/Density**: Monitor `fluid_field_*.vtk` for physical solution stability

---

## Known Limitations & Future Work

- Mesh default boundary is always NoSlip; color-based mapping for multiple obstacle types not yet supported (can be extended via Config block)
- ParserUBB and DynamicUBB tie to y-direction domain height; generalize for arbitrary axis if needed
- No adaptive mesh refinement; single resolution throughout
- Periodicity in mesh direction requires user to ensure continuity across boundaries

---

## References

- **04_LBComplexGeometry**: Mesh handling, voxelization, octree
- **06_LBBoundaryCondition**: Boundary condition types and parameter structure
- **waLBerla Mesh Module**: distance_octree, BoundarySetup, ColorToBoundaryMapper
- **waLBerla LBM Module**: Boundary handling factory, collision models
