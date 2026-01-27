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
//! \file 07_LBMeshBoundaryCondition.cpp
//! \author Merged from 04 (mesh handling) and 06 (boundary conditions)
//! \brief Combines mesh-based geometry with flexible boundary condition selection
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

#include "timeloop/all.h"

namespace walberla
{
using LatticeModel_T         = lbm::D2Q9< lbm::collision_model::SRT >;
using Stencil_T              = LatticeModel_T::Stencil;
using CommunicationStencil_T = LatticeModel_T::CommunicationStencil;

using PdfField_T = lbm::PdfField< LatticeModel_T >;

using flag_t      = walberla::uint16_t;
using FlagField_T = FlagField< flag_t >;

// number of ghost layers
const uint_t FieldGhostLayers = uint_t(1);

// unique identifiers for flags (used in boundary handling)
const FlagUID FluidFlagUID("Fluid Flag");
const FlagUID NoSlipFlagUID("NoSlip Flag");
const FlagUID FreeSlipFlagUID("FreeSlip Flag");
const FlagUID SimpleUBBFlagUID("SimpleUBB Flag");
const FlagUID UBBFlagUID("UBB Flag");
const FlagUID DynamicUBBFlagUID("DynamicUBB Flag");
const FlagUID ParserUBBFlagUID("ParserUBB Flag");
const FlagUID SimplePressureFlagUID("SimplePressure Flag");
const FlagUID PressureFlagUID("Pressure Flag");
const FlagUID OutletFlagUID("Outlet Flag");
const FlagUID SimplePABFlagUID("SimplePAB Flag");

// boundary UID for mesh obstacles (used for mesh voxelization)
const mesh::BoundaryInfo::UID MeshObstacleBoundaryUID("Mesh Obstacle");

///////////////////////////
/// PARAMETER STRUCTURE ///
///////////////////////////

struct Setup
{
   std::string wallType;
   std::string inflowType;
   std::string outflowType;

   Vector3< real_t > inflowVelocity;
   real_t outflowPressure;

   // DynamicUBB
   real_t period;

   // ParserUBB
   Config::BlockHandle parser;

   // SimplePAB
   real_t omega;
};

////////////////////////////////
/// CUSTOM BOUNDARY HANDLING ///
////////////////////////////////

class VelocityFunctor
{
 public:
   VelocityFunctor(const Vector3< real_t >& velocity, real_t period, real_t H)
      : velocity_(velocity), period_(period), H_(H)
   {
      constantTerm_ = real_t(4) * velocity_[0] / (H_ * H_);
   }

   void operator()(const real_t time)
   {
      amplitude_ = constantTerm_ * real_t(0.5) * (real_t(1) - std::cos(real_t(2) * math::pi * time / period_));
   }

   Vector3< real_t > operator()(const Vector3< real_t >& pos, const real_t)
   {
      return Vector3< real_t >(amplitude_ * pos[1] * (H_ - pos[1]), real_t(0), real_t(0));
   }

 private:
   const Vector3< real_t > velocity_;
   const real_t period_;
   const real_t H_;

   real_t constantTerm_;
   real_t amplitude_;
};

/// boundary handling
using NoSlip_T    = lbm::NoSlip< LatticeModel_T, flag_t >;
using FreeSlip_T  = lbm::FreeSlip< LatticeModel_T, FlagField_T >;

using SimpleUBB_T    = lbm::SimpleUBB< LatticeModel_T, flag_t >;
using UBB_T          = lbm::UBB< LatticeModel_T, flag_t >;
using DynamicUBB_T   = lbm::DynamicUBB< LatticeModel_T, flag_t, VelocityFunctor >;
using ParserUBB_T    = lbm::ParserUBB< LatticeModel_T, flag_t >;

using SimplePressure_T  = lbm::SimplePressure< LatticeModel_T, flag_t >;
using Pressure_T        = lbm::Pressure< LatticeModel_T, flag_t >;
using Outlet_T          = lbm::Outlet< LatticeModel_T, FlagField_T >;
using SimplePAB_T       = lbm::SimplePAB< LatticeModel_T, FlagField_T >;

using BoundaryHandling_T = BoundaryHandling< FlagField_T, Stencil_T, NoSlip_T, FreeSlip_T,
                                             SimpleUBB_T, UBB_T, DynamicUBB_T, ParserUBB_T,
                                             SimplePressure_T, Pressure_T, Outlet_T, SimplePAB_T >;

class MyBoundaryHandling
{
 public:
   MyBoundaryHandling(const BlockDataID& flagFieldID, const BlockDataID& pdfFieldID, const Setup & setup,
                      const std::shared_ptr< lbm::TimeTracker >& timeTracker)
      : flagFieldID_(flagFieldID), pdfFieldID_(pdfFieldID), setup_(setup), timeTracker_(timeTracker)
   {}

