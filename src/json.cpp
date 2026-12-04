#include "json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace js {

/* ---------------- 生成 ---------------- */

std::string Value::numToString(double d) {
    if (std::isfinite(d) && d == std::floor(d) && std::fabs(d) < 1e15) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(d));
        return buf;
    }
    char buf[40];
    snprintf(buf, sizeof(buf), "%.17g", d);
    return buf;
}

static void escapeTo(std::string& out, const std::string& s) {
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);  // UTF-8 原样输出
                }
        }
    }
    out += '"';
}

void Value::dumpTo(std::string& out, int indent, int depth) const {
    const bool pretty = indent >= 0;
    const std::string pad = pretty ? std::string((depth + 1) * indent, ' ') : std::string();
    const std::string padEnd = pretty ? std::string(depth * indent, ' ') : std::string();

    switch (type_) {
        case Type::Null: out += "null"; break;
        case Type::Bool: out += bool_ ? "true" : "false"; break;
        case Type::Num: out += numToString(num_); break;
        case Type::Str: escapeTo(out, str_); break;
        case Type::Arr:
            if (arr_.empty()) {
                out += "[]";
                break;
            }
            out += '[';
            for (size_t i = 0; i < arr_.size(); ++i) {
                if (i) out += ',';
                if (pretty) {
                    out += '\n';
                    out += pad;
                }
                arr_[i].dumpTo(out, indent, depth + 1);
            }
            if (pretty) {
                out += '\n';
                out += padEnd;
            }
            out += ']';
            break;
        case Type::Obj:
            if (obj_.empty()) {
                out += "{}";
                break;
            }
            out += '{';
            for (size_t i = 0; i < obj_.size(); ++i) {
                if (i) out += ',';
                if (pretty) {
                    out += '\n';
                    out += pad;
                }
                escapeTo(out, obj_[i].first);
                out += pretty ? ": " : ":";
                obj_[i].second.dumpTo(out, indent, depth + 1);
            }
            if (pretty) {
                out += '\n';
                out += padEnd;
            }
            out += '}';
            break;
    }
}

std::string Value::dump(int indent) const {
    std::string out;
    out.reserve(256);
    dumpTo(out, indent, 0);
    return out;
}

/* ---------------- 解析 ---------------- */

namespace {

struct Parser {
    const std::string& s;
    size_t i = 0;
    std::string err;

    explicit Parser(const std::string& text) : s(text) {}

    void skipWs() {
        while (i < s.size()) {
            char c = s[i];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                ++i;
            } else if (c == '/' && i + 1 < s.size() && s[i + 1] == '/') {
                // 容忍 // 行注释：有些分享链接里的 JSON 带注释
                while (i < s.size() && s[i] != '\n') ++i;
            } else {
                break;
            }
        }
    }

    bool fail(const std::string& msg) {
        if (err.empty()) err = msg + "（位置 " + std::to_string(i) + "）";
        return false;
    }

    bool parseValue(Value& out) {
        skipWs();
        if (i >= s.size()) return fail("内容为空或提前结束");
        char c = s[i];
        switch (c) {
            case '{': return parseObject(out);
            case '[': return parseArray(out);
            case '"': {
                std::string str;
                if (!parseString(str)) return false;
                out = Value(std::move(str));
                return true;
            }
            case 't':
                if (s.compare(i, 4, "true") == 0) {
                    i += 4;
                    out = Value(true);
                    return true;
                }
                return fail("非法字面量");
            case 'f':
                if (s.compare(i, 5, "false") == 0) {
                    i += 5;
                    out = Value(false);
                    return true;
                }
                return fail("非法字面量");
            case 'n':
                if (s.compare(i, 4, "null") == 0) {
                    i += 4;
                    out = Value();
                    return true;
                }
                return fail("非法字面量");
            default: return parseNumber(out);
        }
    }

    bool parseNumber(Value& out) {
        size_t start = i;
        if (i < s.size() && (s[i] == '-' || s[i] == '+')) ++i;
        bool digits = false;
        while (i < s.size() && isdigit(static_cast<unsigned char>(s[i]))) {
            ++i;
            digits = true;
        }
        if (i < s.size() && s[i] == '.') {
            ++i;
            while (i < s.size() && isdigit(static_cast<unsigned char>(s[i]))) {
                ++i;
                digits = true;
            }
        }
        if (digits && i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
            ++i;
            if (i < s.size() && (s[i] == '-' || s[i] == '+')) ++i;
            while (i < s.size() && isdigit(static_cast<unsigned char>(s[i]))) ++i;
        }
        if (!digits) return fail("不是合法的值");
        out = Value(strtod(s.substr(start, i - start).c_str(), nullptr));
        return true;
    }

