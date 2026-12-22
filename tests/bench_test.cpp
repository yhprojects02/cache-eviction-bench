#include <cassert>
#include <iostream>
#include <string>

#include "../src/engine.hpp"
#include "../src/presets.hpp"

void test_scan_resistance_beats_lru() {
    auto presets = bench::get_presets();
    bench::BenchmarkRequest req{presets[0].raw, presets[0].file_name, 24};
    auto report = bench::run_benchmark(req);

    assert(report.detected_format == "csv");
    assert(report.total_requests > 200);
    assert(report.policies.size() == 4);

    double lru_hr = report.policies[0].hit_ratio;
    double arc_hr = report.policies[2].hit_ratio;
    double s3_hr = report.policies[3].hit_ratio;

    assert(s3_hr > lru_hr + 3.0);
    assert(arc_hr > lru_hr + 5.0);
    assert(report.verdict == "SCAN_POLLUTION_DETECTED");
    assert(report.mrc.size() == 5);
    std::cout << "[PASS] test_scan_resistance_beats_lru (LRU=" << lru_hr
              << "% vs ARC=" << arc_hr << "% vs S3-FIFO=" << s3_hr << "%)\n";
}

void test_redis_monitor_parser() {
    auto presets = bench::get_presets();
    bench::BenchmarkRequest req{presets[1].raw, presets[1].file_name, 12};
    auto report = bench::run_benchmark(req);

    assert(report.detected_format == "redis-monitor");
    assert(report.unique_keys > 20);
    assert(report.winner_hit_ratio > 60.0);
    std::cout << "[PASS] test_redis_monitor_parser (winner=" << report.winner_name
              << " " << report.winner_hit_ratio << "%)\n";
}

void test_nginx_byte_hit_ratio_and_markdown() {
    auto presets = bench::get_presets();
    bench::BenchmarkRequest req{presets[2].raw, presets[2].file_name, 10};
    auto report = bench::run_benchmark(req);

    assert(report.detected_format == "nginx");
    assert(report.policies[3].byte_hit_ratio > 30.0 && report.policies[2].byte_hit_ratio > 40.0);
    assert(report.markdown_report.find("Policy Showdown") != std::string::npos);
    assert(report.markdown_report.find("S3-FIFO") != std::string::npos);
    std::cout << "[PASS] test_nginx_byte_hit_ratio_and_markdown (S3-FIFO byteHit="
              << report.policies[3].byte_hit_ratio << "%)\n";
}

void test_plain_text_upload_stream() {
    std::string raw =
        "user:1\nuser:2\nuser:1\nuser:3\nuser:1\nuser:2\n"
        "cold:a\ncold:b\ncold:c\ncold:d\ncold:e\ncold:f\n"
        "user:1\nuser:2\nuser:1\nuser:2\n";
    bench::BenchmarkRequest req{raw, "custom-keys.txt", 4};
    auto report = bench::run_benchmark(req);

    assert(report.detected_format == "plain");
    assert(report.total_requests == 16);
    assert(report.top_keys[0].key == "user:1");
    std::cout << "[PASS] test_plain_text_upload_stream (top=" << report.top_keys[0].key
              << " " << report.top_keys[0].count << "x)\n";
}

int main() {
    test_scan_resistance_beats_lru();
    test_redis_monitor_parser();
    test_nginx_byte_hit_ratio_and_markdown();
    test_plain_text_upload_stream();
    std::cout << "All 4 C++20 cache-eviction-bench tests passed!\n";
    return 0;
}
