// Geode の画面（geode::Label）の日本語化と日本語表示
//
// geode::Label は CCLabelBMFont ではなく、Geode 独自のビットマップフォント描画。
// 日本語の字形がないので、Windows のフォントから日本語のビットマップフォント（.fnt + .png）を
// 作って「予備のフォント」として登録し、足りない文字をそこから描いてもらう。
#include <Geode/Geode.hpp>
#include <Geode/ui/Label.hpp>

#include <Windows.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>

#include "Translate.hpp"

using namespace geode::prelude;

namespace {

constexpr int kFontPx = 28;   // 字の大きさ（ピクセル）
constexpr int kOutline = 2;   // 黒フチの太さ
constexpr int kAtlasW = 2048; // 画像の横幅
constexpr int kCharsetVer = 1;

// 作る文字の一覧: かな・記号・全角英数・第一水準漢字・辞書で使う文字
std::vector<wchar_t> buildCharset() {
    std::set<wchar_t> set;
    auto range = [&](wchar_t a, wchar_t b) { for (wchar_t c = a; c <= b; ++c) set.insert(c); };
    range(0x3000, 0x30FF); // 記号・ひらがな・カタカナ
    range(0xFF01, 0xFF9F); // 全角英数・半角カナ
    range(0x2010, 0x2026); // ダッシュ・…
    range(0x2190, 0x2193); // 矢印
    set.insert(0x00D7);    // ×
    set.insert(0x203B);    // ※

    // 第一水準漢字（Shift_JIS の 0x889F〜0x9872）
    for (int lead = 0x88; lead <= 0x98; ++lead) {
        for (int trail = 0x40; trail <= 0xFC; ++trail) {
            if (trail == 0x7F) continue;
            char bytes[2] = {char(lead), char(trail)};
            wchar_t wc = 0;
            if (MultiByteToWideChar(932, MB_ERR_INVALID_CHARS, bytes, 2, &wc, 1) == 1 && wc >= 0x4E00) set.insert(wc);
        }
    }
    for (char32_t c : jp::dictChars()) {
        if (c >= 0x80 && c < 0x10000) set.insert(wchar_t(c));
    }
    return {set.begin(), set.end()};
}

// 1 方向の最大値フィルタ（フチを作る）
void dilate(std::vector<uint8_t>& a, int w, int h, int r) {
    std::vector<uint8_t> t(a.size());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint8_t m = 0;
            for (int k = std::max(0, x - r); k <= std::min(w - 1, x + r); ++k) m = std::max(m, a[y * w + k]);
            t[y * w + x] = m;
        }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint8_t m = 0;
            for (int k = std::max(0, y - r); k <= std::min(h - 1, y + r); ++k) m = std::max(m, t[k * w + x]);
            a[y * w + x] = m;
        }
}

