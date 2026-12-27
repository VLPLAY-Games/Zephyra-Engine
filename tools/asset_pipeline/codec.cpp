// Offline codecs. No GL context and no mutation of source files.
#include "zephyra/renderer.h"
#include "zephyra/model.h"
#include "zephyra/audio.h"
#define DR_FLAC_IMPLEMENTATION
#include "dr_flac.h"
#include <memory>
#include "meshoptimizer.h"
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#define STBI_ONLY_PSD
#define STBI_ONLY_HDR
#include "stb_image.h"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
static void require(bool test, const std::string &message) {
    if (!test)
        throw std::runtime_error(message);
}
static double number(const char *text, double lo, double hi) {
    size_t end;
    double n = std::stod(text, &end);
    require(end == std::string(text).size() && std::isfinite(n) && n >= lo && n <= hi, "Invalid numeric setting");
    return n;
}
static float linear(float value) {
    return value <= .04045f ? value / 12.92f : std::pow((value + .055f) / 1.055f, 2.4f);
}
static unsigned char quantize(float value) { return (unsigned char)std::lround(std::clamp(value, 0.f, 1.f) * 255.f); }
static float srgb(float value) {
    return value <= .0031308f ? value * 12.92f : 1.055f * std::pow(value, 1.f / 2.4f) - .055f;
}
static std::vector<unsigned char> resize(const std::vector<unsigned char> &source, int w, int h, int nw, int nh,
                                         const std::string &mode) {
    std::vector<unsigned char> result(size_t(nw) * nh * 4);
    // Area filter; premultiplied alpha in linear light for colors, vector average for normals.
    for (int y = 0; y < nh; ++y) {
        double y0 = double(y) * h / nh, y1 = double(y + 1) * h / nh;
        for (int x = 0; x < nw; ++x) {
            double x0 = double(x) * w / nw, x1 = double(x + 1) * w / nw;
            double sum[4] = {}, weight = 0;
            for (int yy = int(y0); yy < std::min(h, int(std::ceil(y1))); ++yy)
                for (int xx = int(x0); xx < std::min(w, int(std::ceil(x1))); ++xx) {
                    double coverage = (std::min(x1, double(xx + 1)) - std::max(x0, double(xx))) *
                                      (std::min(y1, double(yy + 1)) - std::max(y0, double(yy)));
                    const unsigned char *p = &source[(size_t(yy) * w + xx) * 4];
                    float a = p[3] / 255.f;
                    for (int c = 0; c < 3; ++c) {
                        float v = p[c] / 255.f;
                        if (mode == "normal")
                            v = v * 2 - 1;
                        else {
                            if (mode == "srgb")
                                v = linear(v);
                            v *= a;
                        }
                        sum[c] += v * coverage;
                    }
                    sum[3] += a * coverage;
                    weight += coverage;
                }
            unsigned char *p = &result[(size_t(y) * nw + x) * 4];
            if (mode == "normal") {
                double len = std::sqrt(sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2]);
                if (len < 1e-12) {
                    sum[0] = sum[1] = 0;
                    sum[2] = 1;
                    len = 1;
                }
                for (int c = 0; c < 3; ++c)
                    p[c] = quantize(float(sum[c] / len * .5 + .5));
            } else {
                for (int c = 0; c < 3; ++c) {
                    float value = sum[3] > 1e-12 ? float(sum[c] / sum[3]) : 0;
                    p[c] = quantize(mode == "srgb" ? srgb(value) : value);
                }
            }
            p[3] = quantize(float(sum[3] / weight));
        }
    }
    return result;
}
static void texture(const char *source, const char *destination, int limit, const std::string &mode, bool mips) {
    require(mode == "linear" || mode == "srgb" || mode == "normal", "Invalid texture color mode");
    int w = 0, h = 0, n;
    require(stbi_info(source, &w, &h, &n) && w > 0 && h > 0 && w <= 8192 && h <= 8192,
            "Invalid image or dimensions exceed 8192");
    if (fs::path(source).extension() == ".psd") {
        std::ifstream f(source, std::ios::binary);
        unsigned char header[26]{};
        f.read((char *)header, 26);
        require(f.gcount() == 26 && header[22] == 0 && header[23] == 8 && header[24] == 0 && header[25] == 3,
                "PSD requires RGB 8-bit flattened composite (raw/RLE)");
    }
    unsigned char *decoded = stbi_load(source, &w, &h, &n, 4);
    require(decoded != nullptr, "Image decode failed");
    std::vector<unsigned char> pixels(decoded, decoded + size_t(w) * h * 4);
    stbi_image_free(decoded);
    int original_w = w, original_h = h;
    if (std::max(w, h) > limit) {
        float factor = float(limit) / std::max(w, h);
        int nw = std::max(1, int(std::floor(w * factor))), nh = std::max(1, int(std::floor(h * factor)));
        pixels = resize(pixels, w, h, nw, nh, mode);
        w = nw;
        h = nh;
    } else if (mode == "normal")
        pixels = resize(pixels, w, h, w, h, mode);
    require(stbi_write_png(destination, w, h, 4, pixels.data(), w * 4) != 0, "Cannot write cooked PNG");
    int target_w = w, target_h = h, levels = 1;
    while (mips && (w > 1 || h > 1)) {
        int nw = std::max(1, w / 2), nh = std::max(1, h / 2);
        pixels = resize(pixels, w, h, nw, nh, mode);
        w = nw;
        h = nh;
        std::string path = std::string(destination) + ".mip" + std::to_string(levels) + ".png";
        require(stbi_write_png(path.c_str(), w, h, 4, pixels.data(), w * 4) != 0, "Cannot write mip PNG");
        ++levels;
    }
    std::cout << "{\"version\":1,\"source_width\":" << original_w << ",\"source_height\":" << original_h
              << ",\"width\":" << target_w << ",\"height\":" << target_h << ",\"mip_levels\":" << levels
              << ",\"gpu_base_bytes\":" << size_t(target_w) * target_h * 4 << "}\n";
}

