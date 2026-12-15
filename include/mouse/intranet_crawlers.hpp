#pragma once

#include "mouse/file_indexer.hpp"
#include "mouse/platform_net.hpp"
#include "mouse/types.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace mouse {

// ============================================================================
// Enterprise Intranet Crawlers:
//   1. Native RFC 959 / RFC 2428 FTP Passive-Mode Recursive Crawler (`ftp://...`)
//   2. Cross-Platform SMB / Windows UNC Share Crawler (`smb://...` & `\\server\share`)
//      + Native TCP Port-445 SMB2 Dialect Handshake Probe (`\xFESMB` SMB 2.0.2 - 3.1.1)
// ============================================================================
class IntranetCrawlers {
public:
    struct FtpEndpoint {
        std::string user = "anonymous";
        std::string pass = "mouse@intranet.local";
        std::string host;
        uint16_t port = 21;
        std::string root_path = "/";
    };

    struct SmbEndpoint {
        std::string user;
        std::string pass;
        std::string host;
        uint16_t port = 445;
        std::string share;
        std::string subpath;
    };

    static bool parse_ftp_url(std::string_view url, FtpEndpoint& out) {
        out = FtpEndpoint{};
        if (url.rfind("ftp://", 0) != 0) return false;
        std::string_view rest = url.substr(6);

        size_t slash = rest.find('/');
        std::string_view authority = (slash == std::string_view::npos) ? rest : rest.substr(0, slash);
        out.root_path = (slash == std::string_view::npos) ? "/" : std::string(rest.substr(slash));
        if (out.root_path.empty()) out.root_path = "/";

        size_t at = authority.rfind('@');
        std::string_view hostport = authority;
        if (at != std::string_view::npos) {
            std::string_view cred = authority.substr(0, at);
            hostport = authority.substr(at + 1);
            size_t colon = cred.find(':');
            if (colon == std::string_view::npos) {
                out.user = std::string(cred);
            } else {
                out.user = std::string(cred.substr(0, colon));
                out.pass = std::string(cred.substr(colon + 1));
            }
        }

        size_t pcolon = hostport.rfind(':');
        if (pcolon != std::string_view::npos) {
            out.host = std::string(hostport.substr(0, pcolon));
            try {
                out.port = static_cast<uint16_t>(std::stoi(std::string(hostport.substr(pcolon + 1))));
            } catch (...) {
                return false;
            }
        } else {
            out.host = std::string(hostport);
        }
        return !out.host.empty() && out.port > 0;
    }