// .fnt と .png を作る
bool generateFont(std::filesystem::path const& fntPath, std::filesystem::path const& pngPath, std::wstring const& face) {
    auto chars = buildCharset();

    HDC dc = CreateCompatibleDC(nullptr);
    HFONT font = CreateFontW(-kFontPx, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, face.c_str());
    auto oldFont = SelectObject(dc, font);
    TEXTMETRICW tm{};
    GetTextMetricsW(dc, &tm);
    int pad = kOutline + 1;
    int cellH = tm.tmHeight + pad * 2;

    // 置き場所を決める
    struct Glyph { wchar_t c; int x, y, w, adv; };
    std::vector<Glyph> glyphs;
    int x = 0, y = 0;
    for (wchar_t c : chars) {
        SIZE sz{};
        GetTextExtentPoint32W(dc, &c, 1, &sz);
        if (sz.cx <= 0) continue;
        int cw = sz.cx + pad * 2;
        if (x + cw > kAtlasW) { x = 0; y += cellH; }
        glyphs.push_back({c, x, y, cw, int(sz.cx)});
        x += cw;
    }
    int atlasH = y + cellH;

    // 白い字を黒い背景に描く
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = kAtlasW;
    bi.bmiHeader.biHeight = -atlasH;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp) {
        SelectObject(dc, oldFont);
        DeleteObject(font);
        DeleteDC(dc);
        return false;
    }
    auto oldBmp = SelectObject(dc, bmp);
    std::fill_n(static_cast<uint32_t*>(bits), size_t(kAtlasW) * atlasH, 0u);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    for (auto const& g : glyphs) TextOutW(dc, g.x + pad, g.y + pad, &g.c, 1);
    GdiFlush();

    size_t n = size_t(kAtlasW) * atlasH;
    std::vector<uint8_t> fill(n), edge(n);
    auto px = static_cast<uint8_t*>(bits);
    for (size_t i = 0; i < n; ++i) fill[i] = std::max({px[i * 4], px[i * 4 + 1], px[i * 4 + 2]});
    edge = fill;
    dilate(edge, kAtlasW, atlasH, kOutline);

    SelectObject(dc, oldBmp);
    SelectObject(dc, oldFont);
    DeleteObject(bmp);
    DeleteObject(font);
    DeleteDC(dc);

    // 白い字＋黒フチ（ストレートアルファ）
    std::vector<uint8_t> rgba(n * 4);
    for (size_t i = 0; i < n; ++i) {
        float af = fill[i] / 255.f, ao = edge[i] / 255.f;
        float a = af + ao * (1.f - af);
        uint8_t c = a > 0.f ? uint8_t(std::clamp(af / a, 0.f, 1.f) * 255.f) : 255;
        rgba[i * 4 + 0] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = c;
        rgba[i * 4 + 3] = uint8_t(std::clamp(a, 0.f, 1.f) * 255.f);
    }
    auto img = new CCImage();
    bool ok = img->initWithImageData(rgba.data(), int(rgba.size()), CCImage::kFmtRawData, kAtlasW, atlasH, 8)
        && img->saveToFile(pngPath.string().c_str(), false);
    img->release();
    if (!ok) return false;

    // BMFont 形式のテキスト
    std::string fnt;
    fnt += fmt::format("info face=\"karuwaka-jp\" size={} bold=1 italic=0 charset=\"\" unicode=1 stretchH=100 smooth=1 aa=1 padding=0,0,0,0 spacing=0,0\n", kFontPx);
    fnt += fmt::format("common lineHeight={} base={} scaleW={} scaleH={} pages=1 packed=0\n", int(tm.tmHeight), int(tm.tmAscent), kAtlasW, atlasH);
    fnt += fmt::format("page id=0 file=\"{}\"\n", pngPath.filename().string());
    fnt += fmt::format("chars count={}\n", glyphs.size());
    for (auto const& g : glyphs) {
        fnt += fmt::format("char id={} x={} y={} width={} height={} xoffset={} yoffset={} xadvance={} page=0 chnl=15\n",
            int(g.c), g.x, g.y, g.w, cellH, -pad, -pad, g.adv);
    }
    std::ofstream out(fntPath, std::ios::binary);
    out << fnt;
    return out.good();
}

// 予備のフォント（初めて必要になったときに読み込む。なければ作る）
geode::BitmapFont* fallbackFont() {
    static geode::BitmapFont* font = nullptr;
    static bool tried = false;
    if (tried) return font;
    tried = true;

    auto faceName = Mod::get()->getSettingValue<std::string>("font");
    if (faceName.empty()) faceName = "Meiryo";
    auto dir = std::filesystem::path(Mod::get()->getSaveDir().native()) / "fonts";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    auto key = std::hash<std::string>{}(fmt::format("{}|{}|{}|{}", faceName, kFontPx, kOutline, kCharsetVer)) & 0xffffffff;
    auto fnt = dir / fmt::format("jp_{:08x}.fnt", key);
    auto png = dir / fmt::format("jp_{:08x}.png", key);

    if (!std::filesystem::exists(fnt) || !std::filesystem::exists(png)) {
        auto wface = std::wstring(faceName.begin(), faceName.end());
        if (!generateFont(fnt, png, wface)) {
            log::warn("日本語フォントを作れませんでした");
            return nullptr;
        }
        log::info("日本語フォントを作りました: {}", fnt.string());
    }
    font = geode::BitmapFont::load(fnt.string());
    if (!font) log::warn("日本語フォントを読み込めませんでした");
    return font;
}

bool hasNonAscii(std::string_view s) {
    for (char c : s) if (static_cast<unsigned char>(c) >= 0x80) return true;
    return false;
}

