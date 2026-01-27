# Lambda Function Examples for Flexible Boundary Detection

## Why Lambda Functions?

Lambda functions make boundary detection **explicit, flexible, and reusable**. Instead of relying on mesh colors or hard-coded logic, you can customize detection criteria on-the-fly.

## Basic Examples (Current Implementation)

### 1. Mesh Obstacle Detection (Distance-Based)

```cpp
auto isCellInsideMesh = [&](const Cell& cell, IBlock* block) -> bool {
   Vector3<real_t> cellCenter = blocks->getBlockLocalCellCenter(*block, cell);
   real_t distance = distanceOctree->sqSignedDistance(cellCenter);
   return distance < real_c(0); // negative = inside mesh
};
```

**Works with ANY mesh geometry!** No color coding required.

### 2. Domain Boundary Detection

```cpp
// Inflow at domain entrance
auto inflowLinks = [&](const Cell& cell, IBlock* block) -> bool {
   Cell globalCell = cell;
   blocks->transformBlockLocalToGlobalCell(globalCell, block);
   return globalCell.x() <= blocks->getDomainCellBB().xMin();
};

// Outflow at domain exit
auto outflowLinks = [&](const Cell& cell, IBlock* block) -> bool {
   Cell globalCell = cell;
   blocks->transformBlockLocalToGlobalCell(globalCell, block);
   return globalCell.x() >= blocks->getDomainCellBB().xMax();
};
```

## Advanced Examples

### 3. Partial Inflow (Only Bottom Half)

```cpp
auto partialInflowLinks = [&](const Cell& cell, IBlock* block) -> bool {
   Cell globalCell = cell;
   blocks->transformBlockLocalToGlobalCell(globalCell, block);
   Vector3<real_t> cellCenter = blocks->getCellCenter(globalCell);
   
   // Only inflow on bottom half of inlet
   return (globalCell.x() <= blocks->getDomainCellBB().xMin()) &&
          (cellCenter.z() < domainAABB.zMax() / 2.0);
};
```

**Use case:** Simulating inlet with partial blockage

### 4. Multi-Region Mesh Detection

```cpp
// Detect main body vs. small features
auto isLargeObstacle = [&](const Cell& cell, IBlock* block) -> bool {
   Vector3<real_t> cellCenter = blocks->getBlockLocalCellCenter(*block, cell);
   real_t distance = distanceOctree->sqSignedDistance(cellCenter);
   
   if (distance >= 0) return false; // Outside mesh
   
   // Check if inside main body (far from surface)
   return distance < real_c(-0.5 * dx); // More than 0.5 cells inside
};

auto isSurfaceLayer = [&](const Cell& cell, IBlock* block) -> bool {
   Vector3<real_t> cellCenter = blocks->getBlockLocalCellCenter(*block, cell);
   real_t distance = distanceOctree->sqSignedDistance(cellCenter);
   
   // Thin layer near surface
   return (distance < 0) && (distance >= real_c(-0.5 * dx));
};
```

**Use case:** Different boundary treatments for surface vs. interior

### 5. Flow Direction Dependent Boundaries

```cpp
auto inflowOrOutflow = [&](const Cell& cell, IBlock* block, 
                          const Vector3<real_t>& localVelocity) -> std::string {
   Cell globalCell = cell;
   blocks->transformBlockLocalToGlobalCell(globalCell, block);
   
   if (globalCell.x() <= blocks->getDomainCellBB().xMin()) {
      // Velocity pointing inward = inflow, outward = outflow
      return localVelocity.x() > 0 ? "inflow" : "outflow";
   }
   return "none";
};
```

**Use case:** Adaptive boundaries based on local flow

### 6. Region-Based Boundary Types

```cpp
// Different boundary conditions in different regions
auto regionBasedBoundary = [&](const Cell& cell, IBlock* block) -> std::string {
   Vector3<real_t> cellCenter = blocks->getBlockLocalCellCenter(*block, cell);
   
   // Check which region we're in
   if (cellCenter.y() < domainAABB.ySize() / 3.0) {
      return "noSlip";  // Bottom third
   } else if (cellCenter.y() > 2.0 * domainAABB.ySize() / 3.0) {
      return "freeSlip"; // Top third
   } else {
      return "slip";     // Middle third
   }
};
```

**Use case:** Ground effect simulations with different wall treatments

### 7. Time-Dependent Boundaries

```cpp
// Pulsating inflow
auto pulsatingInflow = [&](const Cell& cell, IBlock* block, uint_t timestep) -> bool {
   Cell globalCell = cell;
   blocks->transformBlockLocalToGlobalCell(globalCell, block);
   
   if (globalCell.x() > blocks->getDomainCellBB().xMin()) return false;
   
   // Only active during certain time windows
   real_t phase = real_c(2.0 * M_PI * timestep / 100.0);
   return std::sin(phase) > 0; // Active half the time
};
```

**Use case:** Pulsating/oscillating flows

### 8. Proximity-Based Detection

```cpp
// Detect cells near mesh surface (for refinement, turbulence models, etc.)
auto nearSurface = [&](const Cell& cell, IBlock* block, real_t threshold) -> bool {
   Vector3<real_t> cellCenter = blocks->getBlockLocalCellCenter(*block, cell);
   real_t distance = std::sqrt(std::abs(distanceOctree->sqSignedDistance(cellCenter)));
   
   // Within threshold distance of mesh surface
   return distance < threshold;
};

// Usage: nearSurface(cell, block, 3.0 * dx) // Within 3 cells of surface
```