    // Crawl an FTP intranet server recursively using EPSV / PASV over TCP sockets
    static std::vector<Document> crawl_ftp(const std::string& ftp_url,
                                           size_t max_files,
                                           std::string& error_out) {
        std::vector<Document> docs;
        FtpEndpoint ep;
        if (!parse_ftp_url(ftp_url, ep)) {
            error_out = "Invalid FTP URL (expected ftp://[user:pass@]host[:port]/path)";
            return docs;
        }

        net::SocketHandle ctrl = connect_tcp(ep.host, ep.port, 5);
        if (ctrl == net::INVALID_SOCK) {
            error_out = "Could not connect to FTP server " + ep.host + ":" + std::to_string(ep.port);
            return docs;
        }

        std::string line_buf;
        int code = 0;
        std::string msg;
        if (!ftp_read_reply(ctrl, line_buf, code, msg) || (code != 220 && code != 120)) {
            net::close_socket(ctrl);
            error_out = "FTP greeting failed";
            return docs;
        }

        if (!ftp_cmd(ctrl, "USER " + ep.user, line_buf, code, msg)) {
            net::close_socket(ctrl);
            error_out = "FTP USER command failed";
            return docs;
        }
        if (code == 331) {
            if (!ftp_cmd(ctrl, "PASS " + ep.pass, line_buf, code, msg) || (code != 230 && code != 202)) {
                net::close_socket(ctrl);
                error_out = "FTP login rejected (" + std::to_string(code) + ")";
                return docs;
            }
        } else if (code != 230 && code != 202) {
            net::close_socket(ctrl);
            error_out = "FTP USER rejected (" + std::to_string(code) + ")";
            return docs;
        }

        // Binary mode for clean PDF / DOCX / HTML byte transfer
        (void)ftp_cmd(ctrl, "TYPE I", line_buf, code, msg);

        std::string port_part = (ep.port == 21) ? "" : (":" + std::to_string(ep.port));
        std::string base_prefix = "ftp://" + ep.host + port_part;

        // Check if root_path itself points directly to a single supported file!
        std::string root_ext = FileIndexer::extension_of(ep.root_path);
        if (!root_ext.empty() && FileIndexer::is_supported_extension(root_ext)) {
            std::string file_bytes;
            if (ftp_retr_file(ctrl, ep.host, ep.root_path, line_buf, file_bytes)) {
                size_t sl = ep.root_path.rfind('/');
                std::string fname = (sl == std::string::npos) ? ep.root_path : ep.root_path.substr(sl + 1);
                Document d;
                if (FileIndexer::parse_file_bytes(file_bytes, root_ext, fname,
                                                  base_prefix + ep.root_path, ep.host, d)) {
                    docs.push_back(std::move(d));
                }
            }
            (void)ftp_send(ctrl, "QUIT");
            net::close_socket(ctrl);
            return docs;
        }

        std::deque<std::pair<std::string, int>> dir_queue;
        dir_queue.push_back({ep.root_path, 0});
        std::unordered_set<std::string> visited_dirs;

        while (!dir_queue.empty() && docs.size() < max_files) {
            auto [cur_dir, depth] = dir_queue.front();
            dir_queue.pop_front();
            if (depth > 5 || !visited_dirs.insert(cur_dir).second) continue;

            std::string listing;
            bool is_nlst = false;
            if (!ftp_list_dir(ctrl, ep.host, cur_dir, line_buf, listing, is_nlst)) continue;

            std::istringstream iss(listing);
            std::string row;
            while (std::getline(iss, row) && docs.size() < max_files) {
                if (!row.empty() && row.back() == '\r') row.pop_back();
                if (row.empty()) continue;

                bool entry_is_dir = false;
                std::string name;
                if (is_nlst) {
                    size_t sl = row.rfind('/');
                    name = (sl == std::string::npos) ? row : row.substr(sl + 1);
                    entry_is_dir = FileIndexer::extension_of(name).empty() && name.find('.') == std::string::npos;
                } else {
                    if (!parse_ftp_list_line(row, name, entry_is_dir)) continue;
                }
                if (name.empty() || name == "." || name == "..") continue;

                std::string child_path = (cur_dir == "/" || cur_dir.back() == '/')
                    ? (cur_dir + name)
                    : (cur_dir + "/" + name);

                if (entry_is_dir) {
                    dir_queue.push_back({child_path, depth + 1});
                } else {
                    std::string ext = FileIndexer::extension_of(name);
                    if (!FileIndexer::is_supported_extension(ext)) continue;

                    std::string raw_file;
                    if (ftp_retr_file(ctrl, ep.host, child_path, line_buf, raw_file)) {
                        Document d;
                        if (FileIndexer::parse_file_bytes(raw_file, ext, name,
                                                          base_prefix + child_path, ep.host, d)) {
                            docs.push_back(std::move(d));
                        }
                    }
                }
            }
        }

        (void)ftp_send(ctrl, "QUIT");
        net::close_socket(ctrl);
        if (docs.empty()) {
            error_out = "Connected to FTP server, but no supported indexable files were found";
        }
        return docs;
    }

