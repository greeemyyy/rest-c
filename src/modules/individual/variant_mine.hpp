#pragma once
// ============================================================================
// ВАРИАНТ: планирование производственной программы.
//
// Предприятие выпускает до 20 видов изделий. Для каждого изделия известны
// спрос, обязательный минимум выпуска, прибыль с единицы и расход трёх
// ресурсов (трудозатраты, станочное время, материал). Известны мощности
// предприятия по каждому ресурсу. Модуль строит план выпуска одной из трёх
// жадных стратегий либо сравнивает все три.
//
// Формат запроса (JSON):
// {
//   "strategy": 1,                     // 1, 2, 3 или 4 (сравнить все)
//   "capacity": {"labor": 100, "machine": 100, "material": 200},
//   "products": [
//     {"name": "Болт М8", "demand": 1000, "minimum": 0, "profit": 4.5,
//      "labor": 0.01, "machine": 0.02, "material": 0.05}
//   ]
// }
//
// Имя namespace остаётся TaskVariant — так работает task.hpp.
// Зависимости: только стандартная библиотека C++.
// ============================================================================

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <locale>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#include "../../json.hpp"

namespace TaskVariant {

    // ------------------------------------------------------------------------
    // Константы задачи.
    // ------------------------------------------------------------------------
    constexpr int       kResCount     = 3;          // число видов ресурсов
    constexpr size_t    kMaxProducts  = 20;         // наибольшее число изделий
    constexpr size_t    kMaxNameBytes = 40;         // наибольшая длина названия
    constexpr long long kMaxUnits     = 1000000;    // наибольший спрос, шт.
    constexpr double    kMaxCoef      = 1000000.0;  // наибольшая прибыль/расход
    constexpr double    kMaxCapacity  = 1.0e9;      // наибольшая мощность
    constexpr double    kEps          = 1e-9;       // допуск сравнения

    static const char* const kResKeys[kResCount] = {"labor", "machine", "material"};
    static const char* const kStrategyNames[4] = {
        "", "profit_priority", "profit_per_resource_priority", "proportional_to_demand"};

    // ------------------------------------------------------------------------
    // Входные данные.
    // ------------------------------------------------------------------------
    struct Product {
        std::string name;                 // название
        long long   demand  = 0;          // спрос (верхняя граница выпуска)
        long long   minimum = 0;          // обязательный минимум выпуска
        double      profit  = 0;          // прибыль с единицы
        double      need[kResCount] = {0, 0, 0};   // расход ресурсов на единицу
    };

    struct Input {
        int                  strategy = 0;                 // 1..3 или 4 (сравнить)
        double               capacity[kResCount] = {0, 0, 0};
        std::vector<Product> products;
        std::string          parse_error;   // не пусто, если тело не разобрано
    };

    // ------------------------------------------------------------------------
    // Выходные данные.
    // ------------------------------------------------------------------------
    struct Output {
        int                    strategy = 0;     // применённая (при сравнении — лучшая)
        bool                   compared = false; // выполнялось ли сравнение
        std::vector<Product>   products;         // копия для вывода
        std::vector<long long> qty;              // план выпуска
        double                 capacity[kResCount] = {0, 0, 0};
        double                 used[kResCount]     = {0, 0, 0};
        bool                   limiting[kResCount] = {false, false, false};
        double                 profit = 0;       // суммарная прибыль
        long long              total  = 0;       // суммарный выпуск
        bool                   demand_met = true;
        long long              cmp_total[4]  = {0, 0, 0, 0};
        double                 cmp_profit[4] = {0, 0, 0, 0};
        int                    best = 0;         // лучшая стратегия при сравнении
    };

    namespace impl {

        // ====================================================================
        // Минимальный разбор JSON (только стандартная библиотека).
        // ====================================================================
        struct JV {
            enum Type { Null, Bool, Num, Str, Arr, Obj };
            Type                     t = Null;
            double                   n = 0;
            std::string              s;
            std::vector<JV>          a;      // элементы массива
            std::vector<std::string> keys;   // ключи объекта
            std::vector<JV>          vals;   // значения объекта

