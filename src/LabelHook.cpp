// 表示側: CCLabelBMFont（ゲーム中のほぼすべての文字）に日本語が入っていたら、
// ビットマップフォントの文字を隠し、Windows のフォントで描いた画像を代わりに表示する。
//
// CCLabelBMFont は CCSpriteBatchNode なので子のスプライトしか描かない。
// そこで CCSpriteBatchNode::visit をフックして、日本語のラベルだけ自前の画像を描く。
#include <Geode/Geode.hpp>
#include <Geode/modify/CCLabelBMFont.hpp>
#include <Geode/modify/CCSpriteBatchNode.hpp>
#include <Geode/binding/CCTextInputNode.hpp>

#include <Windows.h>

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

#include "codec.hpp"
#include "Translate.hpp"
#include "Cfg.hpp"

using namespace geode::prelude;

namespace {

// setString の中から updateLabel が呼ばれる入れ子を数える（二重処理を防ぐ）
int g_depth = 0;
// 日本語を表示中のラベル（visit のたびに全部のバッチノードで型を調べないため）
std::unordered_set<CCNode*> g_active;

// 描いた文字の画像の使い回し（同じ文字・フォント・大きさなら作り直さない）
std::unordered_map<std::string, Ref<CCTexture2D>> g_texCache;
constexpr size_t kTexCacheMax = 400;

CCTexture2D* cachedTexture(std::string const& key) {
    auto it = g_texCache.find(key);
    return it != g_texCache.end() ? it->second.data() : nullptr;
}

void storeTexture(std::string const& key, CCTexture2D* tex) {
    if (g_texCache.size() >= kTexCacheMax) {
        // いっぱいになったら、ほかで使われていないものを捨てる
        for (auto it = g_texCache.begin(); it != g_texCache.end();) {
            if (it->second->retainCount() <= 1) it = g_texCache.erase(it);
            else ++it;
        }
    }
    g_texCache[key] = tex;
}

struct FontStyle {
    float sizeRatio; // 行の高さに対する文字サイズ
    bool outline;    // 黒いフチを付けるか
    bool bold;
    bool gold;       // 金色にするか
};

FontStyle styleFor(std::string const& fnt) {
    if (fnt.find("goldFont") != std::string::npos) return {0.62f, true, true, true};
    if (fnt.find("bigFont") != std::string::npos) return {0.62f, true, true, false};
    if (fnt.find("chatFont") != std::string::npos) return {0.78f, false, false, false};
    return {0.7f, false, false, false};
}

ccColor3B mul(ccColor3B a, ccColor3B b) {
    return {
        GLubyte(a.r * b.r / 255),
        GLubyte(a.g * b.g / 255),
        GLubyte(a.b * b.b / 255),
    };
}

std::wstring widen(std::string const& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

// 文字列を GDI で描いて RGBA のテクスチャにする（白い文字＋黒いフチ、ストレートアルファ）
CCTexture2D* renderText(
    std::wstring const& text, std::wstring const& face, int px, bool bold,
    CCTextAlignment align, int wrapPx, int outlinePx
) {
    if (text.empty() || px <= 0) return nullptr;

    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return nullptr;
    HFONT font = CreateFontW(
        -px, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, face.c_str()
    );
    HGDIOBJ oldFont = SelectObject(dc, font);

    UINT fmt = DT_NOPREFIX | DT_EXPANDTABS;
    if (align == kCCTextAlignmentCenter) fmt |= DT_CENTER;
    else if (align == kCCTextAlignmentRight) fmt |= DT_RIGHT;
    else fmt |= DT_LEFT;
    if (wrapPx > 0) fmt |= DT_WORDBREAK;

    RECT calc{0, 0, wrapPx > 0 ? wrapPx : 0, 0};
    DrawTextW(dc, text.c_str(), int(text.size()), &calc, fmt | DT_CALCRECT);
    int pad = outlinePx + 2;
    int textW = std::max<int>(1, calc.right - calc.left);
    int textH = std::max<int>(1, calc.bottom - calc.top);
    if (wrapPx > 0) textW = std::max(textW, wrapPx);
    int w = textW + pad * 2;
    int h = textH + pad * 2;
    if (w > 8192 || h > 8192) {
        SelectObject(dc, oldFont);
        DeleteObject(font);
        DeleteDC(dc);
        return nullptr;
    }

    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h; // 上から下へ
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) {
        SelectObject(dc, oldFont);
        DeleteObject(font);
        DeleteDC(dc);
        return nullptr;
    }
    HGDIOBJ oldBmp = SelectObject(dc, bmp);
    std::memset(bits, 0, size_t(w) * h * 4);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    RECT draw{pad, pad, pad + textW, pad + textH};
    DrawTextW(dc, text.c_str(), int(text.size()), &draw, fmt);
    GdiFlush();

    // 文字の濃さ（0〜255）
    auto src = static_cast<uint8_t const*>(bits);
    std::vector<uint8_t> fill(size_t(w) * h);
    for (size_t i = 0; i < fill.size(); ++i) {
        fill[i] = std::max({src[i * 4], src[i * 4 + 1], src[i * 4 + 2]});
    }

    // フチ: 文字の濃さを四角く広げる（横 → 縦の順で最大値）
    std::vector<uint8_t> edge;
    if (outlinePx > 0) {
        std::vector<uint8_t> tmp(fill.size());
        edge.assign(fill.size(), 0);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                uint8_t m = 0;
                for (int k = std::max(0, x - outlinePx); k <= std::min(w - 1, x + outlinePx); ++k) {
                    m = std::max(m, fill[size_t(y) * w + k]);
                }
                tmp[size_t(y) * w + x] = m;
            }
        }
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                uint8_t m = 0;
                for (int k = std::max(0, y - outlinePx); k <= std::min(h - 1, y + outlinePx); ++k) {
                    m = std::max(m, tmp[size_t(k) * w + x]);
                }
                edge[size_t(y) * w + x] = m;
            }
        }
    }

    std::vector<uint8_t> rgba(size_t(w) * h * 4);
    for (size_t i = 0; i < fill.size(); ++i) {
        float af = fill[i] / 255.f;
        float ao = edge.empty() ? 0.f : edge[i] / 255.f;
        float a = af + ao * (1.f - af);
        uint8_t c = a > 0.f ? uint8_t(std::clamp(af / a, 0.f, 1.f) * 255.f) : 255;
        rgba[i * 4 + 0] = c;
        rgba[i * 4 + 1] = c;
        rgba[i * 4 + 2] = c;
        rgba[i * 4 + 3] = uint8_t(std::clamp(a, 0.f, 1.f) * 255.f);
    }

    SelectObject(dc, oldBmp);
    SelectObject(dc, oldFont);
    DeleteObject(bmp);
    DeleteObject(font);
    DeleteDC(dc);

    auto tex = new CCTexture2D();
    if (!tex->initWithData(rgba.data(), kCCTexture2DPixelFormat_RGBA8888, w, h, CCSize(float(w), float(h)))) {
        tex->release();
        return nullptr;
    }
    tex->setAntiAliasTexParameters();
    tex->autorelease();
    return tex;
}

} // namespace

