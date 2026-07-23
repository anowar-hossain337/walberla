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
//! \file ParticleAndVolumeFractionMappingSweepsGPU.h
//! \ingroup lbm_mesapd_coupling
//! \author Samuel Kemmler <samuel.kemmler@fau.de>
//
//======================================================================================================================

#pragma once

#include "domain_decomposition/StructuredBlockStorage.h"

#include "field/GhostLayerField.h"

#include "gpu/AddGPUFieldToStorage.h"
#include "gpu/FieldCopy.h"
#include "gpu/FieldIndexing.h"
#include "gpu/GPUField.h"
#include "gpu/HostFieldAllocator.h"
#include "gpu/Kernel.h"

#include "lbm_mesapd_coupling/DataTypesCodegen.h"
#include "lbm_mesapd_coupling/mapping/ParticleBoundingBox.h"
#include "lbm_mesapd_coupling/utility/ParticleSelector.h"

#include "mesa_pd/common/AABBConversion.h"
#include "mesa_pd/data/ParticleAccessorWithShape.h"
#include "mesa_pd/data/ParticleStorage.h"
#include "mesa_pd/data/shape/ConvexPolyhedron.h"
#include "mesa_pd/kernel/SingleCast.h"

#include <functional>
#include <mesa_pd/data/ParticleStorage.h>
#include <mesa_pd/data/shape/Sphere.h>

#include "ParticleAndVolumeFractionMappingKernels.h"

namespace walberla
{
namespace lbm_mesapd_coupling
{
namespace psm
{
namespace gpu
{

template< int Weighting_T >
void mapParticles(const IBlock& blockIt,
                  const ParticleAndVolumeFractionSoA_T< Weighting_T >& particleAndVolumeFractionSoA,
                  const real_t* const spherePositions, const real_t* const sphereRadii, const real_t* const f_rs,
                  const size_t* const numParticlesSubBlocks, const size_t* const particleIDsSubBlocks,
                  const Vector3< uint_t > subBlocksPerDim)
{
   auto nOverlappingParticlesField =
      blockIt.getData< nOverlappingParticlesFieldGPU_T >(particleAndVolumeFractionSoA.nOverlappingParticlesFieldID);
   auto BsField  = blockIt.getData< BsFieldGPU_T >(particleAndVolumeFractionSoA.BsFieldID);
   auto idxField = blockIt.getData< idxFieldGPU_T >(particleAndVolumeFractionSoA.idxFieldID);
   auto BField   = blockIt.getData< BFieldGPU_T >(particleAndVolumeFractionSoA.BFieldID);

   auto myKernel = walberla::gpu::make_kernel(&(linearApproximation< Weighting_T >) );
   myKernel.addFieldIndexingParam(walberla::gpu::FieldIndexing< uint_t >::xyz(*nOverlappingParticlesField));
   myKernel.addFieldIndexingParam(walberla::gpu::FieldIndexing< real_t >::xyz(*BsField));
   myKernel.addFieldIndexingParam(walberla::gpu::FieldIndexing< id_t >::xyz(*idxField));
   myKernel.addFieldIndexingParam(walberla::gpu::FieldIndexing< real_t >::xyz(*BField));
   myKernel.addParam(particleAndVolumeFractionSoA.omega_);
   myKernel.addParam(spherePositions);
   myKernel.addParam(sphereRadii);
   myKernel.addParam(f_rs);
   Vector3< real_t > blockStart = blockIt.getAABB().minCorner();
   myKernel.addParam(double3{ blockStart[0], blockStart[1], blockStart[2] });
   myKernel.addParam(blockIt.getAABB().xSize() / real_t(nOverlappingParticlesField->xSize()));
   myKernel.addParam(numParticlesSubBlocks);
   myKernel.addParam(particleIDsSubBlocks);
   myKernel.addParam(uint3{ uint(subBlocksPerDim[0]), uint(subBlocksPerDim[1]), uint(subBlocksPerDim[2]) });
   myKernel();
}

template< typename ParticleAccessor_T, typename ParticleSelector_T, int Weighting_T >
class SphereFractionMappingSweep
{
 public:
   SphereFractionMappingSweep(const shared_ptr< StructuredBlockStorage >& blockStorage,
                              const shared_ptr< ParticleAccessor_T >& ac,
                              const ParticleSelector_T& mappingParticleSelector,
                              ParticleAndVolumeFractionSoA_T< Weighting_T >& particleAndVolumeFractionSoA,
                              const Vector3< uint_t > subBlockSize)
      : blockStorage_(blockStorage), ac_(ac), mappingParticleSelector_(mappingParticleSelector),
        particleAndVolumeFractionSoA_(particleAndVolumeFractionSoA), subBlockSize_(subBlockSize)
   {
      static_assert(std::is_base_of_v< mesa_pd::data::IAccessor, ParticleAccessor_T >,
                    "Provide a valid accessor as template");
      for (auto blockIt = blockStorage_->begin(); blockIt != blockStorage_->end(); ++blockIt)
      {
         auto aabb = blockIt->getAABB();
         if (size_t(aabb.xSize()) % subBlockSize_[0] != 0 || size_t(aabb.ySize()) % subBlockSize_[1] != 0 ||
             size_t(aabb.zSize()) % subBlockSize_[2] != 0)
         {
            WALBERLA_ABORT("Number of cells per block (" << aabb << ") is not divisible by subBlockSize ("
                                                         << subBlockSize_ << ").")
         }
      }
   }