static void hdr(const char *source, const char *destination, int limit) {
    int w, h, n;
    require(stbi_info(source, &w, &h, &n) && w > 0 && h > 0 && w <= 8192 && h <= 8192, "Invalid HDR dimensions");
    float *raw = stbi_loadf(source, &w, &h, &n, 3);
    require(raw != nullptr, "HDR decode failed");
    std::vector<float> source_pixels(raw, raw + size_t(w) * h * 3);
    stbi_image_free(raw);
    int original_w = w, original_h = h;
    float factor = std::min(1.f, float(limit) / std::max(w, h));
    int nw = std::max(1, int(std::floor(w * factor))), nh = std::max(1, int(std::floor(h * factor)));
    std::vector<float> pixels(size_t(nw) * nh * 3);
    for (int y = 0; y < nh; y++)
        for (int x = 0; x < nw; x++) {
            double x0 = double(x) * w / nw, x1 = double(x + 1) * w / nw, y0 = double(y) * h / nh,
                   y1 = double(y + 1) * h / nh;
            double sum[3] = {}, weight = 0;
            for (int yy = int(y0); yy < std::min(h, int(std::ceil(y1))); yy++)
                for (int xx = int(x0); xx < std::min(w, int(std::ceil(x1))); xx++) {
                    double a = (std::min(x1, double(xx + 1)) - std::max(x0, double(xx))) *
                               (std::min(y1, double(yy + 1)) - std::max(y0, double(yy)));
                    for (int c = 0; c < 3; c++) {
                        float v = source_pixels[(size_t(yy) * w + xx) * 3 + c];
                        require(std::isfinite(v) && v >= 0, "Non-finite/negative HDR pixel");
                        sum[c] += v * a;
                    }
                    weight += a;
                }
            for (int c = 0; c < 3; c++)
                pixels[(size_t(y) * nw + x) * 3 + c] = float(sum[c] / weight);
        }
    require(stbi_write_hdr(destination, nw, nh, 3, pixels.data()) != 0, "HDR write failed");
    float tf = std::min(1.f, 128.f / std::max(nw, nh));
    int tw = std::max(1, int(nw * tf)), th = std::max(1, int(nh * tf));
    std::vector<unsigned char> thumb(size_t(tw) * th * 4);
    for (int y = 0; y < th; y++)
        for (int x = 0; x < tw; x++) {
            for (int c = 0; c < 3; c++) {
                float v = pixels[(size_t(y * nh / th) * nw + x * nw / tw) * 3 + c];
                thumb[(size_t(y) * tw + x) * 4 + c] = quantize(srgb(v / (1 + v)));
            }
            thumb[(size_t(y) * tw + x) * 4 + 3] = 255;
        }
    std::string path = std::string(destination) + ".thumbnail.png";
    require(stbi_write_png(path.c_str(), tw, th, 4, thumb.data(), tw * 4) != 0, "HDR thumbnail write failed");
    std::cout << "{\"version\":1,\"source_width\":" << original_w << ",\"source_height\":" << original_h
              << ",\"width\":" << nw << ",\"height\":" << nh << ",\"format\":\"RGBE\"}\n";
}