    // Parse smb://[user:pass@]server[:port]/share[/subpath] OR Windows UNC \\server\share[\subpath]
    static bool parse_smb_target(std::string_view input, SmbEndpoint& out) {
        out = SmbEndpoint{};
        std::string norm(input);
        for (char& c : norm) if (c == '\\') c = '/';

        std::string_view rest = norm;
        if (rest.rfind("smb://", 0) == 0) {
            rest.remove_prefix(6);
        } else if (rest.rfind("//", 0) == 0) {
            rest.remove_prefix(2);
        } else {
            return false;
        }

        size_t slash = rest.find('/');
        if (slash == std::string_view::npos) return false;
        std::string_view authority = rest.substr(0, slash);
        std::string_view path_part = rest.substr(slash + 1);

        size_t at = authority.rfind('@');
        std::string_view hostport = authority;
        if (at != std::string_view::npos) {
            std::string_view cred = authority.substr(0, at);
            hostport = authority.substr(at + 1);
            size_t colon = cred.find(':');
            if (colon == std::string_view::npos) out.user = std::string(cred);
            else {
                out.user = std::string(cred.substr(0, colon));
                out.pass = std::string(cred.substr(colon + 1));
            }
        }

        size_t pcolon = hostport.rfind(':');
        if (pcolon != std::string_view::npos) {
            out.host = std::string(hostport.substr(0, pcolon));
            try {
                out.port = static_cast<uint16_t>(std::stoi(std::string(hostport.substr(pcolon + 1))));
            } catch (...) {
                return false;
            }
        } else {
            out.host = std::string(hostport);
        }

        size_t slash2 = path_part.find('/');
        if (slash2 == std::string_view::npos) {
            out.share = std::string(path_part);
        } else {
            out.share = std::string(path_part.substr(0, slash2));
            out.subpath = std::string(path_part.substr(slash2 + 1));
            while (!out.subpath.empty() && out.subpath.back() == '/') out.subpath.pop_back();
        }
        return !out.host.empty() && !out.share.empty();
    }

    // Native TCP SMB2_NEGOTIATE wire handshake (`\xFESMB`, port 445) — verifies live SMB2/3 server & dialect!
    static bool probe_smb2_dialect(const std::string& host, uint16_t port, uint16_t& negotiated_dialect) {
        negotiated_dialect = 0;
        net::SocketHandle s = connect_tcp(host, port, 3);
        if (s == net::INVALID_SOCK) return false;

        // Build NetBIOS (4 B) + SMB2 Header (64 B) + SMB2 NEGOTIATE Request (36 B + 5 dialects = 46 B) = 114 bytes
        std::array<uint8_t, 114> pkt{};
        uint32_t smb_len = 110;
        pkt[0] = 0x00;
        pkt[1] = static_cast<uint8_t>((smb_len >> 16) & 0xFFU);
        pkt[2] = static_cast<uint8_t>((smb_len >> 8) & 0xFFU);
        pkt[3] = static_cast<uint8_t>(smb_len & 0xFFU);

        // SMB2 ProtocolId: 0xFE 'S' 'M' 'B'
        pkt[4] = 0xFE; pkt[5] = 'S'; pkt[6] = 'M'; pkt[7] = 'B';
        pkt[8] = 64;   pkt[9] = 0;   // StructureSize = 64
        pkt[16] = 0;   pkt[17] = 0;  // Command = SMB2_NEGOTIATE (0x0000)
        pkt[18] = 1;   pkt[19] = 0;  // CreditRequest = 1

        // SMB2 NEGOTIATE body at offset 68
        pkt[68] = 36;  pkt[69] = 0;  // StructureSize = 36
        pkt[70] = 5;   pkt[71] = 0;  // DialectCount = 5
        pkt[72] = 1;   pkt[73] = 0;  // SecurityMode = Signing Enabled
        // Dialects: 0x0202, 0x0210, 0x0300, 0x0302, 0x0311
        constexpr std::array<uint16_t, 5> dialects = {0x0202, 0x0210, 0x0300, 0x0302, 0x0311};
        for (size_t i = 0; i < dialects.size(); ++i) {
            pkt[104 + i * 2] = static_cast<uint8_t>(dialects[i] & 0xFFU);
            pkt[105 + i * 2] = static_cast<uint8_t>((dialects[i] >> 8) & 0xFFU);
        }

        if (::send(s, reinterpret_cast<const char*>(pkt.data()), static_cast<int>(pkt.size()), net::SEND_FLAGS) <= 0) {
            net::close_socket(s);
            return false;
        }

        uint8_t resp[256]{};
        int r = ::recv(s, reinterpret_cast<char*>(resp), static_cast<int>(sizeof(resp)), 0);
        net::close_socket(s);
        if (r < 74) return false;
        if (resp[4] != 0xFE || resp[5] != 'S' || resp[6] != 'M' || resp[7] != 'B') return false;

        // DialectRevision in SMB2 NEGOTIATE Response is at offset 4 + 64 + 4 = 72
        negotiated_dialect = static_cast<uint16_t>(resp[72] | (static_cast<uint16_t>(resp[73]) << 8));
        return negotiated_dialect != 0;
    }