   void operator()(IBlock* block)
   {
      size_t numMappedParticles = 0;
      particleAndVolumeFractionSoA_.mappingUIDs.clear();
      for (size_t idx = 0; idx < ac_->size(); ++idx)
      {
         if (mappingParticleSelector_(idx, *ac_))
         {
            numMappedParticles++;
            // Store UIDs to make sure that the particles have not changed between the mapping and the PSM sweep
            particleAndVolumeFractionSoA_.mappingUIDs.push_back(ac_->getUid(idx));
         }
      }

      if (numMappedParticles == uint_t(0)) return;

      // Allocate memory storing the particle information needed for the overlap fraction computations
      const size_t scalarArraySize = numMappedParticles * sizeof(real_t);

      if (particleAndVolumeFractionSoA_.positions != nullptr)
      {
         WALBERLA_GPU_CHECK(gpuFree(particleAndVolumeFractionSoA_.positions));
      }
      real_t* positions_h = (real_t*) malloc(3 * scalarArraySize);
      real_t* radii_h     = (real_t*) malloc(scalarArraySize);
      real_t* f_r_h = (real_t*) malloc(scalarArraySize); // f_r is described in https://doi.org/10.1108/EC-02-2016-0052

      // Store particle information inside the memory
      size_t idxMapped = 0;
      for (size_t idx = 0; idx < ac_->size(); ++idx)
      {
         if (mappingParticleSelector_(idx, *ac_))
         {
            for (size_t d = 0; d < 3; ++d)
            {
               positions_h[idxMapped * 3 + d] = ac_->getPosition(idx)[d];
            }
            // If other shapes than spheres are mapped, ignore them here
            if (ac_->getShape(idx)->getShapeType() == mesa_pd::data::Sphere::SHAPE_TYPE)
            {
               const real_t radius = static_cast< mesa_pd::data::Sphere* >(ac_->getShape(idx))->getRadius();
               radii_h[idxMapped]  = radius;
               real_t Va           = real_t(
                  (1.0 / 12.0 - radius * radius) * atan((0.5 * sqrt(radius * radius - 0.5)) / (0.5 - radius * radius)) +
                  1.0 / 3.0 * sqrt(radius * radius - 0.5) +
                  (radius * radius - 1.0 / 12.0) * atan(0.5 / sqrt(radius * radius - 0.5)) -
                  4.0 / 3.0 * radius * radius * radius * atan(0.25 / (radius * sqrt(radius * radius - 0.5))));
               f_r_h[idxMapped] = Va - radius + real_t(0.5);
            }
            idxMapped++;
         }
      }

      // Update fraction mapping
      // Split the block into sub-blocks and sort the particle indices into each overlapping sub-block. This way, in
      // the particle mapping, each gpu thread only has to check the potentially overlapping particles.
      auto blockAABB = block->getAABB();
      const Vector3< uint_t > subBlocksPerDim =
         Vector3< uint_t >(uint_t(blockAABB.xSize()) / subBlockSize_[0], uint_t(blockAABB.ySize()) / subBlockSize_[1],
                           uint_t(blockAABB.zSize()) / subBlockSize_[2]);
      const size_t numSubBlocks = subBlocksPerDim[0] * subBlocksPerDim[1] * subBlocksPerDim[2];
      std::vector< std::vector< size_t > > subBlocks(numSubBlocks);

      idxMapped = 0;
      for (size_t idx = 0; idx < ac_->size(); ++idx)
      {
         if (mappingParticleSelector_(idx, *ac_))
         {
            if (ac_->getShape(idx)->getShapeType() == mesa_pd::data::Sphere::SHAPE_TYPE)
            {
               auto sphereAABB = mesa_pd::getParticleAABB(idx, *ac_);
               if (blockAABB.intersects(sphereAABB))
               {
                  auto intersectionAABB = blockAABB.getIntersection(sphereAABB);
                  intersectionAABB.translate(-blockAABB.minCorner());
                  mesa_pd::Vec3 blockScaling = mesa_pd::Vec3(real_t(subBlocksPerDim[0]) / blockAABB.sizes()[0],
                                                             real_t(subBlocksPerDim[1]) / blockAABB.sizes()[1],
                                                             real_t(subBlocksPerDim[2]) / blockAABB.sizes()[2]);

                  for (size_t z = size_t(intersectionAABB.zMin() * blockScaling[2]);
                       z < size_t(ceil(intersectionAABB.zMax() * blockScaling[2])); ++z)
                  {
                     for (size_t y = size_t(intersectionAABB.yMin() * blockScaling[1]);
                          y < size_t(ceil(intersectionAABB.yMax() * blockScaling[1])); ++y)
                     {
                        for (size_t x = size_t(intersectionAABB.xMin() * blockScaling[0]);
                             x < size_t(ceil(intersectionAABB.xMax() * blockScaling[0])); ++x)
                        {
                           size_t index = z * subBlocksPerDim[0] * subBlocksPerDim[1] + y * subBlocksPerDim[0] + x;
                           subBlocks[index].push_back(idxMapped);
                        }
                     }
                  }
               }
            }
            idxMapped++;
         }
      }

      size_t maxParticlesPerSubBlock = 0;
      std::for_each(subBlocks.begin(), subBlocks.end(), [&maxParticlesPerSubBlock](std::vector< size_t >& subBlock) {
         maxParticlesPerSubBlock = std::max(maxParticlesPerSubBlock, subBlock.size());
      });

      size_t* numParticlesPerSubBlock_h = (size_t*) malloc(numSubBlocks * sizeof(size_t));
      size_t* particleIDsSubBlocks_h    = nullptr;
      if (maxParticlesPerSubBlock > uint_t(0))
      {
         particleIDsSubBlocks_h = (size_t*) malloc(numSubBlocks * maxParticlesPerSubBlock * sizeof(size_t));
      }
      // Copy data from std::vector to memory
      for (size_t z = 0; z < subBlocksPerDim[2]; ++z)
      {
         for (size_t y = 0; y < subBlocksPerDim[1]; ++y)
         {
            for (size_t x = 0; x < subBlocksPerDim[0]; ++x)
            {
               size_t index = z * subBlocksPerDim[0] * subBlocksPerDim[1] + y * subBlocksPerDim[0] + x;
               numParticlesPerSubBlock_h[index] = subBlocks[index].size();
               for (size_t k = 0; k < subBlocks[index].size(); k++)
               {
                  particleIDsSubBlocks_h[index + k * numSubBlocks] = subBlocks[index][k];
               }
            }
         }
      }

      WALBERLA_GPU_CHECK(gpuMalloc(&(particleAndVolumeFractionSoA_.positions), 3 * scalarArraySize));
      WALBERLA_GPU_CHECK(
         gpuMemcpy(particleAndVolumeFractionSoA_.positions, positions_h, 3 * scalarArraySize, gpuMemcpyHostToDevice));

      real_t* radii;
      WALBERLA_GPU_CHECK(gpuMalloc(&radii, scalarArraySize));
      WALBERLA_GPU_CHECK(gpuMemcpy(radii, radii_h, scalarArraySize, gpuMemcpyHostToDevice));

      real_t* f_r;
      WALBERLA_GPU_CHECK(gpuMalloc(&f_r, scalarArraySize));
      WALBERLA_GPU_CHECK(gpuMemcpy(f_r, f_r_h, scalarArraySize, gpuMemcpyHostToDevice));

      size_t* numParticlesPerSubBlock;
      WALBERLA_GPU_CHECK(gpuMalloc(&numParticlesPerSubBlock, numSubBlocks * sizeof(size_t)));
      WALBERLA_GPU_CHECK(gpuMemcpy(numParticlesPerSubBlock, numParticlesPerSubBlock_h, numSubBlocks * sizeof(size_t),
                                   gpuMemcpyHostToDevice));

      size_t* particleIDsSubBlocks;
      if (maxParticlesPerSubBlock > uint_t(0))
      {
         WALBERLA_GPU_CHECK(gpuMalloc(&particleIDsSubBlocks, numSubBlocks * maxParticlesPerSubBlock * sizeof(size_t)));
         WALBERLA_GPU_CHECK(gpuMemcpy(particleIDsSubBlocks, particleIDsSubBlocks_h,
                                      numSubBlocks * maxParticlesPerSubBlock * sizeof(size_t), gpuMemcpyHostToDevice));
      }

      mapParticles(*block, particleAndVolumeFractionSoA_, particleAndVolumeFractionSoA_.positions, radii, f_r,
                   numParticlesPerSubBlock, particleIDsSubBlocks, subBlocksPerDim);

      WALBERLA_GPU_CHECK(gpuFree(numParticlesPerSubBlock));
      free(numParticlesPerSubBlock_h);

      if (maxParticlesPerSubBlock > uint_t(0))
      {
         WALBERLA_GPU_CHECK(gpuFree(particleIDsSubBlocks));
         free(particleIDsSubBlocks_h);
      }

      WALBERLA_GPU_CHECK(gpuFree(radii));
      free(radii_h);

      WALBERLA_GPU_CHECK(gpuFree(f_r));
      free(f_r_h);

      free(positions_h);
   }

