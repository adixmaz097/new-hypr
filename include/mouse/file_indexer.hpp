#pragma once

#include "mouse/crawler.hpp"
#include "mouse/deflate_zip.hpp"
#include "mouse/tokenizer.hpp"
#include "mouse/types.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace mouse {

class FileIndexer {
public:
    static bool is_supported_extension(const std::string& ext_lower) {
        static const std::unordered_set<std::string> supported = {
            "txt", "md", "markdown", "html", "htm", "cpp", "hpp", "cc", "c", "h",
            "py", "rs", "js", "ts", "json", "xml", "rss", "csv", "yaml", "yml",
            "pdf", "docx", "xlsx", "pptx", "odt", "epub", "rtf"
        };
        return supported.count(ext_lower) > 0;
    }

    static std::string extension_of(std::string_view path_or_name) {
        size_t slash = path_or_name.find_last_of("/\\");
        std::string_view base = (slash == std::string_view::npos) ? path_or_name : path_or_name.substr(slash + 1);
        size_t dot = base.rfind('.');
        if (dot == std::string_view::npos || dot + 1 >= base.size()) return "";
        std::string ext(base.substr(dot + 1));
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return ext;
    }

    // Native zero-dependency PDF parser supporting BOTH uncompressed AND /FlateDecode zlib streams!
    static std::pair<std::string, std::string> extract_pdf_bytes(std::string_view pdf_raw,
                                                                 std::string_view fallback_title = "PDF Document") {
        std::string title = parse_pdf_title(pdf_raw);
        std::string text;
        text.reserve(std::min<size_t>(pdf_raw.size() / 2, 65536));

        // 1. Walk every `stream ... endstream` object (handles /FlateDecode zlib compression)
        size_t pos = 0;
        bool saw_stream = false;
        while ((pos = pdf_raw.find("stream", pos)) != std::string_view::npos) {
            // Avoid matching "endstream" itself!
            if (pos >= 3 && pdf_raw.substr(pos - 3, 3) == "end") {
                pos += 6;
                continue;
            }
            size_t data_start = pos + 6;
            if (data_start < pdf_raw.size() && pdf_raw[data_start] == '\r') ++data_start;
            if (data_start < pdf_raw.size() && pdf_raw[data_start] == '\n') ++data_start;
            else if (data_start == pos + 6) {
                pos += 6;
                continue;
            }

            size_t end_s = pdf_raw.find("endstream", data_start);
            if (end_s == std::string_view::npos) break;
            saw_stream = true;

            size_t dict_start = (pos > 320) ? (pos - 320) : 0;
            std::string_view dict_win = pdf_raw.substr(dict_start, pos - dict_start);
            bool is_flate = (dict_win.find("/FlateDecode") != std::string_view::npos) ||
                            (dict_win.find("/Fl ") != std::string_view::npos) ||
                            (dict_win.find("/Fl>") != std::string_view::npos);

            size_t stream_len = end_s - data_start;
            while (stream_len > 0 && (pdf_raw[data_start + stream_len - 1] == '\r' ||
                                      pdf_raw[data_start + stream_len - 1] == '\n')) {
                --stream_len;
            }
            std::string_view raw_chunk = pdf_raw.substr(data_start, stream_len);

            if (is_flate) {
                std::string inflated;
                if (DeflateZip::inflate_zlib(raw_chunk, inflated, 4 * 1024 * 1024)) {
                    if (title.empty()) title = parse_pdf_title(inflated);
                    extract_pdf_bt_blocks(inflated, text);
                }
            } else {
                extract_pdf_bt_blocks(raw_chunk, text);
            }

            pos = end_s + 9;
            if (text.size() > 256 * 1024) break;
        }

        // 2. Fallback scan across raw bytes if PDF had inline BT..ET without stream wrappers
        if (!saw_stream || text.empty()) {
            extract_pdf_bt_blocks(pdf_raw, text);
        }

        if (title.empty()) title = std::string(fallback_title);
        return {title, text};
    }