    // Cross-platform SMB / Windows UNC Share Crawler
    static std::vector<Document> crawl_smb(const std::string& smb_target,
                                           size_t max_files,
                                           std::string& error_out) {
        SmbEndpoint ep;
        if (!parse_smb_target(smb_target, ep)) {
            error_out = "Invalid SMB path (use smb://server/share/folder or \\\\server\\share\\folder)";
            return {};
        }

        std::string canonical_prefix = "smb://" + ep.host + "/" + ep.share +
                                       (ep.subpath.empty() ? "" : ("/" + ep.subpath));

        // Candidate filesystem paths:
        //  1. Native Windows UNC path (`\\server\share\subpath`) — supported directly by Windows kernel!
        //  2. Mounted Linux CIFS / Samba / WSL paths (`/mnt/<share>`, `/media/<share>`, `/smb/<host>/<share>`)
        std::vector<std::string> candidate_paths;
#ifdef _WIN32
        std::string win_unc = "\\\\" + ep.host + "\\" + ep.share;
        if (!ep.subpath.empty()) {
            std::string sp = ep.subpath;
            for (char& c : sp) if (c == '/') c = '\\';
            win_unc += "\\" + sp;
        }
        candidate_paths.push_back(win_unc);
#else
        std::string suffix = ep.subpath.empty() ? "" : ("/" + ep.subpath);
        candidate_paths.push_back("//" + ep.host + "/" + ep.share + suffix);
        candidate_paths.push_back("/mnt/" + ep.share + suffix);
        candidate_paths.push_back("/mnt/smb/" + ep.host + "/" + ep.share + suffix);
        candidate_paths.push_back("/media/" + ep.share + suffix);
#endif

        std::error_code ec;
        for (const auto& cp : candidate_paths) {
            if (std::filesystem::exists(cp, ec) && std::filesystem::is_directory(cp, ec)) {
                auto docs = FileIndexer::crawl_local_directory(cp, max_files, canonical_prefix, ep.host);
                if (!docs.empty()) return docs;
            }
        }

        // Probe live SMB2 TCP port (default 445) to report exact server reachability & dialect
        uint16_t dialect = 0;
        if (probe_smb2_dialect(ep.host, ep.port, dialect)) {
            std::ostringstream oss;
            oss << "SMB2 server " << ep.host << ":" << ep.port << " is online (negotiated dialect 0x"
                << std::hex << dialect << "). Mount //" << ep.host << "/" << ep.share
                << " or run on Windows UNC to index protected share files.";
            error_out = oss.str();
        } else {
            error_out = "SMB share unreachable at " + ep.host + ":" + std::to_string(ep.port) +
                        " (//" + ep.host + "/" + ep.share + ")";
        }
        return {};
    }

private:
    static net::SocketHandle connect_tcp(const std::string& host, uint16_t port, int timeout_sec) {
        net::ensure_init();
        addrinfo hints{}, *res = nullptr;
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        std::string ps = std::to_string(port);
        if (::getaddrinfo(host.c_str(), ps.c_str(), &hints, &res) != 0 || !res) {
            return net::INVALID_SOCK;
        }
        net::SocketHandle sock = ::socket(res->ai_family, res->ai_socktype, res->ai_protocol);
        if (sock == net::INVALID_SOCK) {
            ::freeaddrinfo(res);
            return net::INVALID_SOCK;
        }
        net::set_timeouts(sock, timeout_sec);
        if (::connect(sock, res->ai_addr, static_cast<int>(res->ai_addrlen)) != 0) {
            net::close_socket(sock);
            ::freeaddrinfo(res);
            return net::INVALID_SOCK;
        }
        ::freeaddrinfo(res);
        return sock;
    }