   shared_ptr< StructuredBlockStorage > blockStorage_;
   const shared_ptr< ParticleAccessor_T > ac_;
   const ParticleSelector_T& mappingParticleSelector_;
   ParticleAndVolumeFractionSoA_T< Weighting_T >& particleAndVolumeFractionSoA_;
   const Vector3< uint_t > subBlockSize_;
};

template< typename ParticleAccessor_T, typename ParticleSelector_T, int Weighting_T >
class BoxFractionMappingSweep
{
 public:
   BoxFractionMappingSweep(const shared_ptr< StructuredBlockStorage >& blockStorage,
                           const shared_ptr< ParticleAccessor_T >& ac, const id_t boxUid,
                           const Vector3< real_t > boxEdgeLength,
                           ParticleAndVolumeFractionSoA_T< Weighting_T >& particleAndVolumeFractionSoA,
                           const ParticleSelector_T& mappingParticleSelector)
      : blockStorage_(blockStorage), ac_(ac), boxUid_(boxUid), boxEdgeLength_(boxEdgeLength),
        particleAndVolumeFractionSoA_(particleAndVolumeFractionSoA), mappingParticleSelector_(mappingParticleSelector)
   {
      static_assert(std::is_base_of_v< mesa_pd::data::IAccessor, ParticleAccessor_T >,
                    "Provide a valid accessor as template");
   }

