#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace rio {

constexpr int kMaxBones = 96;

#pragma pack(push, 1)
struct RmdlHeaderV2 {
    char magic[4];        // "RMDL"
    uint32_t version;     // 2
    uint32_t vert_count;
    uint32_t idx_count;
    float bbox_min[3];
    float bbox_max[3];
};

struct RmdlVertex {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
    uint8_t bones[4];
    float weights[4];
};

struct SceneVertex {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
};

struct RtexHeader {
    char magic[4];        // "RTEX"
    uint32_t version;     // 1
    uint16_t width;
    uint16_t height;
    uint32_t format;      // 1 = RGBA8
};

struct RsceHeader {
    char magic[4];        // "RSCE"
    uint32_t version;     // 1
    uint32_t tex_count;
    uint32_t batch_count;
    float bbox_min[3];
    float bbox_max[3];
};

struct RfntHeader {
    char magic[4];        // "RFNT"
    uint32_t version;     // 1
    uint32_t glyph_count;
};

struct RfntGlyphRec {
    uint8_t code;
    uint8_t pad[3];
    float u0, v0, u1, v1;
    float aspect;
};
#pragma pack(pop)

static_assert(sizeof(RmdlHeaderV2) == 40, "RmdlHeaderV2 must be 40 bytes");
static_assert(sizeof(RmdlVertex) == 52, "RmdlVertex must be 52 bytes");
static_assert(sizeof(SceneVertex) == 32, "SceneVertex must be 32 bytes");
static_assert(sizeof(RtexHeader) == 16, "RtexHeader must be 16 bytes");
static_assert(sizeof(RsceHeader) == 40, "RsceHeader must be 40 bytes");
static_assert(sizeof(RfntHeader) == 12, "RfntHeader must be 12 bytes");
static_assert(sizeof(RfntGlyphRec) == 24, "RfntGlyphRec must be 24 bytes");

struct ModelData {
    std::vector<RmdlVertex> vertices;
    std::vector<uint16_t> indices;
    float bbox_min[3] = {0.0f, 0.0f, 0.0f};
    float bbox_max[3] = {0.0f, 0.0f, 0.0f};
    float bone_centroids[kMaxBones][3] = {};
};

struct TextureData {
    uint16_t width = 0;
    uint16_t height = 0;
    std::vector<uint8_t> rgba;
};

struct SceneBatchData {
    int32_t tex_index = -1;
    std::vector<SceneVertex> vertices;
    std::vector<uint32_t> indices;
};

struct SceneData {
    std::vector<TextureData> textures;
    std::vector<SceneBatchData> batches;
    float bbox_min[3] = {0.0f, 0.0f, 0.0f};
    float bbox_max[3] = {0.0f, 0.0f, 0.0f};
};

struct RhythmNote {
    float time_sec = 0.0f;
    int lane = 0;     // 0..3
    int pitch = 0;
    bool hit = false;
    bool missed = false;
};

struct RioFontData {
    std::vector<RfntGlyphRec> glyphs;
};

inline bool load_rfnt(const std::string& path, RioFontData& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    RfntHeader hdr{};
    if (std::fread(&hdr, sizeof(hdr), 1, f) != 1 ||
        std::memcmp(hdr.magic, "RFNT", 4) != 0 || hdr.version != 1 ||
        hdr.glyph_count == 0 || hdr.glyph_count > 256) {
        std::fclose(f);
        return false;
    }
    out.glyphs.resize(hdr.glyph_count);
    bool ok = std::fread(out.glyphs.data(), sizeof(RfntGlyphRec), hdr.glyph_count, f) == hdr.glyph_count;
    std::fclose(f);
    return ok;
}