    static bool ftp_send(net::SocketHandle s, const std::string& cmd) {
        std::string wire = cmd + "\r\n";
        return ::send(s, wire.data(), static_cast<int>(wire.size()), net::SEND_FLAGS) > 0;
    }

    static bool ftp_read_line(net::SocketHandle s, std::string& buf, std::string& line_out) {
        while (true) {
            size_t nl = buf.find('\n');
            if (nl != std::string::npos) {
                line_out = buf.substr(0, nl);
                if (!line_out.empty() && line_out.back() == '\r') line_out.pop_back();
                buf.erase(0, nl + 1);
                return true;
            }
            char tmp[1024];
            int n = ::recv(s, tmp, static_cast<int>(sizeof(tmp)), 0);
            if (n <= 0) return false;
            buf.append(tmp, static_cast<size_t>(n));
            if (buf.size() > 65536) return false;
        }
    }

    static bool ftp_read_reply(net::SocketHandle s, std::string& buf, int& code_out, std::string& msg_out) {
        msg_out.clear();
        std::string line;
        if (!ftp_read_line(s, buf, line) || line.size() < 3) return false;
        if (!std::isdigit(static_cast<unsigned char>(line[0])) ||
            !std::isdigit(static_cast<unsigned char>(line[1])) ||
            !std::isdigit(static_cast<unsigned char>(line[2]))) {
            return false;
        }
        code_out = (line[0] - '0') * 100 + (line[1] - '0') * 10 + (line[2] - '0');
        msg_out = line;

        // Multiline reply per RFC 959: "220-..." continues until "220 ..."
        if (line.size() >= 4 && line[3] == '-') {
            std::string term = line.substr(0, 3) + " ";
            while (ftp_read_line(s, buf, line)) {
                msg_out += "\n" + line;
                if (line.rfind(term, 0) == 0) break;
            }
        }
        return true;
    }

    static bool ftp_cmd(net::SocketHandle s, const std::string& cmd,
                        std::string& buf, int& code_out, std::string& msg_out) {
        if (!ftp_send(s, cmd)) return false;
        return ftp_read_reply(s, buf, code_out, msg_out);
    }

    static net::SocketHandle ftp_open_passive(net::SocketHandle ctrl,
                                              const std::string& fallback_host,
                                              std::string& buf) {
        int code = 0;
        std::string msg;

        // 1. Prefer EPSV (RFC 2428 — NAT & IPv6 friendly: "(|||port|)")
        if (ftp_cmd(ctrl, "EPSV", buf, code, msg) && code == 229) {
            size_t lp = msg.find('(');
            size_t rp = msg.find(')', lp == std::string::npos ? 0 : lp);
            if (lp != std::string::npos && rp != std::string::npos && rp > lp + 4) {
                char delim = msg[lp + 1];
                size_t p2 = msg.rfind(delim, rp - 1);
                size_t p1 = (p2 == std::string::npos || p2 == 0) ? std::string::npos : msg.rfind(delim, p2 - 1);
                if (p1 != std::string::npos && p2 > p1 + 1) {
                    try {
                        uint16_t dport = static_cast<uint16_t>(std::stoi(msg.substr(p1 + 1, p2 - p1 - 1)));
                        if (dport > 0) return connect_tcp(fallback_host, dport, 5);
                    } catch (...) {}
                }
            }
        }

        // 2. Fallback to classic PASV (RFC 959: "(h1,h2,h3,h4,p1,p2)")
        if (ftp_cmd(ctrl, "PASV", buf, code, msg) && code == 227) {
            size_t lp = msg.find('(');
            size_t rp = msg.find(')', lp == std::string::npos ? 0 : lp);
            if (lp != std::string::npos && rp != std::string::npos) {
                std::vector<int> nums;
                std::stringstream ss(msg.substr(lp + 1, rp - lp - 1));
                std::string tok;
                while (std::getline(ss, tok, ',')) {
                    try { nums.push_back(std::stoi(tok)); } catch (...) {}
                }
                if (nums.size() == 6) {
                    uint16_t dport = static_cast<uint16_t>((nums[4] & 0xFF) * 256 + (nums[5] & 0xFF));
                    return connect_tcp(fallback_host, dport, 5);
                }
            }
        }
        return net::INVALID_SOCK;
    }

