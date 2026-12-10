#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace rio {

#pragma pack(push, 1)
struct RmdlHeader {
    char magic[4];       // "RMDL"
    uint32_t version;    // 1
    uint32_t vert_count;
    uint32_t idx_count;
    float bbox_min[3];
    float bbox_max[3];
};

struct RmdlVertex {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
};

struct RtexHeader {
    char magic[4];       // "RTEX"
    uint32_t version;    // 1
    uint16_t width;
    uint16_t height;
    uint32_t format;     // 1 = RGBA8
};
#pragma pack(pop)

static_assert(sizeof(RmdlHeader) == 40, "RmdlHeader must be 40 bytes");
static_assert(sizeof(RmdlVertex) == 32, "RmdlVertex must be 32 bytes");
static_assert(sizeof(RtexHeader) == 16, "RtexHeader must be 16 bytes");

struct ModelData {
    std::vector<RmdlVertex> vertices;
    std::vector<uint16_t> indices;
    float bbox_min[3] = {0.0f, 0.0f, 0.0f};
    float bbox_max[3] = {0.0f, 0.0f, 0.0f};
};

struct TextureData {
    uint16_t width = 0;
    uint16_t height = 0;
    std::vector<uint8_t> rgba;
};

inline bool load_rmdl(const std::string& path, ModelData& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;

    RmdlHeader hdr{};
    if (std::fread(&hdr, sizeof(hdr), 1, f) != 1) {
        std::fclose(f);
        return false;
    }
    if (std::memcmp(hdr.magic, "RMDL", 4) != 0 || hdr.version != 1 || hdr.vert_count == 0 || hdr.idx_count == 0) {
        std::fclose(f);
        return false;
    }

    out.vertices.resize(hdr.vert_count);
    out.indices.resize(hdr.idx_count);
    std::memcpy(out.bbox_min, hdr.bbox_min, sizeof(hdr.bbox_min));
    std::memcpy(out.bbox_max, hdr.bbox_max, sizeof(hdr.bbox_max));

    bool ok =
        std::fread(out.vertices.data(), sizeof(RmdlVertex), hdr.vert_count, f) == hdr.vert_count &&
        std::fread(out.indices.data(), sizeof(uint16_t), hdr.idx_count, f) == hdr.idx_count;
    std::fclose(f);
    return ok;
}

inline bool load_rtex(const std::string& path, TextureData& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;

    RtexHeader hdr{};
    if (std::fread(&hdr, sizeof(hdr), 1, f) != 1) {
        std::fclose(f);
        return false;
    }
    if (std::memcmp(hdr.magic, "RTEX", 4) != 0 || hdr.version != 1 || hdr.format != 1 ||
        hdr.width == 0 || hdr.height == 0) {
        std::fclose(f);
        return false;
    }

    size_t byte_count = static_cast<size_t>(hdr.width) * static_cast<size_t>(hdr.height) * 4u;
    out.width = hdr.width;
    out.height = hdr.height;
    out.rgba.resize(byte_count);

    bool ok = std::fread(out.rgba.data(), 1, byte_count, f) == byte_count;
    std::fclose(f);
    return ok;
}

}  // namespace rio