   BoundaryHandling_T* operator()(IBlock* const block, const StructuredBlockStorage* const storage) const;

 private:
   const BlockDataID flagFieldID_;
   const BlockDataID pdfFieldID_;

   Setup setup_;
   std::shared_ptr< lbm::TimeTracker > timeTracker_;

};

BoundaryHandling_T* MyBoundaryHandling::operator()(IBlock* const block,
                                                   const StructuredBlockStorage* const storage) const
{
   Vector3< real_t > domainSize(real_c(storage->getNumberOfXCells()), real_c(storage->getNumberOfYCells()),
                                real_c(storage->getNumberOfZCells()));

   real_t H = domainSize[1];

   VelocityFunctor velocity(setup_.inflowVelocity, setup_.period, H);

   WALBERLA_ASSERT_NOT_NULLPTR(block)

   FlagField_T* flagField = block->getData< FlagField_T >(flagFieldID_);
   PdfField_T* pdfField   = block->getData< PdfField_T >(pdfFieldID_);

   const auto fluidFlag = flagField->getOrRegisterFlag(FluidFlagUID);

   BoundaryHandling_T* handling = new BoundaryHandling_T(
      "Boundary Handling", flagField, fluidFlag,
      NoSlip_T("NoSlip", NoSlipFlagUID, pdfField),
      FreeSlip_T("FreeSlip", FreeSlipFlagUID, pdfField, flagField, fluidFlag),
      SimpleUBB_T("SimpleUBB", SimpleUBBFlagUID, pdfField, setup_.inflowVelocity),
      UBB_T("UBB", UBBFlagUID, pdfField),
      DynamicUBB_T("DynamicUBB", DynamicUBBFlagUID, pdfField, timeTracker_, storage->getLevel(*block), velocity,
                   block->getAABB()),
      ParserUBB_T("ParserUBB", ParserUBBFlagUID, pdfField, flagField, timeTracker_, storage->getLevel(*block),
                  block->getAABB()),
      SimplePressure_T("SimplePressure", SimplePressureFlagUID, pdfField, setup_.outflowPressure),
      Pressure_T("Pressure", PressureFlagUID, pdfField),
      Outlet_T("Outlet", OutletFlagUID, pdfField, flagField, fluidFlag),
      SimplePAB_T("SimplePAB", SimplePABFlagUID, pdfField, flagField, setup_.outflowPressure, setup_.omega,
                  FluidFlagUID, NoSlipFlagUID));

   CellInterval domainBB = storage->getDomainCellBB();
   storage->transformGlobalToBlockLocalCellInterval(domainBB, *block);

   cell_idx_t ghost = cell_idx_t(FieldGhostLayers);

   domainBB.xMin() -= ghost;
   domainBB.xMax() += ghost;

   // WEST - Inflow
   CellInterval west(domainBB.xMin(), domainBB.yMin(),
                     domainBB.zMin(), domainBB.xMin(),
                     domainBB.yMax(), domainBB.zMin());

   if (setup_.inflowType == "SimpleUBB") {
      handling->forceBoundary(SimpleUBBFlagUID, west);
   }
   else if (setup_.inflowType == "UBB")
   {
      Cell offset(0, 0, 0);
      storage->transformBlockLocalToGlobalCell(offset, *block);

      for (auto cellIt : west)
      {
         Cell globalCell = cellIt + offset;
         const real_t y = real_c(globalCell[1]);

         Vector3< real_t > ubbVel(0);
         ubbVel[0] = -real_t(4) * y * (y - H) / (H * H) * setup_.inflowVelocity[0];

         handling->forceBoundary(UBBFlagUID, cellIt.x(), cellIt.y(), cellIt.z(), UBB_T::Velocity(ubbVel));
      }
   }
   else if (setup_.inflowType == "DynamicUBB")
   {
      handling->forceBoundary(DynamicUBBFlagUID, west);
   }
   else if (setup_.inflowType == "ParserUBB")
   {
      const uint_t maxSize = 150;
      std::array<char, maxSize> x_eq;
      snprintf(x_eq.data(), maxSize, "0.1*4/%f/%f * y * (%f - y) * 0.5 * (1 - cos(2 * 3.1415926538 * t / %f));", H, H, H, setup_.period);

      std::array< std::string, 3 > eqs = { x_eq.data(), "0", "0" };
      handling->forceBoundary(ParserUBBFlagUID, west, ParserUBB_T::Parser(eqs));

      // Alternative: use config-based parser
      handling->forceBoundary(ParserUBBFlagUID, west, ParserUBB_T::Parser(setup_.parser));
   }
   else
   {
      WALBERLA_ABORT("Please specify a valid inflow type.")
   }

   // EAST - outflow
   CellInterval east(domainBB.xMax(), domainBB.yMin(),
                     domainBB.zMin(), domainBB.xMax(),
                     domainBB.yMax(), domainBB.zMin());

   if (setup_.outflowType == "SimplePressure") {
      handling->forceBoundary(SimplePressureFlagUID, east);
   }
   else if (setup_.outflowType == "Pressure")
   {
      Cell offset(0, 0, 0);
      storage->transformBlockLocalToGlobalCell(offset, *block);

      for (auto cellIt : east)
      {
         Cell globalCell = cellIt + offset;
         const real_t y = real_c(globalCell[1]);

         real_t local_density =
            setup_.outflowPressure * (real_t(1.0) + real_t(0.01) * std::sin(real_t(2.0 * 3.1415926538) * y / H));

         handling->forceBoundary(PressureFlagUID, cellIt.x(), cellIt.y(), cellIt.z(),
                                 Pressure_T::LatticeDensity(local_density));
      }
   }
   else if (setup_.outflowType == "Outlet")
   {
      handling->forceBoundary(OutletFlagUID, east);
   }
   else if (setup_.outflowType == "SimplePAB")
   {
      handling->forceBoundary(SimplePABFlagUID, east);
   }
   else
   {
      WALBERLA_ABORT("Please specify a valid outflow type.")
   }

   domainBB.yMin() -= ghost;
   domainBB.yMax() += ghost;

   // SOUTH - wall
   CellInterval south(domainBB.xMin(), domainBB.yMin(),
                      domainBB.zMin(), domainBB.xMax(),
                      domainBB.yMin(), domainBB.zMax());

   // NORTH - wall
   CellInterval north(domainBB.xMin(), domainBB.yMax(),
                      domainBB.zMin(), domainBB.xMax(),
                      domainBB.yMax(), domainBB.zMax());

   if (setup_.wallType == "NoSlip")
   {
      handling->forceBoundary(NoSlipFlagUID, south);
      handling->forceBoundary(NoSlipFlagUID, north);
   }
   else if (setup_.wallType == "FreeSlip")
   {
      handling->forceBoundary(FreeSlipFlagUID, south);
      handling->forceBoundary(FreeSlipFlagUID, north);
   }
   else
   {
      WALBERLA_ABORT("Please specify a valid wall type.")
   }

   handling->fillWithDomain(domainBB);

   return handling;
}

///////////////////////////////////
/// HELPER FUNCTIONS FOR MESHES ///
///////////////////////////////////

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

