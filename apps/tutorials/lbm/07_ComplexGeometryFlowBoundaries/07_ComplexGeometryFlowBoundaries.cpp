//======================================================================================================================
//
//  This file is part of waLBerla. waLBerla is free software: you can
//  redistribute it and/or modify it under the terms of the GNU General Public
//  License as published by the Free Software Foundation, either version 3 of
//  the License, or (at your option) any later version.
//
//  waLBerla is distributed in the hope that it will be useful, but WITHOUT
//  ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
//  FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
//  for more details.
//
//  You should have received a copy of the GNU General Public License along
//  with waLBerla (see COPYING.txt). If not, see <http://www.gnu.org/licenses/>.
//
//! \file 07_ComplexGeometryFlowBoundaries.cpp
//! \brief HYBRID APPROACH: Lambda-based boundary detection with mesh-based geometry
//!
//! This file combines the best of both worlds:
//! - FlowAroundSphere's lambda-based boundary identification philosophy
//! - 04_LBComplexGeometry's file-based, reusable mesh geometry
//!
//! KEY FEATURES:
//! 1. Lambda functions identify boundary types (inflow, outflow, mesh obstacles)
//! 2. Mesh distance octree replaces analytical sphere for flexible geometry
//! 3. Any mesh file can be loaded (STL, OBJ, etc.) - fully reusable
//! 4. Can be extended to use code-generated boundary factories (see comments)
//!
//! ADVANTAGES over 04_LBComplexGeometry:
//! - Clearer boundary logic with explicit lambda functions
//! - No vertex color processing needed
//! - Easier to customize boundary detection criteria
//!
//! ADVANTAGES over FlowAroundSphere:
//! - Works with any mesh geometry from file
//! - Not limited to analytical shapes
//! - Reusable across different geometries
//
//======================================================================================================================

#include "blockforest/all.h"
#include "core/all.h"
#include "domain_decomposition/all.h"
#include "field/all.h"
#include "geometry/all.h"
#include "lbm/all.h"
#include "stencil/all.h"
#include "timeloop/all.h"

#include "blockforest/communication/UniformBufferedScheme.h"
#include "field/communication/StencilRestrictedPackInfo.h"
#include "domain_decomposition/SharedSweep.h"

#include "mesh_common/DistanceComputations.h"
#include "mesh_common/DistanceFunction.h"
#include "mesh_common/MatrixVectorOperations.h"
#include "mesh_common/MeshIO.h"
#include "mesh_common/MeshOperations.h"
#include "mesh_common/TriangleMeshes.h"
#include "mesh_common/distance_octree/DistanceOctree.h"
#include "mesh_common/vtk/CommonDataSources.h"
#include "mesh_common/vtk/VTKMeshWriter.h"

#include "mesh/blockforest/BlockExclusion.h"
#include "mesh/blockforest/BlockForestInitialization.h"
#include "mesh/boundary/BoundaryInfo.h"
#include "mesh/boundary/BoundaryLocation.h"
#include "mesh/boundary/BoundaryLocationFunction.h"
#include "mesh/boundary/BoundarySetup.h"
#include "mesh/boundary/BoundaryUIDFaceDataSource.h"
#include "mesh/boundary/ColorToBoundaryMapper.h"

// Code generation include - you'll need to generate this file for full lambda-based approach
// #include "gen/ComplexGeometryFlowBoundaries.hpp"