   void operator()(IBlock* block)
   {
      // Reason for edit start: Phase 4a makes the box mapping sweep populate the same mapping UID and particle-position state that the shared velocity and force reduction sweeps expect.
      size_t numMappedParticles = 0;
      particleAndVolumeFractionSoA_.mappingUIDs.clear();
      for (size_t idx = 0; idx < ac_->size(); ++idx)
      {
         if (mappingParticleSelector_(idx, *ac_))
         {
            numMappedParticles++;
            particleAndVolumeFractionSoA_.mappingUIDs.push_back(ac_->getUid(idx));
         }
      }

      if (numMappedParticles == uint_t(0)) return;

      const size_t scalarArraySize = numMappedParticles * sizeof(real_t);

      if (particleAndVolumeFractionSoA_.positions != nullptr)
      {
         WALBERLA_GPU_CHECK(gpuFree(particleAndVolumeFractionSoA_.positions));
      }
      real_t* positions_h = (real_t*) malloc(3 * scalarArraySize);

      size_t idxMapped = 0;
      size_t boxIdxMapped = 0;
      size_t boxParticleIdx = ac_->getInvalidIdx();
      bool boxParticleFound = false;
      for (size_t idx = 0; idx < ac_->size(); ++idx)
      {
         if (mappingParticleSelector_(idx, *ac_))
         {
            for (size_t d = 0; d < 3; ++d)
            {
               positions_h[idxMapped * 3 + d] = ac_->getPosition(idx)[d];
            }
            if (ac_->getUid(idx) == boxUid_)
            {
               boxIdxMapped = idxMapped;
               boxParticleIdx = idx;
               boxParticleFound = true;
            }
            idxMapped++;
         }
      }
      WALBERLA_CHECK(boxParticleFound, "Phase 4a box mapping requires the configured box UID to be selected for mapping.")

      WALBERLA_GPU_CHECK(gpuMalloc(&(particleAndVolumeFractionSoA_.positions), 3 * scalarArraySize));
      WALBERLA_GPU_CHECK(
         gpuMemcpy(particleAndVolumeFractionSoA_.positions, positions_h, 3 * scalarArraySize, gpuMemcpyHostToDevice));
      // Reason for edit end: Phase 4a makes the box mapping sweep populate the same mapping UID and particle-position state that the shared velocity and force reduction sweeps expect.

      auto nOverlappingParticlesField =
         block->getData< nOverlappingParticlesFieldGPU_T >(particleAndVolumeFractionSoA_.nOverlappingParticlesFieldID);
      auto BsField  = block->getData< BsFieldGPU_T >(particleAndVolumeFractionSoA_.BsFieldID);
      auto idxField = block->getData< idxFieldGPU_T >(particleAndVolumeFractionSoA_.idxFieldID);
      auto BField   = block->getData< BFieldGPU_T >(particleAndVolumeFractionSoA_.BFieldID);

      auto myKernel = walberla::gpu::make_kernel(&(boxMapping< Weighting_T >) );
      myKernel.addFieldIndexingParam(walberla::gpu::FieldIndexing< uint_t >::xyz(*nOverlappingParticlesField));
      myKernel.addFieldIndexingParam(walberla::gpu::FieldIndexing< real_t >::xyz(*BsField));
      myKernel.addFieldIndexingParam(walberla::gpu::FieldIndexing< id_t >::xyz(*idxField));
      myKernel.addFieldIndexingParam(walberla::gpu::FieldIndexing< real_t >::xyz(*BField));
      myKernel.addParam(particleAndVolumeFractionSoA_.omega_);
      // Reason for edit start: Phase 4b forwards the box center and inverse rotation matrix to the GPU mapper so box occupancy is evaluated in particle body coordinates instead of with an axis-aligned world-space shortcut.
      WALBERLA_CHECK(boxParticleIdx != ac_->getInvalidIdx(),
                     "Phase 4b rotating box mapping requires a valid box particle index.")
      const Vector3< real_t > boxPosition = ac_->getPosition(boxParticleIdx);
      const Vector3< real_t > boxHalfEdgeLength =
         Vector3< real_t >(boxEdgeLength_[0] / real_t(2), boxEdgeLength_[1] / real_t(2), boxEdgeLength_[2] / real_t(2));
      const auto boxRotationTranspose = ac_->getRotation(boxParticleIdx).getMatrix().getTranspose();
      myKernel.addParam(double3{ boxPosition[0], boxPosition[1], boxPosition[2] });
      myKernel.addParam(double3{ boxHalfEdgeLength[0], boxHalfEdgeLength[1], boxHalfEdgeLength[2] });
      myKernel.addParam(double3{ boxRotationTranspose[0], boxRotationTranspose[1], boxRotationTranspose[2] });
      myKernel.addParam(double3{ boxRotationTranspose[3], boxRotationTranspose[4], boxRotationTranspose[5] });
      myKernel.addParam(double3{ boxRotationTranspose[6], boxRotationTranspose[7], boxRotationTranspose[8] });
      // Reason for edit end: Phase 4b forwards the box center and inverse rotation matrix to the GPU mapper so box occupancy is evaluated in particle body coordinates instead of with an axis-aligned world-space shortcut.
      Vector3< real_t > blockStart = block->getAABB().minCorner();
      myKernel.addParam(double3{ blockStart[0], blockStart[1], blockStart[2] });
      myKernel.addParam(block->getAABB().xSize() / real_t(nOverlappingParticlesField->xSize()));
      myKernel.addParam(id_t(boxIdxMapped));
      myKernel();

      free(positions_h);
   }

