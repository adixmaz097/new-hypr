#pragma once

#include <charconv>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace mouse::json {

struct Value;
using Array = std::vector<Value>;
using Object = std::map<std::string, Value>;

struct Value {
    using Variant = std::variant<std::nullptr_t, bool, double, int64_t, std::string, Array, Object>;
    Variant data = nullptr;

    Value() = default;
    Value(std::nullptr_t) : data(nullptr) {}
    Value(bool b) : data(b) {}
    Value(int v) : data(static_cast<int64_t>(v)) {}
    Value(uint32_t v) : data(static_cast<int64_t>(v)) {}
    Value(uint64_t v) : data(static_cast<int64_t>(v)) {}
    Value(int64_t v) : data(v) {}
    Value(float v) : data(static_cast<double>(v)) {}
    Value(double v) : data(v) {}
    Value(const char* s) : data(std::string(s)) {}
    Value(std::string s) : data(std::move(s)) {}
    Value(std::string_view sv) : data(std::string(sv)) {}
    Value(Array a) : data(std::move(a)) {}
    Value(Object o) : data(std::move(o)) {}

    bool is_null() const { return std::holds_alternative<std::nullptr_t>(data); }
    bool is_bool() const { return std::holds_alternative<bool>(data); }
    bool is_number() const {
        return std::holds_alternative<double>(data) || std::holds_alternative<int64_t>(data);
    }
    bool is_string() const { return std::holds_alternative<std::string>(data); }
    bool is_array() const { return std::holds_alternative<Array>(data); }
    bool is_object() const { return std::holds_alternative<Object>(data); }

    bool as_bool(bool fallback = false) const {
        if (auto* p = std::get_if<bool>(&data)) return *p;
        return fallback;
    }

    double as_double(double fallback = 0.0) const {
        if (auto* p = std::get_if<double>(&data)) return *p;
        if (auto* i = std::get_if<int64_t>(&data)) return static_cast<double>(*i);
        return fallback;
    }

    int64_t as_int(int64_t fallback = 0) const {
        if (auto* i = std::get_if<int64_t>(&data)) return *i;
        if (auto* d = std::get_if<double>(&data)) return static_cast<int64_t>(*d);
        return fallback;
    }

    std::string as_string(std::string fallback = "") const {
        if (auto* s = std::get_if<std::string>(&data)) return *s;
        return fallback;
    }

    const Array& as_array() const {
        static const Array empty;
        if (auto* a = std::get_if<Array>(&data)) return *a;
        return empty;
    }

    const Object& as_object() const {
        static const Object empty;
        if (auto* o = std::get_if<Object>(&data)) return *o;
        return empty;
    }

    Value& operator[](const std::string& key) {
        if (!is_object()) data = Object{};
        return std::get<Object>(data)[key];
    }

    const Value& get(const std::string& key) const {
        static const Value null_val{};
        if (auto* o = std::get_if<Object>(&data)) {
            auto it = o->find(key);
            if (it != o->end()) return it->second;
        }
        return null_val;
    }

    bool contains(const std::string& key) const {
        if (auto* o = std::get_if<Object>(&data)) {
            return o->find(key) != o->end();
        }
        return false;
    }
};

inline void escape_string(std::ostringstream& os, std::string_view sv) {
    os << '"';
    for (unsigned char c : sv) {
        switch (c) {
            case '"':  os << "\\\""; break;
            case '\\': os << "\\\\"; break;
            case '\b': os << "\\b"; break;
            case '\f': os << "\\f"; break;
            case '\n': os << "\\n"; break;
            case '\r': os << "\\r"; break;
            case '\t': os << "\\t"; break;
            default:
                if (c < 0x20) {
                    os << "\\u" << std::hex << std::setw(4) << std::setfill('0')
                       << static_cast<int>(c) << std::dec;
                } else {
                    os << static_cast<char>(c);
                }
        }
    }
    os << '"';
}

inline void serialize_to(std::ostringstream& os, const Value& v) {
    if (v.is_null()) {
        os << "null";
    } else if (auto* b = std::get_if<bool>(&v.data)) {
        os << (*b ? "true" : "false");
    } else if (auto* i = std::get_if<int64_t>(&v.data)) {
        os << *i;
    } else if (auto* d = std::get_if<double>(&v.data)) {
        if (std::isnan(*d) || std::isinf(*d)) {
            os << "0.0";
        } else {
            os << std::setprecision(6) << *d;
        }
    } else if (auto* s = std::get_if<std::string>(&v.data)) {
        escape_string(os, *s);
    } else if (auto* a = std::get_if<Array>(&v.data)) {
        os << '[';
        for (size_t idx = 0; idx < a->size(); ++idx) {
            if (idx > 0) os << ',';
            serialize_to(os, (*a)[idx]);
        }
        os << ']';
    } else if (auto* o = std::get_if<Object>(&v.data)) {
        os << '{';
        bool first = true;
        for (const auto& [k, val] : *o) {
            if (!first) os << ',';
            first = false;
            escape_string(os, k);
            os << ':';
            serialize_to(os, val);
        }
        os << '}';
    }
}