            const JV* find(const std::string& k) const {
                for (size_t i = 0; i < keys.size(); i++)
                    if (keys[i] == k) return &vals[i];
                return nullptr;
            }
        };

        inline void append_utf8(std::string& out, unsigned cp) {
            if (cp < 0x80) {
                out.push_back(static_cast<char>(cp));
            } else if (cp < 0x800) {
                out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            } else if (cp < 0x10000) {
                out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            } else {
                out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
        }

        class Parser {
        public:
            explicit Parser(const std::string& text) : s_(text) {}

            bool parse(JV& out) {
                skip_ws();
                if (!value(out, 0)) return false;
                skip_ws();
                if (p_ != s_.size()) return fail("unexpected data after the JSON value");
                return true;
            }
            const std::string& error() const { return err_; }

        private:
            const std::string& s_;
            size_t             p_ = 0;
            std::string        err_;

            bool fail(const char* m) {
                if (err_.empty()) err_ = m;
                return false;
            }
            void skip_ws() {
                while (p_ < s_.size() &&
                       (s_[p_] == ' ' || s_[p_] == '\t' || s_[p_] == '\n' || s_[p_] == '\r'))
                    ++p_;
            }
            bool literal(const char* lit) {
                size_t len = std::char_traits<char>::length(lit);
                if (s_.compare(p_, len, lit) == 0) { p_ += len; return true; }
                return false;
            }

            bool value(JV& v, int depth) {
                if (depth > 32) return fail("JSON is nested too deeply");
                if (p_ >= s_.size()) return fail("unexpected end of JSON");
                char c = s_[p_];
                if (c == '{') return object(v, depth);
                if (c == '[') return array(v, depth);
                if (c == '"') { v.t = JV::Str; return str(v.s); }
                if (c == '-' || (c >= '0' && c <= '9')) return number(v);
                if (literal("true"))  { v.t = JV::Bool; v.n = 1; return true; }
                if (literal("false")) { v.t = JV::Bool; v.n = 0; return true; }
                if (literal("null"))  { v.t = JV::Null; return true; }
                return fail("unexpected character in JSON");
            }

            bool object(JV& v, int depth) {
                v.t = JV::Obj;
                ++p_;
                skip_ws();
                if (p_ < s_.size() && s_[p_] == '}') { ++p_; return true; }
                for (;;) {
                    skip_ws();
                    if (p_ >= s_.size() || s_[p_] != '"') return fail("object key must be a string");
                    std::string key;
                    if (!str(key)) return false;
                    skip_ws();
                    if (p_ >= s_.size() || s_[p_] != ':') return fail("':' expected after object key");
                    ++p_;
                    skip_ws();
                    JV item;
                    if (!value(item, depth + 1)) return false;
                    v.keys.push_back(std::move(key));
                    v.vals.push_back(std::move(item));
                    skip_ws();
                    if (p_ >= s_.size()) return fail("unexpected end of JSON");
                    if (s_[p_] == ',') { ++p_; continue; }
                    if (s_[p_] == '}') { ++p_; return true; }
                    return fail("',' or '}' expected");
                }
            }

            bool array(JV& v, int depth) {
                v.t = JV::Arr;
                ++p_;
                skip_ws();
                if (p_ < s_.size() && s_[p_] == ']') { ++p_; return true; }
                for (;;) {
                    skip_ws();
                    JV item;
                    if (!value(item, depth + 1)) return false;
                    v.a.push_back(std::move(item));
                    skip_ws();
                    if (p_ >= s_.size()) return fail("unexpected end of JSON");
                    if (s_[p_] == ',') { ++p_; continue; }
                    if (s_[p_] == ']') { ++p_; return true; }
                    return fail("',' or ']' expected");
                }
            }

            bool hex4(unsigned& cp) {
                if (p_ + 4 > s_.size()) return fail("invalid \\u escape");
                cp = 0;
                for (int i = 0; i < 4; i++) {
                    char h = s_[p_++];
                    cp <<= 4;
                    if (h >= '0' && h <= '9') cp |= static_cast<unsigned>(h - '0');
                    else if (h >= 'a' && h <= 'f') cp |= static_cast<unsigned>(h - 'a' + 10);
                    else if (h >= 'A' && h <= 'F') cp |= static_cast<unsigned>(h - 'A' + 10);
                    else return fail("invalid \\u escape");
                }
                return true;
            }

            bool str(std::string& out) {
                ++p_;   // открывающая кавычка
                out.clear();
                while (p_ < s_.size()) {
                    unsigned char c = static_cast<unsigned char>(s_[p_++]);
                    if (c == '"') return true;
                    if (c < 0x20) return fail("control character in string");
                    if (c != '\\') { out.push_back(static_cast<char>(c)); continue; }
                    if (p_ >= s_.size()) break;
                    char e = s_[p_++];
                    switch (e) {
                        case '"':  out.push_back('"');  break;
                        case '\\': out.push_back('\\'); break;
                        case '/':  out.push_back('/');  break;
                        case 'b':  out.push_back('\b'); break;
                        case 'f':  out.push_back('\f'); break;
                        case 'n':  out.push_back('\n'); break;
                        case 'r':  out.push_back('\r'); break;
                        case 't':  out.push_back('\t'); break;
                        case 'u': {
                            unsigned cp = 0;
                            if (!hex4(cp)) return false;
                            if (cp >= 0xD800 && cp <= 0xDBFF) {
                                if (p_ + 1 < s_.size() && s_[p_] == '\\' && s_[p_ + 1] == 'u') {
                                    p_ += 2;
                                    unsigned lo = 0;
                                    if (!hex4(lo)) return false;
                                    if (lo < 0xDC00 || lo > 0xDFFF) return fail("invalid surrogate pair");
                                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                                } else {
                                    return fail("invalid surrogate pair");
                                }
                            } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                                return fail("invalid surrogate pair");
                            }
                            append_utf8(out, cp);
                            break;
                        }
                        default: return fail("invalid escape sequence");
                    }
                }
                return fail("unterminated string");
            }

            bool number(JV& v) {
                size_t start = p_;
                if (s_[p_] == '-') ++p_;
                if (p_ >= s_.size()) return fail("invalid number");
                if (s_[p_] == '0') {
                    ++p_;
                } else if (s_[p_] >= '1' && s_[p_] <= '9') {
                    while (p_ < s_.size() && s_[p_] >= '0' && s_[p_] <= '9') ++p_;
                } else {
                    return fail("invalid number");
                }
                if (p_ < s_.size() && s_[p_] == '.') {
                    ++p_;
                    if (p_ >= s_.size() || s_[p_] < '0' || s_[p_] > '9') return fail("invalid number");
                    while (p_ < s_.size() && s_[p_] >= '0' && s_[p_] <= '9') ++p_;
                }
                if (p_ < s_.size() && (s_[p_] == 'e' || s_[p_] == 'E')) {
                    ++p_;
                    if (p_ < s_.size() && (s_[p_] == '+' || s_[p_] == '-')) ++p_;
                    if (p_ >= s_.size() || s_[p_] < '0' || s_[p_] > '9') return fail("invalid number");
                    while (p_ < s_.size() && s_[p_] >= '0' && s_[p_] <= '9') ++p_;
                }
                std::istringstream is(s_.substr(start, p_ - start));
                is.imbue(std::locale::classic());
                double d = 0;
                is >> d;
                if (is.fail() || !std::isfinite(d)) return fail("number is out of range");
                v.t = JV::Num;
                v.n = d;
                return true;
            }
        };

