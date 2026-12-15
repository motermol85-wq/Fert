#pragma once
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

#include "core/Log.h"

namespace core {

// Flat JSON config: {"key": value, ...}. No nesting, no arrays.
struct Config {
    int width = 1920;
    int height = 1080;
    bool borderless = false;
    bool vsync = false;
    float fov = 90.0f;        // horizontal FOV in degrees
    int fpsLimit = 0;         // 0 = unlimited
    float sensitivity = 1.0f; // multiplier, 1.0 = 0.022 deg/count
    std::string quality = "auto";  // auto | mobile_low | mobile_mid | mobile_high | low | medium | high | ultra
    std::string mode = "defuse";   // id from content::Modes()
    std::string map = "harbor_yard";  // id from content::Maps()

    void Load(const std::string& path) {
        std::ifstream f(path);
        if (!f) {
            Log("Config: %s not found, using defaults", path.c_str());
            return;
        }
        std::stringstream ss;
        ss << f.rdbuf();
        const std::string s = ss.str();

        std::string v;
        if (Find(s, "width", v)) width = std::atoi(v.c_str());
        if (Find(s, "height", v)) height = std::atoi(v.c_str());
        if (Find(s, "borderless", v)) borderless = (v == "true");
        if (Find(s, "vsync", v)) vsync = (v == "true");
        if (Find(s, "fov", v)) fov = static_cast<float>(std::atof(v.c_str()));
        if (Find(s, "fpsLimit", v)) fpsLimit = std::atoi(v.c_str());
        if (Find(s, "sensitivity", v)) sensitivity = static_cast<float>(std::atof(v.c_str()));
        if (Find(s, "quality", v) && !v.empty()) quality = v;
        if (Find(s, "mode", v) && !v.empty()) mode = v;
        if (Find(s, "map", v) && !v.empty()) map = v;

        width = std::max(width, 640);
        height = std::max(height, 360);
        fov = std::clamp(fov, 60.0f, 120.0f);
        fpsLimit = std::max(fpsLimit, 0);
        sensitivity = std::clamp(sensitivity, 0.05f, 20.0f);
    }

private:
    static bool Find(const std::string& s, const char* key, std::string& out) {
        const std::string k = std::string("\"") + key + "\"";
        size_t p = s.find(k);
        if (p == std::string::npos) return false;
        p = s.find(':', p + k.size());
        if (p == std::string::npos) return false;
        ++p;
        while (p < s.size() && std::isspace(static_cast<unsigned char>(s[p]))) ++p;
        size_t e = p;
        while (e < s.size() && s[e] != ',' && s[e] != '}' && s[e] != '\n' && s[e] != '\r') ++e;
        out = s.substr(p, e - p);
        while (!out.empty() && (std::isspace(static_cast<unsigned char>(out.back())) || out.back() == '"')) out.pop_back();
        while (!out.empty() && out.front() == '"') out.erase(out.begin());
        return true;
    }
};

}  // namespace core