class $modify(JPLabel, CCLabelBMFont) {
    struct Fields {
        Ref<CCSprite> sprite;  // 日本語を描いた画像
        std::string key;       // 作ったときの条件（同じなら作り直さない）
        bool gold = false;
        bool active = false;   // 画像で描いているか
        std::string orig;      // 日本語化する前の英語（設定を切り替えたときに戻す用）
    };

    // 日本語化: 辞書にある英語なら日本語に置き換えた文字列を返す
    std::optional<std::string> jpTranslate(char const* str) {
        if (!str || !jp::translateEnabled()) return std::nullopt;
        // 入力欄の文字は、打った文字なので訳さない（プレースホルダだけ訳す）
        CCNode* p = this->getParent();
        for (int i = 0; p && i < 5; ++i, p = p->getParent()) {
            if (auto input = typeinfo_cast<CCTextInputNode*>(p)) {
                if (input->m_caption != str) return std::nullopt;
                break;
            }
        }
        if (this->getIsBatched()) {
            // まとめ描きのラベルは日本語を描けないので訳さない（記録だけ）
            if (!jp::translateUi(str)) return std::nullopt;
            jp::noteUntranslated(str, true);
            return std::nullopt;
        }
        return jp::translateUi(str);
    }

    bool initWithString(char const* str, char const* fnt, float width, CCTextAlignment align, CCPoint offset) {
        auto ja = this->jpTranslate(str);
        bool ok = CCLabelBMFont::initWithString(ja ? ja->c_str() : str, fnt, width, align, offset);
        if (ok) m_fields->orig = ja ? str : "";
        return ok;
    }