        // Проверка, что строка — корректный UTF-8.
        inline bool valid_utf8(const std::string& s) {
            size_t i = 0;
            while (i < s.size()) {
                unsigned char c = static_cast<unsigned char>(s[i]);
                size_t len = 0;
                unsigned cp = 0;
                if (c < 0x80)               { i++; continue; }
                else if ((c & 0xE0) == 0xC0) { len = 2; cp = c & 0x1F; }
                else if ((c & 0xF0) == 0xE0) { len = 3; cp = c & 0x0F; }
                else if ((c & 0xF8) == 0xF0) { len = 4; cp = c & 0x07; }
                else return false;
                if (i + len > s.size()) return false;
                for (size_t k = 1; k < len; k++) {
                    unsigned char cc = static_cast<unsigned char>(s[i + k]);
                    if ((cc & 0xC0) != 0x80) return false;
                    cp = (cp << 6) | (cc & 0x3F);
                }
                if ((len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) ||
                    (len == 4 && cp < 0x10000) || cp > 0x10FFFF ||
                    (cp >= 0xD800 && cp <= 0xDFFF))
                    return false;
                i += len;
            }
            return true;
        }

        // ====================================================================
        // Расчёт плана (перенос алгоритмов из консольной версии).
        // ====================================================================
        struct Plan {
            std::vector<long long> qty;
            double                 used[kResCount] = {0, 0, 0};
            double                 profit = 0;
        };