struct Vertex {
    float position[3], normal[3], uv[2];
};
struct Group {
    std::string material;
    std::vector<Vertex> vertices;
};
static int obj_index(const std::string &text, size_t count) {
    if (text.empty())
        return -1;
    size_t end;
    long long index = std::stoll(text, &end);
    require(end == text.size() && index != 0, "Invalid OBJ index");
    if (index < 0)
        index = (long long)count + index + 1;
    require(index > 0 && (size_t)index <= count, "OBJ index out of bounds");
    return int(index - 1);
}
static void mesh(const char *source, const char *destination, float reduction, bool border, float error) {
    std::ifstream in(source);
    require(bool(in), "Cannot open OBJ");
    std::vector<std::array<float, 3>> positions, normals;
    std::vector<std::array<float, 2>> uvs;
    std::vector<Group> groups(1);
    std::vector<std::string> libraries;
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream s(line);
        std::string op;
        s >> op;
        if (op.empty() || op[0] == '#')
            continue;
        if (op == "v" || op == "vn") {
            std::array<float, 3> v{};
            require(bool(s >> v[0] >> v[1] >> v[2]), "Invalid OBJ position/normal");
            for (float f : v)
                require(std::isfinite(f), "Non-finite OBJ vertex");
            (op == "v" ? positions : normals).push_back(v);
        } else if (op == "vt") {
            std::array<float, 2> v{};
            require(bool(s >> v[0] >> v[1]), "Invalid OBJ UV");
            require(std::isfinite(v[0]) && std::isfinite(v[1]), "Non-finite OBJ UV");
            uvs.push_back(v);
        } else if (op == "mtllib") {
            std::string rest;
            std::getline(s, rest);
            libraries.push_back(rest);
        } else if (op == "usemtl") {
            std::string material;
            std::getline(s, material);
            groups.push_back({material, {}});
        } else if (op == "f") {
            std::vector<Vertex> face;
            std::string token;
            while (s >> token) {
                if (token[0] == '#')
                    break;
                size_t slash = token.find('/'),
                       slash2 = slash == std::string::npos ? slash : token.find('/', slash + 1);
                int p = obj_index(token.substr(0, slash), positions.size());
                require(p >= 0, "Missing OBJ position");
                int t =
                    slash == std::string::npos
                        ? -1
                        : obj_index(token.substr(slash + 1, slash2 == std::string::npos ? slash2 : slash2 - slash - 1),
                                    uvs.size());
                int n = slash2 == std::string::npos ? -1 : obj_index(token.substr(slash2 + 1), normals.size());
                Vertex v{};
                std::copy(positions[p].begin(), positions[p].end(), v.position);
                if (t >= 0)
                    std::copy(uvs[t].begin(), uvs[t].end(), v.uv);
                if (n >= 0)
                    std::copy(normals[n].begin(), normals[n].end(), v.normal);
                face.push_back(v);
                require(face.size() <= 256, "OBJ face exceeds 256 vertices");
            }
            require(face.size() >= 3, "OBJ face needs at least 3 vertices");
            for (size_t i = 1; i + 1 < face.size(); ++i) {
                Vertex a = face[0], b = face[i], c = face[i + 1];
                float e[3], f[3], normal[3];
                for (int k = 0; k < 3; ++k) {
                    e[k] = b.position[k] - a.position[k];
                    f[k] = c.position[k] - a.position[k];
                }
                normal[0] = e[1] * f[2] - e[2] * f[1];
                normal[1] = e[2] * f[0] - e[0] * f[2];
                normal[2] = e[0] * f[1] - e[1] * f[0];
                float len = std::sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
                require(len > 1e-15, "Degenerate OBJ triangle");
                for (Vertex *v : {&a, &b, &c}) {
                    float norm =
                        v->normal[0] * v->normal[0] + v->normal[1] * v->normal[1] + v->normal[2] * v->normal[2];
                    if (norm < 1e-15)
                        for (int k = 0; k < 3; ++k)
                            v->normal[k] = normal[k] / len;
                    groups.back().vertices.push_back(*v);
                }
            }
        }
        require(positions.size() <= 8000000 && normals.size() <= 8000000 && uvs.size() <= 8000000,
                "OBJ vertex budget exceeded");
    }
    std::ofstream out(destination);
    require(bool(out), "Cannot write cooked OBJ");
    out << std::setprecision(9) << "# Zephyra cooked static mesh; UV/normal/material seams retained\n";
    for (const auto &lib : libraries)
        out << "mtllib" << lib << "\n";
    size_t base = 1, before = 0, after = 0, vertices_before = 0, vertices_after = 0;
    for (const Group &group : groups) {
        const auto &v = group.vertices;
        if (v.empty())
            continue;
        before += v.size() / 3;
        vertices_before += v.size();
        std::vector<unsigned int> remap(v.size());
        size_t count = meshopt_generateVertexRemap(remap.data(), nullptr, v.size(), v.data(), v.size(), sizeof(Vertex));
        std::vector<Vertex> unique(count);
        std::vector<unsigned int> indices(v.size()), simplified(v.size());
        meshopt_remapVertexBuffer(unique.data(), v.data(), v.size(), sizeof(Vertex), remap.data());
        meshopt_remapIndexBuffer(indices.data(), nullptr, v.size(), remap.data());
        // Lock all duplicated-position wedges: UV and hard-normal seams cannot drift.
        std::map<std::array<float, 3>, std::vector<size_t>> wedges;
        for (size_t i = 0; i < count; ++i)
            wedges[{unique[i].position[0], unique[i].position[1], unique[i].position[2]}].push_back(i);
        std::vector<unsigned char> locks(count);
        for (const auto &w : wedges)
            if (w.second.size() > 1)
                for (size_t i : w.second)
                    locks[i] = 1;
        size_t target = std::max(size_t(3), size_t(std::floor(indices.size() * (1 - reduction / 100.f) / 3)) * 3);
        const float weights[5] = {.25f, .25f, .25f, 1.f, 1.f};
        float result_error = 0;
        size_t size = indices.size();
        if (reduction > 0)
            size = meshopt_simplifyWithAttributes(simplified.data(), indices.data(), indices.size(), unique[0].position,
                                                  count, sizeof(Vertex), unique[0].normal, sizeof(Vertex), weights, 5,
                                                  locks.data(), target, error, border ? meshopt_SimplifyLockBorder : 0,
                                                  &result_error);
        else
            simplified = indices;
        simplified.resize(size);
        std::vector<unsigned int> compact_remap(count);
        size_t compact_count = meshopt_optimizeVertexFetchRemap(compact_remap.data(), simplified.data(), size, count);
        std::vector<Vertex> compact(compact_count);
        meshopt_remapVertexBuffer(compact.data(), unique.data(), count, sizeof(Vertex), compact_remap.data());
        meshopt_remapIndexBuffer(simplified.data(), simplified.data(), size, compact_remap.data());
        if (!group.material.empty())
            out << "usemtl" << group.material << "\n";
        for (const Vertex &q : compact)
            out << "v " << q.position[0] << ' ' << q.position[1] << ' ' << q.position[2] << "\n";
        for (const Vertex &q : compact)
            out << "vt " << q.uv[0] << ' ' << q.uv[1] << "\n";
        for (const Vertex &q : compact)
            out << "vn " << q.normal[0] << ' ' << q.normal[1] << ' ' << q.normal[2] << "\n";
        for (size_t i = 0; i < size; i += 3) {
            out << "f";
            for (int k = 0; k < 3; ++k) {
                size_t index = base + simplified[i + k];
                out << ' ' << index << '/' << index << '/' << index;
            }
            out << "\n";
        }
        base += compact_count;
        after += size / 3;
        vertices_after += compact_count;
    }
    require(before > 0, "OBJ has no triangles");
    out.close();
    require(bool(out), "OBJ write failed");
    std::cout << "{\"version\":1,\"triangles_before\":" << before << ",\"triangles_after\":" << after
              << ",\"polygons_after\":" << after << ",\"vertices_before\":" << vertices_before
              << ",\"vertices_after\":" << vertices_after << ",\"requested_reduction\":" << reduction
              << ",\"actual_reduction\":" << (100.0 * (1 - double(after) / before)) << ",\"limited_by_constraints\":"
              << (after > size_t(std::ceil(before * (1 - reduction / 100.f))) ? "true" : "false") << "}\n";
}
static void sheet(const char *destination, int count, char **frames) {
    require(count > 0 && count <= 256, "Aseprite supports up to 256 image frames");
    int columns = int(std::ceil(std::sqrt(float(count)))), rows = (count + columns - 1) / columns;
    int fw = 0, fh = 0;
    std::vector<unsigned char> atlas;
    for (int i = 0; i < count; i++) {
        int w, h, n;
        unsigned char *image = stbi_load(frames[i], &w, &h, &n, 4);
        require(image != nullptr, "Cannot read animation frame");
        if (i == 0) {
            fw = w;
            fh = h;
            require(w * columns <= 8192 && h * rows <= 8192, "Aseprite sheet exceeds 8192; reduce frame resolution");
            atlas.resize(size_t(w) * columns * h * rows * 4);
        }
        require(w == fw && h == fh, "Aseprite frame dimensions differ");
        for (int y = 0; y < h; y++)
            std::copy(image + size_t(y) * w * 4, image + size_t(y + 1) * w * 4,
                      atlas.begin() + ((size_t(i / columns * h + y) * w * columns) + (i % columns * w)) * 4);
        stbi_image_free(image);
    }
    require(stbi_write_png(destination, fw * columns, fh * rows, 4, atlas.data(), fw * columns * 4) != 0,
            "Cannot write sprite sheet");
    std::cout << "{\"columns\":" << columns << ",\"rows\":" << rows << "}\n";
}

