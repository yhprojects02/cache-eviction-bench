#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <list>
#include <map>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace bench {

struct TraceEvent {
    std::string key;
    std::uint64_t size_bytes = 1024;
};

struct PolicyResult {
    std::string id;
    std::string name;
    std::string mechanism;
    std::uint64_t hits = 0;
    std::uint64_t misses = 0;
    std::uint64_t evictions = 0;
    std::uint64_t hit_bytes = 0;
    std::uint64_t total_bytes = 0;
    double hit_ratio = 0.0;
    double byte_hit_ratio = 0.0;
    double delta_vs_lru = 0.0;
};

struct MrcPoint {
    std::size_t capacity = 0;
    double lru_hit_ratio = 0.0;
    double lfu_hit_ratio = 0.0;
    double arc_hit_ratio = 0.0;
    double s3fifo_hit_ratio = 0.0;
};

struct HotKey {
    std::string key;
    std::uint64_t count = 0;
    double share_pct = 0.0;
};

struct BenchmarkRequest {
    std::string raw;
    std::string file_name = "pasted-trace.log";
    std::size_t capacity = 64;
};

struct BenchmarkReport {
    std::string file_name;
    std::string detected_format;
    std::size_t capacity = 64;
    std::uint64_t total_requests = 0;
    std::uint64_t unique_keys = 0;
    std::uint64_t one_hit_wonders = 0;
    double one_hit_ratio = 0.0;
    std::string winner_id;
    std::string winner_name;
    double winner_hit_ratio = 0.0;
    double gain_over_lru = 0.0;
    std::string verdict;
    std::size_t recommended_capacity = 64;
    std::vector<PolicyResult> policies;
    std::vector<MrcPoint> mrc;
    std::vector<HotKey> top_keys;
    std::string markdown_report;
};

inline double round1(double v) {
    return std::round(v * 10.0) / 10.0;
}

inline std::string trim(const std::string& s) {
    std::size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
    std::size_t e = s.size();
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
    return s.substr(b, e - b);
}

inline std::string json_escape(const std::string& s) {
    std::ostringstream o;
    for (unsigned char c : s) {
        switch (c) {
            case '"': o << "\\\""; break;
            case '\\': o << "\\\\"; break;
            case '\b': o << "\\b"; break;
            case '\f': o << "\\f"; break;
            case '\n': o << "\\n"; break;
            case '\r': o << "\\r"; break;
            case '\t': o << "\\t"; break;
            default:
                if (c < 0x20) {
                    o << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<int>(c) << std::dec;
                } else {
                    o << static_cast<char>(c);
                }
        }
    }
    return o.str();
}

