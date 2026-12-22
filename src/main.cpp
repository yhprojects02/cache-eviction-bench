#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "engine.hpp"
#include "presets.hpp"

namespace {

constexpr std::size_t MAX_BODY_BYTES = 10 * 1024 * 1024; // 10 MB

std::string read_file(const std::string& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return "";
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return ss.str();
}

std::string content_type_for(const std::string& path) {
    if (path.ends_with(".html")) return "text/html; charset=utf-8";
    if (path.ends_with(".css")) return "text/css; charset=utf-8";
    if (path.ends_with(".js")) return "application/javascript; charset=utf-8";
    if (path.ends_with(".svg")) return "image/svg+xml";
    if (path.ends_with(".png")) return "image/png";
    return "application/octet-stream";
}

std::string extract_json_string(const std::string& body, const std::string& field) {
    std::string needle = "\"" + field + "\"";
    auto pos = body.find(needle);
    if (pos == std::string::npos) return "";
    pos = body.find(':', pos + needle.size());
    if (pos == std::string::npos) return "";
    pos = body.find('"', pos + 1);
    if (pos == std::string::npos) return "";
    ++pos;
    std::string out;
    while (pos < body.size()) {
        char c = body[pos++];
        if (c == '"') break;
        if (c == '\\' && pos < body.size()) {
            char esc = body[pos++];
            switch (esc) {
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                default: out.push_back(esc); break;
            }
        } else {
            out.push_back(c);
        }
    }
    return out;
}

std::size_t extract_json_uint(const std::string& body, const std::string& field, std::size_t fallback) {
    std::string needle = "\"" + field + "\"";
    auto pos = body.find(needle);
    if (pos == std::string::npos) return fallback;
    pos = body.find(':', pos + needle.size());
    if (pos == std::string::npos) return fallback;
    ++pos;
    while (pos < body.size() && (body[pos] == ' ' || body[pos] == '\t' || body[pos] == '"')) ++pos;
    std::size_t end = pos;
    while (end < body.size() && std::isdigit(static_cast<unsigned char>(body[end]))) ++end;
    if (end == pos) return fallback;
    try {
        return static_cast<std::size_t>(std::stoull(body.substr(pos, end - pos)));
    } catch (...) {
        return fallback;
    }
}

bench::BenchmarkRequest parse_multipart(const std::string& body, const std::string& content_type) {
    bench::BenchmarkRequest req;
    auto bpos = content_type.find("boundary=");
    if (bpos == std::string::npos) return req;
    std::string boundary = content_type.substr(bpos + 9);
    if (auto semi = boundary.find(';'); semi != std::string::npos) boundary = boundary.substr(0, semi);
    boundary = bench::trim(boundary);
    if (!boundary.empty() && boundary.front() == '"' && boundary.back() == '"') {
        boundary = boundary.substr(1, boundary.size() - 2);
    }
    std::string sep = "--" + boundary;
    std::size_t pos = 0;

    while ((pos = body.find(sep, pos)) != std::string::npos) {
        pos += sep.size();
        if (pos + 2 <= body.size() && body.compare(pos, 2, "--") == 0) break;
        if (pos + 2 <= body.size() && body.compare(pos, 2, "\r\n") == 0) pos += 2;

        auto hdr_end = body.find("\r\n\r\n", pos);
        if (hdr_end == std::string::npos) break;
        std::string headers = body.substr(pos, hdr_end - pos);
        std::size_t val_start = hdr_end + 4;
        auto next = body.find("\r\n" + sep, val_start);
        if (next == std::string::npos) break;
        std::string val = body.substr(val_start, next - val_start);

        if (headers.find("name=\"file\"") != std::string::npos) {
            req.raw = val;
            auto fn = headers.find("filename=\"");
            if (fn != std::string::npos) {
                fn += 10;
                auto fn_end = headers.find('"', fn);
                if (fn_end != std::string::npos) req.file_name = headers.substr(fn, fn_end - fn);
            }
        } else if (headers.find("name=\"capacity\"") != std::string::npos) {
            try { req.capacity = static_cast<std::size_t>(std::stoull(bench::trim(val))); } catch (...) {}
        }
        pos = next + 2;
    }
    return req;
}

void send_response(int fd, int status, const std::string& status_text, const std::string& ct, const std::string& body) {
    std::ostringstream oss;
    oss << "HTTP/1.1 " << status << " " << status_text << "\r\n"
        << "Content-Type: " << ct << "\r\n"
        << "Content-Length: " << body.size() << "\r\n"
        << "Connection: close\r\n\r\n"
        << body;
    std::string wire = oss.str();
    std::size_t sent = 0;
    while (sent < wire.size()) {
        ssize_t n = ::send(fd, wire.data() + sent, wire.size() - sent, 0);
        if (n <= 0) break;
        sent += static_cast<std::size_t>(n);
    }
}

void handle_client(int client_fd, const std::string& web_dir) {
    std::string raw_req;
    char buf[8192];
    std::size_t header_end = std::string::npos;
    std::size_t content_length = 0;

    while (raw_req.size() < MAX_BODY_BYTES + 16384) {
        ssize_t n = ::recv(client_fd, buf, sizeof(buf), 0);
        if (n <= 0) break;
        raw_req.append(buf, static_cast<std::size_t>(n));
        if (header_end == std::string::npos) {
            header_end = raw_req.find("\r\n\r\n");
            if (header_end != std::string::npos) {
                std::string hdrs = raw_req.substr(0, header_end);
                std::istringstream hs(hdrs);
                std::string hl;
                while (std::getline(hs, hl)) {
                    std::string low = hl;
                    std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                    if (low.rfind("content-length:", 0) == 0) {
                        try { content_length = static_cast<std::size_t>(std::stoull(bench::trim(hl.substr(15)))); } catch (...) {}
                    }
                }
            }
        }
        if (header_end != std::string::npos && raw_req.size() >= header_end + 4 + content_length) {
            break;
        }
    }

    if (header_end == std::string::npos) {
        ::close(client_fd);
        return;
    }

    std::string header_block = raw_req.substr(0, header_end);
    std::string body = raw_req.substr(header_end + 4, content_length);

    std::istringstream hs(header_block);
    std::string method, path, version;
    hs >> method >> path >> version;

    std::string content_type;
    std::string hl;
    std::getline(hs, hl);
    while (std::getline(hs, hl)) {
        std::string low = hl;
        std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (low.rfind("content-type:", 0) == 0) {
            content_type = bench::trim(hl.substr(13));
        }
    }

    if (auto q = path.find('?'); q != std::string::npos) path = path.substr(0, q);

    if (method == "GET" && path == "/api/health") {
        send_response(client_fd, 200, "OK", "application/json; charset=utf-8",
            "{\"status\":\"ok\",\"storageMode\":\"stateless-memory\",\"schema\":\"none\",\"engine\":\"cpp20-cache-eviction-bench\"}");
    } else if (method == "GET" && path == "/api/presets") {
        send_response(client_fd, 200, "OK", "application/json; charset=utf-8", bench::presets_to_json());
    } else if (method == "POST" && path == "/api/benchmark") {
        bench::BenchmarkRequest req;
        if (content_type.find("multipart/form-data") != std::string::npos) {
            req = parse_multipart(body, content_type);
        } else {
            req.raw = extract_json_string(body, "raw");
            req.file_name = extract_json_string(body, "fileName");
            req.capacity = extract_json_uint(body, "capacity", 24);
        }
        auto report = bench::run_benchmark(req);
        send_response(client_fd, 200, "OK", "application/json; charset=utf-8", bench::report_to_json(report));
    } else if (method == "GET") {
        std::string rel = (path == "/" || path.empty()) ? "index.html" : path.substr(1);
        if (rel.find("..") != std::string::npos) {
            send_response(client_fd, 403, "Forbidden", "text/plain", "Forbidden");
        } else {
            std::string full = web_dir + "/" + rel;
            std::string file_data = read_file(full);
            if (file_data.empty()) {
                send_response(client_fd, 404, "Not Found", "text/plain", "Not Found");
            } else {
                send_response(client_fd, 200, "OK", content_type_for(rel), file_data);
            }
        }
    } else {
        send_response(client_fd, 405, "Method Not Allowed", "application/json", "{\"error\":\"Method not allowed\"}");
    }

    ::close(client_fd);
}

} // namespace

int main() {
    const char* port_env = std::getenv("PORT");
    int port = port_env ? std::atoi(port_env) : 8080;
    if (port <= 0) port = 8080;

    const char* web_env = std::getenv("WEB_DIR");
    std::string web_dir = web_env ? std::string(web_env) : "web";

    int server_fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        std::perror("socket");
        return 1;
    }

    int opt = 1;
    ::setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(static_cast<uint16_t>(port));

    if (::bind(server_fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        std::perror("bind");
        ::close(server_fd);
        return 1;
    }

    if (::listen(server_fd, 64) < 0) {
        std::perror("listen");
        ::close(server_fd);
        return 1;
    }

    std::cout << "cache-eviction-bench (C++20) listening on http://0.0.0.0:" << port << std::endl;

    while (true) {
        sockaddr_in client_addr{};
        socklen_t client_len = sizeof(client_addr);
        int client_fd = ::accept(server_fd, reinterpret_cast<sockaddr*>(&client_addr), &client_len);
        if (client_fd < 0) continue;
        std::thread(handle_client, client_fd, web_dir).detach();
    }
    return 0;
}
