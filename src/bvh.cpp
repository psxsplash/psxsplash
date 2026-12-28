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

int BVHManager::cullFrustum(const Frustum &frustum, RefRange *out,
                            int maxRanges) const {
  if (!isLoaded() || m_nodeCount == 0)
    return 0;

  // Nodes to visit, each with the planes that cut its parent in the upper half.
  uint32_t stack[32];
  int top = 0;
  int count = 0;
  stack[top++] = Frustum::ALL_PLANES << 16;

  while (top > 0) {
    const uint32_t entry = stack[--top];
    const BVHNode &node = m_nodes[entry & 0xffff];
    uint32_t planes = entry >> 16;
    if (planes != 0) {
      planes = frustum.cutBy(node, planes);
      if (planes == Frustum::OUTSIDE)
        continue;
    }

    if (node.isLeaf()) {
      if (count > 0 && out[count - 1].first + out[count - 1].count == node.firstTriangle) {
        out[count - 1].count += node.triangleCount;
      } else {
        if (count == maxRanges)
          break;
        out[count++] = {node.firstTriangle, node.triangleCount};
      }
      continue;
    }

    // Push right first so left is processed first (stack is LIFO)
    if (node.rightChild != 0xFFFF && top < 32)
      stack[top++] = planes << 16 | node.rightChild;
    if (node.leftChild != 0xFFFF && top < 32)
      stack[top++] = planes << 16 | node.leftChild;
  }

  return count;
}

} // namespace psxsplash
