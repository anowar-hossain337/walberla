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
//! \file PSMSweepCollection.h
//! \ingroup lbm_mesapd_coupling
//! \author Samuel Kemmler <samuel.kemmler@fau.de>
//
//======================================================================================================================

#pragma once

#ifdef WALBERLA_BUILD_WITH_GPU_SUPPORT
#   include "lbm_mesapd_coupling/partially_saturated_cells_method/codegen/PSMWrapperSweepsGPU.h"
#   include "lbm_mesapd_coupling/partially_saturated_cells_method/codegen/ParticleAndVolumeFractionMappingSweepsGPU.h"
#else
#   include "lbm_mesapd_coupling/partially_saturated_cells_method/codegen/PSMWrapperSweepsCPU.h"
#   include "lbm_mesapd_coupling/partially_saturated_cells_method/codegen/ParticleAndVolumeFractionMappingSweepsCPU.h"
#endif

#include <memory>

namespace walberla
{
namespace lbm_mesapd_coupling
{
namespace psm
{
namespace gpu
{

// The deviceSyncWrapper can be used so that the timeloop measures the correct device runtime
inline auto deviceSyncWrapper = [](std::function< void(IBlock*) > sweep) {
   return [sweep](IBlock* b) {
      sweep(b);
#ifdef WALBERLA_BUILD_WITH_GPU_SUPPORT
      WALBERLA_GPU_CHECK(gpuDeviceSynchronize());
#endif
   };
};

// Reason for edit start: Phase 4a keeps sphere and box mapping available under one PSM collection so the app can switch representations without duplicating the downstream velocity and force sweeps.
enum class ParticleMappingRepresentation
{
   sphere,
   box,
   convexPolyhedron
};
// Reason for edit end: Phase 4a keeps sphere and box mapping available under one PSM collection so the app can switch representations without duplicating the downstream velocity and force sweeps.

template< typename ParticleAccessor_T, typename ParticleSelector_T, int Weighting_T >
class PSMSweepCollection
{
 public:
   PSMSweepCollection(const shared_ptr< StructuredBlockStorage >& bs, const shared_ptr< ParticleAccessor_T >& ac,
                      const ParticleSelector_T& ps,
                      ParticleAndVolumeFractionSoA_T< Weighting_T >& particleAndVolumeFractionSoA,
                      const Vector3< uint_t > particleSubBlockSize = Vector3< uint_t >(10),
                      const ParticleMappingRepresentation particleMappingRepresentation = ParticleMappingRepresentation::sphere,
                      const id_t boxUid = id_t(0),
                      const Vector3< real_t > boxEdgeLength = Vector3< real_t >(real_t(1)))
      : setParticleVelocitiesSweep(SetParticleVelocitiesSweep< ParticleAccessor_T, ParticleSelector_T, Weighting_T >(
           bs, ac, ps, particleAndVolumeFractionSoA)),
        reduceParticleForcesSweep(ReduceParticleForcesSweep< ParticleAccessor_T, ParticleSelector_T, Weighting_T >(
           bs, ac, ps, particleAndVolumeFractionSoA))
   {
      // Reason for edit start: Phase 4a selects the sphere or box mapping sweep at construction time while preserving the existing shared particle-velocity and force-reduction sweeps.
      if (particleMappingRepresentation == ParticleMappingRepresentation::sphere)
      {
         sphereFractionMappingSweep_ =
            std::make_unique< SphereFractionMappingSweep< ParticleAccessor_T, ParticleSelector_T, Weighting_T > >(
               bs, ac, ps, particleAndVolumeFractionSoA, particleSubBlockSize);
         particleMappingSweep = [this](IBlock* block) { (*sphereFractionMappingSweep_)(block); };
      }
      else if (particleMappingRepresentation == ParticleMappingRepresentation::box)
      {
#ifdef WALBERLA_BUILD_WITH_GPU_SUPPORT
         boxFractionMappingSweep_ =
            std::make_unique< BoxFractionMappingSweep< ParticleAccessor_T, ParticleSelector_T, Weighting_T > >(
               bs, ac, boxUid, boxEdgeLength, particleAndVolumeFractionSoA, ps);
         particleMappingSweep = [this](IBlock* block) { (*boxFractionMappingSweep_)(block); };
#else
         WALBERLA_ABORT("Phase 4a box mapping in PSMSweepCollection currently requires GPU support.")
#endif
      }
      // Reason for edit start: Phase 4c adds a third additive mapping branch so one ConvexPolyhedron prototype can reuse the existing shared velocity and force-reduction sweeps without disturbing the sphere or box paths.
      else
      {
#if defined(WALBERLA_BUILD_WITH_GPU_SUPPORT) && defined(WALBERLA_MESAPD_CONVEX_POLYHEDRON_AVAILABLE)
         convexPolyhedronFractionMappingSweep_ =
            std::make_unique< ConvexPolyhedronFractionMappingSweep< ParticleAccessor_T, ParticleSelector_T, Weighting_T > >(
               bs, ac, boxUid, particleAndVolumeFractionSoA, ps);
         particleMappingSweep = [this](IBlock* block) { (*convexPolyhedronFractionMappingSweep_)(block); };
#elif !defined(WALBERLA_BUILD_WITH_GPU_SUPPORT)
         WALBERLA_ABORT("Phase 4c convex-polyhedron mapping in PSMSweepCollection currently requires GPU support.")
#else
         WALBERLA_ABORT("Phase 4c convex-polyhedron mapping in PSMSweepCollection requires OpenMesh-backed ConvexPolyhedron support.")
#endif
      }
      // Reason for edit end: Phase 4c adds a third additive mapping branch so one ConvexPolyhedron prototype can reuse the existing shared velocity and force-reduction sweeps without disturbing the sphere or box paths.
      // Reason for edit end: Phase 4a selects the sphere or box mapping sweep at construction time while preserving the existing shared particle-velocity and force-reduction sweeps.
   }
   std::function< void(IBlock*) > particleMappingSweep;
   SetParticleVelocitiesSweep< ParticleAccessor_T, ParticleSelector_T, Weighting_T > setParticleVelocitiesSweep;
   ReduceParticleForcesSweep< ParticleAccessor_T, ParticleSelector_T, Weighting_T > reduceParticleForcesSweep;