// Multi-format trace parser: supports CSV/TSV (key,size), Nginx access logs, Redis MONITOR, and plain key-per-line.
inline std::pair<std::vector<TraceEvent>, std::string> parse_trace(const std::string& raw) {
    std::vector<TraceEvent> events;
    std::istringstream iss(raw);
    std::string line;
    int fmt_nginx = 0, fmt_redis = 0, fmt_csv = 0, fmt_plain = 0;
    bool first_line = true;

    while (std::getline(iss, line)) {
        std::string t = trim(line);
        if (t.empty() || t[0] == '#') continue;

        if (first_line) {
            first_line = false;
            std::string low = t;
            std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (low.rfind("key,", 0) == 0 || low.rfind("key\t", 0) == 0 || low.rfind("object_key,", 0) == 0) {
                fmt_csv++;
                continue;
            }
        }

        auto q1 = t.find('"');
        if (q1 != std::string::npos) {
            auto q2 = t.find('"', q1 + 1);
            if (q2 != std::string::npos) {
                std::string req = t.substr(q1 + 1, q2 - q1 - 1);
                std::istringstream rs(req);
                std::string method, path, proto;
                if ((rs >> method >> path >> proto) && proto.rfind("HTTP/", 0) == 0) {
                    std::uint64_t bytes = 1024;
                    std::istringstream after(t.substr(q2 + 1));
                    int status = 200;
                    std::uint64_t b = 0;
                    if (after >> status >> b) {
                        if (b > 0) bytes = b;
                    }
                    events.push_back({path, bytes});
                    fmt_nginx++;
                    continue;
                }
            }
        }

        if (t.find("\"GET\"") != std::string::npos || t.find("\"HGET\"") != std::string::npos ||
            t.find("\"SET\"") != std::string::npos || t.find("\"MGET\"") != std::string::npos) {
            std::vector<std::string> quoted;
            std::size_t pos = 0;
            while ((pos = t.find('"', pos)) != std::string::npos) {
                auto end = t.find('"', pos + 1);
                if (end == std::string::npos) break;
                quoted.push_back(t.substr(pos + 1, end - pos - 1));
                pos = end + 1;
            }
            if (quoted.size() >= 2) {
                events.push_back({quoted[1], 1024});
                fmt_redis++;
                continue;
            }
        }

        char delim = 0;
        if (t.find(',') != std::string::npos) delim = ',';
        else if (t.find('\t') != std::string::npos) delim = '\t';

        if (delim != 0) {
            std::vector<std::string> cols;
            std::istringstream cs(t);
            std::string col;
            while (std::getline(cs, col, delim)) cols.push_back(trim(col));
            if (!cols.empty() && !cols[0].empty()) {
                std::string key = cols[0];
                std::uint64_t sz = 1024;
                if (cols.size() >= 3) {
                    if (cols[0].find(':') != std::string::npos || cols[0].find('-') != std::string::npos) {
                        key = cols[1];
                        try { sz = std::max<std::uint64_t>(64, std::stoull(cols[2])); } catch (...) {}
                    } else {
                        try { sz = std::max<std::uint64_t>(64, std::stoull(cols[1])); } catch (...) {}
                    }
                } else if (cols.size() == 2) {
                    try { sz = std::max<std::uint64_t>(64, std::stoull(cols[1])); } catch (...) {}
                }
                events.push_back({key, sz});
                fmt_csv++;
                continue;
            }
        }

        std::istringstream ps(t);
        std::string key;
        std::uint64_t sz = 1024;
        if (ps >> key) {
            std::uint64_t parsed = 0;
            if (ps >> parsed && parsed > 0) sz = parsed;
            events.push_back({key, sz});
            fmt_plain++;
        }
    }

    std::string fmt = "plain";
    int best = fmt_plain;
    if (fmt_csv > best) { best = fmt_csv; fmt = "csv"; }
    if (fmt_nginx > best) { best = fmt_nginx; fmt = "nginx"; }
    if (fmt_redis > best) { best = fmt_redis; fmt = "redis-monitor"; }
    return {events, fmt};
}

inline PolicyResult simulate_lru(const std::vector<TraceEvent>& events, std::size_t cap) {
    PolicyResult res;
    res.id = "lru";
    res.name = "LRU";
    res.mechanism = "Recency doubly-linked list + hash map (evicts least recently used)";
    if (cap == 0) return res;

    std::list<std::string> order;
    std::unordered_map<std::string, std::list<std::string>::iterator> map;
    map.reserve(cap * 2);

    for (const auto& ev : events) {
        res.total_bytes += ev.size_bytes;
        auto it = map.find(ev.key);
        if (it != map.end()) {
            res.hits++;
            res.hit_bytes += ev.size_bytes;
            order.splice(order.begin(), order, it->second);
        } else {
            res.misses++;
            if (map.size() >= cap) {
                const std::string& victim = order.back();
                map.erase(victim);
                order.pop_back();
                res.evictions++;
            }
            order.push_front(ev.key);
            map[ev.key] = order.begin();
        }
    }
    if (!events.empty()) {
        res.hit_ratio = round1(100.0 * static_cast<double>(res.hits) / static_cast<double>(events.size()));
    }
    if (res.total_bytes > 0) {
        res.byte_hit_ratio = round1(100.0 * static_cast<double>(res.hit_bytes) / static_cast<double>(res.total_bytes));
    }
    return res;
}