// 日本語が入っていたら予備のフォントを登録する
void ensureFallback(geode::Label* label, std::string_view text) {
    if (!hasNonAscii(text)) return;
    auto font = fallbackFont();
    if (!font || !label->getFont(0)) return;
    for (size_t i = 0; i < 16; ++i) {
        auto f = label->getFont(i);
        if (!f) break;
        if (f == font) return;
    }
    label->registerFont(font);
}

constexpr char const* kOrigKey = "karuwaka-orig";

// 日本語化: 辞書にあれば置き換え、元の英語を覚えておく
std::string translateFor(geode::Label* label, std::string text) {
    if (jp::translateEnabled()) {
        if (auto ja = jp::translateUi(text)) {
            label->setUserObject(kOrigKey, CCString::create(text));
            return *ja;
        }
    }
    if (label->getUserObject(kOrigKey)) label->setUserObject(kOrigKey, nullptr);
    return text;
}

// protected の init を呼ぶための入り口
struct LabelAccess : geode::Label {
    using geode::Label::initWithString;
};

thread_local int g_inHook = 0; // 自分の呼び出しを訳し直さないため

void detourSetText(geode::Label* self, std::string text) {
    if (g_inHook) return self->setText(std::move(text));
    ++g_inHook;
    auto out = translateFor(self, std::move(text));
    ensureFallback(self, out);
    self->setText(std::move(out));
    --g_inHook;
}

// setString は CCLabelProtocol の仮想関数なので、this は CCLabelProtocol の部分を指して来る（MSVC の決まり）
void detourSetString(CCLabelProtocol* proto, char const* str) {
    if (g_inHook || !str) return proto->setString(str);
    auto self = static_cast<geode::Label*>(proto);
    ++g_inHook;
    auto out = translateFor(self, str);
    ensureFallback(self, out);
    proto->setString(out.c_str());
    --g_inHook;
}

void detourSetRichText(geode::Label* self, std::string text) {
    if (!g_inHook) ensureFallback(self, text);
    self->setRichText(std::move(text));
}

bool detourInitWithString(geode::Label* self, std::string text, geode::BitmapFont* font) {
    if (g_inHook) return static_cast<LabelAccess*>(self)->initWithString(std::move(text), font);
    ++g_inHook;
    auto out = translateFor(self, std::move(text));
    bool nonAscii = hasNonAscii(out);
    bool ok = static_cast<LabelAccess*>(self)->initWithString(std::move(out), font);
    if (ok && nonAscii) ensureFallback(self, "\x80");
    --g_inHook;
    return ok;
}

// Geode.dll が公開している関数を名前で探してフックする
template <class F>
void hookAt(char const* symbol, F detour, char const* name) {
    auto addr = GetProcAddress(GetModuleHandleW(L"Geode.dll"), symbol);
    if (!addr) {
        log::warn("{} の場所がわかりません", name);
        return;
    }
    if (auto res = Mod::get()->hook(reinterpret_cast<void*>(addr), detour, name); res.isErr()) {
        log::warn("{} をフックできません: {}", name, res.unwrapErr());
    }
}

} // namespace

$execute {
    hookAt("?setText@Label@geode@@QEAAXV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@@Z",
        &detourSetText, "geode::Label::setText");
    hookAt("?setRichText@Label@geode@@QEAAXV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@@Z",
        &detourSetRichText, "geode::Label::setRichText");
    hookAt("?initWithString@Label@geode@@IEAA_NV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@PEAVBitmapFont@2@@Z",
        &detourInitWithString, "geode::Label::initWithString");
    hookAt("?setString@Label@geode@@UEAAXPEBD@Z", &detourSetString, "geode::Label::setString");
}

// 日本語化を切り替えたとき、Geode のラベルも作り直す（LabelHook.cpp から呼ぶ）
void jpRetranslateGeodeLabel(CCNode* node) {
    auto label = typeinfo_cast<geode::Label*>(node);
    if (!label) return;
    std::string src;
    if (auto orig = typeinfo_cast<CCString*>(label->getUserObject(kOrigKey))) src = orig->getCString();
    else src = std::string(label->getText());
    label->setText(std::move(src));
}
