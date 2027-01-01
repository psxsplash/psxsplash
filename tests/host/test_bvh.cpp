// Host tests for the walk of a scene's BVH (src/world/bvh.cpp), compiled natively:
// it must find the triangles that testing every node on its own does.

#include <stdlib.h>

#include <vector>

#include "world/bvh.hh"

#include "testing.hh"

using namespace psxsplash;

namespace {

int32_t between(int32_t lo, int32_t hi) { return lo + rand() % (hi - lo + 1); }

struct Tree {
    std::vector<BVHNode> nodes;
    std::vector<TriangleRef> refs;

    // Children after their parent and leaves' triangles in that order, as the exporter writes them.
    explicit Tree(int depth) {
        nodes.push_back({-60000, -20000, -60000, 60000, 20000, 60000, 0xffff, 0xffff, 0, 0});
        std::vector<int> left{depth};
        for (size_t i = 0; i < nodes.size(); i++) {
            if (left[i] == 0 || (i > 0 && rand() % 8 == 0)) {
                nodes[i].firstTriangle = uint16_t(refs.size());
                nodes[i].triangleCount = uint16_t(between(1, 9));
                for (int t = 0; t < nodes[i].triangleCount; t++) refs.push_back({uint16_t(i), uint16_t(t)});
                continue;
            }
            for (int c = 0; c < 2; c++) {
                BVHNode n = nodes[i];
                n.leftChild = n.rightChild = 0xffff;
                int32_t* lo = &n.minX;
                int32_t* hi = &n.maxX;
                const int axis = rand() % 3;
                const int32_t cut = between(lo[axis], hi[axis]);
                (c ? lo : hi)[axis] = cut;
                (c ? nodes[i].rightChild : nodes[i].leftChild) = uint16_t(nodes.size());
                nodes.push_back(n);
                left.push_back(left[i] - 1);
            }
        }
    }

    // Returns how many leaves it found.
    int everyNode(const Frustum& f, int i, std::vector<uint16_t>& out) const {
        const BVHNode& n = nodes[size_t(i)];
        if (!f.testAABB(n)) return 0;
        if (n.isLeaf()) {
            for (int t = 0; t < n.triangleCount; t++) out.push_back(uint16_t(n.firstTriangle + t));
            return 1;
        }
        const int left = everyNode(f, n.leftChild, out);
        return left + everyNode(f, n.rightChild, out);
    }
};

}  // namespace

TEST(finds_the_same_triangles_in_the_same_order) {
    srand(1);
    int some = 0, inside = 0, merged = 0;
    for (int round = 0; round < 400; round++) {
        const Tree tree(between(0, 7));
        BVHManager bvh;
        bvh.initialize(tree.nodes.data(), uint16_t(tree.nodes.size()), tree.refs.data(), uint16_t(tree.refs.size()));
        for (int view = 0; view < 20; view++) {
            Frustum f;
            for (auto& p : f.planes)
                p = {between(-4096, 4096), between(-4096, 4096), between(-4096, 4096), between(view < 4 ? 80000 : -30000, 120000)};
            std::vector<uint16_t> want, got;
            const int leaves = tree.everyNode(f, 0, want);
            std::vector<RefRange> ranges(size_t(bvh.getLeafCount()));
            const int n = bvh.cullFrustum(f, ranges.data(), int(ranges.size()));
            for (int i = 0; i < n; i++)
                for (int t = 0; t < ranges[size_t(i)].count; t++) got.push_back(uint16_t(ranges[size_t(i)].first + t));
            CHECK_EQ(got == want, true);
            some += !want.empty() && want.size() < tree.refs.size();
            inside += want.size() == tree.refs.size();
            merged += n < leaves;
        }
    }
    // The control: views that cut the tree, and ones that hold all of it.
    CHECK_EQ(some > 500 && inside > 500 && merged > 500, true);
}

TEST(a_box_inside_needs_no_more_planes) {
    Frustum f;
    for (auto& p : f.planes) p = {4096, 0, 0, 1000};  // x >= -1000
    BVHNode n = {0, 0, 0, 10, 10, 10, 0xffff, 0xffff, 0, 1};
    CHECK_EQ(f.cutBy(n, Frustum::ALL_PLANES), 0u);
    n.minX = -1001;
    CHECK_EQ(f.cutBy(n, 0x5), 0x5u);
    n.maxX = -1001;
    CHECK_EQ(f.cutBy(n, 0x5), Frustum::OUTSIDE);
    CHECK_EQ(f.cutBy(n, 0), 0u);
}

int main() { return psxsplash::test::runAll(); }