        // Наибольшее число дополнительных единиц изделия при остатках rem[].
        inline long long max_units(const Product& p, long long already, const double rem[]) {
            long long room = p.demand - already;
            if (room <= 0) return 0;
            double limit = static_cast<double>(room);
            for (int r = 0; r < kResCount; r++) {
                if (p.need[r] > 0) {
                    double k = rem[r] / p.need[r];
                    if (k < 0) k = 0;
                    k = std::floor(k + kEps);
                    if (k < limit) limit = k;
                }
            }
            return static_cast<long long>(limit);
        }

        // Добавляет q единиц изделия в план и списывает ресурсы.
        inline void add_units(const Product& p, long long q, long long& qty, double rem[]) {
            qty += q;
            for (int r = 0; r < kResCount; r++) {
                rem[r] -= static_cast<double>(q) * p.need[r];
                if (rem[r] < 0) rem[r] = 0;
            }
        }

        // Изделия в порядке убывания удельной прибыли.
        inline std::vector<int> order_by_profit(const std::vector<Product>& pr) {
            std::vector<int> idx(pr.size());
            for (size_t i = 0; i < idx.size(); i++) idx[i] = static_cast<int>(i);
            std::stable_sort(idx.begin(), idx.end(),
                             [&pr](int a, int b) { return pr[a].profit > pr[b].profit; });
            return idx;
        }

        // Изделия в порядке убывания прибыли на единицу «взвешенных» ресурсов.
        inline std::vector<int> order_by_efficiency(const std::vector<Product>& pr,
                                                    const double rem[]) {
            std::vector<double> key(pr.size());
            for (size_t i = 0; i < pr.size(); i++) {
                double load = 0;
                for (int r = 0; r < kResCount && load < 1e300; r++) {
                    if (pr[i].need[r] > 0)
                        load += (rem[r] > 0) ? pr[i].need[r] / rem[r] : 1e300;
                }
                key[i] = (load <= 0) ? 1e300 : pr[i].profit / load;
            }
            std::vector<int> idx(pr.size());
            for (size_t i = 0; i < idx.size(); i++) idx[i] = static_cast<int>(i);
            std::stable_sort(idx.begin(), idx.end(),
                             [&key](int a, int b) { return key[a] > key[b]; });
            return idx;
        }

        // Выпуск по очереди: каждое прибыльное изделие — в максимально возможном объёме.
        inline void fill_by_order(const std::vector<Product>& pr, const std::vector<int>& order,
                                  std::vector<long long>& qty, double rem[]) {
            for (size_t k = 0; k < order.size(); k++) {
                int i = order[k];
                if (pr[i].profit <= 0) continue;
                long long q = max_units(pr[i], qty[i], rem);
                add_units(pr[i], q, qty[i], rem);
            }
        }

