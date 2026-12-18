#pragma once

#include "mouse/platform_net.hpp"

#include <atomic>
#include <cctype>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <mutex>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace mouse {

struct HttpRequest {
    std::string method;
    std::string path;
    std::string query_string;
    std::unordered_map<std::string, std::string> query;
    std::unordered_map<std::string, std::string> headers;
    std::string body;
};

struct HttpResponse {
    int status = 200;
    std::string content_type = "application/json; charset=utf-8";
    std::string body;
};

class HttpServer {
public:
    using Handler = std::function<HttpResponse(const HttpRequest&)>;

    HttpServer() = default;
    ~HttpServer() { stop(); }

    static std::string url_decode(std::string_view sv) {
        std::string out;
        out.reserve(sv.size());
        for (size_t i = 0; i < sv.size(); ++i) {
            if (sv[i] == '+') {
                out.push_back(' ');
            } else if (sv[i] == '%' && i + 2 < sv.size() &&
                       std::isxdigit(static_cast<unsigned char>(sv[i + 1])) &&
                       std::isxdigit(static_cast<unsigned char>(sv[i + 2]))) {
                auto hex_val = [](char c) -> int {
                    if (c >= '0' && c <= '9') return c - '0';
                    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                    return c - 'A' + 10;
                };
                char ch = static_cast<char>((hex_val(sv[i + 1]) << 4) | hex_val(sv[i + 2]));
                out.push_back(ch);
                i += 2;
            } else {
                out.push_back(sv[i]);
            }
        }
        return out;
    }

    bool start_background(const std::string& bind_ip, uint16_t port, Handler handler, size_t num_workers = 8) {
        if (running_.load()) return false;
        net::ensure_init();
        handler_ = std::move(handler);

        net::SocketHandle lfd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (lfd == net::INVALID_SOCK) return false;

        net::set_reuseaddr(lfd);

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);
        if (bind_ip == "0.0.0.0" || bind_ip.empty()) {
            addr.sin_addr.s_addr = INADDR_ANY;
        } else {
            ::inet_pton(AF_INET, bind_ip.c_str(), &addr.sin_addr);
        }

        if (::bind(lfd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
            net::close_socket(lfd);
            return false;
        }
        if (::listen(lfd, 128) != 0) {
            net::close_socket(lfd);
            return false;
        }

        listen_fd_.store(lfd);
        running_.store(true);

        num_workers = std::max<size_t>(2, num_workers);
        workers_.clear();
        workers_.reserve(num_workers);
        for (size_t i = 0; i < num_workers; ++i) {
            workers_.emplace_back([this]() { worker_loop(); });
        }
        accept_thread_ = std::thread([this]() { accept_loop(); });
        return true;
    }

    void stop() {
        if (!running_.exchange(false)) return;
        net::SocketHandle lfd = listen_fd_.exchange(net::INVALID_SOCK);
        if (lfd != net::INVALID_SOCK) {
            net::shutdown_socket(lfd);
            net::close_socket(lfd);
        }
        q_cv_.notify_all();
        if (accept_thread_.joinable()) {
            accept_thread_.join();
        }
        for (auto& w : workers_) {
            if (w.joinable()) w.join();
        }
        workers_.clear();
        std::lock_guard<std::mutex> lk(q_mu_);
        while (!conn_queue_.empty()) {
            net::close_socket(conn_queue_.front());
            conn_queue_.pop_front();
        }
    }

private:
    static constexpr size_t MAX_QUEUE_DEPTH = 256;

    std::atomic<net::SocketHandle> listen_fd_{net::INVALID_SOCK};
    std::atomic<bool> running_{false};
    std::thread accept_thread_;
    std::vector<std::thread> workers_;
    std::mutex q_mu_;
    std::condition_variable q_cv_;
    std::deque<net::SocketHandle> conn_queue_;
    Handler handler_;

    void accept_loop() {
        while (running_.load()) {
            net::SocketHandle lfd = listen_fd_.load();
            if (lfd == net::INVALID_SOCK) break;
            sockaddr_in cli{};
            socklen_t clen = sizeof(cli);
            net::SocketHandle cfd = ::accept(lfd, reinterpret_cast<sockaddr*>(&cli), &clen);
            if (cfd == net::INVALID_SOCK) {
                if (!running_.load()) break;
                continue;
            }
            std::lock_guard<std::mutex> lk(q_mu_);
            if (!running_.load() || conn_queue_.size() >= MAX_QUEUE_DEPTH) {
                net::close_socket(cfd);
            } else {
                conn_queue_.push_back(cfd);
                q_cv_.notify_one();
            }
        }
    }

    void worker_loop() {
        while (true) {
            net::SocketHandle cfd = net::INVALID_SOCK;
            {
                std::unique_lock<std::mutex> lk(q_mu_);
                q_cv_.wait(lk, [this]() { return !running_.load() || !conn_queue_.empty(); });
                if (conn_queue_.empty()) {
                    if (!running_.load()) break;
                    continue;
                }
                cfd = conn_queue_.front();
                conn_queue_.pop_front();
            }
            handle_client(cfd);
        }
    }

