#!/usr/bin/env python3
"""
Code generation script for Complex Geometry Flow with Cylinder Obstacles.

This script generates optimized LBM boundary condition implementations using lbmpy
and pystencils for use with waLBerla.

Boundary Conditions:
- Inlet (West): Uniform velocity U in x-direction (UBB - Velocity Bounce Back)
- Outlet (East): Neumann BC (zero normal gradient), pressure = 0 (SimpleExtrapolationOutflow)
- Top/Bottom (North/South): Slip boundary condition
- Lateral (Front/Back): Periodic (handled in config, not here)
- Obstacle (Mesh): Non-slip (NoSlip)

Usage:
    python ComplexGeometryFlowBoundaries.py

Requirements:
    pip install lbmpy pystencils walberla-codegen
"""

import os
from pathlib import Path

# Try to import walberla codegen tools
try:
    from pystencils_walberla import CodeGeneration
    from lbmpy.creationfunctions import LBMConfig, Method, create_lb_method, LBStencil
    from lbmpy.boundaries import NoSlip, FreeSlip, UBB, SimpleExtrapolationOutflow
    from lbmpy_walberla import generate_boundary
    HAS_CODEGEN = True
except ImportError:
    HAS_CODEGEN = False
    print("WARNING: lbmpy/pystencils_walberla not installed or not on PYTHONPATH.")
    print("Ensure lbmpy, pystencils are installed and export PYTHONPATH to walberla/python")


def generate_boundaries():
    """Generate boundary condition code for the cylinder flow simulation."""
    
    if not HAS_CODEGEN:
        print("Cannot proceed without lbmpy. Please install it first.")
        return
    
    # Get the script directory
    script_dir = Path(__file__).parent
    
    # Create code generation context
    codegen = CodeGeneration(
        target='cpu',
        cpu_openmp=False,
        cuda=False,
    )

    # Configure LBM parameters
    lbm_config = LBMConfig(
        stencil=LBStencil('D3Q19'),
        method=Method.SRT,
        force_field=False,
        equilibrium_order=2,
        compressible=True,
        maxwellian_moments=False
    )

    lb_method = create_lb_method(lbm_config)

    print("Generating LBM kernels and boundary conditions...")
    print(f"Stencil: {lbm_config.stencil.name}")
    print(f"Method: {lbm_config.method.name}")
    print(f"Target: CPU")

    print("\nConfiguring boundaries:")

    boundaries = [
        ("NoSlip", NoSlip()),
        ("UBB", UBB(velocity=(lambda: None, 0, 0))),
        ("Outflow", SimpleExtrapolationOutflow(second_order=True)),
        ("FreeSlip", FreeSlip()),
    ]

    for name, bc in boundaries:
        print(f"  - {name}")
        generate_boundary(
            codegen,
            class_name=name,
            boundary_object=bc,
            lb_method=lb_method,
            streaming_pattern='pull',
        )

    print("\nGenerating code files...")
    codegen.generate()

    print(f"\n✓ Code generation complete!")
    print(f"Generated files in: {codegen.output_folder}")
    print("\nGenerated boundary conditions:")
    print("  - gen::NoSlip")
    print("  - gen::UBB")
    print("  - gen::Outflow")
    print("  - gen::FreeSlip")
    print("\nNext steps:")
    print("1. Include generated header: #include \"gen/ComplexGeometryFlowBoundaries.hpp\"")
    print("2. Use boundary factories in C++ code with lambda functions")
    print("3. Compile with: cmake && make")


def generate_advanced():
    """
    Alternative: Generate with more advanced features.
    Uncomment if you want LBM stream-collide kernels too.
    """
    if not HAS_CODEGEN:
        return
    
    from lbmpy.lbmpy_walberla import generate_lb_pack_info
    
    print("\nGenerating advanced features...")
    # This would generate optimized LBM kernels
    # Uncomment when ready for performance optimization


if __name__ == '__main__':
    print("=" * 70)
    print("Complex Geometry Flow - Boundary Condition Code Generation")
    print("Geometry: Cylinder (1_M_Cylinder.obj)")
    print("=" * 70)
    print()
    
    try:
        generate_boundaries()
        print("\n" + "=" * 70)
        print("SUCCESS! Ready to use generated code in C++")
        print("=" * 70)
    except Exception as e:
        print(f"\nERROR during code generation: {e}")
        print("\nTroubleshooting:")
        print("1. Ensure lbmpy is installed: pip install lbmpy")
        print("2. Check Python version (3.7+)")
        print("3. Verify pystencils_walberla is installed")
        raise
