#include "game/Posters.h"

#include "game/Font.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace game {

namespace {

struct Char {
    const char* rows;  // null = space
};

// splits UTF-8 text into lines of glyphs
std::vector<std::vector<Char>> Lines(const char* text) {
    std::vector<std::vector<Char>> out(1);
    for (const char* p = text; *p;) {
        if (*p == '\n') {
            out.emplace_back();
            ++p;
            continue;
        }
        out.back().push_back(Char{Utf8Rows(p)});
        p += Utf8Len(static_cast<unsigned char>(*p));
    }
    return out;
}

struct Build {
    std::vector<render::MeshVertex>& v;
    std::vector<uint32_t>& idx;
    float half;  // half width of the sheet

    // u: distance from the reader's left edge, y: down from the top (negative)
    void Quad(float u0, float u1, float y0, float y1, float z, int mat) {
        const uint32_t base = static_cast<uint32_t>(v.size());
        const float xs[4] = {half - u0, half - u1, half - u1, half - u0};
        const float ys[4] = {y0, y0, y1, y1};
        for (int k = 0; k < 4; ++k) v.push_back({{xs[k], ys[k], z}, {0.0f, 0.0f, 1.0f}, static_cast<float>(mat)});
        for (uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) idx.push_back(base + k);
    }
};

constexpr float kPaperZ = 0.006f, kInkZ = 0.0095f;

}  // namespace

void BuildPoster(const Poster& p, std::vector<render::MeshVertex>& vertices, std::vector<uint32_t>& indices) {
    vertices.clear();
    indices.clear();
    Build b{vertices, indices, p.w * 0.5f};

    // the sheet, finely divided, with a slightly torn lower edge
    const int nx = p.loose ? 14 : 1, ny = p.loose ? 18 : 1;
    const uint32_t first = static_cast<uint32_t>(vertices.size());
    for (int j = 0; j <= ny; ++j)
        for (int i = 0; i <= nx; ++i) {
            const float u = p.w * static_cast<float>(i) / static_cast<float>(nx);
            float y = -p.h * static_cast<float>(j) / static_cast<float>(ny);
            if (p.loose && j == ny) y += 0.022f * std::fabs(std::sin(u * 37.0f + p.pos.x) * std::sin(u * 11.0f));
            vertices.push_back({{b.half - u, y, kPaperZ}, {0.0f, 0.0f, 1.0f}, 0.0f});
        }
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            const uint32_t a = first + static_cast<uint32_t>(j * (nx + 1) + i), c = a + static_cast<uint32_t>(nx + 1);
            for (uint32_t k : {a, a + 1, c + 1, a, c + 1, c}) indices.push_back(k);
        }

    // lettering: the first line is the headline
    const std::vector<std::vector<Char>> lines = Lines(p.text);
    const float margin = p.w * 0.06f;
    size_t longest = 1;
    for (size_t k = 1; k < lines.size(); ++k) longest = std::max(longest, lines[k].size());
    const float headPx = std::min((p.w - 2 * margin) / (6.0f * static_cast<float>(std::max<size_t>(1, lines[0].size())) - 1.0f), p.h * (lines.size() > 1 ? 0.030f : 0.095f));
    const float bodyPx = std::min((p.w - 2 * margin) / (6.0f * static_cast<float>(longest) - 1.0f), p.h * 0.0135f);
    const float bodyStep = 11.0f * bodyPx;
    const float total = 7.0f * headPx + (lines.size() > 1 ? 5.0f * bodyPx + static_cast<float>(lines.size() - 1) * bodyStep : 0.0f);
    float top = -std::max(margin, (p.h - total) * 0.45f);

    for (size_t k = 0; k < lines.size(); ++k) {
        const float px = k == 0 ? headPx : bodyPx;
        const float width = (6.0f * static_cast<float>(lines[k].size()) - 1.0f) * px;
        float u = (p.w - width) * 0.5f;
        for (const Char& ch : lines[k]) {
            if (ch.rows) {
                for (int row = 0; row < 7; ++row)
                    for (int col = 0; col < 5;) {
                        if (ch.rows[row * 5 + col] != '1') {
                            ++col;
                            continue;
                        }
                        int end = col;
                        // short pieces only, so that letters bend with the paper
                        while (end < 5 && ch.rows[row * 5 + end] == '1' && static_cast<float>(end - col + 1) * px <= 0.04f) ++end;
                        end = std::max(end, col + 1);
                        b.Quad(u + static_cast<float>(col) * px, u + static_cast<float>(end) * px, top - static_cast<float>(row) * px,
                               top - static_cast<float>(row + 1) * px, kInkZ, 1);
                        col = end;
                    }
            }
            u += 6.0f * px;
        }
        if (k == 0 && lines.size() > 1) {
            top -= 7.0f * px + 3.0f * bodyPx;
            const int pieces = 10;  // rule under the headline
            for (int i = 0; i < pieces; ++i) {
                const float a = margin + (p.w - 2 * margin) * static_cast<float>(i) / pieces;
                b.Quad(a, a + (p.w - 2 * margin) / pieces, top, top - std::max(0.006f, bodyPx * 0.7f), kInkZ, 2);
            }
            top -= 4.0f * bodyPx;
        } else {
            top -= bodyStep;
        }
    }

    // what holds it: tape on paper, screws on a plate
    for (int side = 0; side < 2; ++side) {
        const float u = side == 0 ? 0.0f : p.w - 0.07f;
        if (p.loose) {
            b.Quad(u - 0.012f, u + 0.082f, 0.022f, -0.030f, kInkZ + 0.001f, 2);
        } else {
            b.Quad(u + 0.025f, u + 0.045f, -0.020f, -0.040f, kInkZ, 1);
            b.Quad(u + 0.025f, u + 0.045f, -p.h + 0.040f, -p.h + 0.020f, kInkZ, 1);
        }
    }
}

}  // namespace game
