#include "engine/render/preview/software_renderer.h"

#include <memory>
#include <thread>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
#include "engine/render/preview/third_party/stb_image_write.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace rage {
namespace {

struct DecodedTexture {
    struct Level {
        int w, h;
        std::vector<uint8_t> px;
    };
    std::vector<Level> levels;
    bool srgb = false;
};

const float* srgbTable() {
    static const std::vector<float> t = [] {
        std::vector<float> v(256);
        for (int i = 0; i < 256; ++i) v[i] = srgbToLinear(i / 255.0f);
        return v;
    }();
    return t.data();
}

Vec4 sampleLevel(const DecodedTexture& t, const DecodedTexture::Level& l, float u, float v) {
    float x = (u - std::floor(u)) * l.w - 0.5f, y = (v - std::floor(v)) * l.h - 0.5f;
    int x0 = int(std::floor(x)), y0 = int(std::floor(y));
    float fx = x - x0, fy = y - y0;
    const float* lut = srgbTable();
    Vec4 sum;
    for (int k = 0; k < 4; ++k) {
        int xi = ((x0 + (k & 1)) % l.w + l.w) % l.w, yi = ((y0 + (k >> 1)) % l.h + l.h) % l.h;
        const uint8_t* p = &l.px[(size_t(yi) * l.w + xi) * 4];
        float w = ((k & 1) ? fx : 1 - fx) * ((k >> 1) ? fy : 1 - fy);
        Vec4 c = t.srgb ? Vec4{lut[p[0]], lut[p[1]], lut[p[2]], p[3] / 255.0f}
                        : Vec4{p[0] / 255.0f, p[1] / 255.0f, p[2] / 255.0f, p[3] / 255.0f};
        sum = sum + c * w;
    }
    return sum;
}

Vec4 sample(const DecodedTexture& t, float u, float v, float lod) {
    if (!std::isfinite(u) || !std::isfinite(v)) u = v = 0;
    lod = clampf(lod, 0, float(t.levels.size() - 1));  // also turns NaN into the top level
    if (!(lod >= 0)) lod = 0;
    size_t l0 = size_t(lod), l1 = std::min(l0 + 1, t.levels.size() - 1);
    Vec4 a = sampleLevel(t, t.levels[l0], u, v);
    float f = lod - l0;
    return f < 0.004f || l0 == l1 ? a : a * (1 - f) + sampleLevel(t, t.levels[l1], u, v) * f;
}

constexpr int kAttribs = 9;  // uv, colour rgba, world normal
struct ClipVertex {
    Vec4 pos;
    float a[kAttribs];
};

// A value that varies linearly over the screen: at(x, y) = c + x * dx + y * dy.
struct Plane {
    double dx, dy, c;
    double at(double x, double y) const { return c + x * dx + y * dy; }
};

struct RasterTriangle {
    double ex[3], ey[3], ec[3];  // edge functions, positive inside
    bool topLeft[3];
    Plane invW, attr[kAttribs];  // attributes are divided by w
    int x0, y0, x1, y1;
    uint32_t material, id;
    float flip;  // -1 when a two-sided surface shows its back
};

}  // namespace

