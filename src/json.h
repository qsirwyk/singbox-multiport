// 极简 JSON：解析 + 生成，对象保持插入顺序（生成的配置给人看，键序别乱）
#pragma once
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace js {

class Value;
using Array = std::vector<Value>;
using Member = std::pair<std::string, Value>;
using Object = std::vector<Member>;  // 有序，键少，线性查找足够

class Value {
public:
    enum class Type { Null, Bool, Num, Str, Arr, Obj };

    Value() : type_(Type::Null) {}
    Value(std::nullptr_t) : type_(Type::Null) {}
    Value(bool b) : type_(Type::Bool), bool_(b) {}
    Value(double d) : type_(Type::Num), num_(d) {}
    Value(int i) : type_(Type::Num), num_(static_cast<double>(i)) {}
    Value(const char* s) : type_(Type::Str), str_(s ? s : "") {}
    Value(std::string s) : type_(Type::Str), str_(std::move(s)) {}

    static Value array() {
        Value v;
        v.type_ = Type::Arr;
        return v;
    }
    static Value object() {
        Value v;
        v.type_ = Type::Obj;
        return v;
    }

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isBool() const { return type_ == Type::Bool; }
    bool isNum() const { return type_ == Type::Num; }
    bool isStr() const { return type_ == Type::Str; }
    bool isArr() const { return type_ == Type::Arr; }
    bool isObj() const { return type_ == Type::Obj; }

    bool asBool(bool def = false) const { return type_ == Type::Bool ? bool_ : def; }
    double asNum(double def = 0) const { return type_ == Type::Num ? num_ : def; }
    int asInt(int def = 0) const { return type_ == Type::Num ? static_cast<int>(num_) : def; }
    const std::string& asStr() const { return str_; }

    const Array& arr() const { return arr_; }
    Array& arr() { return arr_; }
    const Object& obj() const { return obj_; }
    Object& obj() { return obj_; }

    void push(Value v) {
        type_ = Type::Arr;
        arr_.push_back(std::move(v));
    }
    /** 对象里设置键；已存在则覆盖，不存在则追加（保持顺序） */
    void set(const std::string& key, Value v) {
        type_ = Type::Obj;
        for (auto& m : obj_) {
            if (m.first == key) {
                m.second = std::move(v);
                return;
            }
        }
        obj_.emplace_back(key, std::move(v));
    }
    const Value* find(const std::string& key) const {
        if (type_ != Type::Obj) return nullptr;
        for (const auto& m : obj_)
            if (m.first == key) return &m.second;
        return nullptr;
    }
    bool has(const std::string& key) const { return find(key) != nullptr; }

    // 带默认值的便捷取值
    std::string str(const std::string& key, const std::string& def = "") const {
        const Value* v = find(key);
        if (!v) return def;
        if (v->isStr()) return v->asStr();
        if (v->isNum()) return numToString(v->num_);
        if (v->isBool()) return v->bool_ ? "true" : "false";
        return def;
    }
    int integer(const std::string& key, int def = 0) const {
        const Value* v = find(key);
        if (!v) return def;
        if (v->isNum()) return static_cast<int>(v->num_);
        if (v->isStr()) {
            try {
                return std::stoi(v->asStr());
            } catch (...) {
                return def;
            }
        }
        return def;
    }
    double number(const std::string& key, double def = 0) const {
        const Value* v = find(key);
        if (!v) return def;
        if (v->isNum()) return v->num_;
        if (v->isStr()) {
            try {
                return std::stod(v->asStr());
            } catch (...) {
                return def;
            }
        }
        return def;
    }
    bool boolean(const std::string& key, bool def = false) const {
        const Value* v = find(key);
        if (!v) return def;
        if (v->isBool()) return v->asBool();
        if (v->isNum()) return v->num_ != 0;
        if (v->isStr()) {
            const std::string& s = v->asStr();
            return s == "true" || s == "1" || s == "yes";
        }
        return def;
    }

    std::string dump(int indent = -1) const;

    static std::string numToString(double d);

private:
    Type type_;
    bool bool_ = false;
    double num_ = 0;
    std::string str_;
    Array arr_;
    Object obj_;

    void dumpTo(std::string& out, int indent, int depth) const;
};

/** 解析失败返回 false，err 写明原因 */
bool parse(const std::string& text, Value& out, std::string& err);

}  // namespace js