    void setString(char const* str, bool needUpdateLabel) {
        auto ja = this->jpTranslate(str);
        m_fields->orig = ja ? str : "";
        ++g_depth;
        CCLabelBMFont::setString(ja ? ja->c_str() : str, needUpdateLabel);
        --g_depth;
        if (g_depth == 0) this->jpRefresh();
    }

    // 日本語化の設定が変わったとき、元の英語から作り直す
    void jpRetranslate() {
        std::string src = m_fields->orig.empty() ? std::string(this->getString()) : m_fields->orig;
        this->setString(src.c_str(), true);
    }

    void updateLabel() {
        ++g_depth;
        CCLabelBMFont::updateLabel();
        --g_depth;
        if (g_depth == 0) this->jpRefresh();
    }

    // CCSpriteBatchNode::visit から呼ばれる。描いたら true
    bool jpDraw() {
        if (!jp::mayNeedDecode(m_sInitialStringUTF8)) {
            g_active.erase(this);
            return false;
        }
        auto f = m_fields.self();
        if (!f->active || !f->sprite) {
            g_active.erase(this);
            return false;
        }
        if (!this->isVisible()) return true;

        kmGLPushMatrix();
        this->transform();
        ccColor3B color = this->getDisplayedColor();
        if (f->gold) color = mul(color, {255, 214, 70});
        f->sprite->setColor(color);
        f->sprite->setOpacity(this->getDisplayedOpacity());
        f->sprite->visit();
        kmGLPopMatrix();
        return true;
    }

    void jpRefresh() {
        // RobTop の「まとめ描き」ラベルは別の場所で描かれるので対象外
        if (this->getIsBatched()) return;
        std::string raw = m_sInitialStringUTF8;
        if (!jp::mayNeedDecode(raw)) return;

        auto parsed = jp::parse(raw);
        auto f = m_fields.self();
        if (!parsed.changed || !m_pConfiguration) {
            f->active = false;
            return;
        }
        auto utf8 = jp::toUtf8(parsed.text().str());

        auto style = styleFor(m_sFntFile);
        auto mod = Mod::get();
        auto fontName = jp::text("font");
        if (fontName.empty()) fontName = "Meiryo";
        float userScale = static_cast<float>(jp::num("font-scale"));
        bool outline = jp::flag("outline") && style.outline;

        float csf = CC_CONTENT_SCALE_FACTOR();
        float lineH = m_pConfiguration->m_nCommonHeight / csf;
        float fontPts = std::max(4.f, lineH * style.sizeRatio * userScale);
        int px = std::max(6, int(fontPts * csf + 0.5f));
        int outlinePx = outline ? std::max(1, int(px * 0.09f + 0.5f)) : 0;
        int wrapPx = m_fWidth > 0.f ? int(m_fWidth * csf) : 0;

        auto key = fmt::format("{}|{}|{}|{}|{}|{}|{}", utf8, fontName, px, outlinePx, wrapPx, style.bold, int(m_pAlignment));
        if (!f->sprite || f->key != key) {
            auto tex = cachedTexture(key);
            if (!tex) {
                tex = renderText(widen(utf8), widen(fontName), px, style.bold, m_pAlignment, wrapPx, outlinePx);
                if (tex) storeTexture(key, tex);
            }
            if (!tex) {
                f->active = false;
                return;
            }
            f->sprite = CCSprite::createWithTexture(tex);
            f->key = key;
        }
        f->gold = style.gold;
        f->active = true;
        g_active.insert(this);

        // 大きさ: 幅は画像に合わせ、高さは元のフォントの行数ぶん
        auto size = f->sprite->getContentSize();
        int lines = 1;
        for (char c : utf8) if (c == '\n') ++lines;
        float h = std::max(lineH * lines, size.height * 0.75f);
        float w = size.width;
        this->setContentSize({w, h});
        f->sprite->setAnchorPoint({0.5f, 0.5f});
        f->sprite->setPosition({w / 2, h / 2});

        this->jpHideChars(parsed, raw, w);
    }