Image renderSoftware(const Scene& s, const RenderParams& p, RenderStats* stats) {
    const int ss = int(std::max(1u, p.supersample)), W = int(p.width) * ss, H = int(p.height) * ss;
    Mat4 vp = perspectiveReversedInfinite(p.fovY, float(p.width) / float(p.height), p.nearPlane) * p.view;
    DrawList list;
    list.build(s);
    VisibleSet visible;
    list.cull(vp, p.eye, visible);
    std::vector<uint32_t> order = visible.solid;
    order.insert(order.end(), visible.blended.begin(), visible.blended.end());

    // Decode only what is on screen.
    std::vector<std::unique_ptr<DecodedTexture>> textures(s.textures.size());
    for (uint32_t i : order) {
        uint32_t t = s.materials[list.items()[i].material].albedoTexture;
        if (t == kNone || textures[t]) continue;
        auto d = std::make_unique<DecodedTexture>();
        const Texture& src = s.textures[t];
        d->srgb = src.srgb && src.format != TextureFormat::BC4 && src.format != TextureFormat::BC5;
        for (size_t l = 0; l < src.mips.size(); ++l)
            d->levels.push_back({int(src.mips[l].width), int(src.mips[l].height), decodeMip(src, l)});
        textures[t] = std::move(d);
    }

    std::vector<RasterTriangle> tris;
    std::vector<ClipVertex> cv;
    for (uint32_t itemIndex : order) {
        const DrawItem& item = list.items()[itemIndex];
        const Mesh& mesh = s.meshes[item.mesh];
        const Material& mat = s.materials[item.material];
        const Mat4& model = s.instances[item.instance].transform;
        const Mat4 mvp = vp * model;
        const NormalMatrix nm = normalMatrix(model);
        auto shadeVertex = [&](const Vertex& v) {
            ClipVertex c;
            c.pos = mvp * Vec4{v.position.x, v.position.y, v.position.z, 1};
            Vec3 n = normalize(nm * v.normal);
            const float a[kAttribs] = {v.uv.x, v.uv.y, v.color[0] / 255.0f, v.color[1] / 255.0f,
                                       v.color[2] / 255.0f, v.color[3] / 255.0f, n.x, n.y, n.z};
            std::copy(a, a + kAttribs, c.a);
            return c;
        };
        for (uint32_t i = 0; i < item.indexCount; i += 3) {
            ClipVertex in[3], poly[4];
            for (int k = 0; k < 3; ++k) in[k] = shadeVertex(mesh.vertices[mesh.indices[item.firstIndex + i + k]]);
            // Clip against the near plane only (w >= near); the rest is handled by the bounds.
            int n = 0;
            for (int k = 0; k < 3; ++k) {
                const ClipVertex &a = in[k], &b = in[(k + 1) % 3];
                float da = a.pos.w - p.nearPlane, db = b.pos.w - p.nearPlane;
                if (da >= 0) poly[n++] = a;
                if ((da >= 0) != (db >= 0)) {
                    float t = da / (da - db);
                    ClipVertex c;
                    c.pos = a.pos * (1 - t) + b.pos * t;
                    for (int j = 0; j < kAttribs; ++j) c.a[j] = a.a[j] * (1 - t) + b.a[j] * t;
                    poly[n++] = c;
                }
            }
            for (int f = 1; f + 1 < n; ++f) {
                const ClipVertex* v[3] = {&poly[0], &poly[f], &poly[f + 1]};
                double x[3], y[3], iw[3];
                for (int k = 0; k < 3; ++k) {
                    iw[k] = 1.0 / v[k]->pos.w;
                    x[k] = (v[k]->pos.x * iw[k] * 0.5 + 0.5) * W;
                    y[k] = (0.5 - v[k]->pos.y * iw[k] * 0.5) * H;
                }
                // y points down, so a counter-clockwise triangle has negative area here.
                double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
                if (area == 0 || !std::isfinite(area)) continue;
                bool front = (area < 0) != item.mirrored;
                if (!front && p.cullBackFaces && !mat.twoSided) continue;

                RasterTriangle t;
                double sign = area > 0 ? 1 : -1;
                for (int k = 0; k < 3; ++k) {
                    int a = (k + 1) % 3, b = (k + 2) % 3;
                    t.ex[k] = (y[a] - y[b]) * sign;
                    t.ey[k] = (x[b] - x[a]) * sign;
                    t.ec[k] = (x[a] * y[b] - x[b] * y[a]) * sign;
                    t.topLeft[k] = t.ex[k] > 0 || (t.ex[k] == 0 && t.ey[k] > 0);
                }
                auto plane = [&](double q0, double q1, double q2) {
                    double k = 1 / std::fabs(area);
                    return Plane{(t.ex[0] * q0 + t.ex[1] * q1 + t.ex[2] * q2) * k,
                                 (t.ey[0] * q0 + t.ey[1] * q1 + t.ey[2] * q2) * k,
                                 (t.ec[0] * q0 + t.ec[1] * q1 + t.ec[2] * q2) * k};
                };
                t.invW = plane(iw[0], iw[1], iw[2]);
                for (int j = 0; j < kAttribs; ++j)
                    t.attr[j] = plane(v[0]->a[j] * iw[0], v[1]->a[j] * iw[1], v[2]->a[j] * iw[2]);
                auto pixel = [](double d, int hi) { return int(std::min(std::max(d, 0.0), double(hi))); };
                t.x0 = pixel(std::floor(std::min({x[0], x[1], x[2]})), W);
                t.x1 = pixel(std::ceil(std::max({x[0], x[1], x[2]})), W);
                t.y0 = pixel(std::floor(std::min({y[0], y[1], y[2]})), H);
                t.y1 = pixel(std::ceil(std::max({y[0], y[1], y[2]})), H);
                if (t.x0 >= t.x1 || t.y0 >= t.y1) continue;
                t.material = item.material;
                t.id = uint32_t(tris.size());
                t.flip = front ? 1.0f : -1.0f;
                tris.push_back(t);
            }
        }
    }
    if (stats) *stats = {order.size(), list.items().size(), tris.size()};

    // Bin by horizontal band; each band keeps submission order, so blending stays correct.
    const int bandH = 16, bands = (H + bandH - 1) / bandH;
    std::vector<std::vector<uint32_t>> bins(bands);
    for (uint32_t i = 0; i < tris.size(); ++i)
        for (int b = tris[i].y0 / bandH; b <= (tris[i].y1 - 1) / bandH; ++b) bins[b].push_back(i);

    const Environment& env = s.environment;
    const Vec3 toSun = normalize(-env.sunDirection);
    std::vector<Vec3> color(size_t(W) * H, env.skyColor);
    std::vector<float> depth(size_t(W) * H, 0.0f);

    auto rasterBand = [&](int band) {
        int by0 = band * bandH, by1 = std::min(H, by0 + bandH);
        for (uint32_t ti : bins[band]) {
            const RasterTriangle& t = tris[ti];
            const Material& mat = s.materials[t.material];
            const DecodedTexture* tex = mat.albedoTexture == kNone ? nullptr : textures[mat.albedoTexture].get();
            for (int yi = std::max(t.y0, by0); yi < std::min(t.y1, by1); ++yi) {
                double py = yi + 0.5;
                for (int xi = t.x0; xi < t.x1; ++xi) {
                    double px = xi + 0.5;
                    bool inside = true;
                    for (int k = 0; k < 3 && inside; ++k) {
                        double e = t.ex[k] * px + t.ey[k] * py + t.ec[k];
                        inside = e > 0 || (e == 0 && t.topLeft[k]);
                    }
                    if (!inside) continue;
                    double iw = t.invW.at(px, py);
                    float z = float(iw * p.nearPlane);
                    size_t at = size_t(yi) * W + xi;
                    if (z <= depth[at]) continue;
                    double w = 1 / iw;
                    float a[kAttribs];
                    for (int j = 0; j < kAttribs; ++j) a[j] = float(t.attr[j].at(px, py) * w);

                    Vec4 c = mat.baseColor;
                    if (tex) {
                        const auto& top = tex->levels[0];
                        double dudx = (t.attr[0].dx - a[0] * t.invW.dx) * w * top.w;
                        double dvdx = (t.attr[1].dx - a[1] * t.invW.dx) * w * top.h;
                        double dudy = (t.attr[0].dy - a[0] * t.invW.dy) * w * top.w;
                        double dvdy = (t.attr[1].dy - a[1] * t.invW.dy) * w * top.h;
                        double r2 = std::max(dudx * dudx + dvdx * dvdx, dudy * dudy + dvdy * dvdy);
                        Vec4 q = sample(*tex, a[0], a[1], r2 > 0 ? float(0.5 * std::log2(r2)) : 0);
                        c = {c.x * q.x, c.y * q.y, c.z * q.z, c.w * q.w};
                    }
                    if (p.mode == ViewMode::Shaded)
                        c = {c.x * a[2], c.y * a[3], c.z * a[4], c.w * a[5]};
                    if (mat.alphaMode == AlphaMode::Mask && c.w < mat.alphaCutoff) continue;
                    Vec3 rgb{c.x, c.y, c.z};
                    Vec3 n = normalize(Vec3{a[6], a[7], a[8]}) * t.flip;
                    switch (p.mode) {
                        case ViewMode::Shaded:
                            if (!mat.unlit) {
                                Vec3 light = lerp(env.ambientDown, env.ambientUp, n.z * 0.5f + 0.5f);
                                rgb = rgb * (light + env.sunColor * std::max(0.0f, dot(n, toSun)));
                            }
                            break;
                        case ViewMode::Albedo: break;
                        case ViewMode::Normals: rgb = (n + Vec3{1, 1, 1}) * 0.5f; break;
                        case ViewMode::Uv: rgb = {a[0] - std::floor(a[0]), a[1] - std::floor(a[1]), 0}; break;
                        case ViewMode::Triangles: {
                            uint32_t h = (t.id + 1) * 2654435761u;
                            float k = 0.35f + 0.65f * std::fabs(dot(n, normalize(Vec3{0.4f, 0.3f, 0.85f})));
                            rgb = Vec3{0.25f + (h >> 24) / 340.0f, 0.25f + ((h >> 16) & 255) / 340.0f,
                                       0.25f + ((h >> 8) & 255) / 340.0f} * k;
                            break;
                        }
                    }
                    if (mat.alphaMode == AlphaMode::Blend && p.mode == ViewMode::Shaded) {
                        color[at] = lerp(color[at], rgb, clampf(c.w, 0, 1));
                    } else {
                        color[at] = rgb;
                        depth[at] = z;
                    }
                }
            }
        }
    };
    unsigned threads = p.threads ? p.threads : std::max(1u, std::thread::hardware_concurrency());
    srgbTable();
    std::vector<std::thread> pool;
    for (unsigned k = 0; k < threads; ++k)
        pool.emplace_back([&, k] {
            for (int b = int(k); b < bands; b += int(threads)) rasterBand(b);
        });
    for (auto& t : pool) t.join();

    Image out;
    out.width = p.width, out.height = p.height;
    out.rgba.resize(size_t(p.width) * p.height * 4);
    for (uint32_t y = 0; y < p.height; ++y)
        for (uint32_t x = 0; x < p.width; ++x) {
            Vec3 sum;
            for (int k = 0; k < ss * ss; ++k) {
                Vec3 c = color[size_t(y * ss + k / ss) * W + x * ss + k % ss];
                sum += Vec3{clampf(c.x, 0, 1), clampf(c.y, 0, 1), clampf(c.z, 0, 1)};
            }
            uint8_t* px = &out.rgba[(size_t(y) * p.width + x) * 4];
            for (int c = 0; c < 3; ++c) px[c] = uint8_t(linearToSrgb(sum[c] / float(ss * ss)) * 255 + 0.5f);
            px[3] = 255;
        }
    return out;
}

bool writePng(const std::string& path, const Image& i) {
    return stbi_write_png(path.c_str(), int(i.width), int(i.height), 4, i.rgba.data(), int(i.width) * 4) != 0;
}

}  // namespace rage
