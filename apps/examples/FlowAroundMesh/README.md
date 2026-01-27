# FlowAroundMesh Example

This is a waLBerla LBM simulation example demonstrating flow around mesh-based geometries. It's similar to `FlowAroundSphere` but uses a cylindrical mesh geometry instead of a primitive sphere.

## Overview

The application simulates incompressible flow around a cylinder using the Lattice Boltzmann Method (LBM) with:
- **D3Q19 Stencil**: 19-velocity lattice Boltzmann stencil
- **Cumulant Collision Model**: Advanced collision operator
- **Boundary Conditions**: 
  - No-slip boundary condition on cylinder and domain walls
  - UBB (Uniform Bounce-Back) inflow condition
  - Fixed density outflow condition

## Files

- `FlowAroundMeshExample.cpp`: Main C++ simulation code
- `FlowAroundMeshExample.py`: Code generator for boundary condition kernels (pystencils/sweepgen)
- `FlowAroundMeshExample.prm`: Configuration file with simulation parameters
- `CMakeLists.txt`: Build configuration
- `1M_Cylinder.obj`: Mesh file representing the cylindrical obstacle

## Building

The application is built as part of the waLBerla library. Ensure SWEEPGEN is enabled in your waLBerla CMake configuration:

```bash
cd /home/yanlab/walberla/walberla/build/debug
cmake /home/yanlab/walberla/walberla -DWALBERLA_ENABLE_SWEEPGEN=ON
cmake --build . --target FlowAroundMeshExample --parallel 4
```

## Configuration

Edit `FlowAroundMeshExample.prm` to customize the simulation:

### Domain Setup

```
DomainSetup
{
    blocks < 1, 1, 1 >;              # Number of blocks in each direction
    cellsPerBlock < 100, 50, 50 >;   # Cells per block
    periodic < 0, 0, 0 >;             # Non-periodic boundaries
}
```

### Simulation Parameters

```
Parameters
{
    re              100000;           # Reynolds number
    u_max           0.1;              # Maximum inflow velocity (in lattice units)
    timesteps       5001;             # Number of time steps to simulate
    
    // Mesh/Cylinder geometry parameters
    meshFile        1M_Cylinder.obj;  # Path to mesh file (OBJ format)
    meshScale       0.05;             # Scaling factor for cylinder radius
    meshCenterX     0.35;             # Normalized X position (0-1, relative to domain)
    meshCenterY     0.5;              # Normalized Y position (0-1)
    meshCenterZ     0.5;              # Normalized Z position (0-1)
}
```

### Output Settings

```
Output
{
    vtkWriteFrequency   500;          # Write VTK output every N timesteps
}
```

## Running the Simulation

```bash
cd /home/yanlab/walberla/walberla/build/debug/apps/examples/FlowAroundMesh
./FlowAroundMeshExample FlowAroundMeshExample.prm
```

Output files will be generated in the `vtk_out/` directory in VTK format for visualization with ParaView or VisIt.

## Physics Parameters

The Reynolds number is defined as:
$$Re = \frac{\rho \cdot u \cdot D}{\mu}$$

Where:
- `u` = reference velocity (u_max)
- `D` = reference length (10% of domain size in X)
- `\mu` = kinematic viscosity (computed from Re)

The relaxation parameter `omega` is computed from the viscosity:
```cpp
real_t omega = lbm::collision_model::omegaFromViscosity(viscosity);
```

## Mesh Geometry

The application currently uses a **cylinder geometry** with parameters from the mesh file reference. The cylinder:
- Is positioned at `(meshCenterX, meshCenterY, meshCenterZ) * domain_size`
- Has radius = `meshScale`
- Extends vertically (Y-direction) across the entire domain
- Has no-slip boundary condition on its surface

To use different mesh geometries, modify the `meshGeometry` creation in the C++ code or extend the implementation to load actual triangle mesh data for more complex shapes.

## Performance Notes

- **Typical runtime**: ~5 minutes for 5000 timesteps on a single CPU
- **Memory usage**: ~100-200 MB
- **VTK output**: Generated at intervals specified by `vtkWriteFrequency`

## Visualization

To visualize the results:

1. Open ParaView
2. File → Open → Select VTK files in `vtk_out/` directory
3. Apply filters for velocity magnitude and density visualization

## Customization

To modify the geometry:

1. **Change cylinder parameters**: Edit `meshScale`, `meshCenterX/Y/Z` in the prm file
2. **Use different mesh files**: Update `meshFile` parameter (OBJ, POV, OFF formats supported)
3. **Adjust mesh positioning**: Modify the parameter values in `FlowAroundMeshExample.prm`

## References

- waLBerla documentation: https://i10git.cs.fau.de/walberla/walberla/-/wikis/home
- LBM theory and implementation details in waLBerla source code
