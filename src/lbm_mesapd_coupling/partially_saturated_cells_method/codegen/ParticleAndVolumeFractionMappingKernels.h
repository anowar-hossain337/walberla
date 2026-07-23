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
//! \file ParticleAndVolumeFractionMappingKernels.h
//! \ingroup lbm_mesapd_coupling
//! \author Samuel Kemmler <samuel.kemmler@fau.de>
//
//======================================================================================================================

#pragma once

#include "core/DataTypes.h"
#include "core/math/Vector3.h"

#include "gpu/FieldAccessor.h"

namespace walberla
{
namespace lbm_mesapd_coupling
{
namespace psm
{
namespace gpu
{

template< int Weighting_T >
__global__ void superSampling(walberla::gpu::FieldAccessor< uint_t > nOverlappingParticlesField,
                              walberla::gpu::FieldAccessor< real_t > BsField,
                              walberla::gpu::FieldAccessor< id_t > idxField,
                              walberla::gpu::FieldAccessor< real_t > BField, const real_t omega,
                              const real_t* __restrict__ const spherePositions,
                              const real_t* __restrict__ const sphereRadii, const double3 blockStart, const real_t dx,
                              const int3 nSamples, const size_t* __restrict__ const numParticlesSubBlocks,
                              const size_t* __restrict__ const particleIDsSubBlocks, const uint3 subBlocksPerDim);

template< int Weighting_T >
__global__ void
   linearApproximation(walberla::gpu::FieldAccessor< uint_t > nOverlappingParticlesField,
                       walberla::gpu::FieldAccessor< real_t > BsField, walberla::gpu::FieldAccessor< id_t > idxField,
                       walberla::gpu::FieldAccessor< real_t > BField, const real_t omega,
                       const real_t* __restrict__ const spherePositions, const real_t* __restrict__ const sphereRadii,
                       const real_t* __restrict__ const f_rs, const double3 blockStart, const real_t dx,
                       const size_t* __restrict__ const numParticlesSubBlocks,
                       const size_t* __restrict__ const particleIDsSubBlocks, const uint3 subBlocksPerDim);

template< int Weighting_T >
__global__ void boxMapping(walberla::gpu::FieldAccessor< uint_t > nOverlappingParticlesField,
                           walberla::gpu::FieldAccessor< real_t > BsField,
                           walberla::gpu::FieldAccessor< id_t > idxField, walberla::gpu::FieldAccessor< real_t > BField,
                           const real_t omega, const double3 boxCenter, const double3 boxHalfEdgeLength,
                           const double3 boxRotationTransposeRow0, const double3 boxRotationTransposeRow1,
                           const double3 boxRotationTransposeRow2, const double3 blockStart, const real_t dx,
                           const id_t idxMapped);

// Reason for edit start: Phase 4c declares a dedicated convex-polyhedron GPU mapper so one OpenMesh-backed MesaPD shape can populate the same Bs/B overlap fields as the existing sphere and box paths.
template< int Weighting_T >
__global__ void convexPolyhedronMapping(walberla::gpu::FieldAccessor< uint_t > nOverlappingParticlesField,
                                        walberla::gpu::FieldAccessor< real_t > BsField,
                                        walberla::gpu::FieldAccessor< id_t > idxField,
                                        walberla::gpu::FieldAccessor< real_t > BField, const real_t omega,
                                        const double3 particleCenter, const double3 particleRotationTransposeRow0,
                                        const double3 particleRotationTransposeRow1,
                                        const double3 particleRotationTransposeRow2,
                                        const real_t* __restrict__ const faceNormals,
                                        const real_t* __restrict__ const facePoints, const uint_t numFaces,
                                        const real_t boundingSphereRadius, const double3 blockStart, const real_t dx,
                                        // Reason for edit start: Phase 4e lets repeated convex-piece kernel launches decide whether to clear the overlap fields first and whether to do the final Bs normalization only after the last piece has been accumulated.
                                        const id_t idxMapped, const bool clearFields,
                                        const bool normalizeFractions);
                                        // Reason for edit end: Phase 4e lets repeated convex-piece kernel launches decide whether to clear the overlap fields first and whether to do the final Bs normalization only after the last piece has been accumulated.
// Reason for edit end: Phase 4c declares a dedicated convex-polyhedron GPU mapper so one OpenMesh-backed MesaPD shape can populate the same Bs/B overlap fields as the existing sphere and box paths.

} // namespace gpu
} // namespace psm
} // namespace lbm_mesapd_coupling
} // namespace walberla
