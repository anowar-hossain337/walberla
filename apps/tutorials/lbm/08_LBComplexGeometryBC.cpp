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
//! \file 08_LBComplexGeometryBC.cpp
//! \author Generated based on 04_LBComplexGeometry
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

#include "timeloop/all.h"

#include "gen/08_LBComplexGeometryBC.hpp"

namespace walberla
{
uint_t numGhostLayers = uint_t(1);

using LatticeModel_T         = lbm::D3Q19< lbm::collision_model::SRT >;
using Stencil_T              = LatticeModel_T::Stencil;
using CommunicationStencil_T = LatticeModel_T::CommunicationStencil;

using PdfField_T = lbm::PdfField< LatticeModel_T >;

using GenPdfField_T = field::GhostLayerField<double, 19>; // D3Q19 has 19 velocities, matches generated code

using flag_t      = walberla::uint8_t;
using FlagField_T = FlagField< flag_t >;

using ScalarField_T = field::GhostLayerField<double, 1>;
using VectorField_T = field::GhostLayerField<double, 3>;

using CommScheme = blockforest::communication::UniformBufferedScheme<Stencil_T>;
using PdfsPackInfo = field::communication::StencilRestrictedPackInfo<GenPdfField_T, Stencil_T>;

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

   double omega = parameters.getParameter< double >("omega", 1.4);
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

      BlockDataID pdfsId = field::addToStorage<GenPdfField_T>(blocks, "pdfs", real_c(0.0), field::fzyx, numGhostLayers);
   BlockDataID rhoId = field::addToStorage<ScalarField_T>(blocks, "rho", real_c(0.0), field::fzyx, 0);
   BlockDataID uId = field::addToStorage<VectorField_T>(blocks, "u", real_c(0.0), field::fzyx, 0);
   BlockDataID flagFieldId = field::addFlagFieldToStorage< FlagField_T >(blocks, "flag field", numGhostLayers);

   /////////////////////////
   /// BOUNDARY HANDLING ///
   /////////////////////////

   const FlagUID fluidFlagUID("Fluid");

   // Initialize macroscopic fields using generated sweep
   LBComplexBC::gen::IntializeMacroFields initFields{rhoId, uId, vel_inflow};
   LBComplexBC::gen::LBM::InitPdfs lbInit{pdfsId, rhoId, uId};

   for (auto &b : *blocks)
   {
      initFields(&b);
      lbInit(&b);
   }

   // Set up mesh-based obstacle boundaries
   // Note: BoundaryInfo uses boundary::BUID not field::FlagUID
   const boundary::BoundaryUID obstacleUID("ObstacleNoSlip");
   mesh::ColorToBoundaryMapper< mesh::TriangleMesh > colorToBoundaryMapper{
      mesh::BoundaryInfo(obstacleUID)};
   colorToBoundaryMapper.set(mesh::TriangleMesh::Color(255, 255, 255),
                             mesh::BoundaryInfo(obstacleUID));

   auto boundaryLocations = colorToBoundaryMapper.addBoundaryInfoToMesh(*mesh);

   mesh::VTKMeshWriter< mesh::TriangleMesh > meshWriter(mesh, "meshBoundaries", 1);
   meshWriter.addDataSource(make_shared< mesh::BoundaryUIDFaceDataSource< mesh::TriangleMesh > >(boundaryLocations));
   meshWriter.addDataSource(make_shared< mesh::ColorFaceDataSource< mesh::TriangleMesh > >());
   meshWriter.addDataSource(make_shared< mesh::ColorVertexDataSource< mesh::TriangleMesh > >());
   meshWriter();

   // Voxelize mesh for obstacle boundaries
   mesh::BoundarySetup boundarySetup(blocks, makeMeshDistanceFunction(distanceOctree), numGhostLayers);

   // Mark fluid cells using flag field
   for (auto &block : *blocks)
   {
      auto flagField = block.getData< FlagField_T >(flagFieldId);
      auto flag = flagField->registerFlag(fluidFlagUID);
      
      CellInterval cells = flagField->xyzSize();
      for (auto cell : cells)
      {
         flagField->addFlag(cell, flag);
      }
   }

   // Set up generated boundary conditions with link selection
   const real_t meshEps = dx * real_c(0.5);

   auto inflowLinks = [&](auto link) -> bool {
      blocks->transformBlockLocalToGlobalCell(link.wallCell, link.block);
      return link.wallCell.x() < blocks->getDomainCellBB().xMin();
   };

   auto outflowLinks = [&](auto link) -> bool {
      blocks->transformBlockLocalToGlobalCell(link.wallCell, link.block);
      return link.wallCell.x() > blocks->getDomainCellBB().xMax();
   };

   auto northSouthWallLinks = [&](auto link) -> bool {
      blocks->transformBlockLocalToGlobalCell(link.wallCell, link.block);
      return link.wallCell.y() < blocks->getDomainCellBB().yMin() || 
             link.wallCell.y() > blocks->getDomainCellBB().yMax();
   };
   
   auto isNorthSouthWallLinks = [&](auto link) -> bool {
      Cell wallCell = link.wallCell;
      blocks->transformBlockLocalToGlobalCell(wallCell, link.block);
      return wallCell.y() < blocks->getDomainCellBB().yMin() || 
             wallCell.y() > blocks->getDomainCellBB().yMax();
   };

   // Counter for diagnostic logging
   uint_t meshObstacleCount = 0;
   uint_t northSouthWallCount = 0;
   uint_t totalLinksChecked = 0;
   uint_t linksWithSolidInside = 0;
   uint_t linksWithFluidOutside = 0;

