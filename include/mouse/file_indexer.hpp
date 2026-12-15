#pragma once

#include "mouse/crawler.hpp"
#include "mouse/tokenizer.hpp"
#include "mouse/types.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace mouse {

class FileIndexer {
public:
    // Native zero-dependency PDF text & title extractor (scans PDF BT..ET Tj / TJ operators)
    static std::pair<std::string, std::string> extract_pdf_bytes(std::string_view pdf_raw,
                                                                 std::string_view fallback_title = "PDF Document") {
        std::string title;
        size_t tpos = pdf_raw.find("/Title");
        if (tpos != std::string_view::npos && tpos + 8 < pdf_raw.size()) {
            size_t lp = pdf_raw.find('(', tpos);
            size_t rp = (lp != std::string_view::npos) ? pdf_raw.find(')', lp + 1) : std::string_view::npos;
            if (lp != std::string_view::npos && rp != std::string_view::npos && rp - lp <= 200) {
                title = unescape_pdf_string(pdf_raw.substr(lp + 1, rp - lp - 1));
            }
        }

        std::string text;
        text.reserve(std::min<size_t>(pdf_raw.size() / 4, 65536));

        size_t pos = 0;
        while ((pos = pdf_raw.find("BT", pos)) != std::string_view::npos) {
            if (pos > 0 && std::isalnum(static_cast<unsigned char>(pdf_raw[pos - 1]))) {
                ++pos;
                continue;
            }
            size_t et = pdf_raw.find("ET", pos + 2);
            if (et == std::string_view::npos) break;
            std::string_view blk = pdf_raw.substr(pos + 2, et - (pos + 2));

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
                }
            }
            pos = et + 2;
            if (text.size() > 128 * 1024) break;
        }

        if (title.empty()) title = std::string(fallback_title);
        return {title, text};
    }

    // Recursively crawl and index a local folder (Windows F:\... or Linux /path/...)
    static std::vector<Document> crawl_local_directory(const std::string& root_dir, size_t max_files = 200) {
        std::vector<Document> out;
        std::error_code ec;
        std::filesystem::path root_path(root_dir);
        if (!std::filesystem::exists(root_path, ec) || !std::filesystem::is_directory(root_path, ec)) {
            return out;
        }

        static const std::unordered_set<std::string> ignored_dirs = {
            ".git", "node_modules", "build", "data", "target", ".cache", ".venv", "__pycache__", "dist", "out"
        };
        static const std::unordered_set<std::string> text_exts = {
            "txt", "md", "markdown", "html", "htm", "cpp", "hpp", "cc", "c", "h",
            "py", "rs", "js", "ts", "json", "xml", "rss", "csv", "yaml", "yml", "pdf"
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
            if (ec || fsize == 0 || fsize > 2 * 1024 * 1024) continue;

            std::string ext = p.extension().generic_string();
            if (!ext.empty() && ext[0] == '.') ext.erase(0, 1);
            std::transform(ext.begin(), ext.end(), ext.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (!text_exts.count(ext)) continue;

            std::ifstream ifs(p, std::ios::binary);
            if (!ifs) continue;
            std::ostringstream ss;
            ss << ifs.rdbuf();
            std::string raw = ss.str();

            Document d;
            std::string abs_generic = std::filesystem::absolute(p, ec).generic_string();
            if (!abs_generic.empty() && abs_generic[0] != '/') {
                d.url = "file:///" + abs_generic; // Windows drive path e.g. file:///F:/docs/a.md
            } else {
                d.url = "file://" + abs_generic;
            }
            d.host = "local-files";
            d.filetype = (ext == "htm") ? "html" : ext;
            d.importance = 1.4f;
            d.change_rate = 0.25f;

            if (ext == "pdf") {
                auto [ptitle, ptext] = extract_pdf_bytes(raw, fname);
                d.title = ptitle;
                d.body = ptext;
            } else if (ext == "html" || ext == "htm") {
                auto parsed = WebExtractor::parse_html(raw, d.url);
                d.title = parsed.title.empty() ? fname : parsed.title;
                d.body = parsed.clean_text;
            } else {
                d.title = fname;
                // Extract # Markdown H1 heading if present
                if (ext == "md" || ext == "markdown") {
                    std::istringstream ls(raw);
                    std::string line;
                    while (std::getline(ls, line)) {
                        if (line.rfind("# ", 0) == 0 && line.size() > 2) {
                            d.title = line.substr(2);
                            if (!d.title.empty() && d.title.back() == '\r') d.title.pop_back();
                            break;
                        }
                    }
                }
                d.body = std::move(raw);
            }

            if (!d.body.empty()) {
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
    static std::string unescape_pdf_string(std::string_view s) {
        std::string out;
        out.reserve(s.size());
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '\\' && i + 1 < s.size()) {
                char n = s[++i];
                if (n == 'n' || n == 'r' || n == 't') out.push_back(' ');
                else out.push_back(n);
            } else if (static_cast<unsigned char>(s[i]) >= 32 && static_cast<unsigned char>(s[i]) < 127) {
                out.push_back(s[i]);
            }
        }
        return out;
    }

    static std::string extract_simple_tag(std::string_view src, std::string_view tag) {
        std::string open = "<" + std::string(tag);
        std::string close = "</" + std::string(tag) + ">";
        size_t p = src.find(open);
        if (p == std::string_view::npos) return "";
        size_t gt = src.find('>', p);
        if (gt == std::string_view::npos) return "";
        size_t e = src.find(close, gt + 1);
        if (e == std::string_view::npos) return "";
        return std::string(src.substr(gt + 1, e - gt - 1));
    }

    static std::string extract_dc_tag(std::string_view src, std::string_view local_name) {
        std::string v = extract_simple_tag(src, "dc:" + std::string(local_name));
        if (v.empty()) v = extract_simple_tag(src, local_name);
        return v;
    }
};

} // namespace mouse