 private:
   std::unique_ptr< SphereFractionMappingSweep< ParticleAccessor_T, ParticleSelector_T, Weighting_T > >
      sphereFractionMappingSweep_;
#ifdef WALBERLA_BUILD_WITH_GPU_SUPPORT
   std::unique_ptr< BoxFractionMappingSweep< ParticleAccessor_T, ParticleSelector_T, Weighting_T > >
      boxFractionMappingSweep_;
#ifdef WALBERLA_MESAPD_CONVEX_POLYHEDRON_AVAILABLE
   std::unique_ptr< ConvexPolyhedronFractionMappingSweep< ParticleAccessor_T, ParticleSelector_T, Weighting_T > >
      convexPolyhedronFractionMappingSweep_;
#endif
#endif
};

template< typename SweepCollection, typename PSMSweep >
void addPSMSweepsToTimeloop(SweepTimeloop& timeloop, SweepCollection& psmSweepCollection, PSMSweep& psmSweep,
                            bool synchronize = true)
{
   if (synchronize)
   {
      timeloop.add() << Sweep(deviceSyncWrapper(psmSweepCollection.particleMappingSweep), "Particle mapping");
      timeloop.add() << Sweep(deviceSyncWrapper(psmSweepCollection.setParticleVelocitiesSweep),
                              "Set particle velocities");
      timeloop.add() << Sweep(deviceSyncWrapper(psmSweep), "PSM sweep");
      timeloop.add() << Sweep(deviceSyncWrapper(psmSweepCollection.reduceParticleForcesSweep),
                              "Reduce particle forces");
   }
   else
   {
      timeloop.add() << Sweep(psmSweepCollection.particleMappingSweep, "Particle mapping");
      timeloop.add() << Sweep(psmSweepCollection.setParticleVelocitiesSweep, "Set particle velocities");
      timeloop.add() << Sweep(psmSweep, "PSM sweep");
      timeloop.add() << Sweep(psmSweepCollection.reduceParticleForcesSweep, "Reduce particle forces");
   };
}

template< typename SweepCollection, typename PSMSweep, typename Communication >
void addPSMSweepsToTimeloops(SweepTimeloop& commTimeloop, SweepTimeloop& timeloop, Communication& comm,
                             SweepCollection& psmSweepCollection, PSMSweep& psmSweep, bool synchronize = true)
{
   if (synchronize)
   {
      commTimeloop.add() << BeforeFunction([&]() { comm.startCommunication(); })
                         << Sweep(deviceSyncWrapper(psmSweepCollection.particleMappingSweep), "Particle mapping");
      commTimeloop.add() << Sweep(deviceSyncWrapper(psmSweepCollection.setParticleVelocitiesSweep),
                                  "Set particle velocities");
      commTimeloop.add() << Sweep(deviceSyncWrapper(psmSweep.getInnerSweep()), "PSM inner sweep")
                         << AfterFunction([&]() { comm.wait(); }, "LBM Communication (wait)");
      timeloop.add() << Sweep(deviceSyncWrapper(psmSweep.getOuterSweep()), "PSM outer sweep");
      timeloop.add() << Sweep(deviceSyncWrapper(psmSweepCollection.reduceParticleForcesSweep),
                              "Reduce particle forces");
   }
   else
   {
      commTimeloop.add() << BeforeFunction([&]() { comm.startCommunication(); })
                         << Sweep(psmSweepCollection.particleMappingSweep, "Particle mapping");
      commTimeloop.add() << Sweep(psmSweepCollection.setParticleVelocitiesSweep, "Set particle velocities");
      commTimeloop.add() << Sweep(psmSweep.getInnerSweep(), "PSM inner sweep")
                         << AfterFunction([&]() { comm.wait(); }, "LBM Communication (wait)");
      timeloop.add() << Sweep(psmSweep.getOuterSweep(), "PSM outer sweep");
      timeloop.add() << Sweep(psmSweepCollection.reduceParticleForcesSweep, "Reduce particle forces");
   };
}

} // namespace gpu
} // namespace psm
} // namespace lbm_mesapd_coupling
} // namespace walberla