   auto meshObstacleLinks = [&](auto link) -> bool {
      blocks->transformBlockLocalToGlobalCell(link.wallCell, link.block);
      blocks->transformBlockLocalToGlobalCell(link.fluidCell, link.block);
      auto cellCenterSolid = blocks->getCellCenter(link.wallCell);
      auto cellCenterFluid = blocks->getCellCenter(link.fluidCell);
      
      real_t dSolid = triDist->signedDistance(mesh::toOpenMesh(cellCenterSolid));
      real_t dFluid = triDist->signedDistance(mesh::toOpenMesh(cellCenterFluid));
      
      totalLinksChecked++;
      if (dSolid < -meshEps) linksWithSolidInside++;
      if (dFluid > meshEps) linksWithFluidOutside++;
      
      // FIXED: Correct logic - solid cell should be INSIDE (negative), fluid cell OUTSIDE (positive)
      bool isObstacle = (dSolid < -meshEps) && (dFluid > meshEps);
      if (isObstacle) meshObstacleCount++;
      
      // Debug output for first few mesh links
      if (totalLinksChecked <= 10 && !isNorthSouthWallLinks(link)) {
         WALBERLA_LOG_INFO_ON_ROOT("Mesh link check: dSolid=" << dSolid << " dFluid=" << dFluid << " meshEps=" << meshEps << " isObstacle=" << isObstacle);
      }
      
      return isObstacle;
   };

   auto noSlip = LBComplexBC::gen::NoSlipFactory{blocks, pdfsId}.selectLinks([&](auto link) {
      bool isNorthSouth = northSouthWallLinks(link);
      if (isNorthSouth) northSouthWallCount++;
      return isNorthSouth || meshObstacleLinks(link);
   });
   
   WALBERLA_LOG_INFO_ON_ROOT("NoSlip boundary links selected: " << northSouthWallCount << " north/south wall links, " << meshObstacleCount << " mesh obstacle links");
   WALBERLA_LOG_INFO_ON_ROOT("Mesh link diagnostics: total checked=" << totalLinksChecked << " solidInside=" << linksWithSolidInside << " fluidOutside=" << linksWithFluidOutside << " epsilon=" << meshEps);

   auto inflow = LBComplexBC::gen::UBBFactory{blocks, pdfsId, vel_inflow}.selectLinks([&](auto link) {
      return inflowLinks(link);
   });
   
   WALBERLA_LOG_INFO_ON_ROOT("Inflow boundary links selected");

   auto outflow = LBComplexBC::gen::OutflowFactory{blocks, pdfsId}.selectLinks([&](auto link) {
      return outflowLinks(link);
   });
   
   WALBERLA_LOG_INFO_ON_ROOT("Outflow boundary links selected");
   //////////////////////////////////

   SweepTimeloop timeloop(blocks->getBlockStorage(), timesteps);

   auto streamCollide = std::make_shared<LBComplexBC::gen::LBM::StreamCollide>(pdfsId, rhoId, uId, omega);

   CommScheme communication(blocks);
   communication.addPackInfo(std::make_shared<PdfsPackInfo>(pdfsId));

   timeloop.add() << Sweep(makeSharedSweep(streamCollide)) << AfterFunction(communication);
   timeloop.add() << Sweep(noSlip);
   timeloop.add() << Sweep(inflow);
   timeloop.add() << Sweep(outflow);

   // Disable stability checker as it expects PdfField_T not GenPdfField_T
   //timeloop.addFuncAfterTimeStep(makeSharedFunctor(field::makeStabilityChecker< PdfField_T, FlagField_T >(
   //                                 walberlaEnv.config(), blocks, pdfsId, flagFieldId, fluidFlagUID)),
   //                              "LBM stability check");

   timeloop.addFuncAfterTimeStep(timing::RemainingTimeLogger(timeloop.getNrOfTimeSteps(), remainingTimeLoggerFrequency),
                                 "remaining time logger");

   //////////////////
   /// VTK OUTPUT ///
   //////////////////

   auto VTKParams = walberlaEnv.config()->getBlock("VTK");
   uint_t vtkWriteFrequency = 50;
   
   if (vtkWriteFrequency > 0)
   {
      auto vtkOutput = vtk::createVTKOutput_BlockData(*blocks, "fluid_field", vtkWriteFrequency, uint_t(0), false,
                                                      "vtk_out", "simulation_step", false, true, true, false, 0);

      field::FlagFieldCellFilter< FlagField_T > fluidFilter(flagFieldId);
      fluidFilter.addFlag(fluidFlagUID);
      vtkOutput->addCellInclusionFilter(fluidFilter);

      auto densityWriter = make_shared<field::VTKWriter<ScalarField_T, float>>(rhoId, "Density");
      auto velocityWriter = make_shared<field::VTKWriter<VectorField_T, float>>(uId, "Velocity");
      
      vtkOutput->addCellDataWriter(densityWriter);
      vtkOutput->addCellDataWriter(velocityWriter);

      timeloop.addFuncAfterTimeStep(vtk::writeFiles(vtkOutput), "VTK Output");
   }

   WALBERLA_LOG_INFO_ON_ROOT("About to run timeloop with " << timesteps << " steps");
   timeloop.run();
   WALBERLA_LOG_INFO_ON_ROOT("Timeloop completed successfully");

   return EXIT_SUCCESS;
}
} // namespace walberla

int main(int argc, char** argv) { walberla::main(argc, argv); }
