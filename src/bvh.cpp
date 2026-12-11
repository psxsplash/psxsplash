#include "bvh.hh"

namespace psxsplash {

void BVHManager::initialize(const BVHNode *nodes, uint16_t nodeCount,
                            const TriangleRef *triangleRefs,
                            uint16_t triangleRefCount) {
  m_nodes = nodes;
  m_nodeCount = nodeCount;
  m_triangleRefs = triangleRefs;
  m_triangleRefCount = triangleRefCount;
}


template <typename Test>
int BVHManager::collect(const Test &test, TriangleRef *outRefs,
                        int maxRefs) const {
  // Iterative traversal using explicit stack.
  uint16_t stack[32];
  int top = 0;
  int currentCount = 0;

  stack[top++] = 0;

  while (top > 0 && currentCount < maxRefs) {
    uint16_t idx = stack[--top];
    const BVHNode &node = m_nodes[idx];

    if (!test(node))
      continue;

    if (node.isLeaf()) {
      int count = node.triangleCount;
      int available = maxRefs - currentCount;
      if (count > available)
        count = available;
      for (int i = 0; i < count; i++) {
        outRefs[currentCount + i] = m_triangleRefs[node.firstTriangle + i];
      }
      currentCount += count;
      continue;
    }

    // Push right first so left is processed first (stack is LIFO)
    if (node.rightChild != 0xFFFF && top < 32) {
      stack[top++] = node.rightChild;
    }
    if (node.leftChild != 0xFFFF && top < 32) {
      stack[top++] = node.leftChild;
    }
  }

  return currentCount;
}

int BVHManager::cullFrustum(const Frustum &frustum, TriangleRef *outRefs,
                            int maxRefs) const {
  if (!isLoaded() || m_nodeCount == 0)
    return 0;

  return collect([&](const BVHNode &node) { return frustum.testAABB(node); },
                 outRefs, maxRefs);
}

int BVHManager::queryRegion(int32_t minX, int32_t minY, int32_t minZ,
                            int32_t maxX, int32_t maxY, int32_t maxZ,
                            TriangleRef *outRefs, int maxRefs) const {
  if (!isLoaded() || m_nodeCount == 0)
    return 0;

  return collect(
      [&](const BVHNode &node) {
        return aabbOverlap(node, minX, minY, minZ, maxX, maxY, maxZ);
      },
      outRefs, maxRefs);
}

bool BVHManager::aabbOverlap(const BVHNode &node, int32_t qMinX, int32_t qMinY,
                             int32_t qMinZ, int32_t qMaxX, int32_t qMaxY,
                             int32_t qMaxZ) {
  if (node.maxX < qMinX || node.minX > qMaxX)
    return false;
  if (node.maxY < qMinY || node.minY > qMaxY)
    return false;
  if (node.maxZ < qMinZ || node.minZ > qMaxZ)
    return false;
  return true;
}

} // namespace psxsplash