   // read mesh parameters
   auto meshParameters = walberlaEnv.config()->getOneBlock("MeshSetup");

   std::string meshFile = meshParameters.getParameter< std::string >("meshFile");

   ////////////////////
   /// PROCESS MESH ///
   ////////////////////

   WALBERLA_LOG_INFO_ON_ROOT("Using mesh from " << meshFile << ".")

   // read in mesh with vertex colors on a single process and broadcast it
   auto mesh = make_shared< mesh::TriangleMesh >();
   mesh->request_vertex_colors();
   mesh::readAndBroadcast(meshFile, *mesh);

   // color faces according to vertices
   vertexToFaceColor(*mesh, mesh::TriangleMesh::Color(255, 255, 255));

   // add information to mesh that is required for computing signed distances from a point to a triangle
   auto triDist = make_shared< mesh::TriangleDistance< mesh::TriangleMesh > >(mesh);

   // building distance octree
   auto distanceOctree = make_shared< mesh::DistanceOctree< mesh::TriangleMesh > >(triDist);

   WALBERLA_LOG_INFO_ON_ROOT("Octree has height " << distanceOctree->height())

   // write distance octree to file
   WALBERLA_ROOT_SECTION()
   {
      distanceOctree->writeVTKOutput("distanceOctree");
   }