    // Native zero-dependency Office & eBook parser (.docx, .xlsx, .pptx, .odt, .epub)
    static std::pair<std::string, std::string> extract_office_or_epub_bytes(
        std::string_view zip_raw,
        const std::string& ext_lower,
        std::string_view fallback_title = "Office Document") {

        std::unordered_map<std::string, std::string> entries;
        if (!DeflateZip::extract_zip_entries(zip_raw, entries)) {
            return {std::string(fallback_title), ""};
        }

        std::string title;
        if (auto it = entries.find("docProps/core.xml"); it != entries.end()) {
            title = extract_dc_tag(it->second, "title");
        } else if (auto it2 = entries.find("meta.xml"); it2 != entries.end()) {
            title = extract_dc_tag(it2->second, "title");
        }

        std::string text;
        if (ext_lower == "docx") {
            if (auto it = entries.find("word/document.xml"); it != entries.end()) {
                text = extract_xml_text_preserving_breaks(it->second, {"</w:p>", "<w:br", "<w:tab"});
            }
        } else if (ext_lower == "xlsx") {
            if (auto it = entries.find("xl/sharedStrings.xml"); it != entries.end()) {
                text = extract_xml_text_preserving_breaks(it->second, {"</si>"});
            }
            for (const auto& [k, v] : entries) {
                if (k.rfind("xl/worksheets/sheet", 0) == 0) {
                    text += " " + extract_xml_text_preserving_breaks(v, {"</row>"});
                }
            }
        } else if (ext_lower == "pptx") {
            std::vector<std::string> slides;
            for (const auto& [k, _] : entries) {
                if (k.rfind("ppt/slides/slide", 0) == 0 && k.ends_with(".xml")) {
                    slides.push_back(k);
                }
            }
            std::sort(slides.begin(), slides.end());
            for (const auto& sk : slides) {
                text += extract_xml_text_preserving_breaks(entries[sk], {"</a:p>"}) + "\n";
            }
        } else if (ext_lower == "odt") {
            if (auto it = entries.find("content.xml"); it != entries.end()) {
                text = extract_xml_text_preserving_breaks(it->second, {"</text:p>", "</text:h>"});
            }
        } else if (ext_lower == "epub") {
            std::vector<std::string> chaps;
            for (const auto& [k, v] : entries) {
                if (title.empty() && k.ends_with(".opf")) {
                    title = extract_dc_tag(v, "title");
                }
                if (k.ends_with(".xhtml") || k.ends_with(".html") || k.ends_with(".htm")) {
                    chaps.push_back(k);
                }
            }
            std::sort(chaps.begin(), chaps.end());
            for (const auto& ck : chaps) {
                auto parsed = WebExtractor::parse_html(entries[ck], "");
                if (title.empty() && !parsed.title.empty()) title = parsed.title;
                text += parsed.clean_text + "\n";
            }
        }

        if (title.empty()) title = std::string(fallback_title);
        return {title, text};
    }

    // Unified byte-buffer -> Document converter (shared by Local Folder, FTP, SMB, and Upload)
    static bool parse_file_bytes(const std::string& raw,
                                 const std::string& ext_lower,
                                 const std::string& filename,
                                 const std::string& doc_url,
                                 const std::string& host,
                                 Document& out_doc) {
        if (raw.empty() || !is_supported_extension(ext_lower)) return false;

        out_doc = Document{};
        out_doc.url = doc_url;
        out_doc.host = host;
        out_doc.filetype = (ext_lower == "htm") ? "html" : ext_lower;
        out_doc.importance = 1.4f;
        out_doc.change_rate = 0.25f;

        if (ext_lower == "pdf") {
            auto [ptitle, ptext] = extract_pdf_bytes(raw, filename);
            out_doc.title = ptitle;
            out_doc.body = ptext;
        } else if (ext_lower == "docx" || ext_lower == "xlsx" || ext_lower == "pptx" ||
                   ext_lower == "odt" || ext_lower == "epub") {
            auto [otitle, otext] = extract_office_or_epub_bytes(raw, ext_lower, filename);
            out_doc.title = otitle;
            out_doc.body = otext;
        } else if (ext_lower == "html" || ext_lower == "htm") {
            auto parsed = WebExtractor::parse_html(raw, doc_url);
            out_doc.title = parsed.title.empty() ? filename : parsed.title;
            out_doc.body = parsed.clean_text;
            out_doc.images = parsed.images;
            for (const auto& [lu, _] : parsed.outlinks) out_doc.outlinks.push_back(lu);
        } else if (ext_lower == "rtf") {
            out_doc.title = filename;
            out_doc.body = strip_rtf(raw);
        } else {
            out_doc.title = filename;
            if (ext_lower == "md" || ext_lower == "markdown") {
                std::istringstream ls(raw);
                std::string line;
                while (std::getline(ls, line)) {
                    if (line.rfind("# ", 0) == 0 && line.size() > 2) {
                        out_doc.title = line.substr(2);
                        if (!out_doc.title.empty() && out_doc.title.back() == '\r') out_doc.title.pop_back();
                        break;
                    }
                }
            }
            out_doc.body = raw;
        }

        return !out_doc.body.empty();
    }