static void model_info(const char *path) {
    ZModel *m = z_model_load_cpu(path);
    require(m != nullptr, "Cooked model failed runtime validation");
    int triangles = 0, joints = 0, channels = 0;
    for (int i = 0; i < m->part_count; i++)
        triangles += m->parts[i].mesh->index_count / 3;
    for (int i = 0; i < m->skin_count; i++)
        joints += m->skins[i].joint_count;
    for (int i = 0; i < m->anim_count; i++)
        channels += m->anims[i].channel_count;
    std::cout << "{\"parts\":" << m->part_count << ",\"nodes\":" << m->node_count << ",\"skins\":" << m->skin_count
              << ",\"joints\":" << joints << ",\"animations\":" << m->anim_count << ",\"channels\":" << channels
              << ",\"triangles\":" << triangles << "}\n";
    z_model_free(m);
}

static void flac(const char *source, const char *destination) {
    std::unique_ptr<drflac, decltype(&drflac_close)> decoder(drflac_open_file(source, nullptr), drflac_close);
    require(bool(decoder), "Invalid FLAC stream");
    require(decoder->channels >= 1 && decoder->channels <= 2 && decoder->sampleRate >= 8000 &&
                decoder->sampleRate <= 192000,
            "FLAC requires mono/stereo, 8..192 kHz");
    std::ofstream out(destination, std::ios::binary);
    require(bool(out), "Cannot write FLAC derivative");
    auto u16 = [&](uint16_t v) {
        char b[2] = {char(v), char(v >> 8)};
        out.write(b, 2);
    };
    auto u32 = [&](uint32_t v) {
        char b[4] = {char(v), char(v >> 8), char(v >> 16), char(v >> 24)};
        out.write(b, 4);
    };
    out.write("RIFF", 4);
    u32(0);
    out.write("WAVEfmt ", 8);
    u32(16);
    u16(1);
    u16(uint16_t(decoder->channels));
    u32(decoder->sampleRate);
    u32(decoder->sampleRate * decoder->channels * 2);
    u16(uint16_t(decoder->channels * 2));
    u16(16);
    out.write("data", 4);
    u32(0);
    std::vector<drflac_int16> buffer(8192 * decoder->channels);
    uint64_t total = 0;
    for (;;) {
        uint64_t n = drflac_read_pcm_frames_s16(decoder.get(), 8192, buffer.data());
        if (!n)
            break;
        total += n;
        require(total * decoder->channels * 2 <= 512ull * 1024 * 1024, "Decoded FLAC exceeds 512 MiB WAV budget");
        for (size_t i = 0; i < n * decoder->channels; i++)
            u16(uint16_t(buffer[i]));
    }
    require(total > 0 && (!decoder->totalPCMFrameCount || total == decoder->totalPCMFrameCount),
            "Truncated FLAC stream");
    uint32_t bytes = uint32_t(total * decoder->channels * 2);
    out.seekp(4);
    u32(bytes + 36);
    out.seekp(40);
    u32(bytes);
    out.close();
    require(bool(out), "FLAC WAV write failed");
    std::cout << "{\"sample_rate\":" << decoder->sampleRate << ",\"channels\":" << decoder->channels
              << ",\"frames\":" << total << "}\n";
}

