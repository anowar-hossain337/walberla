waLBerla_link_files_to_builddir( *.prm )
waLBerla_link_files_to_builddir( *.png )

add_executable ( 01_BasicLBM 01_BasicLBM.cpp )
target_link_libraries ( 01_BasicLBM walberla::blockforest walberla::core walberla::field walberla::lbm
        walberla::geometry walberla::timeloop )

add_executable ( 02_BasicLBM_ExemplaryExtensions 02_BasicLBM_ExemplaryExtensions.cpp )
target_link_libraries ( 02_BasicLBM_ExemplaryExtensions walberla::blockforest walberla::core walberla::field
        walberla::lbm walberla::geometry walberla::timeloop )

add_executable ( 03_LBLidDrivenCavity 03_LBLidDrivenCavity.cpp )
target_link_libraries ( 03_LBLidDrivenCavity walberla::blockforest walberla::boundary walberla::core walberla::field
        walberla::lbm walberla::stencil walberla::timeloop walberla::vtk )

if ( WALBERLA_BUILD_WITH_OPENMESH )

waLBerla_link_geometry_to_builddir(*.obj)

add_executable ( 04_LBComplexGeometry 04_LBComplexGeometry.cpp )
target_link_libraries( 04_LBComplexGeometry walberla::blockforest walberla::boundary walberla::core walberla::field
        walberla::lbm walberla::mesh walberla::stencil walberla::timeloop walberla::vtk )

add_executable ( 07_LBMeshBoundaryCondition 07_LBMeshBoundaryCondition.cpp )
target_link_libraries( 07_LBMeshBoundaryCondition walberla::blockforest walberla::boundary walberla::core walberla::field
        walberla::lbm walberla::mesh walberla::stencil walberla::timeloop walberla::vtk )

add_subdirectory( 07_ComplexGeometryFlowBoundaries )

if ( WALBERLA_ENABLE_SWEEPGEN )
   add_executable ( 08_LBComplexGeometryBC 08_LBComplexGeometryBC.cpp )
   walberla_generate_sources( 08_LBComplexGeometryBC SCRIPTS 08_LBComplexGeometryBC.py )
   target_link_libraries( 08_LBComplexGeometryBC PRIVATE walberla::blockforest walberla::boundary walberla::core 
           walberla::experimental walberla::field walberla::lbm walberla::mesh walberla::stencil 
           walberla::timeloop walberla::vtk OpenMeshCore OpenMeshTools )
   
   add_executable ( 09_LBComplexGeometryHybrid 09_LBComplexGeometryHybrid.cpp )
   walberla_generate_sources( 09_LBComplexGeometryHybrid SCRIPTS 09_LBComplexGeometryHybrid.py )
   target_link_libraries( 09_LBComplexGeometryHybrid PRIVATE walberla::blockforest walberla::boundary walberla::core 
           walberla::experimental walberla::field walberla::lbm walberla::mesh walberla::stencil 
           walberla::timeloop walberla::vtk OpenMeshCore OpenMeshTools )
endif()

endif()

add_executable ( 05_BackwardFacingStep 05_BackwardFacingStep.cpp )
target_link_libraries ( 05_BackwardFacingStep walberla::blockforest walberla::boundary walberla::core walberla::field
        walberla::lbm walberla::stencil walberla::timeloop walberla::vtk )

add_executable ( 06_LBBoundaryCondition 06_LBBoundaryCondition.cpp )
target_link_libraries ( 06_LBBoundaryCondition walberla::blockforest walberla::boundary walberla::core walberla::field
        walberla::lbm walberla::stencil walberla::timeloop walberla::vtk )