    static void appendUtf8(std::string& out, unsigned int cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    bool parseHex4(unsigned int& cp) {
        if (i + 4 > s.size()) return fail("\\u 转义不完整");
        cp = 0;
        for (int k = 0; k < 4; ++k) {
            char c = s[i + k];
            cp <<= 4;
            if (c >= '0' && c <= '9') cp |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') cp |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') cp |= static_cast<unsigned>(c - 'A' + 10);
            else return fail("\\u 转义里有非十六进制字符");
        }
        i += 4;
        return true;
    }

    bool parseString(std::string& out) {
        if (s[i] != '"') return fail("字符串要以引号开头");
        ++i;
        out.clear();
        while (true) {
            if (i >= s.size()) return fail("字符串没有闭合");
            unsigned char c = static_cast<unsigned char>(s[i]);
            if (c == '"') {
                ++i;
                return true;
            }
            if (c == '\\') {
                ++i;
                if (i >= s.size()) return fail("转义不完整");
                char e = s[i++];
                switch (e) {
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case '/': out += '/'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'u': {
                        unsigned int cp = 0;
                        if (!parseHex4(cp)) return false;
                        // 代理对
                        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < s.size() && s[i] == '\\' &&
                            s[i + 1] == 'u') {
                            size_t save = i;
                            i += 2;
                            unsigned int lo = 0;
                            if (parseHex4(lo) && lo >= 0xDC00 && lo <= 0xDFFF) {
                                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                            } else {
                                i = save;  // 不是合法低位，按原样处理高位
                            }
                        }
                        appendUtf8(out, cp);
                        break;
                    }
                    default: return fail("不认识的转义字符");
                }
                continue;
            }
            out += static_cast<char>(c);
            ++i;
        }
    }

    bool parseArray(Value& out) {
        ++i;  // [
        out = Value::array();
        skipWs();
        if (i < s.size() && s[i] == ']') {
            ++i;
            return true;
        }
        while (true) {
            Value v;
            if (!parseValue(v)) return false;
            out.arr().push_back(std::move(v));
            skipWs();
            if (i >= s.size()) return fail("数组没有闭合");
            if (s[i] == ',') {
                ++i;
                skipWs();
                // 容忍末尾逗号
                if (i < s.size() && s[i] == ']') {
                    ++i;
                    return true;
                }
                continue;
            }
            if (s[i] == ']') {
                ++i;
                return true;
            }
            return fail("数组里缺少逗号");
        }
    }

    bool parseObject(Value& out) {
        ++i;  // {
        out = Value::object();
        skipWs();
        if (i < s.size() && s[i] == '}') {
            ++i;
            return true;
        }
        while (true) {
            skipWs();
            if (i >= s.size() || s[i] != '"') return fail("对象的键要是字符串");
            std::string key;
            if (!parseString(key)) return false;
            skipWs();
            if (i >= s.size() || s[i] != ':') return fail("键后面缺少冒号");
            ++i;
            Value v;
            if (!parseValue(v)) return false;
            out.set(key, std::move(v));
            skipWs();
            if (i >= s.size()) return fail("对象没有闭合");
            if (s[i] == ',') {
                ++i;
                skipWs();
                if (i < s.size() && s[i] == '}') {
                    ++i;
                    return true;
                }
                continue;
            }
            if (s[i] == '}') {
                ++i;
                return true;
            }
            return fail("对象里缺少逗号");
        }
    }
};

}  // namespace

bool parse(const std::string& text, Value& out, std::string& err) {
    Parser p(text);
    // 跳过 UTF-8 BOM
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) {
        p.i = 3;
    }
    if (!p.parseValue(out)) {
        err = p.err;
        return false;
    }
    p.skipWs();
    if (p.i != text.size()) {
        err = "结尾有多余内容（位置 " + std::to_string(p.i) + "）";
        return false;
    }
    return true;
}

}  // namespace js