   shared_ptr< StructuredBlockStorage > blockStorage_;
   const shared_ptr< ParticleAccessor_T > ac_;
   const id_t boxUid_;
   const Vector3< real_t > boxEdgeLength_;
   ParticleAndVolumeFractionSoA_T< Weighting_T >& particleAndVolumeFractionSoA_;
   const ParticleSelector_T& mappingParticleSelector_;
};

#ifdef WALBERLA_MESAPD_CONVEX_POLYHEDRON_AVAILABLE
// Reason for edit start: Phase 4c adds one ConvexPolyhedron mapping sweep that mirrors the existing box sweep plumbing so a single mesh-backed body can fill the shared PSM overlap fields without disturbing the sphere or box implementations.
template< typename ParticleAccessor_T, typename ParticleSelector_T, int Weighting_T >
class ConvexPolyhedronFractionMappingSweep
{
 public:
   ConvexPolyhedronFractionMappingSweep(const shared_ptr< StructuredBlockStorage >& blockStorage,
                                       const shared_ptr< ParticleAccessor_T >& ac,
                                       const id_t convexPolyhedronUid,
                                       ParticleAndVolumeFractionSoA_T< Weighting_T >& particleAndVolumeFractionSoA,
                                       const ParticleSelector_T& mappingParticleSelector)
      : blockStorage_(blockStorage), ac_(ac), convexPolyhedronUid_(convexPolyhedronUid),
        particleAndVolumeFractionSoA_(particleAndVolumeFractionSoA), mappingParticleSelector_(mappingParticleSelector)
   {
      static_assert(std::is_base_of_v< mesa_pd::data::IAccessor, ParticleAccessor_T >,
                    "Provide a valid accessor as template");
   }