inline PolicyResult simulate_lfu(const std::vector<TraceEvent>& events, std::size_t cap) {
    PolicyResult res;
    res.id = "lfu";
    res.name = "LFU (O(1))";
    res.mechanism = "Frequency-bucketed doubly-linked lists with LRU tie-breaking";
    if (cap == 0) return res;

    struct Node {
        std::string key;
        std::uint64_t freq;
    };
    std::unordered_map<std::uint64_t, std::list<Node>> buckets;
    std::unordered_map<std::string, std::list<Node>::iterator> pos;
    std::uint64_t min_freq = 0;

    for (const auto& ev : events) {
        res.total_bytes += ev.size_bytes;
        auto it = pos.find(ev.key);
        if (it != pos.end()) {
            res.hits++;
            res.hit_bytes += ev.size_bytes;
            std::uint64_t f = it->second->freq;
            buckets[f].erase(it->second);
            if (buckets[f].empty()) {
                buckets.erase(f);
                if (min_freq == f) min_freq = f + 1;
            }
            buckets[f + 1].push_front({ev.key, f + 1});
            pos[ev.key] = buckets[f + 1].begin();
        } else {
            res.misses++;
            if (pos.size() >= cap) {
                auto& b = buckets[min_freq];
                pos.erase(b.back().key);
                b.pop_back();
                if (b.empty()) buckets.erase(min_freq);
                res.evictions++;
            }
            min_freq = 1;
            buckets[1].push_front({ev.key, 1});
            pos[ev.key] = buckets[1].begin();
        }
    }
    if (!events.empty()) {
        res.hit_ratio = round1(100.0 * static_cast<double>(res.hits) / static_cast<double>(events.size()));
    }
    if (res.total_bytes > 0) {
        res.byte_hit_ratio = round1(100.0 * static_cast<double>(res.hit_bytes) / static_cast<double>(res.total_bytes));
    }
    return res;
}

inline PolicyResult simulate_arc(const std::vector<TraceEvent>& events, std::size_t cap) {
    PolicyResult res;
    res.id = "arc";
    res.name = "ARC";
    res.mechanism = "Adaptive Replacement Cache (T1/T2 live + B1/B2 ghost lists with dynamic p)";
    if (cap == 0) return res;

    std::list<std::string> t1, t2, b1, b2;
    std::unordered_map<std::string, std::list<std::string>::iterator> m_t1, m_t2, m_b1, m_b2;
    std::size_t p = 0;

    auto replace = [&](bool in_b2) {
        if (!t1.empty() && ((t1.size() > p) || (in_b2 && t1.size() == p))) {
            std::string victim = t1.back();
            t1.pop_back();
            m_t1.erase(victim);
            b1.push_front(victim);
            m_b1[victim] = b1.begin();
            res.evictions++;
        } else if (!t2.empty()) {
            std::string victim = t2.back();
            t2.pop_back();
            m_t2.erase(victim);
            b2.push_front(victim);
            m_b2[victim] = b2.begin();
            res.evictions++;
        }
    };

    for (const auto& ev : events) {
        res.total_bytes += ev.size_bytes;
        const std::string& k = ev.key;

        if (auto it = m_t1.find(k); it != m_t1.end()) {
            res.hits++;
            res.hit_bytes += ev.size_bytes;
            t1.erase(it->second);
            m_t1.erase(it);
            t2.push_front(k);
            m_t2[k] = t2.begin();
            continue;
        }
        if (auto it = m_t2.find(k); it != m_t2.end()) {
            res.hits++;
            res.hit_bytes += ev.size_bytes;
            t2.splice(t2.begin(), t2, it->second);
            continue;
        }

        res.misses++;
        if (auto it = m_b1.find(k); it != m_b1.end()) {
            std::size_t delta = (b1.size() >= b2.size()) ? 1 : (b2.size() / std::max<std::size_t>(1, b1.size()));
            p = std::min(cap, p + delta);
            replace(false);
            b1.erase(it->second);
            m_b1.erase(it);
            t2.push_front(k);
            m_t2[k] = t2.begin();
            continue;
        }
        if (auto it = m_b2.find(k); it != m_b2.end()) {
            std::size_t delta = (b2.size() >= b1.size()) ? 1 : (b1.size() / std::max<std::size_t>(1, b2.size()));
            p = (p > delta) ? (p - delta) : 0;
            replace(true);
            b2.erase(it->second);
            m_b2.erase(it);
            t2.push_front(k);
            m_t2[k] = t2.begin();
            continue;
        }

        std::size_t l1 = t1.size() + b1.size();
        if (l1 == cap) {
            if (t1.size() < cap) {
                if (!b1.empty()) {
                    m_b1.erase(b1.back());
                    b1.pop_back();
                }
                replace(false);
            } else if (!t1.empty()) {
                m_t1.erase(t1.back());
                t1.pop_back();
                res.evictions++;
            }
        } else if (l1 < cap) {
            std::size_t total = l1 + t2.size() + b2.size();
            if (total >= cap) {
                if (total == 2 * cap && !b2.empty()) {
                    m_b2.erase(b2.back());
                    b2.pop_back();
                }
                replace(false);
            }
        }
        t1.push_front(k);
        m_t1[k] = t1.begin();
    }

    if (!events.empty()) {
        res.hit_ratio = round1(100.0 * static_cast<double>(res.hits) / static_cast<double>(events.size()));
    }
    if (res.total_bytes > 0) {
        res.byte_hit_ratio = round1(100.0 * static_cast<double>(res.hit_bytes) / static_cast<double>(res.total_bytes));
    }
    return res;
}