        // Пересчёт расхода ресурсов и прибыли по готовому плану.
        inline void evaluate(const std::vector<Product>& pr, Plan& plan) {
            plan.profit = 0;
            for (int r = 0; r < kResCount; r++) plan.used[r] = 0;
            for (size_t i = 0; i < pr.size(); i++) {
                plan.profit += static_cast<double>(plan.qty[i]) * pr[i].profit;
                for (int r = 0; r < kResCount; r++)
                    plan.used[r] += static_cast<double>(plan.qty[i]) * pr[i].need[r];
            }
        }

        // Закладывает обязательный минимум. Возвращает номер ресурса, которого
        // не хватает, либо -1, если минимум выполним.
        inline int apply_minimums(const std::vector<Product>& pr, const double cap[],
                                  std::vector<long long>& qty, double rem[]) {
            qty.assign(pr.size(), 0);
            for (int r = 0; r < kResCount; r++) rem[r] = cap[r];
            for (size_t i = 0; i < pr.size(); i++) {
                qty[i] = pr[i].minimum;
                for (int r = 0; r < kResCount; r++)
                    rem[r] -= static_cast<double>(pr[i].minimum) * pr[i].need[r];
            }
            for (int r = 0; r < kResCount; r++)
                if (rem[r] < -kEps * std::max(1.0, cap[r])) return r;
            for (int r = 0; r < kResCount; r++)
                if (rem[r] < 0) rem[r] = 0;
            return -1;
        }

        // Строит план выбранной стратегии (1, 2 или 3). Минимум должен быть выполним.
        inline Plan build_plan(const std::vector<Product>& pr, const double cap[], int strategy) {
            Plan plan;
            double rem[kResCount];
            apply_minimums(pr, cap, plan.qty, rem);
            switch (strategy) {
                case 1:
                    fill_by_order(pr, order_by_profit(pr), plan.qty, rem);
                    break;
                case 2:
                    fill_by_order(pr, order_by_efficiency(pr, rem), plan.qty, rem);
                    break;
                case 3: {
                    double k = 1.0;
                    for (int r = 0; r < kResCount; r++) {
                        double want = 0;
                        for (size_t i = 0; i < pr.size(); i++)
                            if (pr[i].profit > 0)
                                want += static_cast<double>(pr[i].demand - pr[i].minimum) *
                                        pr[i].need[r];
                        if (want > 0 && rem[r] < want) k = std::min(k, rem[r] / want);
                    }
                    for (size_t i = 0; i < pr.size(); i++) {
                        if (pr[i].profit <= 0) continue;
                        long long extra = pr[i].demand - pr[i].minimum;
                        long long q = static_cast<long long>(
                            std::floor(static_cast<double>(extra) * k + kEps));
                        q = std::min(q, max_units(pr[i], plan.qty[i], rem));
                        add_units(pr[i], q, plan.qty[i], rem);
                    }
                    fill_by_order(pr, order_by_profit(pr), plan.qty, rem);   // добираем остатки
                    break;
                }
                default: break;
            }
            evaluate(pr, plan);
            return plan;
        }

        // ====================================================================
        // Формирование JSON.
        // ====================================================================
        inline std::string num(double v, int digits) {
            if (!std::isfinite(v)) return "0";
            char buf[64];
            std::snprintf(buf, sizeof buf, "%.*f", digits, v);
            std::string s(buf);
            // убираем «минус ноль»
            if (!s.empty() && s[0] == '-') {
                bool zero = true;
                for (char c : s)
                    if (c >= '1' && c <= '9') { zero = false; break; }
                if (zero) s.erase(0, 1);
            }
            // запятая вместо точки невозможна при локали "C", но подстрахуемся
            for (char& c : s) if (c == ',') c = '.';
            return s;
        }

