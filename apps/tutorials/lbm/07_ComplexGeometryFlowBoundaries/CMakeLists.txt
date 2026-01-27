waLBerla_link_files_to_builddir( *.prm )

add_executable ( 07_ComplexGeometryFlowBoundaries 07_ComplexGeometryFlowBoundaries.cpp )
target_link_libraries( 07_ComplexGeometryFlowBoundaries walberla::blockforest walberla::boundary walberla::core 
                       walberla::field walberla::lbm walberla::mesh walberla::stencil walberla::timeloop 
                       walberla::vtk walberla::geometry )
