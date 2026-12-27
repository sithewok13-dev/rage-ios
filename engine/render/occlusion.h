// What stands behind walls need not be drawn. The large opaque triangles of a level that never move are drawn into a
// small picture of distances here, by the processor, before anything is sent to the GPU; whatever lies behind all of it
// is left out. In doubt a thing counts as seen: along the free edges of a wall only pixels that it covers completely
// count, and with the farthest distance in them. What hills hide is found first, see horizon.h.
#pragma once
#include <vector>

#include "engine/render/draw_list.h"
#include "engine/render/horizon.h"

namespace rage {

class Occluders {
public:
    static constexpr int kWidth = 256, kHeight = 128;
    // `leastArea`: of a triangle, in square metres. Smaller ones cost as much and hide little. Where there are more than
    // `most` of that size, only larger ones are taken.
    void build(const Scene& scene, const DrawList& list, float leastArea = 0.5f, size_t most = 600000, unsigned threads = 4);

    // Takes out of both lists what cannot be seen. That is not tried where there is little to draw, and not all the
    // time where it has saved little; false then.
    bool leaveOut(const Mat4& viewProjection, Vec3 eye, float nearPlane, const DrawList& list, VisibleSet& still, DynamicDraws& moving);

    void wake() { pause_ = 0; }  // for pictures that do not follow each other: the next one is tried in any case

    // The steps of that. draw() takes the nearest walls first and no more than `most` triangles.
    void draw(const Mat4& viewProjection, Vec3 eye, float nearPlane, size_t most = 5000);
    bool hidden(const Aabb& bounds) const;

    size_t triangles() const { return triangles_.size(); }
    const Horizon& horizon() const { return horizon_; }
    size_t bytes() const { return horizon_.bytes() + vertices_.capacity() * sizeof(Vec3) + triangles_.capacity() * sizeof(Triangle) + groups_.capacity() * sizeof(Group); }
    size_t leftOut() const { return leftOut_; }  // draws, by the last leaveOut()
    size_t drawn() const { return drawn_; }  // triangles, in the last picture

private:
    static constexpr uint16_t kOpen = 0xffff, kJoined = 0xfffe;
    enum : uint8_t { kAway, kFlatly, kFacing };  // how a triangle is seen
    static constexpr size_t kLeastDraws = 300, kLeastForHills = 100;
    static constexpr int kPause = 30;  // pictures
    // Numbers count from the start of the group.
    struct Triangle {
        uint16_t v[3];
        // What is at the edge from v[i] to v[i + 1]: another triangle of the group, one of another group that lies
        // flat beside this one (kJoined), or nothing.
        uint16_t beside[3];
    };
    struct Group {  // the triangles of one DrawItem, or some of them
        Aabb bounds, whole;  // of its triangles here, of all
        uint32_t first, count, firstVertex, vertexCount;
        float nearDistance, drawDistance;  // see Submesh
        bool twoSided;
    };
    struct Corner {
        float x, y, w;
        Vec4 clip;
    };
    void fill(const Corner& a, const Corner& b, const Corner& c, const bool open[3], float beside);
    void cutAndFill(const Corner* const corners[3], const bool open[3], float beside);
    Corner corner(Vec4 clip) const;

    Horizon horizon_;
    std::vector<Vec3> vertices_;
    std::vector<Triangle> triangles_;
    std::vector<Group> groups_;
    std::vector<float> nearness_, least_;  // 1 / distance of every pixel, and the least of every kTile x kTile
    Mat4 viewProjection_;
    float near_ = 1;
    size_t drawn_ = 0, leftOut_ = 0;
    int pause_ = 0;
    // Only for the time of a call.
    std::vector<Corner> corners_;
    std::vector<uint8_t> faces_, out_;
    std::vector<float> falls_;  // by triangle, see fill()
    std::vector<std::pair<float, uint32_t>> order_;
};

}  // namespace rage