   ///////////////////////////
   /// CREATE BLOCK FOREST ///
   ///////////////////////////

   // Use uniform block forest (like 06) so MyBoundaryHandling can set channel boundaries correctly
   // Mesh will be handled by marking interior cells after blocks are created
   auto config = walberlaEnv.config();
   auto blocks = blockforest::createUniformBlockGridFromConfig(config);

   ////////////////////////////////////
   /// CREATE AND INITIALIZE FIELDS ///
   ////////////////////////////////////

   // create fields
   LatticeModel_T latticeModel = LatticeModel_T(lbm::collision_model::SRT(omega));
   BlockDataID pdfFieldId =
      lbm::addPdfFieldToStorage(blocks, "pdf field", latticeModel, initialVelocity, real_t(1), FieldGhostLayers);
   BlockDataID flagFieldId = field::addFlagFieldToStorage< FlagField_T >(blocks, "flag field", FieldGhostLayers);

   /////////////////////////
   /// BOUNDARY HANDLING ///
   /////////////////////////

   // read boundaries config
   auto boundariesConfig = walberlaEnv.config()->getOneBlock("Boundaries");

   Setup setup;
   setup.wallType        = boundariesConfig.getParameter< std::string >("wallType", "NoSlip");
   setup.inflowType      = boundariesConfig.getParameter< std::string >("inflowType", "SimpleUBB");
   setup.outflowType     = boundariesConfig.getParameter< std::string >("outflowType", "SimplePressure");
   setup.inflowVelocity  = boundariesConfig.getParameter< Vector3< real_t > >("inflowVelocity", Vector3< real_t >());
   setup.outflowPressure = boundariesConfig.getParameter< real_t >("outflowPressure", real_t(1));

   setup.period = boundariesConfig.getParameter< real_t >("period", real_t(100));

   if (setup.inflowType == "ParserUBB") setup.parser = boundariesConfig.getBlock("Parser");

   setup.omega = omega;

   // create time tracker for dynamic/parser boundaries
   std::shared_ptr< lbm::TimeTracker > const timeTracker = std::make_shared< lbm::TimeTracker >();

   // add custom boundary handling to storage
   BlockDataID const boundaryHandlingID = blocks->addStructuredBlockData< BoundaryHandling_T >(
      MyBoundaryHandling(flagFieldId, pdfFieldId, setup, timeTracker), "boundary handling");

   // Color-to-boundary mapping for mesh obstacles (for VTK visualization)
   mesh::ColorToBoundaryMapper< mesh::TriangleMesh > colorToBoundaryMapper(
      (mesh::BoundaryInfo(MeshObstacleBoundaryUID)));
   colorToBoundaryMapper.set(mesh::TriangleMesh::Color(255, 255, 255),
                             mesh::BoundaryInfo(MeshObstacleBoundaryUID));

   // mark boundaries on mesh
   auto boundaryLocations = colorToBoundaryMapper.addBoundaryInfoToMesh(*mesh);

   // write mesh info to file for verification
   mesh::VTKMeshWriter< mesh::TriangleMesh > meshWriter(mesh, "meshBoundaries", 1);
   meshWriter.addDataSource(make_shared< mesh::BoundaryUIDFaceDataSource< mesh::TriangleMesh > >(boundaryLocations));
   meshWriter.addDataSource(make_shared< mesh::ColorFaceDataSource< mesh::TriangleMesh > >());
   meshWriter.addDataSource(make_shared< mesh::ColorVertexDataSource< mesh::TriangleMesh > >());
   meshWriter();

   // Voxelize mesh and mark interior cells as NoSlip obstacles
   // Use BoundarySetup to properly handle mesh voxelization
   mesh::BoundarySetup boundarySetup(blocks, makeMeshDistanceFunction(distanceOctree), FieldGhostLayers);

   // Mark cells outside mesh as fluid domain (this doesn't override channel boundaries from MyBoundaryHandling)
   boundarySetup.setDomainCells< BoundaryHandling_T >(boundaryHandlingID, mesh::BoundarySetup::OUTSIDE);

   // Now mark cells inside mesh with NoSlip boundary
   // Create a mapping from the mesh boundary UID to the NoSlip flag UID
   // This tells BoundarySetup to use NoSlip for all mesh obstacle cells
   auto meshBoundaryLocation = makeBoundaryLocationFunction(distanceOctree, boundaryLocations);
   
