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
//! \file 09_LBComplexGeometryHybrid.cpp
//! \author Hybrid boundary handling: Traditional mesh boundaries + Generated domain boundaries
//! \brief Combines mesh-based obstacle boundaries (from 04) with generated inflow/outflow boundaries (from 08)
//
//======================================================================================================================

#include "blockforest/all.h"
#include "core/all.h"
#include "domain_decomposition/all.h"
#include "field/all.h"
#include "geometry/all.h"
#include "lbm/all.h"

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

#include "blockforest/communication/UniformBufferedScheme.h"
#include "field/communication/StencilRestrictedPackInfo.h"
#include "domain_decomposition/SharedSweep.h"

#include "timeloop/all.h"

#include "gen/09_LBComplexGeometryHybrid.hpp"

namespace walberla
{
uint_t numGhostLayers = uint_t(1);

using LatticeModel_T         = lbm::D3Q19< lbm::collision_model::SRT >;
using Stencil_T              = LatticeModel_T::Stencil;
using CommunicationStencil_T = LatticeModel_T::CommunicationStencil;

// Use standard PdfField for compatibility with traditional boundary handling
using PdfField_T = lbm::PdfField< LatticeModel_T >;

using flag_t      = walberla::uint8_t;
using FlagField_T = FlagField< flag_t >;

template< typename MeshType >
void vertexToFaceColor(MeshType& mesh, const typename MeshType::Color& defaultColor)
{
   WALBERLA_CHECK(mesh.has_vertex_colors())
   mesh.request_face_colors();

   for (auto faceIt = mesh.faces_begin(); faceIt != mesh.faces_end(); ++faceIt)
   {
      typename MeshType::Color vertexColor;

      bool useVertexColor = true;

      auto vertexIt = mesh.fv_iter(*faceIt);
      WALBERLA_ASSERT(vertexIt.is_valid())

      vertexColor = mesh.color(*vertexIt);

      ++vertexIt;
      while (vertexIt.is_valid() && useVertexColor)
      {
         if (vertexColor != mesh.color(*vertexIt)) useVertexColor = false;
         ++vertexIt;
      }

      mesh.set_color(*faceIt, useVertexColor ? vertexColor : defaultColor);
   }
}

int main(int argc, char** argv)
{
   walberla::Environment walberlaEnv(argc, argv);

   mpi::MPIManager::instance()->useWorldComm();

   ///////////////////////
   /// PARAMETER INPUT ///
   ///////////////////////

   auto parameters = walberlaEnv.config()->getOneBlock("Parameters");

   real_t omega = parameters.getParameter< real_t >("omega", real_c(1.4));
   const Vector3< real_t > initialVelocity =
      parameters.getParameter< Vector3< real_t > >("initialVelocity", Vector3< real_t >());
   const uint_t timesteps = parameters.getParameter< uint_t >("timesteps", uint_c(10));
   const double vel_inflow = parameters.getParameter< double >("vel_inflow", 0.1);

   const real_t remainingTimeLoggerFrequency =
      parameters.getParameter< real_t >("remainingTimeLoggerFrequency", real_c(3.0));

   auto domainParameters = walberlaEnv.config()->getOneBlock("DomainSetup");

   std::string meshFile = domainParameters.getParameter< std::string >("meshFile");

   Vector3< uint_t > domainScaling =
      domainParameters.getParameter< Vector3< uint_t > >("domainScaling", Vector3< uint_t >(1));

   const real_t dx = domainParameters.getParameter< real_t >("dx", real_t(1));
   const Vector3< bool > periodicity =
      domainParameters.getParameter< Vector3< bool > >("periodic", Vector3< bool >(true));
   const Vector3< uint_t > cellsPerBlock = domainParameters.getParameter< Vector3< uint_t > >("cellsPerBlock");

   ////////////////////
   /// PROCESS MESH ///
   ////////////////////

   WALBERLA_LOG_INFO_ON_ROOT("Using mesh from " << meshFile << ".")

   auto mesh = make_shared< mesh::TriangleMesh >();
   mesh->request_vertex_colors();
   mesh::readAndBroadcast(meshFile, *mesh);

   vertexToFaceColor(*mesh, mesh::TriangleMesh::Color(255, 255, 255));

   auto triDist = make_shared< mesh::TriangleDistance< mesh::TriangleMesh > >(mesh);

   auto distanceOctree = make_shared< mesh::DistanceOctree< mesh::TriangleMesh > >(triDist);

   WALBERLA_LOG_INFO_ON_ROOT("Octree has height " << distanceOctree->height())

   WALBERLA_ROOT_SECTION()
   {
      distanceOctree->writeVTKOutput("distanceOctree");
   }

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

   auto domainAABB = blocks->getDomain();
   WALBERLA_LOG_INFO_ON_ROOT("dx " << dx << " domain " << domainAABB)

   // Use standard PdfField for traditional boundary handling compatibility
   LatticeModel_T latticeModel = LatticeModel_T(lbm::collision_model::SRT(omega));
   BlockDataID pdfFieldId =
      lbm::addPdfFieldToStorage(blocks, "pdf field", latticeModel, initialVelocity, real_t(1), numGhostLayers);
   BlockDataID flagFieldId = field::addFlagFieldToStorage< FlagField_T >(blocks, "flag field", numGhostLayers);

   /////////////////////////////////////////////////////////////
   /// TRADITIONAL BOUNDARY HANDLING FOR MESH OBSTACLES ONLY ///
   /////////////////////////////////////////////////////////////

   const FlagUID fluidFlagUID("Fluid");

   auto boundariesConfig = walberlaEnv.config()->getOneBlock("Boundaries");

   using BHFactory = lbm::DefaultBoundaryHandlingFactory< LatticeModel_T, FlagField_T >;

   // Create boundary handling - only mesh obstacles will use this
   BlockDataID boundaryHandlingId = BHFactory::addBoundaryHandlingToStorage(
      blocks, "boundary handling", flagFieldId, pdfFieldId, fluidFlagUID,
      Vector3< real_t >(), // velocity0 - not used for mesh
      Vector3< real_t >(), // velocity1 - not used for mesh
      real_c(1.0),         // pressure0 - not used for mesh
      real_c(1.0));        // pressure1 - not used for mesh

   // Map mesh colors to NoSlip boundary
   mesh::ColorToBoundaryMapper< mesh::TriangleMesh > colorToBoundaryMapper(
      (mesh::BoundaryInfo(BHFactory::getNoSlipBoundaryUID())));
   colorToBoundaryMapper.set(mesh::TriangleMesh::Color(255, 255, 255),
                             mesh::BoundaryInfo(BHFactory::getNoSlipBoundaryUID()));

   auto boundaryLocations = colorToBoundaryMapper.addBoundaryInfoToMesh(*mesh);

   WALBERLA_ROOT_SECTION()
   {
      mesh::VTKMeshWriter< mesh::TriangleMesh > meshWriter(mesh, "meshBoundaries", 1);
      meshWriter.addDataSource(make_shared< mesh::BoundaryUIDFaceDataSource< mesh::TriangleMesh > >(boundaryLocations));
      meshWriter.addDataSource(make_shared< mesh::ColorFaceDataSource< mesh::TriangleMesh > >());
      meshWriter.addDataSource(make_shared< mesh::ColorVertexDataSource< mesh::TriangleMesh > >());
      meshWriter();
   }

   // Voxelize mesh and set up obstacle boundaries
   mesh::BoundarySetup boundarySetup(blocks, makeMeshDistanceFunction(distanceOctree), numGhostLayers);

   // Set fluid cells
   boundarySetup.setDomainCells< BHFactory::BoundaryHandling >(boundaryHandlingId, mesh::BoundarySetup::OUTSIDE);

   // Set up obstacle boundaries from mesh
   boundarySetup.setBoundaries< BHFactory::BoundaryHandling >(
      boundaryHandlingId, makeBoundaryLocationFunction(distanceOctree, boundaryLocations), mesh::BoundarySetup::INSIDE);

   WALBERLA_LOG_INFO_ON_ROOT("Traditional mesh obstacle boundaries set up")

   ////////////////////////////////////////////////////////////
   /// GENERATED BOUNDARY FACTORIES FOR DOMAIN BOUNDARIES   ///
   ////////////////////////////////////////////////////////////

   // Link selectors for domain boundaries (MPI-safe)
   // NOTE: Since mesh is centered and doesn't touch domain boundaries,
   // we skip distance checks for performance (can re-enable if needed)
   auto inflowLinks = [blocks](auto link) -> bool {
      Cell globalWallCell = link.wallCell;
      blocks->transformBlockLocalToGlobalCell(globalWallCell, link.block);
      return globalWallCell.x() <= blocks->getDomainCellBB().xMin();
   };

   auto outflowLinks = [blocks](auto link) -> bool {
      Cell globalWallCell = link.wallCell;
      blocks->transformBlockLocalToGlobalCell(globalWallCell, link.block);
      return globalWallCell.x() >= blocks->getDomainCellBB().xMax();
   };

   auto wallLinks = [blocks](auto link) -> bool {
      Cell globalWallCell = link.wallCell;
      blocks->transformBlockLocalToGlobalCell(globalWallCell, link.block);
      // Only north/south walls (y-direction); z is periodic
      return (globalWallCell.y() <= blocks->getDomainCellBB().yMin() || 
              globalWallCell.y() >= blocks->getDomainCellBB().yMax());
   };

   // Counters for diagnostics (thread-local)
   uint_t inflowCount = 0;
   uint_t outflowCount = 0;
   uint_t wallCount = 0;

   auto inflow = LBComplexHybrid::gen::UBBFactory{blocks, pdfFieldId, vel_inflow}.selectLinks([&inflowLinks, &inflowCount](auto link) {
      bool isInflow = inflowLinks(link);
      if (isInflow) inflowCount++;
      return isInflow;
   });

   auto outflow = LBComplexHybrid::gen::OutflowFactory{blocks, pdfFieldId}.selectLinks([&outflowLinks, &outflowCount](auto link) {
      bool isOutflow = outflowLinks(link);
      if (isOutflow) outflowCount++;
      return isOutflow;
   });

   auto walls = LBComplexHybrid::gen::NoSlipFactory{blocks, pdfFieldId}.selectLinks([&wallLinks, &wallCount](auto link) {
      bool isWall = wallLinks(link);
      if (isWall) wallCount++;
      return isWall;
   });

   // Gather boundary link counts from all MPI processes
   uint_t globalInflowCount = 0, globalOutflowCount = 0, globalWallCount = 0;
   #ifdef WALBERLA_BUILD_WITH_MPI
   mpi::reduceInplace(inflowCount, mpi::SUM);
   mpi::reduceInplace(outflowCount, mpi::SUM);
   mpi::reduceInplace(wallCount, mpi::SUM);
   globalInflowCount = inflowCount;
   globalOutflowCount = outflowCount;
   globalWallCount = wallCount;
   #else
   globalInflowCount = inflowCount;
   globalOutflowCount = outflowCount;
   globalWallCount = wallCount;
   #endif

   WALBERLA_LOG_INFO_ON_ROOT("Generated boundary links selected (total across all processes):");
   WALBERLA_LOG_INFO_ON_ROOT("  Inflow: " << globalInflowCount << " links");
   WALBERLA_LOG_INFO_ON_ROOT("  Outflow: " << globalOutflowCount << " links");
   WALBERLA_LOG_INFO_ON_ROOT("  Walls: " << globalWallCount << " links");

   // Synchronize all processes before starting timeloop
   MPI_Barrier(MPI_COMM_WORLD);

   //////////////////////////////////
   /// SET UP SWEEPS AND TIMELOOP ///
   //////////////////////////////////

   SweepTimeloop timeloop(blocks->getBlockStorage(), timesteps);

   // Communication for PDF field
   blockforest::communication::UniformBufferedScheme< CommunicationStencil_T > communication(blocks);
   communication.addPackInfo(make_shared< lbm::PdfFieldPackInfo< LatticeModel_T > >(pdfFieldId));

   // Timeloop structure (CRITICAL ORDER):
   // 1. Stream & Collide
   // 2. Communication (ghost sync)
   // 3. Traditional mesh boundary handling (applied to cells)
   // 4. Generated domain boundaries (applied to links)

   // 1) stream & collide first
   timeloop.add() << Sweep(
      makeSharedSweep(lbm::makeCellwiseSweep< LatticeModel_T, FlagField_T >(pdfFieldId, flagFieldId, fluidFlagUID)),
      "LB stream & collide");

   // 2) communication and 3) mesh boundaries
   timeloop.add() << BeforeFunction(communication, "communication")
                  << Sweep(BHFactory::BoundaryHandling::getBlockSweep(boundaryHandlingId), "traditional mesh boundaries");

   // 4) generated domain boundaries
   timeloop.add() << Sweep(inflow, "generated inflow boundary");
   timeloop.add() << Sweep(outflow, "generated outflow boundary");
   timeloop.add() << Sweep(walls, "generated wall boundaries");

   // Stability check
   timeloop.addFuncAfterTimeStep(makeSharedFunctor(field::makeStabilityChecker< PdfField_T, FlagField_T >(
                                    walberlaEnv.config(), blocks, pdfFieldId, flagFieldId, fluidFlagUID)),
                                 "LBM stability check");

   timeloop.addFuncAfterTimeStep(timing::RemainingTimeLogger(timeloop.getNrOfTimeSteps(), remainingTimeLoggerFrequency),
                                 "remaining time logger");

   //////////////////
   /// VTK OUTPUT ///
   //////////////////

   auto VTKParams = walberlaEnv.config()->getBlock("VTK");
   uint_t vtkWriteFrequency = VTKParams.getBlock("fluid_field").getParameter("writeFrequency", uint_t(0));
   
   if (vtkWriteFrequency > 0)
   {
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
   }

   WALBERLA_LOG_INFO_ON_ROOT("About to run timeloop with " << timesteps << " steps");
   timeloop.run();
   WALBERLA_LOG_INFO_ON_ROOT("Timeloop completed successfully");

   return EXIT_SUCCESS;
}
} // namespace walberla

int main(int argc, char** argv) { walberla::main(argc, argv); }