static void primitive(const char *source, const char *destination, float reduction, bool border, float error) {
    std::ifstream in(source, std::ios::binary);
    uint32_t counts[2]{};
    in.read((char *)counts, 8);
    require(bool(in) && counts[0] > 0 && counts[0] <= 4000000 && counts[1] > 0 && counts[1] <= 12000000 &&
                counts[1] % 3 == 0,
            "Invalid primitive budget");
    std::vector<Vertex> vertices(counts[0]);
    std::vector<uint32_t> indices(counts[1]), result(counts[1]);
    in.read((char *)vertices.data(), std::streamsize(vertices.size() * sizeof(Vertex)));
    in.read((char *)indices.data(), std::streamsize(indices.size() * 4));
    require(bool(in), "Truncated primitive");
    for (uint32_t index : indices)
        require(index < vertices.size(), "Primitive index out of bounds");
    std::map<std::array<float, 3>, std::vector<size_t>> wedges;
    for (size_t i = 0; i < vertices.size(); i++) {
        for (float p : vertices[i].position)
            require(std::isfinite(p), "Non-finite primitive position");
        wedges[{vertices[i].position[0], vertices[i].position[1], vertices[i].position[2]}].push_back(i);
    }
    std::vector<unsigned char> locks(vertices.size());
    for (const auto &w : wedges)
        if (w.second.size() > 1)
            for (size_t i : w.second)
                locks[i] = 1;
    const float weights[5] = {.25f, .25f, .25f, 1, 1};
    float actual_error = 0;
    size_t target = std::max(size_t(3), size_t(std::floor(indices.size() * (1 - reduction / 100.f) / 3)) * 3);
    size_t count = meshopt_simplifyWithAttributes(result.data(), indices.data(), indices.size(), vertices[0].position,
                                                  vertices.size(), sizeof(Vertex), vertices[0].normal, sizeof(Vertex),
                                                  weights, 5, locks.data(), target, error,
                                                  border ? meshopt_SimplifyLockBorder : 0, &actual_error);
    std::ofstream out(destination, std::ios::binary);
    uint32_t size = uint32_t(count);
    out.write((char *)&size, 4);
    out.write((char *)result.data(), std::streamsize(count * 4));
    out.close();
    require(bool(out), "Cannot write primitive indices");
    std::cout << "{\"triangles_before\":" << indices.size() / 3 << ",\"triangles_after\":" << count / 3
              << ",\"limited_by_constraints\":" << (count > target ? "true" : "false") << ",\"error\":" << actual_error
              << "}\n";
}