    // Recursively crawl and index a local or mounted UNC directory (Windows F:\... / \\server\share or Linux /path/...)
    static std::vector<Document> crawl_local_directory(const std::string& root_dir,
                                                       size_t max_files = 200,
                                                       const std::string& url_prefix_override = "",
                                                       const std::string& host_override = "") {
        std::vector<Document> out;
        std::error_code ec;
        std::filesystem::path root_path(root_dir);
        if (!std::filesystem::exists(root_path, ec) || !std::filesystem::is_directory(root_path, ec)) {
            return out;
        }

        static const std::unordered_set<std::string> ignored_dirs = {
            ".git", "node_modules", "build", "data", "target", ".cache", ".venv", "__pycache__", "dist", "out"
        };

        auto opts = std::filesystem::directory_options::skip_permission_denied;
        for (auto it = std::filesystem::recursive_directory_iterator(root_path, opts, ec);
             !ec && it != std::filesystem::recursive_directory_iterator();
             it.increment(ec)) {
            if (out.size() >= max_files) break;

            const auto& p = it->path();
            std::string fname = p.filename().generic_string();
            if (it->is_directory(ec)) {
                if (!fname.empty() && (fname[0] == '.' || ignored_dirs.count(fname))) {
                    it.disable_recursion_pending();
                }
                continue;
            }
            if (!it->is_regular_file(ec)) continue;

            auto fsize = it->file_size(ec);
            if (ec || fsize == 0 || fsize > 8 * 1024 * 1024) continue;

            std::string ext = extension_of(fname);
            if (!is_supported_extension(ext)) continue;

            std::ifstream ifs(p, std::ios::binary);
            if (!ifs) continue;
            std::ostringstream ss;
            ss << ifs.rdbuf();
            std::string raw = ss.str();

            std::string doc_url;
            if (!url_prefix_override.empty()) {
                auto rel = std::filesystem::relative(p, root_path, ec).generic_string();
                doc_url = url_prefix_override + ((url_prefix_override.back() == '/') ? "" : "/") + rel;
            } else {
                std::string abs_generic = std::filesystem::absolute(p, ec).generic_string();
                doc_url = (!abs_generic.empty() && abs_generic[0] != '/')
                    ? ("file:///" + abs_generic)
                    : ("file://" + abs_generic);
            }
            std::string doc_host = host_override.empty() ? "local-files" : host_override;

            Document d;
            if (parse_file_bytes(raw, ext, fname, doc_url, doc_host, d)) {
                out.push_back(std::move(d));
            }
        }
        return out;
    }

    // YaCy Connector Parity #1: MediaWiki XML Dump Importer (<page><title>...<text>...)
    static std::vector<Document> parse_mediawiki_xml(std::string_view xml,
                                                     std::string_view base_wiki_url = "https://wiki.local/wiki/") {
        std::vector<Document> out;
        size_t pos = 0;
        while ((pos = xml.find("<page>", pos)) != std::string_view::npos) {
            size_t end_p = xml.find("</page>", pos);
            if (end_p == std::string_view::npos) break;
            std::string_view page = xml.substr(pos, end_p - pos + 7);

            std::string title = extract_simple_tag(page, "title");
            std::string raw_wiki = extract_simple_tag(page, "text");
            if (!title.empty() && !raw_wiki.empty()) {
                Document d;
                std::string slug = title;
                for (char& c : slug) if (c == ' ') c = '_';
                d.url = std::string(base_wiki_url) + slug;
                d.host = TextProcessor::extract_host(d.url);
                d.title = title;
                d.body = TextProcessor::strip_wiki_markup(raw_wiki);
                d.filetype = "wiki";
                d.importance = 1.6f;
                d.change_rate = 0.2f;
                out.push_back(std::move(d));
            }
            pos = end_p + 7;
        }
        return out;
    }