    static std::string drain_socket(net::SocketHandle ds, size_t max_bytes) {
        std::string out;
        char tmp[4096];
        while (out.size() < max_bytes) {
            int n = ::recv(ds, tmp, static_cast<int>(sizeof(tmp)), 0);
            if (n <= 0) break;
            out.append(tmp, static_cast<size_t>(n));
        }
        return out;
    }

    static bool ftp_list_dir(net::SocketHandle ctrl,
                             const std::string& host,
                             const std::string& dir,
                             std::string& buf,
                             std::string& listing_out,
                             bool& is_nlst_out) {
        is_nlst_out = false;
        net::SocketHandle ds = ftp_open_passive(ctrl, host, buf);
        if (ds == net::INVALID_SOCK) return false;

        int code = 0;
        std::string msg;
        if (!ftp_cmd(ctrl, "LIST " + dir, buf, code, msg) || (code != 150 && code != 125)) {
            net::close_socket(ds);
            ds = ftp_open_passive(ctrl, host, buf);
            if (ds == net::INVALID_SOCK) return false;
            if (!ftp_cmd(ctrl, "NLST " + dir, buf, code, msg) || (code != 150 && code != 125)) {
                net::close_socket(ds);
                return false;
            }
            is_nlst_out = true;
        }
        listing_out = drain_socket(ds, 512 * 1024);
        net::close_socket(ds);
        (void)ftp_read_reply(ctrl, buf, code, msg);
        return (code == 226 || code == 250);
    }

    static bool ftp_retr_file(net::SocketHandle ctrl,
                              const std::string& host,
                              const std::string& remote_path,
                              std::string& buf,
                              std::string& bytes_out) {
        net::SocketHandle ds = ftp_open_passive(ctrl, host, buf);
        if (ds == net::INVALID_SOCK) return false;

        int code = 0;
        std::string msg;
        if (!ftp_cmd(ctrl, "RETR " + remote_path, buf, code, msg) || (code != 150 && code != 125)) {
            net::close_socket(ds);
            return false;
        }
        bytes_out = drain_socket(ds, 8 * 1024 * 1024);
        net::close_socket(ds);
        (void)ftp_read_reply(ctrl, buf, code, msg);
        return (code == 226 || code == 250) && !bytes_out.empty();
    }

    // Parses both UNIX `ls -l` ("drwxr-xr-x ... filename") and Windows IIS ("05-12-25 10:20AM <DIR> folder")
    static bool parse_ftp_list_line(const std::string& line, std::string& name_out, bool& is_dir_out) {
        if (line.size() < 4 || line.rfind("total ", 0) == 0) return false;

        // Windows IIS / DOS format starts with digit MM-DD-YY
        if (std::isdigit(static_cast<unsigned char>(line[0]))) {
            size_t dir_tok = line.find("<DIR>");
            if (dir_tok != std::string::npos) {
                is_dir_out = true;
                size_t ns = dir_tok + 5;
                while (ns < line.size() && line[ns] == ' ') ++ns;
                name_out = line.substr(ns);
                return !name_out.empty();
            }
            is_dir_out = false;
            std::istringstream iss(line);
            std::string d_tok, t_tok, sz_tok;
            if (!(iss >> d_tok >> t_tok >> sz_tok)) return false;
            std::getline(iss >> std::ws, name_out);
            return !name_out.empty();
        }

        // UNIX ls -l format: first char 'd' = directory, '-' = regular file
        char ftype = line[0];
        if (ftype != 'd' && ftype != '-') return false;
        is_dir_out = (ftype == 'd');

        // Skip 8 whitespace-separated columns (perms, links, owner, group, size, month, day, time/year)
        size_t i = 0;
        for (int col = 0; col < 8; ++col) {
            while (i < line.size() && !std::isspace(static_cast<unsigned char>(line[i]))) ++i;
            while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) ++i;
        }
        if (i >= line.size()) return false;
        name_out = line.substr(i);
        return !name_out.empty();
    }
};

} // namespace mouse