        inline std::string esc(const std::string& s) {
            std::string o;
            for (unsigned char c : s) {
                switch (c) {
                    case '"':  o += "\\\""; break;
                    case '\\': o += "\\\\"; break;
                    case '\b': o += "\\b";  break;
                    case '\f': o += "\\f";  break;
                    case '\n': o += "\\n";  break;
                    case '\r': o += "\\r";  break;
                    case '\t': o += "\\t";  break;
                    default:
                        if (c < 0x20) {
                            char b[8];
                            std::snprintf(b, sizeof b, "\\u%04x", c);
                            o += b;
                        } else {
                            o.push_back(static_cast<char>(c));
                        }
                }
            }
            return o;
        }

        // Получение числового поля объекта. Возвращает false и пишет ошибку.
        inline bool get_num(const JV& obj, const char* key, const std::string& where,
                            double& out, std::string& err) {
            const JV* f = obj.find(key);
            if (!f) { err = where + key + " is required"; return false; }
            if (f->t != JV::Num) { err = where + key + " must be a number"; return false; }
            out = f->n;
            return true;
        }

        // Целое поле: число без дробной части в пределах разумного диапазона.
        inline bool get_int(const JV& obj, const char* key, const std::string& where,
                            long long& out, std::string& err) {
            double d = 0;
            if (!get_num(obj, key, where, d, err)) return false;
            if (d != std::floor(d) || std::fabs(d) > 1e12) {
                err = where + key + " must be an integer";
                return false;
            }
            out = static_cast<long long>(d);
            return true;
        }

    } // namespace impl

    // ------------------------------------------------------------------------
    // Разбор JSON-тела запроса в Input. Ошибки разбора сохраняются в
    // parse_error, а сообщает о них validate().
    // ------------------------------------------------------------------------
    inline Input parse(const std::string& body) {
        Input in;
        try {
            impl::JV root;
            impl::Parser ps(body);
            if (!ps.parse(root)) { in.parse_error = "invalid JSON: " + ps.error(); return in; }
            if (root.t != impl::JV::Obj) { in.parse_error = "request body must be a JSON object"; return in; }

            std::string err;
            long long st = 0;
            if (!impl::get_int(root, "strategy", "", st, err)) { in.parse_error = err; return in; }
            in.strategy = (st >= 0 && st <= 1000) ? static_cast<int>(st) : 0;

            const impl::JV* cap = root.find("capacity");
            if (!cap) { in.parse_error = "capacity is required"; return in; }
            if (cap->t != impl::JV::Obj) { in.parse_error = "capacity must be an object"; return in; }
            for (int r = 0; r < kResCount; r++)
                if (!impl::get_num(*cap, kResKeys[r], "capacity.", in.capacity[r], err)) {
                    in.parse_error = err;
                    return in;
                }

            const impl::JV* prs = root.find("products");
            if (!prs) { in.parse_error = "products is required"; return in; }
            if (prs->t != impl::JV::Arr) { in.parse_error = "products must be an array"; return in; }
            if (prs->a.size() > kMaxProducts) { in.parse_error = "products must contain from 1 to 20 items"; return in; }

            for (size_t i = 0; i < prs->a.size(); i++) {
                const impl::JV& it = prs->a[i];
                std::string where = "products[" + std::to_string(i + 1) + "].";
                if (it.t != impl::JV::Obj) { in.parse_error = "products[" + std::to_string(i + 1) + "] must be an object"; return in; }
                Product p;
                const impl::JV* nm = it.find("name");
                if (!nm) { in.parse_error = where + "name is required"; return in; }
                if (nm->t != impl::JV::Str) { in.parse_error = where + "name must be a string"; return in; }
                p.name = nm->s;
                if (!impl::get_int(it, "demand",  where, p.demand,  err) ||
                    !impl::get_int(it, "minimum", where, p.minimum, err) ||
                    !impl::get_num(it, "profit",  where, p.profit,  err)) {
                    in.parse_error = err;
                    return in;
                }
                for (int r = 0; r < kResCount; r++)
                    if (!impl::get_num(it, kResKeys[r], where, p.need[r], err)) {
                        in.parse_error = err;
                        return in;
                    }
                in.products.push_back(std::move(p));
            }
        } catch (...) {
            in.parse_error = "invalid request body";
        }
        return in;
    }