    // YaCy Connector Parity #2: OAI-PMH Dublin Core XML Harvester (<record>...<dc:title>...)
    static std::vector<Document> parse_oaipmh_xml(std::string_view xml) {
        std::vector<Document> out;
        size_t pos = 0;
        while ((pos = xml.find("<record", pos)) != std::string_view::npos) {
            size_t end_r = xml.find("</record>", pos);
            if (end_r == std::string_view::npos) break;
            std::string_view rec = xml.substr(pos, end_r - pos + 9);

            std::string title = extract_dc_tag(rec, "title");
            std::string desc = extract_dc_tag(rec, "description");
            std::string creator = extract_dc_tag(rec, "creator");
            std::string subject = extract_dc_tag(rec, "subject");
            std::string ident = extract_dc_tag(rec, "identifier");
            if (ident.empty()) ident = extract_simple_tag(rec, "identifier");

            if (!title.empty()) {
                Document d;
                d.url = (ident.rfind("http", 0) == 0)
                    ? ident
                    : ("https://oaipmh.archive.org/record/" + std::to_string(out.size() + 1));
                d.host = TextProcessor::extract_host(d.url);
                d.title = title;
                d.body = (creator.empty() ? "" : ("Author: " + creator + ". ")) +
                         (subject.empty() ? "" : ("Subject: " + subject + ". ")) + desc;
                d.filetype = "oai";
                d.importance = 1.7f;
                d.change_rate = 0.08f;
                out.push_back(std::move(d));
            }
            pos = end_r + 9;
        }
        return out;
    }

private:
    static std::string parse_pdf_title(std::string_view pdf_raw) {
        size_t tpos = pdf_raw.find("/Title");
        if (tpos == std::string_view::npos || tpos + 7 >= pdf_raw.size()) return "";
        size_t cur = tpos + 6;
        while (cur < pdf_raw.size() && std::isspace(static_cast<unsigned char>(pdf_raw[cur]))) ++cur;
        if (cur >= pdf_raw.size()) return "";
        if (pdf_raw[cur] == '(') {
            size_t rp = pdf_raw.find(')', cur + 1);
            if (rp != std::string_view::npos && rp - cur <= 240) {
                return unescape_pdf_string(pdf_raw.substr(cur + 1, rp - cur - 1));
            }
        } else if (pdf_raw[cur] == '<') {
            size_t rg = pdf_raw.find('>', cur + 1);
            if (rg != std::string_view::npos && rg - cur <= 480) {
                return decode_pdf_hex_string(pdf_raw.substr(cur + 1, rg - cur - 1));
            }
        }
        return "";
    }

    static void extract_pdf_bt_blocks(std::string_view src, std::string& text) {
        size_t pos = 0;
        while ((pos = src.find("BT", pos)) != std::string_view::npos) {
            if (pos > 0 && std::isalnum(static_cast<unsigned char>(src[pos - 1]))) {
                ++pos;
                continue;
            }
            size_t et = src.find("ET", pos + 2);
            if (et == std::string_view::npos) break;
            std::string_view blk = src.substr(pos + 2, et - (pos + 2));

            for (size_t i = 0; i < blk.size(); ++i) {
                if (blk[i] == '(') {
                    size_t j = i + 1;
                    int depth = 1;
                    while (j < blk.size() && depth > 0) {
                        if (blk[j] == '\\' && j + 1 < blk.size()) { j += 2; continue; }
                        if (blk[j] == '(') ++depth;
                        else if (blk[j] == ')') --depth;
                        ++j;
                    }
                    if (depth == 0 && j > i + 1) {
                        std::string frag = unescape_pdf_string(blk.substr(i + 1, (j - 1) - (i + 1)));
                        if (!frag.empty()) {
                            text += frag;
                            text.push_back(' ');
                        }
                    }
                    i = j - 1;
                } else if (blk[i] == '<' && (i + 1 >= blk.size() || blk[i + 1] != '<')) {
                    size_t rg = blk.find('>', i + 1);
                    if (rg != std::string_view::npos && rg > i + 1) {
                        std::string frag = decode_pdf_hex_string(blk.substr(i + 1, rg - i - 1));
                        if (!frag.empty()) {
                            text += frag;
                            text.push_back(' ');
                        }
                        i = rg;
                    }
                }
            }
            pos = et + 2;
            if (text.size() > 256 * 1024) break;
        }
    }