**Use case:** Wall-resolved turbulence, boundary layer meshing

### 9. Multiple Mesh Objects

```cpp
// If you have multiple meshes (e.g., main body + wings)
auto mainBodyObstacle = [&](const Cell& cell, IBlock* block) -> bool {
   Vector3<real_t> cellCenter = blocks->getBlockLocalCellCenter(*block, cell);
   real_t distance = mainBodyOctree->sqSignedDistance(cellCenter);
   return distance < real_c(0);
};

auto wingObstacle = [&](const Cell& cell, IBlock* block) -> bool {
   Vector3<real_t> cellCenter = blocks->getBlockLocalCellCenter(*block, cell);
   real_t distance = wingOctree->sqSignedDistance(cellCenter);
   return distance < real_c(0);
};

// Apply different boundary conditions to each
auto isMovingBoundary = wingObstacle; // Wings might move
auto isStaticBoundary = mainBodyObstacle; // Body is static
```

**Use case:** Aircraft simulation with separate fuselage and control surfaces

### 10. Geometric Constraints

```cpp
// Only mark as obstacle if certain geometric conditions are met
auto smartObstacle = [&](const Cell& cell, IBlock* block) -> bool {
   Vector3<real_t> cellCenter = blocks->getBlockLocalCellCenter(*block, cell);
   real_t distance = distanceOctree->sqSignedDistance(cellCenter);
   
   if (distance >= 0) return false; // Outside mesh
   
   // Additional constraints
   real_t x = cellCenter.x();
   real_t y = cellCenter.y();
   real_t z = cellCenter.z();
   
   // Only mark as obstacle if:
   // - Inside mesh AND
   // - In specific geometric region AND
   // - Meets some criterion
   return (x > 0.2 * domainAABB.xSize()) && 
          (z < 0.8 * domainAABB.zSize());
};
```

**Use case:** Partial geometry activation, multi-phase setups

## Combining Lambdas

You can compose complex boundary logic:

```cpp
// Logical combinations
auto complexBoundary = [&](const Cell& cell, IBlock* block) -> bool {
   return (isCellInsideMesh(cell, block) || nearSurface(cell, block, 2*dx)) 
          && !inflowLinks(cell, block);
};

// Sequential checks
auto efficientBoundary = [&](const Cell& cell, IBlock* block) -> bool {
   // Fast check first
   if (!roughCheck(cell, block)) return false;
   
   // Expensive check only if needed
   return expensiveDistanceComputation(cell, block);
};
```

## Usage with Code-Generated Boundaries

Once you generate boundary factories, use lambdas with them:

```cpp
// NoSlip on mesh obstacles
auto noSlip = gen::NoSlipFactory{blocks, pdfFieldId}.selectLinks([&](auto link) {
    return isCellInsideMesh(link.cell(), link.block());
});

// UBB (moving wall) on specific region
auto movingWall = gen::UBBFactory{blocks, pdfFieldId, wallVelocity}.selectLinks([&](auto link) {
    return isMovingBoundary(link.cell(), link.block());
});

// Outflow with smart detection
auto smartOutflow = gen::OutflowFactory{blocks, pdfFieldId}.selectLinks([&](auto link) {
    Cell cell = link.cell();
    auto velocity = getCurrentVelocity(cell, link.block());
    return outflowLinks(cell, link.block()) && velocity.x() > 0;
});
```

## Benefits Over Color-Based Approach

| Color-Based (04_LBComplexGeometry) | Lambda-Based (This Hybrid) |
|-----------------------------------|---------------------------|
| Requires mesh preprocessing | Works with any mesh |
| Fixed at mesh creation time | Dynamic, runtime logic |
| Limited to color palette | Unlimited conditions |
| Hard to modify | Easy to modify |
| No runtime info access | Full access to flow state |
| One boundary per color | Combine multiple conditions |

## Performance Considerations

**Lambda overhead**: Modern compilers inline lambda functions, so there's **no runtime overhead** compared to manual if-statements.

**Distance queries**: The octree distance query is O(log N) where N is mesh size. For large meshes, cache results:

```cpp
// Cache distance field if queries are expensive
std::unordered_map<Cell, real_t> distanceCache;

auto cachedDistance = [&](const Cell& cell, IBlock* block) -> real_t {
   if (distanceCache.find(cell) == distanceCache.end()) {
      Vector3<real_t> pos = blocks->getBlockLocalCellCenter(*block, cell);
      distanceCache[cell] = distanceOctree->sqSignedDistance(pos);
   }
   return distanceCache[cell];
};
```

## Debugging Lambda Boundaries

Add logging to understand what's being detected:

```cpp
auto debugMeshBoundary = [&](const Cell& cell, IBlock* block) -> bool {
   Vector3<real_t> cellCenter = blocks->getBlockLocalCellCenter(*block, cell);
   real_t distance = distanceOctree->sqSignedDistance(cellCenter);
   
   bool isInside = distance < real_c(0);
   
   if (isInside) {
      WALBERLA_LOG_INFO("Cell " << cell << " inside mesh, dist=" << distance);
   }
   
   return isInside;
};
```

## Conclusion

Lambda-based boundary detection gives you:
- ✅ **Flexibility**: Any detection logic you can imagine
- ✅ **Clarity**: Explicit, readable boundary conditions
- ✅ **Power**: Access to full simulation state
- ✅ **Reusability**: Same code, different geometries
- ✅ **Composability**: Combine multiple conditions easily

This is the key advantage of the hybrid approach over traditional color-based methods!
