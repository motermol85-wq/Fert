#include "game/Nav.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace game {

void NavGrid::Build(const std::vector<Aabb>& solids, float minX, float maxX, float minZ, float maxZ) {
    minX_ = minX;
    minZ_ = minZ;
    w_ = static_cast<int>((maxX - minX) / kCell);
    h_ = static_cast<int>((maxZ - minZ) / kCell);
    cost_.assign(static_cast<size_t>(w_) * h_, 0);
    for (int j = 0; j < h_; ++j)
        for (int i = 0; i < w_; ++i) {
            const Float3 c = Centre(j * w_ + i);
            const bool edge = c.x < minX + 0.6f || c.x > maxX - 0.6f || c.z < minZ + 0.6f || c.z > maxZ - 0.6f;
            cost_[static_cast<size_t>(j * w_ + i)] = !edge && !Blocked(solids, c.x, 0.0f, c.z) ? 1 : 0;
        }
    // routes keep a step away from walls when there is room to
    for (int j = 1; j + 1 < h_; ++j)
        for (int i = 1; i + 1 < w_; ++i) {
            uint8_t& c = cost_[static_cast<size_t>(j * w_ + i)];
            if (c != 1) continue;
            for (int dj = -1; dj <= 1; ++dj)
                for (int di = -1; di <= 1; ++di)
                    if (cost_[static_cast<size_t>((j + dj) * w_ + i + di)] == 0) c = 3;
        }
    g_.assign(cost_.size(), 0.0f);
    from_.assign(cost_.size(), -1);
    seen_.assign(cost_.size(), 0);
    stamp_ = 0;
}

void NavGrid::Forbid(float belowZ) {
    for (size_t c = 0; c < cost_.size(); ++c)
        if (Centre(static_cast<int>(c)).z < belowZ) cost_[c] = 0;
}

int NavGrid::Index(float x, float z) const {
    const int i = static_cast<int>(std::floor((x - minX_) / kCell)), j = static_cast<int>(std::floor((z - minZ_) / kCell));
    return i < 0 || j < 0 || i >= w_ || j >= h_ ? -1 : j * w_ + i;
}

Float3 NavGrid::Centre(int cell) const {
    return {minX_ + (static_cast<float>(cell % w_) + 0.5f) * kCell, 0.0f, minZ_ + (static_cast<float>(cell / w_) + 0.5f) * kCell};
}

bool NavGrid::Walkable(float x, float z) const {
    const int c = Index(x, z);
    return c >= 0 && cost_[static_cast<size_t>(c)] != 0;
}

bool NavGrid::Straight(Float3 a, Float3 b) const {
    const float dx = b.x - a.x, dz = b.z - a.z;
    const int n = 1 + static_cast<int>(std::sqrt(dx * dx + dz * dz) / (kCell * 0.5f));
    for (int k = 1; k <= n; ++k) {
        const float t = static_cast<float>(k) / static_cast<float>(n);
        if (!Walkable(a.x + dx * t, a.z + dz * t)) return false;
    }
    return true;
}

int NavGrid::NearestOpen(float x, float z) const {
    const int at = Index(std::clamp(x, minX_, minX_ + w_ * kCell - 0.01f), std::clamp(z, minZ_, minZ_ + h_ * kCell - 0.01f));
    if (at < 0 || cost_[static_cast<size_t>(at)]) return at;
    const int ci = at % w_, cj = at / w_;
    for (int r = 1; r <= 8; ++r)
        for (int dj = -r; dj <= r; ++dj)
            for (int di = -r; di <= r; ++di) {
                if (std::max(std::abs(di), std::abs(dj)) != r) continue;
                const int i = ci + di, j = cj + dj;
                if (i >= 0 && j >= 0 && i < w_ && j < h_ && cost_[static_cast<size_t>(j * w_ + i)]) return j * w_ + i;
            }
    return -1;
}

bool NavGrid::FindPath(Float3 from, Float3 to, std::vector<Float3>& out) {
    out.clear();
    if (!Ready()) return false;
    const int start = NearestOpen(from.x, from.z), goal = NearestOpen(to.x, to.z);
    if (start < 0 || goal < 0) return false;
    ++stamp_;
    heap_.clear();
    const int gi = goal % w_, gj = goal / w_;
    auto ahead = [&](int c) {  // octile distance to the goal
        const float dx = static_cast<float>(std::abs(c % w_ - gi)), dz = static_cast<float>(std::abs(c / w_ - gj));
        return std::max(dx, dz) + 0.4142f * std::min(dx, dz);
    };
    auto later = [](const std::pair<float, int>& a, const std::pair<float, int>& b) { return a.first > b.first; };
    g_[static_cast<size_t>(start)] = 0.0f;
    from_[static_cast<size_t>(start)] = -1;
    seen_[static_cast<size_t>(start)] = stamp_;
    heap_.push_back({ahead(start), start});
    bool found = false;
    while (!heap_.empty()) {
        std::pop_heap(heap_.begin(), heap_.end(), later);
        const auto [f, c] = heap_.back();
        heap_.pop_back();
        if (c == goal) {
            found = true;
            break;
        }
        const float gc = g_[static_cast<size_t>(c)];
        if (f > gc + ahead(c) + 0.001f) continue;  // an outdated entry
        const int ci = c % w_, cj = c / w_;
        for (int dj = -1; dj <= 1; ++dj)
            for (int di = -1; di <= 1; ++di) {
                if (!di && !dj) continue;
                const int i = ci + di, j = cj + dj;
                if (i < 0 || j < 0 || i >= w_ || j >= h_) continue;
                const int n = j * w_ + i;
                const uint8_t cost = cost_[static_cast<size_t>(n)];
                if (!cost) continue;
                if (di && dj && (!cost_[static_cast<size_t>(cj * w_ + i)] || !cost_[static_cast<size_t>(j * w_ + ci)])) continue;
                const float g = gc + (di && dj ? 1.4142f : 1.0f) * static_cast<float>(cost);
                if (seen_[static_cast<size_t>(n)] == stamp_ && g >= g_[static_cast<size_t>(n)]) continue;
                seen_[static_cast<size_t>(n)] = stamp_;
                g_[static_cast<size_t>(n)] = g;
                from_[static_cast<size_t>(n)] = c;
                heap_.push_back({g + ahead(n), n});
                std::push_heap(heap_.begin(), heap_.end(), later);
            }
    }
    if (!found) return false;
    std::vector<Float3> cells;
    for (int c = goal; c >= 0; c = from_[static_cast<size_t>(c)]) cells.push_back(Centre(c));
    std::reverse(cells.begin(), cells.end());
    // string pulling: keep only the corners that a straight walk cannot skip
    Float3 at = from;
    for (size_t i = 0; i < cells.size();) {
        size_t far = i;
        while (far + 1 < cells.size() && Straight(at, cells[far + 1])) ++far;
        out.push_back(cells[far]);
        at = cells[far];
        i = far + 1;
    }
    // the last step goes to the spot itself, not to the middle of its cell
    if (!out.empty() && Walkable(to.x, to.z) && Index(to.x, to.z) == goal) out.back() = {to.x, 0.0f, to.z};
    return true;
}

}  // namespace game