    static std::string unescape_pdf_string(std::string_view s) {
        std::string out;
        out.reserve(s.size());
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '\\' && i + 1 < s.size()) {
                char n = s[++i];
                if (n >= '0' && n <= '7') {
                    int oct = n - '0';
                    for (int k = 0; k < 2 && i + 1 < s.size() && s[i + 1] >= '0' && s[i + 1] <= '7'; ++k) {
                        oct = oct * 8 + (s[++i] - '0');
                    }
                    if (oct >= 32 && oct < 127) out.push_back(static_cast<char>(oct));
                } else if (n == 'n' || n == 'r' || n == 't') {
                    out.push_back(' ');
                } else {
                    out.push_back(n);
                }
            } else if (static_cast<unsigned char>(s[i]) >= 32 && static_cast<unsigned char>(s[i]) < 127) {
                out.push_back(s[i]);
            }
        }
        return out;
    }

    static std::string decode_pdf_hex_string(std::string_view hex) {
        std::vector<uint8_t> bytes;
        int hi = -1;
        auto hval = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
            if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
            return -1;
        };
        for (char c : hex) {
            int v = hval(c);
            if (v < 0) continue;
            if (hi < 0) hi = v;
            else {
                bytes.push_back(static_cast<uint8_t>((hi << 4) | v));
                hi = -1;
            }
        }
        if (hi >= 0) bytes.push_back(static_cast<uint8_t>(hi << 4));

        std::string out;
        size_t start = 0;
        bool utf16be = (bytes.size() >= 2 && bytes[0] == 0xFE && bytes[1] == 0xFF);
        if (utf16be) {
            for (size_t i = 2; i + 1 < bytes.size(); i += 2) {
                uint16_t cp = static_cast<uint16_t>((bytes[i] << 8) | bytes[i + 1]);
                if (cp >= 32 && cp < 127) out.push_back(static_cast<char>(cp));
                else if (cp == '\n' || cp == '\r' || cp == '\t') out.push_back(' ');
            }
            return out;
        }
        for (size_t i = start; i < bytes.size(); ++i) {
            if (bytes[i] >= 32 && bytes[i] < 127) out.push_back(static_cast<char>(bytes[i]));
        }
        return out;
    }

    static std::string extract_xml_text_preserving_breaks(std::string_view xml,
                                                          const std::vector<std::string_view>& break_tokens) {
        std::string raw;
        raw.reserve(xml.size() / 3);
        bool in_tag = false;
        size_t tag_start = 0;

        for (size_t i = 0; i < xml.size(); ++i) {
            if (xml[i] == '<') {
                in_tag = true;
                tag_start = i;
            } else if (xml[i] == '>' && in_tag) {
                std::string_view tag = xml.substr(tag_start, i - tag_start + 1);
                for (auto bt : break_tokens) {
                    if (tag.rfind(bt, 0) == 0) {
                        raw.push_back('\n');
                        break;
                    }
                }
                in_tag = false;
            } else if (!in_tag) {
                raw.push_back(xml[i]);
            }
        }
        return decode_xml_entities(raw);
    }

    static std::string decode_xml_entities(std::string_view s) {
        std::string out;
        out.reserve(s.size());
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '&') {
                if (s.substr(i, 5) == "&amp;") { out.push_back('&'); i += 4; continue; }
                if (s.substr(i, 4) == "&lt;") { out.push_back('<'); i += 3; continue; }
                if (s.substr(i, 4) == "&gt;") { out.push_back('>'); i += 3; continue; }
                if (s.substr(i, 6) == "&quot;") { out.push_back('"'); i += 5; continue; }
                if (s.substr(i, 6) == "&apos;") { out.push_back('\''); i += 5; continue; }
            }
            out.push_back(s[i]);
        }
        return out;
    }

    static std::string strip_rtf(std::string_view rtf) {
        std::string out;
        for (size_t i = 0; i < rtf.size(); ++i) {
            char c = rtf[i];
            if (c == '\\') {
                ++i;
                while (i < rtf.size() && std::isalpha(static_cast<unsigned char>(rtf[i]))) ++i;
                while (i < rtf.size() && (std::isdigit(static_cast<unsigned char>(rtf[i])) || rtf[i] == '-')) ++i;
                if (i < rtf.size() && rtf[i] != ' ') --i;
                out.push_back(' ');
            } else if (c != '{' && c != '}') {
                out.push_back(c);
            }
        }
        return out;
    }

    static std::string extract_simple_tag(std::string_view src, std::string_view tag) {
        std::string open = "<" + std::string(tag);
        std::string close = "</" + std::string(tag) + ">";
        size_t s = src.find(open);
        if (s == std::string_view::npos) return "";
        size_t gt = src.find('>', s + open.size());
        if (gt == std::string_view::npos) return "";
        size_t e = src.find(close, gt + 1);
        if (e == std::string_view::npos) return "";
        return decode_xml_entities(src.substr(gt + 1, e - (gt + 1)));
    }

    static std::string extract_dc_tag(std::string_view src, std::string_view local_name) {
        std::string dc = extract_simple_tag(src, "dc:" + std::string(local_name));
        if (!dc.empty()) return dc;
        return extract_simple_tag(src, local_name);
    }
};

} // namespace mouse