inline std::string dumps(const Value& v) {
    std::ostringstream os;
    serialize_to(os, v);
    return os.str();
}

class Parser {
public:
    explicit Parser(std::string_view src) : src_(src), pos_(0) {}

    Value parse() {
        skip_ws();
        if (pos_ >= src_.size()) return Value{};
        return parse_value();
    }

private:
    std::string_view src_;
    size_t pos_;

    void skip_ws() {
        while (pos_ < src_.size()) {
            char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') ++pos_;
            else break;
        }
    }

    char peek() const { return pos_ < src_.size() ? src_[pos_] : '\0'; }
    char get() { return pos_ < src_.size() ? src_[pos_++] : '\0'; }

    Value parse_value() {
        skip_ws();
        char c = peek();
        if (c == '{') return parse_object();
        if (c == '[') return parse_array();
        if (c == '"') return Value(parse_string());
        if (c == 't') { match("true"); return Value(true); }
        if (c == 'f') { match("false"); return Value(false); }
        if (c == 'n') { match("null"); return Value(nullptr); }
        return parse_number();
    }

    void match(std::string_view kw) {
        if (src_.substr(pos_, kw.size()) != kw) {
            throw std::runtime_error("Invalid JSON literal");
        }
        pos_ += kw.size();
    }

    std::string parse_string() {
        if (get() != '"') throw std::runtime_error("Expected '\"'");
        std::string out;
        while (pos_ < src_.size()) {
            char c = get();
            if (c == '"') return out;
            if (c == '\\') {
                char e = get();
                switch (e) {
                    case '"':  out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/'); break;
                    case 'b':  out.push_back('\b'); break;
                    case 'f':  out.push_back('\f'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    case 'u': {
                        if (pos_ + 4 <= src_.size()) {
                            unsigned int code = 0;
                            for (int k = 0; k < 4; ++k) {
                                char hc = src_[pos_++];
                                code <<= 4;
                                if (hc >= '0' && hc <= '9') code |= (hc - '0');
                                else if (hc >= 'a' && hc <= 'f') code |= (hc - 'a' + 10);
                                else if (hc >= 'A' && hc <= 'F') code |= (hc - 'A' + 10);
                            }
                            if (code < 0x80) {
                                out.push_back(static_cast<char>(code));
                            } else if (code < 0x800) {
                                out.push_back(static_cast<char>(0xC0 | (code >> 6)));
                                out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
                            } else {
                                out.push_back(static_cast<char>(0xE0 | (code >> 12)));
                                out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
                                out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
                            }
                        }
                        break;
                    }
                    default: out.push_back(e); break;
                }
            } else {
                out.push_back(c);
            }
        }
        throw std::runtime_error("Unterminated JSON string");
    }

    Value parse_number() {
        size_t start = pos_;
        bool is_float = false;
        if (peek() == '-') ++pos_;
        while (pos_ < src_.size()) {
            char c = src_[pos_];
            if (c >= '0' && c <= '9') {
                ++pos_;
            } else if (c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-') {
                is_float = true;
                ++pos_;
            } else {
                break;
            }
        }
        std::string num_str(src_.substr(start, pos_ - start));
        if (num_str.empty()) throw std::runtime_error("Invalid JSON number");
        if (is_float) return Value(std::stod(num_str));
        return Value(static_cast<int64_t>(std::stoll(num_str)));
    }

    Value parse_array() {
        get(); // '['
        Array arr;
        skip_ws();
        if (peek() == ']') { get(); return Value(std::move(arr)); }
        while (pos_ < src_.size()) {
            arr.push_back(parse_value());
            skip_ws();
            if (peek() == ',') { get(); continue; }
            if (peek() == ']') { get(); return Value(std::move(arr)); }
            throw std::runtime_error("Expected ',' or ']' in JSON array");
        }
        throw std::runtime_error("Unterminated JSON array");
    }

    Value parse_object() {
        get(); // '{'
        Object obj;
        skip_ws();
        if (peek() == '}') { get(); return Value(std::move(obj)); }
        while (pos_ < src_.size()) {
            skip_ws();
            std::string key = parse_string();
            skip_ws();
            if (get() != ':') throw std::runtime_error("Expected ':' in JSON object");
            obj[std::move(key)] = parse_value();
            skip_ws();
            if (peek() == ',') { get(); continue; }
            if (peek() == '}') { get(); return Value(std::move(obj)); }
            throw std::runtime_error("Expected ',' or '}' in JSON object");
        }
        throw std::runtime_error("Unterminated JSON object");
    }
};

inline Value parse(std::string_view src) {
    Parser p(src);
    return p.parse();
}

} // namespace mouse::json
