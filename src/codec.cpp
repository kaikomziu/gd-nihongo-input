#include "codec.hpp"

#include <array>
#include <cctype>
#include <unordered_map>

namespace jp {

namespace {

constexpr char kAlphabet[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
constexpr int kBase = 62;

// ---------- かな <-> ローマ字の表 ----------

// ひらがな U+3041〜U+3096 のローマ字（小文字）
constexpr std::array<char const*, 0x56> kHira = {
    "xa", "a", "xi", "i", "xu", "u", "xe", "e", "xo", "o",                      // 3041-304A
    "ka", "ga", "ki", "gi", "ku", "gu", "ke", "ge", "ko", "go",                 // 304B-3054
    "sa", "za", "shi", "ji", "su", "zu", "se", "ze", "so", "zo",               // 3055-305E
    "ta", "da", "chi", "di", "xtu", "tsu", "du", "te", "de", "to", "do",       // 305F-3069
    "na", "ni", "nu", "ne", "no",                                              // 306A-306E
    "ha", "ba", "pa", "hi", "bi", "pi", "fu", "bu", "pu", "he", "be", "pe", "ho", "bo", "po", // 306F-307D
    "ma", "mi", "mu", "me", "mo",                                              // 307E-3082
    "xya", "ya", "xyu", "yu", "xyo", "yo",                                     // 3083-3088
    "ra", "ri", "ru", "re", "ro",                                              // 3089-308D
    "xwa", "wa", "wi", "we", "wo", "n", "vu", "xka", "xke",                    // 308E-3096
};

// 拗音（き＋ゃ → kya など）の頭の部分
char const* comboPrefix(char32_t hira) {
    switch (hira) {
        case U'き': return "ky";
        case U'ぎ': return "gy";
        case U'し': return "sh";
        case U'じ': return "j";
        case U'ち': return "ch";
        case U'ぢ': return "dy";
        case U'に': return "ny";
        case U'ひ': return "hy";
        case U'び': return "by";
        case U'ぴ': return "py";
        case U'み': return "my";
        case U'り': return "ry";
        default: return nullptr;
    }
}

char comboVowel(char32_t smallHira) {
    switch (smallHira) {
        case U'ゃ': return 'a';
        case U'ゅ': return 'u';
        case U'ょ': return 'o';
        default: return 0;
    }
}

char32_t smallFromVowel(char v) {
    switch (v) {
        case 'a': return U'ゃ';
        case 'u': return U'ゅ';
        case 'o': return U'ょ';
        default: return 0;
    }
}

bool isHira(char32_t c) { return c >= 0x3041 && c <= 0x3096; }
bool isKata(char32_t c) { return c >= 0x30A1 && c <= 0x30F6; }
char32_t toHira(char32_t c) { return isKata(c) ? c - 0x60 : c; }
bool isKana(char32_t c) { return isHira(c) || isKata(c); }
bool isVowel(char c) {
    c = char(std::tolower(static_cast<unsigned char>(c)));
    return c == 'a' || c == 'i' || c == 'u' || c == 'e' || c == 'o';
}

std::optional<char> punctToAscii(char32_t c) {
    switch (c) {
        case 0x3001: return ',';
        case 0x3002: return '.';
        case 0xFF01: return '!';
        case 0xFF1F: return '?';
        case 0x300C: return '[';
        case 0x300D: return ']';
        case 0x3000: return '_';
        default: return std::nullopt;
    }
}

std::optional<char32_t> asciiToPunct(char c) {
    switch (c) {
        case ',': return char32_t(0x3001);
        case '.': return char32_t(0x3002);
        case '!': return char32_t(0xFF01);
        case '?': return char32_t(0xFF1F);
        case '[': return char32_t(0x300C);
        case ']': return char32_t(0x300D);
        case '_': return char32_t(0x3000);
        default: return std::nullopt;
    }
}

// ローマ字 -> ひらがな（1〜2 文字）の逆引き表
std::unordered_map<std::string, std::u32string> const& reverseTable() {
    static auto const table = [] {
        std::unordered_map<std::string, std::u32string> t;
        for (size_t i = 0; i < kHira.size(); ++i) {
            t[kHira[i]] = std::u32string(1, char32_t(0x3041 + i));
        }
        for (char32_t base = 0x3041; base <= 0x3096; ++base) {
            auto pre = comboPrefix(base);
            if (!pre) continue;
            for (char v : {'a', 'u', 'o'}) {
                t[std::string(pre) + v] = std::u32string{base, smallFromVowel(v)};
            }
        }
        return t;
    }();
    return table;
}

std::string upper(std::string s) {
    for (auto& c : s) c = char(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

// text[i] のかなのローマ字（拗音ならその分も使う）。使った文字数を返す
std::string kanaRomaji(std::vector<Char> const& text, size_t i, size_t& used) {
    char32_t c = text[i].cp;
    if (c == 0x30FC) {
        used = 1;
        return "-";
    }
    bool kata = isKata(c);
    char32_t h = toHira(c);
    used = 1;
    std::string r;
    if (i + 1 < text.size() && text[i + 1].group == -1 && isKana(text[i + 1].cp) &&
        isKata(text[i + 1].cp) == kata) {
        auto pre = comboPrefix(h);
        char v = comboVowel(toHira(text[i + 1].cp));
        if (pre && v) {
            r = std::string(pre) + v;
            used = 2;
        }
    }
    if (r.empty()) r = kHira[h - 0x3041];
    return kata ? upper(r) : r;
}

// ローマ字にできる文字か（読みグループに入っていない、かな・長音）
bool isRomajiChar(Char const& c) {
    return c.group == -1 && (isKana(c.cp) || c.cp == 0x30FC);
}

// ---------- コード（3 文字で 1 文字） ----------

int charValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'Z') return c - 'A' + 10;
    if (c >= 'a' && c <= 'z') return c - 'a' + 36;
    return -1;
}

void appendCode(std::string& out, char32_t cp) {
    auto put = [&](char32_t v) {
        out += kAlphabet[v / (kBase * kBase)];
        out += kAlphabet[(v / kBase) % kBase];
        out += kAlphabet[v % kBase];
    };
    if (cp > 0xFFFF) {
        char32_t v = cp - 0x10000;
        put(0xD800 + (v >> 10));
        put(0xDC00 + (v & 0x3FF));
    }
    else {
        put(cp);
    }
}

bool isHighSurrogate(char32_t c) { return c >= 0xD800 && c <= 0xDBFF; }
bool isLowSurrogate(char32_t c) { return c >= 0xDC00 && c <= 0xDFFF; }

// ---------- エンコード ----------

std::string cleanReading(std::string const& r) {
    std::string out;
    for (char c : r) if (c >= 'a' && c <= 'z') out += c;
    return out;
}

// エンコードしつつ、各文字の「直後」の生位置を記録する
std::string encodeWithOffsets(Text const& text, std::vector<size_t>* after) {
    auto const& cs = text.chars;
    std::string out;
    bool inRun = false;
    if (after) after->assign(cs.size(), 0);

    auto closeRun = [&](size_t lastIndex) {
        if (!inRun) return;
        out += kClose;
        inRun = false;
        if (after && lastIndex < cs.size()) (*after)[lastIndex] = out.size();
    };

    size_t i = 0;
    while (i < cs.size()) {
        char32_t cp = cs[i].cp;
        if (cp < 0x80) {
            if (i > 0) closeRun(i - 1);
            out += char(cp);
            if (after) (*after)[i] = out.size();
            ++i;
            continue;
        }
        if (!inRun) {
            out += kOpen;
            inRun = true;
        }

        if (isRomajiChar(cs[i])) {
            char32_t h = toHira(cp);
            bool kata = isKata(cp);
            std::string r;
            size_t used = 1;
            if (h == U'っ' && cp != 0x30FC) {
                // 次のかなの子音を重ねる（っか → kka）。重ねられないときは xtu
                r = kata ? "XTU" : "xtu";
                if (i + 1 < cs.size() && isRomajiChar(cs[i + 1])) {
                    size_t u2;
                    auto next = kanaRomaji(cs, i + 1, u2);
                    char f = char(std::tolower(static_cast<unsigned char>(next[0])));
                    if (std::isalpha(static_cast<unsigned char>(f)) && !isVowel(f) && f != 'n' && f != 'x') {
                        r = std::string(1, kata ? char(std::toupper(f)) : f);
                    }
                }
            }
            else if (h == U'ん' && cp != 0x30FC) {
                // 次が母音・y・n なら区切りの「'」を付ける（ん＋あ → n'a）
                r = kata ? "N" : "n";
                if (i + 1 < cs.size() && isRomajiChar(cs[i + 1])) {
                    size_t u2;
                    auto next = kanaRomaji(cs, i + 1, u2);
                    char f = char(std::tolower(static_cast<unsigned char>(next[0])));
                    if (isVowel(f) || f == 'y' || f == 'n') r += '\'';
                }
            }
            else {
                r = kanaRomaji(cs, i, used);
            }
            out += r;
            for (size_t k = 0; k < used; ++k) if (after) (*after)[i + k] = out.size();
            i += used;
            continue;
        }

        if (cs[i].group == -1) {
            if (auto p = punctToAscii(cp)) {
                out += *p;
                if (after) (*after)[i] = out.size();
                ++i;
                continue;
            }
        }

        // 読み付きグループ（同じ group の文字をまとめる）。読みなしは、
        // ローマ字にも記号にもできない文字が続く分をまとめる
        int g = cs[i].group;
        size_t j = i;
        while (j < cs.size() && cs[j].cp >= 0x80) {
            if (g >= 0) {
                if (cs[j].group != g) break;
            }
            else {
                if (cs[j].group != -1 || isRomajiChar(cs[j]) || punctToAscii(cs[j].cp)) break;
            }
            ++j;
        }
        out += '(';
        if (g >= 0 && static_cast<size_t>(g) < text.readings.size()) out += cleanReading(text.readings[g]);
        out += ':';
        for (size_t k = i; k < j; ++k) {
            appendCode(out, cs[k].cp);
            if (after) (*after)[k] = out.size();
        }
        out += ')';
        if (after) (*after)[j - 1] = out.size();
        i = j;
    }
    if (!cs.empty()) closeRun(cs.size() - 1);
    return out;
}

// ---------- デコード ----------

// raw[begin, end)（「~」の内側）を読む。失敗したら false
bool decodeRun(std::string_view raw, size_t begin, size_t end, Parsed& p) {
    if (begin >= end) return false;
    std::vector<Unit> units;
    std::vector<std::string> readings;
    auto const& table = reverseTable();
    size_t i = begin;
    auto push = [&](char32_t cp, size_t s, size_t e, int g = -1) {
        units.push_back({cp, s, e, true, g});
    };

    while (i < end) {
        char c = raw[i];

        // 読み付きグループ (yomi:XXXYYY)
        if (c == '(') {
            size_t colon = raw.find(':', i + 1);
            size_t close = raw.find(')', i + 1);
            if (colon == std::string_view::npos || close == std::string_view::npos ||
                colon > close || close >= end) return false;
            std::string reading;
            for (size_t k = i + 1; k < colon; ++k) {
                if (raw[k] < 'a' || raw[k] > 'z') return false;
                reading += raw[k];
            }
            size_t codeLen = close - colon - 1;
            if (codeLen == 0 || codeLen % 3 != 0) return false;
            int g = -1;
            if (!reading.empty()) {
                g = static_cast<int>(p.readings.size() + readings.size());
                readings.push_back(reading);
            }
            std::vector<std::pair<char32_t, size_t>> codes;
            for (size_t k = colon + 1; k < close; k += 3) {
                int v0 = charValue(raw[k]), v1 = charValue(raw[k + 1]), v2 = charValue(raw[k + 2]);
                if (v0 < 0 || v1 < 0 || v2 < 0) return false;
                int v = v0 * kBase * kBase + v1 * kBase + v2;
                if (v < 0x80 || v > 0xFFFF) return false;
                codes.push_back({char32_t(v), k});
            }
            size_t first = units.size();
            for (size_t k = 0; k < codes.size(); ++k) {
                char32_t cp = codes[k].first;
                size_t s = codes[k].second, e = s + 3;
                if (isHighSurrogate(cp)) {
                    if (k + 1 >= codes.size() || !isLowSurrogate(codes[k + 1].first)) return false;
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (codes[k + 1].first - 0xDC00);
                    e += 3;
                    ++k;
                }
                else if (isLowSurrogate(cp)) {
                    return false;
                }
                push(cp, s, e, g);
            }
            units[first].rawStart = i;
            units.back().rawEnd = close + 1;
            i = close + 1;
            continue;
        }

        if (auto pu = asciiToPunct(c)) {
            push(*pu, i, i + 1);
            ++i;
            continue;
        }
        if (c == '-') {
            push(0x30FC, i, i + 1);
            ++i;
            continue;
        }
        if (!std::isalpha(static_cast<unsigned char>(c))) return false;
        bool up = std::isupper(static_cast<unsigned char>(c));
        char lc = char(std::tolower(static_cast<unsigned char>(c)));

        // ん（n' / N'）
        if (lc == 'n' && i + 1 < end && raw[i + 1] == '\'') {
            push(up ? U'ン' : U'ん', i, i + 2);
            i += 2;
            continue;
        }
        // 促音（同じ子音が 2 つ）
        if (!isVowel(lc) && lc != 'n' && i + 1 < end &&
            std::tolower(static_cast<unsigned char>(raw[i + 1])) == lc) {
            push(up ? U'ッ' : U'っ', i, i + 1);
            ++i;
            continue;
        }
        // 長いものから順に表を引く（大文字・小文字は揃っている必要がある）
        bool matched = false;
        for (size_t len = 4; len >= 1; --len) {
            if (i + len > end) continue;
            std::string key;
            bool ok = true;
            for (size_t k = 0; k < len; ++k) {
                char ch = raw[i + k];
                if (!std::isalpha(static_cast<unsigned char>(ch)) ||
                    bool(std::isupper(static_cast<unsigned char>(ch))) != up) {
                    ok = false;
                    break;
                }
                key += char(std::tolower(static_cast<unsigned char>(ch)));
            }
            if (!ok) continue;
            auto it = table.find(key);
            if (it == table.end()) continue;
            auto const& kana = it->second;
            if (kana.size() == 1) {
                push(up ? kana[0] + 0x60 : kana[0], i, i + len);
            }
            else {
                push(up ? kana[0] + 0x60 : kana[0], i, i + 1);
                push(up ? kana[1] + 0x60 : kana[1], i + 1, i + len);
            }
            i += len;
            matched = true;
            break;
        }
        if (!matched) return false;
    }

    // 開き・閉じの記号も先頭・末尾の文字に含める
    units.front().rawStart = begin - 1;
    units.back().rawEnd = end + 1;
    p.units.insert(p.units.end(), units.begin(), units.end());
    p.readings.insert(p.readings.end(), readings.begin(), readings.end());
    return true;
}

// UTF-8 の 1 文字を読む。戻り値は (コードポイント, バイト数)
std::pair<char32_t, size_t> readUtf8(std::string_view s, size_t i) {
    auto b = static_cast<unsigned char>(s[i]);
    auto cont = [&](size_t j) -> int {
        if (j >= s.size()) return -1;
        auto c = static_cast<unsigned char>(s[j]);
        return (c & 0xC0) == 0x80 ? (c & 0x3F) : -1;
    };
    if (b < 0x80) return {b, 1};
    if ((b & 0xE0) == 0xC0) {
        int c1 = cont(i + 1);
        if (c1 >= 0) return {char32_t(((b & 0x1F) << 6) | c1), 2};
    }
    else if ((b & 0xF0) == 0xE0) {
        int c1 = cont(i + 1), c2 = cont(i + 2);
        if (c1 >= 0 && c2 >= 0) return {char32_t(((b & 0x0F) << 12) | (c1 << 6) | c2), 3};
    }
    else if ((b & 0xF8) == 0xF0) {
        int c1 = cont(i + 1), c2 = cont(i + 2), c3 = cont(i + 3);
        if (c1 >= 0 && c2 >= 0 && c3 >= 0)
            return {char32_t(((b & 0x07) << 18) | (c1 << 12) | (c2 << 6) | c3), 4};
    }
    return {0xFFFD, 1};
}

// 生位置 cursor より前にある文字の数（文字の途中なら、その文字の後ろに寄せる）
size_t unitIndexAt(Parsed const& p, size_t cursor) {
    size_t n = 0;
    for (auto const& u : p.units) {
        if (u.rawStart >= cursor) break;
        ++n;
    }
    return n;
}

// ---------- 読みの整形 ----------

// 半角カタカナ → 全角カタカナ（濁点・半濁点もまとめる）
std::u32string normalizeReading(std::u32string_view s) {
    static constexpr char32_t kHalf[] = {
        U'ヲ', U'ァ', U'ィ', U'ゥ', U'ェ', U'ォ', U'ャ', U'ュ', U'ョ', U'ッ', U'ー', // FF66-FF70
        U'ア', U'イ', U'ウ', U'エ', U'オ', U'カ', U'キ', U'ク', U'ケ', U'コ',       // FF71-FF7A
        U'サ', U'シ', U'ス', U'セ', U'ソ', U'タ', U'チ', U'ツ', U'テ', U'ト',       // FF7B-FF84
        U'ナ', U'ニ', U'ヌ', U'ネ', U'ノ', U'ハ', U'ヒ', U'フ', U'ヘ', U'ホ',       // FF85-FF8E
        U'マ', U'ミ', U'ム', U'メ', U'モ', U'ヤ', U'ユ', U'ヨ',                     // FF8F-FF96
        U'ラ', U'リ', U'ル', U'レ', U'ロ', U'ワ', U'ン',                            // FF97-FF9D
    };
    std::u32string out;
    for (char32_t c : s) {
        if (c >= 0xFF66 && c <= 0xFF9D) {
            out += kHalf[c - 0xFF66];
        }
        else if ((c == 0xFF9E || c == 0xFF9F) && !out.empty()) {
            char32_t& b = out.back();
            if (c == 0xFF9E) {
                if (b == U'ウ') b = U'ヴ';
                else if ((b >= U'カ' && b <= U'ト') || (b >= U'ハ' && b <= U'ホ')) b += 1;
            }
            else if (b >= U'ハ' && b <= U'ホ') {
                b += 2;
            }
        }
        else {
            out += c;
        }
    }
    return out;
}

// かなの読み → ローマ字（小文字・英字のみ）
std::string readingToRomaji(std::u32string_view reading) {
    Text t;
    for (char32_t c : normalizeReading(reading)) {
        t.chars.push_back({isKata(c) ? c - 0x60 : c, -1});
    }
    std::string r;
    for (char c : encode(t)) if (c >= 'a' && c <= 'z') r += c;
    return r;
}

} // namespace

// ---------- 公開関数 ----------

Text Text::plain(std::u32string_view s) {
    Text t;
    for (char32_t c : s) t.chars.push_back({c, -1});
    return t;
}

std::u32string Text::str() const {
    std::u32string s;
    for (auto const& c : chars) s += c.cp;
    return s;
}

Text Parsed::text() const {
    Text t;
    t.readings = readings;
    for (auto const& u : units) t.chars.push_back({u.cp, u.group});
    return t;
}

bool mayNeedDecode(std::string_view s) {
    for (char c : s) {
        if (c == kOpen || static_cast<unsigned char>(c) >= 0x80) return true;
    }
    return false;
}

Parsed parse(std::string_view raw) {
    Parsed p;
    size_t i = 0;
    while (i < raw.size()) {
        char c = raw[i];
        if (c == kOpen) {
            size_t j = raw.find(kClose, i + 1);
            if (j != std::string_view::npos && decodeRun(raw, i + 1, j, p)) {
                p.changed = true;
                i = j + 1;
                continue;
            }
            p.units.push_back({char32_t(c), i, i + 1, false, -1});
            ++i;
        }
        else if (static_cast<unsigned char>(c) >= 0x80) {
            auto [cp, len] = readUtf8(raw, i);
            p.units.push_back({cp, i, i + len, false, -1});
            p.changed = true;
            i += len;
        }
        else {
            p.units.push_back({char32_t(c), i, i + 1, false, -1});
            ++i;
        }
    }
    return p;
}

std::string toUtf8(std::u32string_view text) {
    std::string out;
    for (char32_t cp : text) {
        if (cp < 0x80) out += char(cp);
        else if (cp < 0x800) {
            out += char(0xC0 | (cp >> 6));
            out += char(0x80 | (cp & 0x3F));
        }
        else if (cp < 0x10000) {
            out += char(0xE0 | (cp >> 12));
            out += char(0x80 | ((cp >> 6) & 0x3F));
            out += char(0x80 | (cp & 0x3F));
        }
        else {
            out += char(0xF0 | (cp >> 18));
            out += char(0x80 | ((cp >> 12) & 0x3F));
            out += char(0x80 | ((cp >> 6) & 0x3F));
            out += char(0x80 | (cp & 0x3F));
        }
    }
    return out;
}

std::u32string fromUtf8(std::string_view text) {
    std::u32string out;
    size_t i = 0;
    while (i < text.size()) {
        auto [cp, len] = readUtf8(text, i);
        out += cp;
        i += len;
    }
    return out;
}

std::u32string fromUtf16(std::u16string_view text) {
    std::u32string out;
    for (size_t i = 0; i < text.size(); ++i) {
        char32_t c = text[i];
        if (isHighSurrogate(c) && i + 1 < text.size() && isLowSurrogate(text[i + 1])) {
            out += char32_t(0x10000 + ((c - 0xD800) << 10) + (text[i + 1] - 0xDC00));
            ++i;
        }
        else if (!isHighSurrogate(c) && !isLowSurrogate(c)) {
            out += c;
        }
    }
    return out;
}

std::string encode(Text const& text) {
    return encodeWithOffsets(text, nullptr);
}

std::string decodeToUtf8(std::string_view raw) {
    return toUtf8(parse(raw).text().str());
}

Text annotate(std::vector<Clause> const& clauses) {
    Text t;
    for (auto const& cl : clauses) {
        auto const& s = cl.text;
        auto reading = normalizeReading(cl.reading);
        // 前後の同じかなは読みから外す（話す／ハナス → 話 と ハナ）
        size_t pre = 0;
        while (pre < s.size() && pre < reading.size() && isKana(s[pre]) &&
               toHira(s[pre]) == toHira(reading[pre])) ++pre;
        size_t suf = 0;
        while (suf < s.size() - pre && suf < reading.size() - pre &&
               isKana(s[s.size() - 1 - suf]) &&
               toHira(s[s.size() - 1 - suf]) == toHira(reading[reading.size() - 1 - suf])) ++suf;

        bool needsGroup = false;
        for (size_t k = pre; k < s.size() - suf; ++k) {
            if (!isKana(s[k]) && s[k] != 0x30FC && s[k] >= 0x80 && !punctToAscii(s[k])) needsGroup = true;
        }
        int g = -1;
        if (needsGroup && !reading.empty()) {
            auto r = readingToRomaji(reading.substr(pre, reading.size() - pre - suf));
            if (!r.empty()) {
                g = static_cast<int>(t.readings.size());
                t.readings.push_back(r);
            }
        }
        for (size_t k = 0; k < s.size(); ++k) {
            bool inMiddle = k >= pre && k < s.size() - suf;
            t.chars.push_back({s[k], (needsGroup && inMiddle && s[k] >= 0x80) ? g : -1});
        }
    }
    return t;
}

EditResult insertText(std::string_view raw, size_t cursor, Text const& ins) {
    auto p = parse(raw);
    size_t at = unitIndexAt(p, cursor);
    auto text = p.text();

    // 読みのある語の途中に入れたら、その語の読みは合わなくなるので外す
    if (at > 0 && at < text.chars.size()) {
        int g = text.chars[at - 1].group;
        if (g >= 0 && text.chars[at].group == g) {
            for (auto& c : text.chars) if (c.group == g) c.group = -1;
        }
    }
    int offset = static_cast<int>(text.readings.size());
    text.readings.insert(text.readings.end(), ins.readings.begin(), ins.readings.end());
    std::vector<Char> add;
    for (auto c : ins.chars) {
        if (c.group >= 0) c.group += offset;
        add.push_back(c);
    }
    text.chars.insert(text.chars.begin() + at, add.begin(), add.end());

    std::vector<size_t> after;
    auto out = encodeWithOffsets(text, &after);
    size_t last = at + add.size();
    size_t newCursor = last == 0 ? 0 : after[last - 1];
    return {std::move(out), newCursor};
}

std::optional<EditResult> deleteBefore(std::string_view raw, size_t cursor) {
    auto p = parse(raw);
    size_t at = unitIndexAt(p, cursor);
    if (at == 0) return std::nullopt;
    auto const& target = p.units[at - 1];
    // 1 バイトの普通の文字なら、ゲーム本来の処理に任せる
    if (target.rawEnd - target.rawStart <= 1 && !target.encoded) return std::nullopt;
    auto text = p.text();
    // 読みのある語から 1 文字消したら、読みは外す
    int g = text.chars[at - 1].group;
    if (g >= 0) {
        for (auto& c : text.chars) if (c.group == g) c.group = -1;
    }
    text.chars.erase(text.chars.begin() + (at - 1));
    std::vector<size_t> after;
    auto out = encodeWithOffsets(text, &after);
    size_t newCursor = at - 1 == 0 ? 0 : after[at - 2];
    return EditResult{std::move(out), newCursor};
}

} // namespace jp