inline PolicyResult simulate_s3fifo(const std::vector<TraceEvent>& events, std::size_t cap) {
    PolicyResult res;
    res.id = "s3fifo";
    res.name = "S3-FIFO";
    res.mechanism = "Scan-resistant 3-queue FIFO (10% Small probation + 90% Main + Ghost filter)";
    if (cap == 0) return res;

    std::size_t small_cap = std::max<std::size_t>(1, cap / 10);
    std::size_t main_cap = std::max<std::size_t>(1, cap - small_cap);
    std::size_t ghost_cap = main_cap;

    struct Entry {
        std::string key;
        int freq = 0;
        bool in_main = false;
    };

    std::list<Entry> small_q, main_q;
    std::list<std::string> ghost_q;
    std::unordered_map<std::string, std::list<Entry>::iterator> live;
    std::unordered_map<std::string, std::list<std::string>::iterator> ghost;

    auto evict_main = [&]() {
        while (!main_q.empty()) {
            Entry e = main_q.back();
            main_q.pop_back();
            if (e.freq > 0) {
                e.freq--;
                main_q.push_front(e);
                live[e.key] = main_q.begin();
            } else {
                live.erase(e.key);
                res.evictions++;
                break;
            }
        }
    };

    auto push_ghost = [&](const std::string& k) {
        if (ghost.find(k) != ghost.end()) return;
        if (ghost_q.size() >= ghost_cap && !ghost_q.empty()) {
            ghost.erase(ghost_q.back());
            ghost_q.pop_back();
        }
        ghost_q.push_front(k);
        ghost[k] = ghost_q.begin();
    };

    auto evict_small = [&]() {
        while (!small_q.empty()) {
            Entry e = small_q.back();
            small_q.pop_back();
            if (e.freq > 0) {
                e.freq = 0;
                e.in_main = true;
                if (main_q.size() >= main_cap) evict_main();
                main_q.push_front(e);
                live[e.key] = main_q.begin();
            } else {
                live.erase(e.key);
                push_ghost(e.key);
                res.evictions++;
                break;
            }
        }
    };

    for (const auto& ev : events) {
        res.total_bytes += ev.size_bytes;
        auto it = live.find(ev.key);
        if (it != live.end()) {
            res.hits++;
            res.hit_bytes += ev.size_bytes;
            it->second->freq = std::min(3, it->second->freq + 1);
            continue;
        }

        res.misses++;
        auto git = ghost.find(ev.key);
        if (git != ghost.end()) {
            ghost_q.erase(git->second);
            ghost.erase(git);
            if (main_q.size() >= main_cap) evict_main();
            main_q.push_front({ev.key, 0, true});
            live[ev.key] = main_q.begin();
        } else {
            if (small_q.size() >= small_cap) evict_small();
            small_q.push_front({ev.key, 0, false});
            live[ev.key] = small_q.begin();
        }
    }

    if (!events.empty()) {
        res.hit_ratio = round1(100.0 * static_cast<double>(res.hits) / static_cast<double>(events.size()));
    }
    if (res.total_bytes > 0) {
        res.byte_hit_ratio = round1(100.0 * static_cast<double>(res.hit_bytes) / static_cast<double>(res.total_bytes));
    }
    return res;
}

