#pragma once

#include <sstream>
#include <string>
#include <vector>

#include "engine.hpp"

namespace bench {

struct Preset {
    std::string id;
    std::string label;
    std::string file_name;
    std::string summary;
    std::size_t default_capacity;
    std::string raw;
};

inline std::string gen_scan_storm_csv() {
    std::ostringstream s;
    s << "key,size_bytes\n";
    for (int round = 0; round < 6; ++round) {
        for (int i = 1; i <= 12; ++i) {
            s << "hot:listing:" << i << "," << (2048 + i * 256) << "\n";
        }
    }
    for (int i = 1; i <= 45; ++i) {
        s << "scan:archive_row:" << i << ",4096\n";
    }
    for (int round = 0; round < 8; ++round) {
        for (int i = 1; i <= 12; ++i) {
            s << "hot:listing:" << i << "," << (2048 + i * 256) << "\n";
        }
    }
    for (int i = 46; i <= 75; ++i) {
        s << "scan:archive_row:" << i << ",4096\n";
    }
    for (int round = 0; round < 5; ++round) {
        for (int i = 1; i <= 12; ++i) {
            s << "hot:listing:" << i << "," << (2048 + i * 256) << "\n";
        }
    }
    return s.str();
}

inline std::string gen_redis_monitor_log() {
    std::ostringstream s;
    const char* hot_keys[] = {
        "session:tenant_kl", "session:tenant_sg", "rate:fpx_gateway",
        "config:feature_flags", "auth:jwks_pubkey", "menu:nav_v4"
    };
    int ts = 100;
    for (int r = 0; r < 14; ++r) {
        for (int i = 0; i < 6; ++i) {
            s << "1766368800." << (ts++) << " [0 10.0.4.12:51200] \"GET\" \"" << hot_keys[i] << "\"\n";
        }
        s << "1766368800." << (ts++) << " [0 10.0.4.15:51204] \"GET\" \"otp:tmp_" << (1000 + r * 3) << "\"\n";
        s << "1766368800." << (ts++) << " [0 10.0.4.18:51209] \"GET\" \"otp:tmp_" << (1001 + r * 3) << "\"\n";
    }
    return s.str();
}

inline std::string gen_nginx_cdn_log() {
    std::ostringstream s;
    const char* assets[] = {
        "/assets/app.v14.js", "/assets/styles.v14.css", "/api/v1/catalog/featured",
        "/images/hero-kl.webp", "/api/v1/rates/myr-sgd", "/assets/logo.svg"
    };
    const int sizes[] = {84200, 18400, 6400, 142000, 1280, 4200};
    for (int r = 0; r < 12; ++r) {
        for (int i = 0; i < 6; ++i) {
            s << "103.5.180." << (10 + (r % 20)) << " - - [22/Dec/2026:09:15:" << (10 + r)
              << " +0800] \"GET " << assets[i] << " HTTP/1.1\" 200 " << sizes[i] << "\n";
        }
        s << "103.5.180.44 - - [22/Dec/2026:09:16:" << (10 + r)
          << " +0800] \"GET /images/listing-" << (800 + r) << ".webp HTTP/1.1\" 200 96000\n";
        s << "103.5.180.45 - - [22/Dec/2026:09:16:" << (10 + r)
          << " +0800] \"GET /images/listing-" << (900 + r) << ".webp HTTP/1.1\" 200 96000\n";
    }
    return s.str();
}

inline std::vector<Preset> get_presets() {
    return {
        {
            "scan-pollution-storm",
            "Batch Scan Pollution (CSV)",
            "listing-cache-scan.csv",
            "12 hot working-set keys interrupted by 75 one-hit-wonder archive scan keys that flush naive LRU.",
            24,
            gen_scan_storm_csv()
        },
        {
            "redis-session-hotset",
            "Redis MONITOR Hotset",
            "redis-prod-monitor.log",
            "Live Redis MONITOR dump mixing 6 ultra-hot session/JWKS keys with single-use OTP keys.",
            12,
            gen_redis_monitor_log()
        },
        {
            "nginx-edge-cdn",
            "Nginx Edge CDN Access Log",
            "nginx-cdn-edge.log",
            "Variable-size static assets and API responses testing Hit Ratio vs Byte Hit Ratio.",
            10,
            gen_nginx_cdn_log()
        }
    };
}

inline std::string presets_to_json() {
    auto list = get_presets();
    std::ostringstream o;
    o << "{\"presets\":[";
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (i > 0) o << ",";
        o << "{"
          << "\"id\":\"" << json_escape(list[i].id) << "\","
          << "\"label\":\"" << json_escape(list[i].label) << "\","
          << "\"fileName\":\"" << json_escape(list[i].file_name) << "\","
          << "\"summary\":\"" << json_escape(list[i].summary) << "\","
          << "\"defaultCapacity\":" << list[i].default_capacity << ","
          << "\"raw\":\"" << json_escape(list[i].raw) << "\""
          << "}";
    }
    o << "]}";
    return o.str();
}

} // namespace bench
