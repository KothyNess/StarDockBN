#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace star {

// Minimal, zero-exception, order-preserving UTF-8 JSON DOM for Battle.net.config.
struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type = Type::Null;
    bool bval = false;
    std::string sval; // String value (decoded) or exact raw number token
    std::vector<Json> arr;
    std::vector<std::pair<std::string, Json>> obj;

    static Json makeNull() { return Json{}; }
    static Json makeBool(bool b) {
        Json j;
        j.type = Type::Bool;
        j.bval = b;
        return j;
    }
    static Json makeString(std::string s) {
        Json j;
        j.type = Type::String;
        j.sval = std::move(s);
        return j;
    }
    static Json makeObject() {
        Json j;
        j.type = Type::Object;
        return j;
    }

    bool isObject() const { return type == Type::Object; }
    bool isArray() const { return type == Type::Array; }
    bool isString() const { return type == Type::String; }
    bool isBool() const { return type == Type::Bool; }

    Json *find(std::string_view key) {
        if (type != Type::Object) {
            return nullptr;
        }
        for (auto &kv : obj) {
            if (kv.first == key) {
                return &kv.second;
            }
        }
        return nullptr;
    }

    const Json *find(std::string_view key) const {
        if (type != Type::Object) {
            return nullptr;
        }
        for (const auto &kv : obj) {
            if (kv.first == key) {
                return &kv.second;
            }
        }
        return nullptr;
    }

    Json &ensureObject(std::string_view key) {
        if (type != Type::Object) {
            type = Type::Object;
            obj.clear();
        }
        if (auto *p = find(key)) {
            if (!p->isObject()) {
                *p = makeObject();
            }
            return *p;
        }
        obj.emplace_back(std::string(key), makeObject());
        return obj.back().second;
    }

    void set(std::string_view key, Json val) {
        if (type != Type::Object) {
            type = Type::Object;
            obj.clear();
        }
        if (auto *p = find(key)) {
            *p = std::move(val);
            return;
        }
        obj.emplace_back(std::string(key), std::move(val));
    }

    void erase(std::string_view key) {
        if (type != Type::Object) {
            return;
        }
        for (auto it = obj.begin(); it != obj.end(); ++it) {
            if (it->first == key) {
                obj.erase(it);
                return;
            }
        }
    }

    static bool parse(std::string_view text, Json &out) {
        Parser p{text, 0, 0, 0};
        if (text.size() >= 3 && text.substr(0, 3) == "\xef\xbb\xbf") {
            p.i = 3;
        }
        Json tmp;
        if (!p.parseValue(tmp, 0)) {
            return false;
        }
        p.ws();
        if (p.i != p.s.size()) {
            return false;
        }
        out = std::move(tmp);
        return true;
    }

    std::string dump(int indentStep = 4) const {
        std::string out;
        dumpImpl(out, 0, indentStep);
        if (indentStep > 0) {
            out += "\n";
        }
        return out;
    }

  private:
    static void appendUtf8(std::string &out, uint32_t cp) {
        if (cp <= 0x7f) {
            out.push_back((char)cp);
        } else if (cp <= 0x7ff) {
            out.push_back((char)(0xc0 | (cp >> 6)));
            out.push_back((char)(0x80 | (cp & 0x3f)));
        } else if (cp <= 0xffff) {
            out.push_back((char)(0xe0 | (cp >> 12)));
            out.push_back((char)(0x80 | ((cp >> 6) & 0x3f)));
            out.push_back((char)(0x80 | (cp & 0x3f)));
        } else if (cp <= 0x10ffff) {
            out.push_back((char)(0xf0 | (cp >> 18)));
            out.push_back((char)(0x80 | ((cp >> 12) & 0x3f)));
            out.push_back((char)(0x80 | ((cp >> 6) & 0x3f)));
            out.push_back((char)(0x80 | (cp & 0x3f)));
        }
    }

    static void dumpString(std::string &out, std::string_view sv) {
        out.push_back('"');
        for (unsigned char c : sv) {
            switch (c) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\b':
                out += "\\b";
                break;
            case '\f':
                out += "\\f";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                if (c < 0x20) {
                    static const char hex[] = "0123456789abcdef";
                    out += "\\u00";
                    out.push_back(hex[c >> 4]);
                    out.push_back(hex[c & 0xf]);
                } else {
                    out.push_back((char)c);
                }
                break;
            }
        }
        out.push_back('"');
    }

    void dumpImpl(std::string &out, int depth, int step) const {
        auto pad = [&](int d) {
            if (step > 0) {
                out.append((size_t)(d * step), ' ');
            }
        };
        switch (type) {
        case Type::Null:
            out += "null";
            break;
        case Type::Bool:
            out += bval ? "true" : "false";
            break;
        case Type::Number:
            out += sval.empty() ? "0" : sval;
            break;
        case Type::String:
            dumpString(out, sval);
            break;
        case Type::Array:
            if (arr.empty()) {
                out += "[]";
                break;
            }
            out.push_back('[');
            if (step > 0) {
                out.push_back('\n');
            }
            for (size_t i = 0; i < arr.size(); ++i) {
                pad(depth + 1);
                arr[i].dumpImpl(out, depth + 1, step);
                if (i + 1 < arr.size()) {
                    out.push_back(',');
                }
                if (step > 0) {
                    out.push_back('\n');
                }
            }
            pad(depth);
            out.push_back(']');
            break;
        case Type::Object:
            if (obj.empty()) {
                out += "{}";
                break;
            }
            out.push_back('{');
            if (step > 0) {
                out.push_back('\n');
            }
            for (size_t i = 0; i < obj.size(); ++i) {
                pad(depth + 1);
                dumpString(out, obj[i].first);
                out += step > 0 ? ": " : ":";
                obj[i].second.dumpImpl(out, depth + 1, step);
                if (i + 1 < obj.size()) {
                    out.push_back(',');
                }
                if (step > 0) {
                    out.push_back('\n');
                }
            }
            pad(depth);
            out.push_back('}');
            break;
        }
    }

    struct Parser {
        static constexpr size_t MAX_NODES = 65536;
        static constexpr size_t MAX_OBJECT_KEYS = 4096;
        static constexpr size_t MAX_STRING_BYTES = 8 * 1024 * 1024;

        std::string_view s;
        size_t i = 0;
        size_t nodeCount = 0;
        size_t stringBytes = 0;

        void ws() {
            while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) {
                ++i;
            }
        }
        bool eat(char c) {
            if (i < s.size() && s[i] == c) {
                ++i;
                return true;
            }
            return false;
        }
        bool hex4(uint32_t &v) {
            if (i + 4 > s.size()) {
                return false;
            }
            v = 0;
            for (int k = 0; k < 4; ++k) {
                char c = s[i++];
                v <<= 4;
                if (c >= '0' && c <= '9') {
                    v |= (uint32_t)(c - '0');
                } else if (c >= 'a' && c <= 'f') {
                    v |= (uint32_t)(c - 'a' + 10);
                } else if (c >= 'A' && c <= 'F') {
                    v |= (uint32_t)(c - 'A' + 10);
                } else {
                    return false;
                }
            }
            return true;
        }
        bool parseString(std::string &out) {
            if (!eat('"')) {
                return false;
            }
            out.clear();
            while (i < s.size()) {
                unsigned char c = (unsigned char)s[i++];
                if (c == '"') {
                    return true;
                }
                if (c < 0x20) {
                    return false;
                }
                if (c == '\\') {
                    if (i >= s.size()) {
                        return false;
                    }
                    char e = s[i++];
                    switch (e) {
                    case '"':
                    case '\\':
                    case '/':
                        out.push_back(e);
                        break;
                    case 'b':
                        out.push_back('\b');
                        break;
                    case 'f':
                        out.push_back('\f');
                        break;
                    case 'n':
                        out.push_back('\n');
                        break;
                    case 'r':
                        out.push_back('\r');
                        break;
                    case 't':
                        out.push_back('\t');
                        break;
                    case 'u': {
                        uint32_t cp = 0;
                        if (!hex4(cp)) {
                            return false;
                        }
                        if (cp >= 0xdc00 && cp <= 0xdfff) {
                            return false;
                        }
                        if (cp >= 0xd800 && cp <= 0xdbff) {
                            if (i + 2 > s.size() || s[i] != '\\' || s[i + 1] != 'u') {
                                return false;
                            }
                            i += 2;
                            uint32_t lo = 0;
                            if (!hex4(lo) || lo < 0xdc00 || lo > 0xdfff) {
                                return false;
                            }
                            cp = 0x10000 + (((cp - 0xd800) << 10) | (lo - 0xdc00));
                        }
                        appendUtf8(out, cp);
                        break;
                    }
                    default:
                        return false;
                    }
                } else {
                    if (c < 0x80) {
                        out.push_back((char)c);
                    } else {
                        int extra = 0;
                        uint32_t cp = 0;
                        uint32_t minCp = 0;
                        if ((c & 0xe0) == 0xc0) {
                            extra = 1;
                            cp = c & 0x1f;
                            minCp = 0x80;
                        } else if ((c & 0xf0) == 0xe0) {
                            extra = 2;
                            cp = c & 0x0f;
                            minCp = 0x800;
                        } else if ((c & 0xf8) == 0xf0) {
                            extra = 3;
                            cp = c & 0x07;
                            minCp = 0x10000;
                        } else {
                            return false;
                        }
                        if (i + (size_t)extra > s.size()) {
                            return false;
                        }
                        out.push_back((char)c);
                        for (int k = 0; k < extra; ++k) {
                            unsigned char cont = (unsigned char)s[i++];
                            if ((cont & 0xc0) != 0x80) {
                                return false;
                            }
                            cp = (cp << 6) | (cont & 0x3f);
                            out.push_back((char)cont);
                        }
                        if (cp < minCp || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) {
                            return false;
                        }
                    }
                }
                if (stringBytes + out.size() > MAX_STRING_BYTES) {
                    return false;
                }
            }
            return false;
        }
        bool parseNumber(std::string &out) {
            size_t start = i;
            eat('-');
            if (!eat('0')) {
                if (i >= s.size() || s[i] < '1' || s[i] > '9') {
                    return false;
                }
                while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
                    ++i;
                }
            }
            if (eat('.')) {
                if (i >= s.size() || s[i] < '0' || s[i] > '9') {
                    return false;
                }
                while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
                    ++i;
                }
            }
            if (eat('e') || eat('E')) {
                if (!eat('-')) {
                    eat('+');
                }
                if (i >= s.size() || s[i] < '0' || s[i] > '9') {
                    return false;
                }
                while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
                    ++i;
                }
            }
            out.assign(s.substr(start, i - start));
            return true;
        }
        bool parseValue(Json &v, int depth) {
            if (depth > 64 || ++nodeCount > MAX_NODES) {
                return false;
            }
            ws();
            if (i >= s.size()) {
                return false;
            }
            char c = s[i];
            if (c == '{') {
                ++i;
                v = Json::makeObject();
                ws();
                if (eat('}')) {
                    return true;
                }
                std::unordered_map<std::string, size_t> keyIndex;
                for (;;) {
                    ws();
                    std::string key;
                    if (!parseString(key)) {
                        return false;
                    }
                    stringBytes += key.size();
                    if (stringBytes > MAX_STRING_BYTES) {
                        return false;
                    }
                    ws();
                    if (!eat(':')) {
                        return false;
                    }
                    Json child;
                    if (!parseValue(child, depth + 1)) {
                        return false;
                    }
                    auto it = keyIndex.find(key);
                    if (it != keyIndex.end()) {
                        v.obj[it->second].second = std::move(child);
                    } else {
                        if (v.obj.size() >= MAX_OBJECT_KEYS) {
                            return false;
                        }
                        keyIndex.emplace(key, v.obj.size());
                        v.obj.emplace_back(std::move(key), std::move(child));
                    }
                    ws();
                    if (eat('}')) {
                        return true;
                    }
                    if (!eat(',')) {
                        return false;
                    }
                }
            }
            if (c == '[') {
                ++i;
                v = Json{};
                v.type = Type::Array;
                ws();
                if (eat(']')) {
                    return true;
                }
                for (;;) {
                    Json child;
                    if (!parseValue(child, depth + 1)) {
                        return false;
                    }
                    v.arr.push_back(std::move(child));
                    ws();
                    if (eat(']')) {
                        return true;
                    }
                    if (!eat(',')) {
                        return false;
                    }
                }
            }
            if (c == '"') {
                v = Json{};
                v.type = Type::String;
                if (!parseString(v.sval)) {
                    return false;
                }
                stringBytes += v.sval.size();
                return stringBytes <= MAX_STRING_BYTES;
            }
            if (s.substr(i, 4) == "true") {
                i += 4;
                v = Json::makeBool(true);
                return true;
            }
            if (s.substr(i, 5) == "false") {
                i += 5;
                v = Json::makeBool(false);
                return true;
            }
            if (s.substr(i, 4) == "null") {
                i += 4;
                v = Json::makeNull();
                return true;
            }
            v = Json{};
            v.type = Type::Number;
            return parseNumber(v.sval);
        }
    };
};

} // namespace star