    void handle_client(net::SocketHandle cfd) {
        net::set_timeouts(cfd, 5);

        std::string raw;
        char buf[8192];
        size_t hdr_end = std::string::npos;
        size_t content_len = 0;

        while (raw.size() < 2 * 1024 * 1024) {
            auto n = ::recv(cfd, buf, static_cast<int>(sizeof(buf)), 0);
            if (n <= 0) break;
            raw.append(buf, static_cast<size_t>(n));

            if (hdr_end == std::string::npos) {
                hdr_end = raw.find("\r\n\r\n");
                if (hdr_end != std::string::npos) {
                    std::string lower_hdr = raw.substr(0, hdr_end);
                    for (char& c : lower_hdr) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    size_t cl_pos = lower_hdr.find("content-length:");
                    if (cl_pos != std::string::npos) {
                        size_t line_end = lower_hdr.find("\r\n", cl_pos);
                        std::string val = lower_hdr.substr(cl_pos + 15, line_end - (cl_pos + 15));
                        try { content_len = static_cast<size_t>(std::stoull(val)); } catch (...) {}
                    }
                }
            }
            if (hdr_end != std::string::npos && raw.size() >= hdr_end + 4 + content_len) {
                break;
            }
        }

        if (hdr_end == std::string::npos) {
            net::close_socket(cfd);
            return;
        }

        HttpRequest req;
        std::istringstream hs(raw.substr(0, hdr_end));
        std::string req_line;
        std::getline(hs, req_line);
        if (!req_line.empty() && req_line.back() == '\r') req_line.pop_back();

        {
            std::istringstream rl(req_line);
            std::string target;
            rl >> req.method >> target;
            size_t qmark = target.find('?');
            if (qmark == std::string::npos) {
                req.path = url_decode(target);
            } else {
                req.path = url_decode(target.substr(0, qmark));
                req.query_string = target.substr(qmark + 1);
                parse_query_params(req.query_string, req.query);
            }
        }

        std::string hline;
        while (std::getline(hs, hline)) {
            if (!hline.empty() && hline.back() == '\r') hline.pop_back();
            size_t colon = hline.find(':');
            if (colon != std::string::npos) {
                std::string k = hline.substr(0, colon);
                for (char& c : k) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                size_t vs = colon + 1;
                while (vs < hline.size() && hline[vs] == ' ') ++vs;
                req.headers[k] = hline.substr(vs);
            }
        }
        req.body = raw.substr(hdr_end + 4, content_len);

        HttpResponse resp;
        if (req.method == "OPTIONS") {
            resp.status = 204;
            resp.body = "";
        } else {
            try {
                resp = handler_(req);
            } catch (const std::exception& ex) {
                resp.status = 500;
                resp.body = std::string("{\"error\":\"") + ex.what() + "\"}";
            }
        }

        const char* status_text = (resp.status == 200) ? "OK"
                                : (resp.status == 204) ? "No Content"
                                : (resp.status == 400) ? "Bad Request"
                                : (resp.status == 401) ? "Unauthorized"
                                : (resp.status == 404) ? "Not Found"
                                : (resp.status == 429) ? "Too Many Requests"
                                                       : "Internal Server Error";

        std::ostringstream out;
        out << "HTTP/1.1 " << resp.status << " " << status_text << "\r\n"
            << "Content-Type: " << resp.content_type << "\r\n"
            << "Content-Length: " << resp.body.size() << "\r\n"
            << "Access-Control-Allow-Origin: *\r\n"
            << "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
            << "Access-Control-Allow-Headers: Content-Type, X-Mouse-Token, Authorization, X-API-Key\r\n"
            << "Connection: close\r\n\r\n";

        std::string head_bytes = out.str();
        send_all(cfd, head_bytes.data(), head_bytes.size());
        if (!resp.body.empty()) {
            send_all(cfd, resp.body.data(), resp.body.size());
        }
        net::close_socket(cfd);
    }

    static void send_all(net::SocketHandle fd, const char* data, size_t len) {
        size_t sent = 0;
        while (sent < len) {
            auto n = ::send(fd, data + sent, static_cast<int>(len - sent), net::SEND_FLAGS);
            if (n <= 0) break;
            sent += static_cast<size_t>(n);
        }
    }

    static void parse_query_params(std::string_view qs, std::unordered_map<std::string, std::string>& out) {
        size_t start = 0;
        while (start < qs.size()) {
            size_t amp = qs.find('&', start);
            std::string_view pair = (amp == std::string_view::npos) ? qs.substr(start) : qs.substr(start, amp - start);
            size_t eq = pair.find('=');
            if (eq == std::string_view::npos) {
                out[url_decode(pair)] = "";
            } else {
                out[url_decode(pair.substr(0, eq))] = url_decode(pair.substr(eq + 1));
            }
            if (amp == std::string_view::npos) break;
            start = amp + 1;
        }
    }
};

} // namespace mouse
