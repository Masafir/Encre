#pragma once
// JSON minimal : projet embarqué dans le PDF, bibliothèque de signatures, réglages.
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace encre::json {

struct Value {
    enum class T { Null, Bool, Num, Str, Arr, Obj } t = T::Null;
    bool b = false;
    double n = 0;
    std::string s; // UTF-8
    std::vector<Value> arr;
    std::vector<std::pair<std::string, Value>> obj;

    static Value Num(double v) {
        Value x;
        x.t = T::Num;
        x.n = v;
        return x;
    }
    static Value Str(std::string v) {
        Value x;
        x.t = T::Str;
        x.s = std::move(v);
        return x;
    }
    static Value Bool(bool v) {
        Value x;
        x.t = T::Bool;
        x.b = v;
        return x;
    }
    static Value Arr() {
        Value x;
        x.t = T::Arr;
        return x;
    }
    static Value Obj() {
        Value x;
        x.t = T::Obj;
        return x;
    }
    Value& Add(std::string key, Value v) {
        obj.emplace_back(std::move(key), std::move(v));
        return obj.back().second;
    }
    const Value* Get(std::string_view key) const {
        for (const auto& [k, v] : obj)
            if (k == key)
                return &v;
        return nullptr;
    }
    double NumOr(std::string_view key, double def) const {
        const Value* v = Get(key);
        return v && v->t == T::Num ? v->n : v && v->t == T::Bool ? (v->b ? 1 : 0) : def;
    }
    std::string StrOr(std::string_view key, std::string def = {}) const {
        const Value* v = Get(key);
        return v && v->t == T::Str ? v->s : def;
    }
    bool BoolOr(std::string_view key, bool def) const {
        const Value* v = Get(key);
        return v && v->t == T::Bool ? v->b : v && v->t == T::Num ? v->n != 0 : def;
    }
};

std::string Dump(const Value& v);
bool Parse(std::string_view text, Value& out);

std::string Utf8(std::wstring_view w);
std::wstring Wide(std::string_view s);
std::string Base64(std::string_view bytes);
std::string Unbase64(std::string_view text);

} // namespace encre::json