   void operator()(IBlock* block)
   {
      size_t numMappedParticles = 0;
      particleAndVolumeFractionSoA_.mappingUIDs.clear();
      for (size_t idx = 0; idx < ac_->size(); ++idx)
      {
         if (mappingParticleSelector_(idx, *ac_))
         {
            numMappedParticles++;
            particleAndVolumeFractionSoA_.mappingUIDs.push_back(ac_->getUid(idx));
         }
      }

      if (numMappedParticles == uint_t(0)) return;

      const size_t scalarArraySize = numMappedParticles * sizeof(real_t);

      if (particleAndVolumeFractionSoA_.positions != nullptr)
      {
         WALBERLA_GPU_CHECK(gpuFree(particleAndVolumeFractionSoA_.positions));
      }
      real_t* positions_h = (real_t*) malloc(3 * scalarArraySize);

      size_t idxMapped = 0;
      for (size_t idx = 0; idx < ac_->size(); ++idx)
      {
         if (mappingParticleSelector_(idx, *ac_))
         {
            for (size_t d = 0; d < 3; ++d)
            {
               positions_h[idxMapped * 3 + d] = ac_->getPosition(idx)[d];
            }
            idxMapped++;
         }
      }

      WALBERLA_GPU_CHECK(gpuMalloc(&(particleAndVolumeFractionSoA_.positions), 3 * scalarArraySize));
      WALBERLA_GPU_CHECK(
         gpuMemcpy(particleAndVolumeFractionSoA_.positions, positions_h, 3 * scalarArraySize, gpuMemcpyHostToDevice));
      free(positions_h);

      // Reason for edit start: Phase 4e expands the convex mapper from one configured particle UID to every selected ConvexPolyhedron particle so a rigid moving body can be assembled from multiple convex mesh pieces.
      std::vector< std::pair< size_t, size_t > > convexPolyhedronParticles;
      convexPolyhedronParticles.reserve(numMappedParticles);
      size_t idxMappedConvex = 0;
      bool configuredConvexPolyhedronFound = false;
      for (size_t idx = 0; idx < ac_->size(); ++idx)
      {
         if (mappingParticleSelector_(idx, *ac_))
         {
            if (ac_->getShape(idx)->getShapeType() == mesa_pd::data::ConvexPolyhedron::SHAPE_TYPE)
            {
               convexPolyhedronParticles.emplace_back(idx, idxMappedConvex);
               configuredConvexPolyhedronFound = configuredConvexPolyhedronFound || (ac_->getUid(idx) == convexPolyhedronUid_);
            }
            idxMappedConvex++;
         }
      }
      WALBERLA_CHECK(!convexPolyhedronParticles.empty(),
                     "Phase 4e convex-polyhedron mapping requires at least one selected ConvexPolyhedron particle.")
      WALBERLA_CHECK(configuredConvexPolyhedronFound || convexPolyhedronUid_ == id_t(0),
                     "Phase 4e convex-polyhedron mapping could not find the configured ConvexPolyhedron UID among the selected particles.")
      // Reason for edit end: Phase 4e expands the convex mapper from one configured particle UID to every selected ConvexPolyhedron particle so a rigid moving body can be assembled from multiple convex mesh pieces.

      auto nOverlappingParticlesField =
         block->getData< nOverlappingParticlesFieldGPU_T >(particleAndVolumeFractionSoA_.nOverlappingParticlesFieldID);
      auto BsField  = block->getData< BsFieldGPU_T >(particleAndVolumeFractionSoA_.BsFieldID);
      auto idxField = block->getData< idxFieldGPU_T >(particleAndVolumeFractionSoA_.idxFieldID);
      auto BField   = block->getData< BFieldGPU_T >(particleAndVolumeFractionSoA_.BFieldID);

      // Reason for edit start: Phase 4e launches the convex mapper once per convex piece, clearing the overlap fields only on the first launch and normalizing them only on the last launch so all pieces contribute to one rigid-body overlap state.
      for (size_t convexPieceIdx = size_t(0); convexPieceIdx < convexPolyhedronParticles.size(); ++convexPieceIdx)
      {
         const size_t convexPolyhedronParticleIdx = convexPolyhedronParticles[convexPieceIdx].first;
         const size_t convexPolyhedronIdxMapped = convexPolyhedronParticles[convexPieceIdx].second;
         WALBERLA_CHECK_EQUAL(ac_->getShape(convexPolyhedronParticleIdx)->getShapeType(),
                              mesa_pd::data::ConvexPolyhedron::SHAPE_TYPE,
                              "Phase 4e convex-polyhedron mapping requires every selected convex piece to carry a ConvexPolyhedron shape.")
         const auto* convexPolyhedron =
            static_cast< const mesa_pd::data::ConvexPolyhedron* >(ac_->getShape(convexPolyhedronParticleIdx));
         const auto& convexMesh = convexPolyhedron->getMesh();
         WALBERLA_CHECK(convexMesh.has_face_normals(),
                        "Phase 4e convex-polyhedron mapping requires face normals on every ConvexPolyhedron mesh piece.")
         const uint_t numFaces = uint_t(convexMesh.n_faces());
         WALBERLA_CHECK_GREATER(numFaces, uint_t(0),
                                "Phase 4e convex-polyhedron mapping requires every ConvexPolyhedron mesh piece to have at least one face.")

         real_t* faceNormals_h = (real_t*) malloc(size_t(numFaces) * size_t(3) * sizeof(real_t));
         real_t* facePoints_h  = (real_t*) malloc(size_t(numFaces) * size_t(3) * sizeof(real_t));
         uint_t faceIdx = uint_t(0);
         for (const auto faceHandle : convexMesh.faces())
         {
            const auto normal = convexMesh.normal(faceHandle);
            const auto vertexHandle = convexMesh.to_vertex_handle(convexMesh.halfedge_handle(faceHandle));
            const auto point = convexMesh.point(vertexHandle);
            for (uint_t d = uint_t(0); d < uint_t(3); ++d)
            {
               faceNormals_h[size_t(faceIdx) * size_t(3) + size_t(d)] = normal[int_c(d)];
               facePoints_h[size_t(faceIdx) * size_t(3) + size_t(d)]  = point[int_c(d)];
            }
            faceIdx++;
         }

         real_t* faceNormals = nullptr;
         WALBERLA_GPU_CHECK(gpuMalloc(&faceNormals, size_t(numFaces) * size_t(3) * sizeof(real_t)));
         WALBERLA_GPU_CHECK(gpuMemcpy(faceNormals, faceNormals_h, size_t(numFaces) * size_t(3) * sizeof(real_t),
                                      gpuMemcpyHostToDevice));
         real_t* facePoints = nullptr;
         WALBERLA_GPU_CHECK(gpuMalloc(&facePoints, size_t(numFaces) * size_t(3) * sizeof(real_t)));
         WALBERLA_GPU_CHECK(gpuMemcpy(facePoints, facePoints_h, size_t(numFaces) * size_t(3) * sizeof(real_t),
                                      gpuMemcpyHostToDevice));
         free(faceNormals_h);
         free(facePoints_h);

         auto myKernel = walberla::gpu::make_kernel(&(convexPolyhedronMapping< Weighting_T >) );
         myKernel.addFieldIndexingParam(walberla::gpu::FieldIndexing< uint_t >::xyz(*nOverlappingParticlesField));
         myKernel.addFieldIndexingParam(walberla::gpu::FieldIndexing< real_t >::xyz(*BsField));
         myKernel.addFieldIndexingParam(walberla::gpu::FieldIndexing< id_t >::xyz(*idxField));
         myKernel.addFieldIndexingParam(walberla::gpu::FieldIndexing< real_t >::xyz(*BField));
         myKernel.addParam(particleAndVolumeFractionSoA_.omega_);

         const Vector3< real_t > convexPolyhedronPosition = ac_->getPosition(convexPolyhedronParticleIdx);
         const auto convexPolyhedronRotationTranspose =
            ac_->getRotation(convexPolyhedronParticleIdx).getMatrix().getTranspose();
         myKernel.addParam(double3{ convexPolyhedronPosition[0], convexPolyhedronPosition[1], convexPolyhedronPosition[2] });
         myKernel.addParam(double3{ convexPolyhedronRotationTranspose[0], convexPolyhedronRotationTranspose[1],
                                    convexPolyhedronRotationTranspose[2] });
         myKernel.addParam(double3{ convexPolyhedronRotationTranspose[3], convexPolyhedronRotationTranspose[4],
                                    convexPolyhedronRotationTranspose[5] });
         myKernel.addParam(double3{ convexPolyhedronRotationTranspose[6], convexPolyhedronRotationTranspose[7],
                                    convexPolyhedronRotationTranspose[8] });
         myKernel.addParam(faceNormals);
         myKernel.addParam(facePoints);
         myKernel.addParam(numFaces);
         myKernel.addParam(convexPolyhedron->getBoundingSphereRadius());
         const Vector3< real_t > blockStart = block->getAABB().minCorner();
         myKernel.addParam(double3{ blockStart[0], blockStart[1], blockStart[2] });
         myKernel.addParam(block->getAABB().xSize() / real_t(nOverlappingParticlesField->xSize()));
         myKernel.addParam(id_t(convexPolyhedronIdxMapped));
         myKernel.addParam(convexPieceIdx == size_t(0));
         myKernel.addParam(convexPieceIdx + size_t(1) == convexPolyhedronParticles.size());
         myKernel();
         WALBERLA_GPU_CHECK(gpuDeviceSynchronize());
         WALBERLA_GPU_CHECK(gpuFree(faceNormals));
         WALBERLA_GPU_CHECK(gpuFree(facePoints));
      }
      // Reason for edit end: Phase 4e launches the convex mapper once per convex piece, clearing the overlap fields only on the first launch and normalizing them only on the last launch so all pieces contribute to one rigid-body overlap state.
   }

   shared_ptr< StructuredBlockStorage > blockStorage_;
   const shared_ptr< ParticleAccessor_T > ac_;
   const id_t convexPolyhedronUid_;
   ParticleAndVolumeFractionSoA_T< Weighting_T >& particleAndVolumeFractionSoA_;
   const ParticleSelector_T& mappingParticleSelector_;
};
// Reason for edit end: Phase 4c adds one ConvexPolyhedron mapping sweep that mirrors the existing box sweep plumbing so a single mesh-backed body can fill the shared PSM overlap fields without disturbing the sphere or box implementations.
#endif

} // namespace gpu
} // namespace psm
} // namespace lbm_mesapd_coupling
} // namespace walberla