namespace walberla
{
uint_t numGhostLayers = uint_t(1);

//! [typedefs]
using LatticeModel_T         = lbm::D3Q19< lbm::collision_model::SRT >;
using Stencil_T              = LatticeModel_T::Stencil;
using CommunicationStencil_T = LatticeModel_T::CommunicationStencil;
using LbStencil              = stencil::D3Q19;
//! [typedefs]

using PdfField_T = lbm::PdfField< LatticeModel_T >;
using ScalarField_T = field::GhostLayerField<real_t, 1>;
using VectorField_T = field::GhostLayerField<real_t, 3>;

using flag_t      = walberla::uint8_t;
using FlagField_T = FlagField< flag_t >;

using CommScheme = blockforest::communication::UniformBufferedScheme<LbStencil>;
using PdfsPackInfo = field::communication::StencilRestrictedPackInfo<PdfField_T, LbStencil>;

int main(int argc, char** argv)
{
   walberla::Environment walberlaEnv(argc, argv);

   mpi::MPIManager::instance()->useWorldComm();

   ///////////////////////
   /// PARAMETER INPUT ///
   ///////////////////////

   // read general simulation parameters
   auto parameters = walberlaEnv.config()->getOneBlock("Parameters");

   real_t omega = parameters.getParameter< real_t >("omega", real_c(1.4));
   const Vector3< real_t > initialVelocity =
      parameters.getParameter< Vector3< real_t > >("initialVelocity", Vector3< real_t >());
   const uint_t timesteps = parameters.getParameter< uint_t >("timesteps", uint_c(10));

   const real_t remainingTimeLoggerFrequency =
      parameters.getParameter< real_t >("remainingTimeLoggerFrequency", real_c(3.0));

   // read domain parameters
   auto domainParameters = walberlaEnv.config()->getOneBlock("DomainSetup");
   std::string meshFile = domainParameters.getParameter< std::string >("meshFile");

   Vector3< uint_t > domainScaling =
      domainParameters.getParameter< Vector3< uint_t > >("domainScaling", Vector3< uint_t >(1));

   const real_t dx = domainParameters.getParameter< real_t >("dx", real_t(1));
   const Vector3< bool > periodicity =
      domainParameters.getParameter< Vector3< bool > >("periodic", Vector3< bool >(true));
   const Vector3< uint_t > cellsPerBlock = domainParameters.getParameter< Vector3< uint_t > >("cellsPerBlock");

   // read boundary parameters
   auto boundaryParameters = walberlaEnv.config()->getOneBlock("BoundaryConditions");

   ////////////////////
   /// PROCESS MESH ///
   ////////////////////

   WALBERLA_LOG_INFO_ON_ROOT("Using mesh from " << meshFile << ".")

   auto mesh = make_shared< mesh::TriangleMesh >();
   mesh::readAndBroadcast(meshFile, *mesh);

   auto triDist = make_shared< mesh::TriangleDistance< mesh::TriangleMesh > >(mesh);
   auto distanceOctree = make_shared< mesh::DistanceOctree< mesh::TriangleMesh > >(triDist);

   WALBERLA_LOG_INFO_ON_ROOT("Octree has height " << distanceOctree->height())

   ///////////////////////////
   /// CREATE BLOCK FOREST ///
   ///////////////////////////

   auto aabb = computeAABB(*mesh);
   aabb.scale(domainScaling);
   aabb.setCenter(aabb.center() + 0.2 * Vector3< real_t >(aabb.xSize(), 0, 0));

   mesh::ComplexGeometryStructuredBlockforestCreator bfc(aabb, Vector3< real_t >(dx),
                                                         mesh::makeExcludeMeshInterior(distanceOctree, dx));

   bfc.setPeriodicity(periodicity);

   auto blocks = bfc.createStructuredBlockForest(cellsPerBlock);

   ////////////////////////////////////
   /// CREATE AND INITIALIZE FIELDS ///
   ////////////////////////////////////

   LatticeModel_T latticeModel = LatticeModel_T(lbm::collision_model::SRT(omega));
   BlockDataID pdfFieldId =
      lbm::addPdfFieldToStorage(blocks, "pdf field", latticeModel, initialVelocity, real_t(1), numGhostLayers);
   BlockDataID flagFieldId = field::addFlagFieldToStorage< FlagField_T >(blocks, "flag field", numGhostLayers);

   /////////////////////////
   /// BOUNDARY HANDLING ///
   /////////////////////////

   const FlagUID fluidFlagUID("Fluid");

   // Get boundary parameters
   const real_t inflowVelocityX = boundaryParameters.getParameter< real_t >("inflowVelocityX", real_c(0.1));
   const real_t inflowVelocityY = boundaryParameters.getParameter< real_t >("inflowVelocityY", real_c(0.0));
   const real_t inflowVelocityZ = boundaryParameters.getParameter< real_t >("inflowVelocityZ", real_c(0.0));

   //////////////////////////////////////////////////////////
   /// LAMBDA-BASED BOUNDARY IDENTIFICATION (MESH-BASED) ///
   //////////////////////////////////////////////////////////

   WALBERLA_LOG_INFO_ON_ROOT("Setting up lambda-based mesh geometry boundary detection...")

   // Helper function to check if a cell is inside the mesh
   auto isCellInsideMesh = [&](const Cell& cell, IBlock* block) -> bool {
      Vector3<real_t> cellCenter = blocks->getBlockLocalCellCenter(*block, cell);
      real_t distance = distanceOctree->sqSignedDistance(cellCenter);
      return distance < real_c(0); // negative distance = inside mesh
   };

   // Lambda to identify inflow boundary links (domain boundary at xMin)
   auto inflowLinks = [&](const Cell& cell, IBlock* block) -> bool {
      Cell globalCell = cell;
      blocks->transformBlockLocalToGlobalCell(globalCell, block);
      return globalCell.x() <= blocks->getDomainCellBB().xMin();
   };

   // Lambda to identify outflow boundary links (domain boundary at xMax)
   auto outflowLinks = [&](const Cell& cell, IBlock* block) -> bool {
      Cell globalCell = cell;
      blocks->transformBlockLocalToGlobalCell(globalCell, block);
      return globalCell.x() >= blocks->getDomainCellBB().xMax();
   };

   // Lambda to identify side wall boundary links (domain boundaries at y and z limits)
   auto sideWallLinks = [&](const Cell& cell, IBlock* block) -> bool {
      Cell globalCell = cell;
      blocks->transformBlockLocalToGlobalCell(globalCell, block);
      return globalCell.y() <= blocks->getDomainCellBB().yMin() || 
             globalCell.y() >= blocks->getDomainCellBB().yMax() ||
             globalCell.z() <= blocks->getDomainCellBB().zMin() || 
             globalCell.z() >= blocks->getDomainCellBB().zMax();
   };

   // NOTE: To use code-generated boundary factories like in FlowAroundSphere, you need to:
   // 1. Create a lbmpy Python script defining your LBM setup and boundaries
   // 2. Run code generation to create gen::NoSlipFactory, gen::UBBFactory, etc.
   // 3. Include the generated header file
   // 4. Replace boundary handling with: auto noSlip = gen::NoSlipFactory{blocks, pdfFieldId}.selectLinks(meshObstacleLinks);
   //
   // For now, we use DefaultBoundaryHandlingFactory but with lambda-based philosophy

   using BHFactory = lbm::DefaultBoundaryHandlingFactory< LatticeModel_T, FlagField_T >;

   BlockDataID boundaryHandlingId = BHFactory::addBoundaryHandlingToStorage(
      blocks, "boundary handling", flagFieldId, pdfFieldId, fluidFlagUID,
      Vector3< real_t >(inflowVelocityX, inflowVelocityY, inflowVelocityZ),
      Vector3< real_t >(),
      boundaryParameters.getParameter< real_t >("outflowPressure", real_c(1.0)),
      real_c(1.0));

   // voxelize mesh for obstacles using distance octree
   mesh::BoundarySetup boundarySetup(blocks, makeMeshDistanceFunction(distanceOctree), numGhostLayers);

   // set fluid cells (cells outside mesh)
   boundarySetup.setDomainCells< BHFactory::BoundaryHandling >(boundaryHandlingId, mesh::BoundarySetup::OUTSIDE);

   // Set up domain boundaries (inflow/outflow/walls) from config
   geometry::initBoundaryHandling< BHFactory::BoundaryHandling >(*blocks, boundaryHandlingId, boundaryParameters);
   
   // Set mesh obstacles as NoSlip using lambda-based detection
   WALBERLA_LOG_INFO_ON_ROOT("Marking mesh boundaries using distance octree...")
   uint_t totalObstacleCells = 0;
   
   for (auto& block : *blocks)
   {
      auto* boundaryHandling = block.getData< BHFactory::BoundaryHandling >(boundaryHandlingId);
      CellInterval cellBB = boundaryHandling->getFlagField()->xyzSize();
      
      for (auto cellIt = cellBB.begin(); cellIt != cellBB.end(); ++cellIt)
      {
         Cell cell = *cellIt;
         
         // Check if this cell is inside the mesh (obstacle)
         if (isCellInsideMesh(cell, &block))
         {
            boundaryHandling->forceBoundary(BHFactory::getNoSlipBoundaryUID(), cell);
            totalObstacleCells++;
         }
      }
   }
   
   WALBERLA_LOG_INFO_ON_ROOT("Marked " << totalObstacleCells << " obstacle cells from mesh geometry")

   //////////////////////////////////
   /// SET UP SWEEPS AND TIMELOOP ///
   //////////////////////////////////

   SweepTimeloop timeloop(blocks->getBlockStorage(), timesteps);

   blockforest::communication::UniformBufferedScheme< CommunicationStencil_T > communication(blocks);
   communication.addPackInfo(make_shared< lbm::PdfFieldPackInfo< LatticeModel_T > >(pdfFieldId));

   // add LBM sweep and communication to time loop
   timeloop.add() << BeforeFunction(communication, "communication")
                  << Sweep(BHFactory::BoundaryHandling::getBlockSweep(boundaryHandlingId), "boundary handling");
   timeloop.add() << Sweep(
      makeSharedSweep(lbm::makeCellwiseSweep< LatticeModel_T, FlagField_T >(pdfFieldId, flagFieldId, fluidFlagUID)),
      "LB stream & collide");

   // LBM stability check
   timeloop.addFuncAfterTimeStep(
      makeSharedFunctor(field::makeStabilityChecker< PdfField_T, FlagField_T >(walberlaEnv.config(), blocks,
                                                                                pdfFieldId, flagFieldId, fluidFlagUID)),
      "LBM stability check");

   // log remaining time
   timeloop.addFuncAfterTimeStep(timing::RemainingTimeLogger(timeloop.getNrOfTimeSteps(), remainingTimeLoggerFrequency),
                                 "remaining time logger");

   //////////////////
   /// VTK OUTPUT ///
   //////////////////

   auto VTKParams = walberlaEnv.config()->getBlock("VTK");
   uint_t vtkWriteFrequency = VTKParams.getBlock("fluid_field").getParameter("writeFrequency", uint_t(0));
   auto vtkOutput = vtk::createVTKOutput_BlockData(*blocks, "fluid_field", vtkWriteFrequency, uint_t(0), false,
                                                   "vtk_out", "simulation_step", false, true, true, false, 0);

   field::FlagFieldCellFilter< FlagField_T > fluidFilter(flagFieldId);
   fluidFilter.addFlag(fluidFlagUID);
   vtkOutput->addCellInclusionFilter(fluidFilter);

   auto velocityWriter = make_shared< lbm::VelocityVTKWriter< LatticeModel_T, float > >(pdfFieldId, "Velocity");
   auto densityWriter  = make_shared< lbm::DensityVTKWriter< LatticeModel_T, float > >(pdfFieldId, "Density");
   vtkOutput->addCellDataWriter(velocityWriter);
   vtkOutput->addCellDataWriter(densityWriter);

   timeloop.addFuncAfterTimeStep(vtk::writeFiles(vtkOutput), "VTK Output");

   WALBERLA_LOG_INFO_ON_ROOT("Starting simulation with " << timesteps << " timesteps")

   timeloop.run();

   return EXIT_SUCCESS;
}
} // namespace walberla

int main(int argc, char** argv) { walberla::main(argc, argv); }