inline std::string build_markdown(const BenchmarkReport& r) {
    std::ostringstream md;
    md << "# Cache Eviction & Sizing Brief: `" << r.file_name << "`\n\n";
    md << "- **Verdict**: `" << r.verdict << "`\n";
    md << "- **Recommended Policy**: **" << r.winner_name << "** (" << std::fixed << std::setprecision(1)
       << r.winner_hit_ratio << "% hit ratio, " << (r.gain_over_lru >= 0 ? "+" : "") << r.gain_over_lru << " pp vs LRU)\n";
    md << "- **Workload Profile**: " << r.total_requests << " requests across " << r.unique_keys
       << " unique keys (`" << r.detected_format << "` format, " << r.one_hit_ratio << "% one-hit wonders)\n";
    md << "- **Evaluated Capacity**: " << r.capacity << " slots | **Suggested Knee Capacity**: " << r.recommended_capacity << " slots\n\n";

    md << "## Policy Showdown (at " << r.capacity << " slots)\n\n";
    md << "| Policy | Hit Ratio | Byte Hit Ratio | Delta vs LRU | Hits | Misses | Evictions |\n";
    md << "| --- | ---: | ---: | ---: | ---: | ---: | ---: |\n";
    for (const auto& p : r.policies) {
        md << "| **" << p.name << "** | " << p.hit_ratio << "% | " << p.byte_hit_ratio << "% | "
           << (p.delta_vs_lru >= 0 ? "+" : "") << p.delta_vs_lru << " pp | "
           << p.hits << " | " << p.misses << " | " << p.evictions << " |\n";
    }

    md << "\n## Miss Ratio Curve (Hit Ratio Across Capacity Tiers)\n\n";
    md << "| Capacity (slots) | LRU | LFU | ARC | S3-FIFO |\n";
    md << "| ---: | ---: | ---: | ---: | ---: |\n";
    for (const auto& pt : r.mrc) {
        md << "| " << pt.capacity << " | " << pt.lru_hit_ratio << "% | " << pt.lfu_hit_ratio
           << "% | " << pt.arc_hit_ratio << "% | " << pt.s3fifo_hit_ratio << "% |\n";
    }
    return md.str();
}

inline BenchmarkReport run_benchmark(const BenchmarkRequest& req) {
    BenchmarkReport r;
    r.file_name = trim(req.file_name).empty() ? "pasted-trace.log" : req.file_name;
    r.capacity = std::clamp<std::size_t>(req.capacity == 0 ? 64 : req.capacity, 4, 100000);

    auto [events, fmt] = parse_trace(req.raw);
    r.detected_format = fmt;
    r.total_requests = events.size();

    std::unordered_map<std::string, std::uint64_t> counts;
    counts.reserve(events.size());
    for (const auto& ev : events) counts[ev.key]++;
    r.unique_keys = counts.size();

    std::uint64_t ones = 0;
    std::vector<std::pair<std::string, std::uint64_t>> sorted_keys;
    sorted_keys.reserve(counts.size());
    for (const auto& [k, c] : counts) {
        if (c == 1) ones++;
        sorted_keys.emplace_back(k, c);
    }
    r.one_hit_wonders = ones;
    if (r.unique_keys > 0) {
        r.one_hit_ratio = round1(100.0 * static_cast<double>(ones) / static_cast<double>(r.unique_keys));
    }

    std::sort(sorted_keys.begin(), sorted_keys.end(), [](const auto& a, const auto& b) {
        if (a.second != b.second) return a.second > b.second;
        return a.first < b.first;
    });
    for (std::size_t i = 0; i < std::min<std::size_t>(8, sorted_keys.size()); ++i) {
        double pct = r.total_requests > 0
            ? round1(100.0 * static_cast<double>(sorted_keys[i].second) / static_cast<double>(r.total_requests))
            : 0.0;
        r.top_keys.push_back({sorted_keys[i].first, sorted_keys[i].second, pct});
    }

    auto p_lru = simulate_lru(events, r.capacity);
    auto p_lfu = simulate_lfu(events, r.capacity);
    auto p_arc = simulate_arc(events, r.capacity);
    auto p_s3  = simulate_s3fifo(events, r.capacity);

    r.policies = {p_lru, p_lfu, p_arc, p_s3};
    for (auto& p : r.policies) {
        p.delta_vs_lru = round1(p.hit_ratio - p_lru.hit_ratio);
    }

    auto best_it = std::max_element(r.policies.begin(), r.policies.end(), [](const PolicyResult& a, const PolicyResult& b) {
        if (a.hit_ratio != b.hit_ratio) return a.hit_ratio < b.hit_ratio;
        return a.evictions > b.evictions;
    });
    r.winner_id = best_it->id;
    r.winner_name = best_it->name;
    r.winner_hit_ratio = best_it->hit_ratio;
    r.gain_over_lru = round1(r.winner_hit_ratio - p_lru.hit_ratio);

    if (r.gain_over_lru >= 5.0) {
        r.verdict = "SCAN_POLLUTION_DETECTED";
    } else if (r.winner_hit_ratio >= 70.0) {
        r.verdict = "OPTIMAL_HIT_RATE";
    } else if (r.winner_hit_ratio >= 40.0) {
        r.verdict = "UNDER_PROVISIONED";
    } else {
        r.verdict = "CACHE_THRASHING";
    }

    std::vector<double> mults = {0.25, 0.5, 1.0, 2.0, 4.0};
    std::vector<std::size_t> caps;
    for (double m : mults) {
        std::size_t c = std::max<std::size_t>(4, static_cast<std::size_t>(std::round(static_cast<double>(r.capacity) * m)));
        if (caps.empty() || caps.back() != c) caps.push_back(c);
    }

    r.recommended_capacity = r.capacity;
    double prev_best = -1.0;
    for (std::size_t c : caps) {
        MrcPoint pt;
        pt.capacity = c;
        pt.lru_hit_ratio = simulate_lru(events, c).hit_ratio;
        pt.lfu_hit_ratio = simulate_lfu(events, c).hit_ratio;
        pt.arc_hit_ratio = simulate_arc(events, c).hit_ratio;
        pt.s3fifo_hit_ratio = simulate_s3fifo(events, c).hit_ratio;
        double tier_best = std::max({pt.lru_hit_ratio, pt.lfu_hit_ratio, pt.arc_hit_ratio, pt.s3fifo_hit_ratio});
        if (prev_best >= 0.0 && (tier_best - prev_best) >= 6.0) {
            r.recommended_capacity = c;
        }
        prev_best = tier_best;
        r.mrc.push_back(pt);
    }

    r.markdown_report = build_markdown(r);
    return r;
}