#include "aseprite.h"
int run_codec(int argc, char **argv) {
    try {
        if (argc == 6 && std::string(argv[1]) == "aseprite") {
            aseprite(argv[2],argv[3],int(number(argv[4],1,8192)),argv[5]);
        } else if (argc == 7 && std::string(argv[1]) == "primitive") {
            primitive(argv[2], argv[3], float(number(argv[4], 0, 99.999)), number(argv[5], 0, 1) != 0,
                      float(number(argv[6], 0, 1)));
        } else if (argc == 5 && std::string(argv[1]) == "hdr") {
            hdr(argv[2], argv[3], int(number(argv[4], 1, 8192)));
        } else if (argc == 4 && std::string(argv[1]) == "flac") {
            flac(argv[2], argv[3]);
        } else if (argc == 3 && std::string(argv[1]) == "model-info") {
            model_info(argv[2]);
        } else if (argc >= 4 && std::string(argv[1]) == "sheet") {
            sheet(argv[2], argc - 3, argv + 3);
        } else if (argc == 7 && std::string(argv[1]) == "texture") {
            texture(argv[2], argv[3], int(number(argv[4], 1, 8192)), argv[5], number(argv[6], 0, 1) != 0);
        } else if (argc == 7 && std::string(argv[1]) == "mesh") {
            mesh(argv[2], argv[3], float(number(argv[4], 0, 99.999)), number(argv[5], 0, 1) != 0,
                 float(number(argv[6], 0, 1)));
        } else
            throw std::runtime_error("Usage: zephyra_asset_codec texture input output max mode mips | mesh input.obj "
                                     "output.obj reduction lock_border error");
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