   // Apply NoSlip to all cells identified as mesh boundaries (at the mesh surface)
   // We use a lambda to map the mesh boundary location to NoSlip flag
   for (auto blockIt = blocks->begin(); blockIt != blocks->end(); ++blockIt)
   {
      BoundaryHandling_T* boundaryHandling = blockIt->getData< BoundaryHandling_T >(boundaryHandlingID);
      
      CellInterval cellBB = blocks->getCellBBFromAABB(blockIt->getAABB());
      blocks->transformGlobalToBlockLocalCellInterval(cellBB, *blockIt);
      
      for (auto cellIt = cellBB.begin(); cellIt != cellBB.end(); ++cellIt)
      {
         Cell globalCell = *cellIt;
         blocks->transformBlockLocalToGlobalCell(globalCell, *blockIt);
         
         Vector3<real_t> cellCenter = blocks->getCellCenter(globalCell);
         
         // Check if this cell is inside or near the mesh
         auto boundaryLoc = meshBoundaryLocation(cellCenter, blocks->dx());
         
         if (boundaryLoc.isValid())
         {
            // This cell is at a mesh boundary - mark as NoSlip
            boundaryHandling->forceBoundary(NoSlipFlagUID, cellIt->x(), cellIt->y(), cellIt->z());
         }
      }
   }

   //////////////////////////////////
   /// SET UP SWEEPS AND TIMELOOP ///
   //////////////////////////////////

   // create time loop
   SweepTimeloop timeloop(blocks->getBlockStorage(), timesteps);

   // create communication for PdfField
   blockforest::communication::UniformBufferedScheme< CommunicationStencil_T > communication(blocks);
   communication.addPackInfo(make_shared< lbm::PdfFieldPackInfo< LatticeModel_T > >(pdfFieldId));

   // add LBM sweep and communication to time loop
   timeloop.add() << BeforeFunction(communication, "communication")
                  << Sweep(BoundaryHandling_T::getBlockSweep(boundaryHandlingID), "boundary handling");
   timeloop.add() << Sweep(
      makeSharedSweep(lbm::makeCellwiseSweep< LatticeModel_T, FlagField_T >(pdfFieldId, flagFieldId, FluidFlagUID)),
      "LB stream & collide");

   // increment time step counter
   timeloop.addFuncAfterTimeStep(makeSharedFunctor(timeTracker), "time tracking");

   // LBM stability check
   timeloop.addFuncAfterTimeStep(makeSharedFunctor(field::makeStabilityChecker< PdfField_T, FlagField_T >(
                                    walberlaEnv.config(), blocks, pdfFieldId, flagFieldId, FluidFlagUID)),
                                 "LBM stability check");

   // log remaining time
   timeloop.addFuncAfterTimeStep(timing::RemainingTimeLogger(timeloop.getNrOfTimeSteps(), remainingTimeLoggerFrequency),
                                 "remaining time logger");

   //////////////////
   /// VTK OUTPUT ///
   //////////////////

   auto vtkConfig = walberlaEnv.config()->getBlock("VTK");

   uint_t const writeFrequency = vtkConfig.getBlock("fluid_field").getParameter< uint_t >("writeFrequency", uint_t(100));

   auto vtkOutput = vtk::createVTKOutput_BlockData(*blocks, "fluid_field", writeFrequency, FieldGhostLayers, false,
                                                   "vtk_out", "simulation_step", false, true, true, false, 0);

   auto velocityWriter  = std::make_shared< lbm::VelocityVTKWriter< LatticeModel_T, float > >(pdfFieldId, "velocity");
   auto densityWriter   = std::make_shared< lbm::DensityVTKWriter< LatticeModel_T, float > >(pdfFieldId, "density");
   auto flagFieldWriter = std::make_shared< field::VTKWriter< FlagField_T > >(flagFieldId, "flag field");

   vtkOutput->addCellDataWriter(velocityWriter);
   vtkOutput->addCellDataWriter(densityWriter);
   vtkOutput->addCellDataWriter(flagFieldWriter);

   timeloop.addFuncAfterTimeStep(vtk::writeFiles(vtkOutput), "VTKOutput");

   timeloop.run();

   return EXIT_SUCCESS;
}
} // namespace walberla

int main(int argc, char** argv) { walberla::main(argc, argv); }