    // ------------------------------------------------------------------------
    // Проверка входных данных. Возвращает "" если всё в порядке, иначе —
    // текст ошибки. Все ограничения проверяются до расчёта.
    // ------------------------------------------------------------------------
    inline std::string validate(const Input& in) {
        if (!in.parse_error.empty()) return in.parse_error;
        if (in.strategy < 1 || in.strategy > 4)
            return "strategy must be an integer in [1, 4]";
        if (in.products.empty() || in.products.size() > kMaxProducts)
            return "products must contain from 1 to 20 items";

        for (int r = 0; r < kResCount; r++) {
            double c = in.capacity[r];
            if (!std::isfinite(c) || c < 0.0 || c > kMaxCapacity)
                return std::string("capacity.") + kResKeys[r] + " must be in [0, 1000000000]";
        }

        for (size_t i = 0; i < in.products.size(); i++) {
            const Product& p = in.products[i];
            std::string w = "products[" + std::to_string(i + 1) + "].";

            if (p.name.empty() || p.name.size() > kMaxNameBytes)
                return w + "name must be 1..40 bytes long";
            bool blank = true;
            for (unsigned char c : p.name) {
                if (c < 0x20 || c == 0x7F) return w + "name must not contain control characters";
                if (c != ' ') blank = false;
            }
            if (blank) return w + "name must not be blank";
            if (!impl::valid_utf8(p.name)) return w + "name must be valid UTF-8";
            for (size_t j = 0; j < i; j++)
                if (in.products[j].name == p.name) return w + "name must be unique";

            if (p.demand < 1 || p.demand > kMaxUnits)
                return w + "demand must be an integer in [1, 1000000]";
            if (p.minimum < 0 || p.minimum > p.demand)
                return w + "minimum must be an integer in [0, demand]";
            if (!std::isfinite(p.profit) || p.profit < -kMaxCoef || p.profit > kMaxCoef)
                return w + "profit must be in [-1000000, 1000000]";
            for (int r = 0; r < kResCount; r++)
                if (!std::isfinite(p.need[r]) || p.need[r] < 0.0 || p.need[r] > kMaxCoef)
                    return w + kResKeys[r] + " must be in [0, 1000000]";
        }

        // Выполнимость обязательного минимума.
        std::vector<long long> qty;
        double rem[kResCount];
        int lacking = impl::apply_minimums(in.products, in.capacity, qty, rem);
        if (lacking >= 0)
            return std::string("mandatory minimum is not feasible: not enough resource '") +
                   kResKeys[lacking] + "'";
        return "";
    }

    // ------------------------------------------------------------------------
    // Основной расчёт. Вызывается только после успешной validate().
    // ------------------------------------------------------------------------
    inline Output calculate(const Input& in) {
        Output out;
        impl::Plan plan;

        if (in.strategy == 4) {
            out.compared = true;
            int best = 1;
            double bestProfit = 0;
            impl::Plan bestPlan;
            for (int s = 1; s <= 3; s++) {
                impl::Plan cur = impl::build_plan(in.products, in.capacity, s);
                long long total = 0;
                for (long long q : cur.qty) total += q;
                out.cmp_total[s]  = total;
                out.cmp_profit[s] = cur.profit;
                if (s == 1 || cur.profit > bestProfit + kEps) {
                    best = s;
                    bestProfit = cur.profit;
                    bestPlan = cur;
                }
            }
            out.best = best;
            out.strategy = best;
            plan = bestPlan;
        } else {
            out.strategy = in.strategy;
            plan = impl::build_plan(in.products, in.capacity, in.strategy);
        }

        out.products = in.products;
        out.qty = plan.qty;
        out.profit = plan.profit;
        out.total = 0;
        out.demand_met = true;
        for (size_t i = 0; i < out.qty.size(); i++) {
            out.total += out.qty[i];
            if (out.qty[i] < in.products[i].demand) out.demand_met = false;
        }
        for (int r = 0; r < kResCount; r++) {
            out.capacity[r] = in.capacity[r];
            out.used[r] = plan.used[r];
        }

        // Ресурсы, которые мешают выпустить ещё хотя бы одну единицу.
        if (!out.demand_met) {
            for (int r = 0; r < kResCount; r++) {
                double rem = std::max(0.0, out.capacity[r] - out.used[r]);
                for (size_t i = 0; i < in.products.size(); i++) {
                    const Product& p = in.products[i];
                    if (p.profit > 0 && out.qty[i] < p.demand && p.need[r] > 0 &&
                        rem / p.need[r] < 1.0 - kEps) {
                        out.limiting[r] = true;
                        break;
                    }
                }
            }
        }
        return out;
    }