inline bool load_rmdl(const std::string& path, ModelData& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;

    RmdlHeaderV2 hdr{};
    if (std::fread(&hdr, sizeof(hdr), 1, f) != 1) {
        std::fclose(f);
        return false;
    }
    if (std::memcmp(hdr.magic, "RMDL", 4) != 0 || hdr.version != 2 || hdr.vert_count == 0 || hdr.idx_count == 0) {
        std::fclose(f);
        return false;
    }

    std::memcpy(out.bbox_min, hdr.bbox_min, sizeof(hdr.bbox_min));
    std::memcpy(out.bbox_max, hdr.bbox_max, sizeof(hdr.bbox_max));

    if (std::fread(out.bone_centroids, sizeof(float) * 3, kMaxBones, f) != kMaxBones) {
        std::fclose(f);
        return false;
    }

    out.vertices.resize(hdr.vert_count);
    out.indices.resize(hdr.idx_count);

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

inline bool load_rsce(const std::string& path, SceneData& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;

    RsceHeader hdr{};
    if (std::fread(&hdr, sizeof(hdr), 1, f) != 1) {
        std::fclose(f);
        return false;
    }
    if (std::memcmp(hdr.magic, "RSCE", 4) != 0 || hdr.version != 1) {
        std::fclose(f);
        return false;
    }

    std::memcpy(out.bbox_min, hdr.bbox_min, sizeof(hdr.bbox_min));
    std::memcpy(out.bbox_max, hdr.bbox_max, sizeof(hdr.bbox_max));

    out.textures.resize(hdr.tex_count);
    for (uint32_t i = 0; i < hdr.tex_count; ++i) {
        uint16_t wh[2] = {};
        if (std::fread(wh, sizeof(uint16_t), 2, f) != 2) {
            std::fclose(f);
            return false;
        }
        out.textures[i].width = wh[0];
        out.textures[i].height = wh[1];
        size_t nb = static_cast<size_t>(wh[0]) * static_cast<size_t>(wh[1]) * 4u;
        out.textures[i].rgba.resize(nb);
        if (std::fread(out.textures[i].rgba.data(), 1, nb, f) != nb) {
            std::fclose(f);
            return false;
        }
    }

    out.batches.resize(hdr.batch_count);
    for (uint32_t i = 0; i < hdr.batch_count; ++i) {
        int32_t tidx = -1;
        uint32_t vc = 0, ic = 0;
        if (std::fread(&tidx, sizeof(int32_t), 1, f) != 1 ||
            std::fread(&vc, sizeof(uint32_t), 1, f) != 1 ||
            std::fread(&ic, sizeof(uint32_t), 1, f) != 1) {
            std::fclose(f);
            return false;
        }
        out.batches[i].tex_index = tidx;
        out.batches[i].vertices.resize(vc);
        out.batches[i].indices.resize(ic);
        if (std::fread(out.batches[i].vertices.data(), sizeof(SceneVertex), vc, f) != vc ||
            std::fread(out.batches[i].indices.data(), sizeof(uint32_t), ic, f) != ic) {
            std::fclose(f);
            return false;
        }
    }

    std::fclose(f);
    return true;
}

inline bool load_rhythm_tsv(const std::string& path, std::vector<RhythmNote>& out, float max_sec = 58.0f) {
    out.clear();
    std::ifstream in(path);
    if (!in.is_open()) return false;

    std::string line;
    std::getline(in, line);  // Cabeçalho "Track Start_Time Pitch Duration Dynamic"
    float last_t = -1.0f;
    while (std::getline(in, line)) {
        std::istringstream iss(line);
        int track = 0, pitch = 0, dur = 0, dyn = 0;
        float start_t = 0.0f;
        if (!(iss >> track >> start_t >> pitch >> dur >> dyn)) continue;
        if (start_t < 1.2f || start_t > max_sec) continue;
        // Garante espaçamento mínimo jogável entre notas (0.32s)
        if (last_t >= 0.0f && (start_t - last_t) < 0.32f) continue;
        last_t = start_t;

        RhythmNote n;
        n.time_sec = start_t;
        n.pitch = pitch;
        n.lane = (pitch % 4 + 4) % 4;
        out.push_back(n);
    }
    return !out.empty();
}

}  // namespace rio