    // ビットマップの文字を隠し、カーソル位置の計算がだいたい合うように並べ直す
    void jpHideChars(jp::Parsed const& parsed, std::string const& raw, float width) {
        auto children = this->getChildren();
        if (!children) return;

        // 1 行で、生文字列が ASCII だけのときだけ並べ直す（添字と文字が 1 対 1）
        bool canMap = m_fWidth <= 0.f;
        for (char c : raw) {
            if (static_cast<unsigned char>(c) >= 0x80 || c == '\n') canMap = false;
        }

        std::vector<float> xs;
        if (canMap) {
            // 文字ごとのおおよその幅（半角 0.5、全角 1）で左右の位置を出す
            std::vector<float> left(parsed.units.size()), right(parsed.units.size());
            float total = 0.f;
            for (size_t i = 0; i < parsed.units.size(); ++i) {
                left[i] = total;
                total += parsed.units[i].cp < 0x80 ? 0.5f : 1.f;
                right[i] = total;
            }
            float scale = total > 0.f ? width / total : 0.f;
            xs.assign(raw.size(), 0.f);
            for (size_t i = 0; i < parsed.units.size(); ++i) {
                auto const& u = parsed.units[i];
                for (size_t r = u.rawStart; r < u.rawEnd && r < raw.size(); ++r) {
                    float x = (left[i] + right[i]) / 2;
                    if (u.encoded && r == u.rawStart && raw[r] == jp::kOpen) x = left[i];
                    else if (u.encoded && r + 1 == u.rawEnd && raw[r] == jp::kClose) x = right[i];
                    xs[r] = x * scale;
                }
            }
        }

        for (auto child : CCArrayExt<CCNode*>(children)) {
            auto spr = typeinfo_cast<CCSprite*>(child);
            if (!spr) continue;
            spr->setVisible(false);
            int tag = spr->getTag();
            if (canMap && tag >= 0 && static_cast<size_t>(tag) < xs.size()) {
                spr->setPositionX(xs[tag]);
            }
        }
    }
};

class $modify(JPBatchNode, CCSpriteBatchNode) {
    void visit() {
        if (!g_active.empty() && g_active.contains(this)) {
            if (auto label = typeinfo_cast<CCLabelBMFont*>(static_cast<CCNode*>(this))) {
                if (static_cast<JPLabel*>(label)->jpDraw()) return;
            }
            else {
                g_active.erase(this);
            }
        }
        CCSpriteBatchNode::visit();
    }
};

namespace {
void retranslateTree(CCNode* node) {
    if (!node) return;
    if (auto label = typeinfo_cast<CCLabelBMFont*>(node)) {
        static_cast<JPLabel*>(label)->jpRetranslate();
    }
    else {
        jpRetranslateGeodeLabel(node);
    }
    if (auto children = node->getChildren()) {
        for (auto child : CCArrayExt<CCNode*>(children)) retranslateTree(child);
    }
}
} // namespace

void jpRetranslateScene() {
    retranslateTree(CCDirector::sharedDirector()->getRunningScene());
}