inline std::string report_to_json(const BenchmarkReport& r) {
    std::ostringstream o;
    o << std::fixed << std::setprecision(1);
    o << "{"
      << "\"fileName\":\"" << json_escape(r.file_name) << "\","
      << "\"detectedFormat\":\"" << json_escape(r.detected_format) << "\","
      << "\"capacity\":" << r.capacity << ","
      << "\"totalRequests\":" << r.total_requests << ","
      << "\"uniqueKeys\":" << r.unique_keys << ","
      << "\"oneHitWonders\":" << r.one_hit_wonders << ","
      << "\"oneHitRatio\":" << r.one_hit_ratio << ","
      << "\"winnerId\":\"" << json_escape(r.winner_id) << "\","
      << "\"winnerName\":\"" << json_escape(r.winner_name) << "\","
      << "\"winnerHitRatio\":" << r.winner_hit_ratio << ","
      << "\"gainOverLru\":" << r.gain_over_lru << ","
      << "\"verdict\":\"" << json_escape(r.verdict) << "\","
      << "\"recommendedCapacity\":" << r.recommended_capacity << ","
      << "\"policies\":[";
    for (std::size_t i = 0; i < r.policies.size(); ++i) {
        const auto& p = r.policies[i];
        if (i > 0) o << ",";
        o << "{"
          << "\"id\":\"" << json_escape(p.id) << "\","
          << "\"name\":\"" << json_escape(p.name) << "\","
          << "\"mechanism\":\"" << json_escape(p.mechanism) << "\","
          << "\"hits\":" << p.hits << ","
          << "\"misses\":" << p.misses << ","
          << "\"evictions\":" << p.evictions << ","
          << "\"hitRatio\":" << p.hit_ratio << ","
          << "\"byteHitRatio\":" << p.byte_hit_ratio << ","
          << "\"deltaVsLru\":" << p.delta_vs_lru
          << "}";
    }
    o << "],\"mrc\":[";
    for (std::size_t i = 0; i < r.mrc.size(); ++i) {
        const auto& pt = r.mrc[i];
        if (i > 0) o << ",";
        o << "{"
          << "\"capacity\":" << pt.capacity << ","
          << "\"lru\":" << pt.lru_hit_ratio << ","
          << "\"lfu\":" << pt.lfu_hit_ratio << ","
          << "\"arc\":" << pt.arc_hit_ratio << ","
          << "\"s3fifo\":" << pt.s3fifo_hit_ratio
          << "}";
    }
    o << "],\"topKeys\":[";
    for (std::size_t i = 0; i < r.top_keys.size(); ++i) {
        const auto& hk = r.top_keys[i];
        if (i > 0) o << ",";
        o << "{"
          << "\"key\":\"" << json_escape(hk.key) << "\","
          << "\"count\":" << hk.count << ","
          << "\"sharePct\":" << hk.share_pct
          << "}";
    }
    o << "],\"markdownReport\":\"" << json_escape(r.markdown_report) << "\"}";
    return o.str();
}

} // namespace bench