    // ------------------------------------------------------------------------
    // Формирование JSON-ответа из Output.
    // ------------------------------------------------------------------------
    inline std::string to_json(const Output& out) {
        using impl::num;
        using impl::esc;
        std::string j = "{";
        j += "\"strategy\":" + std::to_string(out.strategy);
        j += ",\"strategy_name\":\"" + std::string(kStrategyNames[out.strategy >= 1 && out.strategy <= 3 ? out.strategy : 0]) + "\"";
        j += ",\"total_units\":" + std::to_string(out.total);
        j += ",\"total_profit\":" + num(out.profit, 2);
        j += std::string(",\"demand_met\":") + (out.demand_met ? "true" : "false");

        j += ",\"plan\":[";
        for (size_t i = 0; i < out.products.size(); i++) {
            const Product& p = out.products[i];
            double pct = 100.0 * static_cast<double>(out.qty[i]) / static_cast<double>(p.demand);
            if (i) j += ",";
            j += "{\"name\":\"" + esc(p.name) + "\"";
            j += ",\"demand\":" + std::to_string(p.demand);
            j += ",\"minimum\":" + std::to_string(p.minimum);
            j += ",\"quantity\":" + std::to_string(out.qty[i]);
            j += ",\"demand_percent\":" + num(pct, 1);
            j += ",\"profit\":" + num(static_cast<double>(out.qty[i]) * p.profit, 2) + "}";
        }
        j += "]";

        j += ",\"resources\":[";
        for (int r = 0; r < kResCount; r++) {
            double load = (out.capacity[r] > 0) ? 100.0 * out.used[r] / out.capacity[r] : 0.0;
            if (r) j += ",";
            j += std::string("{\"name\":\"") + kResKeys[r] + "\"";
            j += ",\"used\":" + num(out.used[r], 2);
            j += ",\"capacity\":" + num(out.capacity[r], 2);
            j += ",\"load_percent\":" + num(load, 1) + "}";
        }
        j += "]";

        j += ",\"limiting_resources\":[";
        bool first = true;
        for (int r = 0; r < kResCount; r++) {
            if (!out.limiting[r]) continue;
            if (!first) j += ",";
            j += std::string("\"") + kResKeys[r] + "\"";
            first = false;
        }
        j += "]";

        if (out.compared) {
            j += ",\"best_strategy\":" + std::to_string(out.best);
            j += ",\"comparison\":[";
            for (int s = 1; s <= 3; s++) {
                if (s > 1) j += ",";
                j += "{\"strategy\":" + std::to_string(s);
                j += std::string(",\"strategy_name\":\"") + kStrategyNames[s] + "\"";
                j += ",\"total_units\":" + std::to_string(out.cmp_total[s]);
                j += ",\"total_profit\":" + num(out.cmp_profit[s], 2) + "}";
            }
            j += "]";
        }
        j += "}";
        return j;
    }

} // namespace TaskVariant
