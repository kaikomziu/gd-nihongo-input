// クリック音のカスタム・メニュー背景の変更・レベルのプレビュー
//
// クリック音: ジャンプボタンを押したときに音を鳴らす。GD に入っている効果音か、
//   MOD のセーブフォルダの clicks に置いた click.ogg / click.wav / click.mp3（カスタム）から選ぶ。
// メニュー背景: ホーム画面の背景の絵を、GD の背景 1〜59 番かランダムに変える。
// プレビュー: ダウンロード済みのレベルの全体の形を、点で描いた簡易図で見る（トゲは赤、ポータルは色つき）。
#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/MenuGameLayer.hpp>
#include <Geode/ui/Notification.hpp>

#include <filesystem>
#include <random>
#include <unordered_set>

using namespace geode::prelude;

namespace {

bool ja() { return Mod::get()->getSettingValue<bool>("translate"); }
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

// ---------- クリック音 ----------
// 0 はなし、1 はカスタム、2 から GD の効果音
char const* const kClickSounds[] = {
    "", "custom", "playSound_01.ogg", "counter003.ogg", "crystal01.ogg", "gold02.ogg",
    "chestClick.ogg", "door001.ogg", "secretKey.ogg", "buyItem01.ogg",
};

std::filesystem::path clickDir() {
    auto dir = std::filesystem::path(Mod::get()->getSaveDir().native()) / "clicks";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

std::string clickSoundPath() {
    int i = int(Mod::get()->getSettingValue<int64_t>("click-sound"));
    if (i <= 0 || i >= int(std::size(kClickSounds))) return "";
    if (i == 1) {
        for (char const* name : {"click.ogg", "click.wav", "click.mp3"}) {
            auto p = clickDir() / name;
            if (std::filesystem::exists(p)) return p.string();
        }
        return "";
    }
    return kClickSounds[i];
}

// ---------- メニュー背景 ----------
void applyMenuBackground(MenuGameLayer* layer) {
    int bg = int(Mod::get()->getSettingValue<int64_t>("menu-bg"));
    if (bg == 0 || !layer || !layer->m_backgroundSprite) return;
    static std::mt19937 rng{std::random_device{}()};
    if (bg < 0) bg = std::uniform_int_distribution<int>(1, 59)(rng);
    bg = std::clamp(bg, 1, 59);
    auto tex = CCTextureCache::sharedTextureCache()->addImage(fmt::format("game_bg_{:02}_001.png", bg).c_str(), false);
    if (!tex) return;
    auto spr = layer->m_backgroundSprite;
    auto rect = spr->getTextureRect();
    spr->setTexture(tex);
    ccTexParams params{GL_LINEAR, GL_LINEAR, GL_REPEAT, GL_REPEAT};
    tex->setTexParameters(&params);
    spr->setTextureRect(rect);
}

// ---------- レベルのプレビュー ----------
std::unordered_set<int> const& hazardIds() {
    static std::unordered_set<int> const s = {
        8, 39, 103, 144, 145, 177, 178, 179, 205, 216, 217, 218, 363, 364, 365, 392, 446, 447, 458, 459,
        667, 720, 989, 991, 1715, 1716, 1717, 1718, 1719, 1720, 1721, 1722, 1723, 1724, 1725, 1726, 1727,
        1728, 1729, 1730, 1731, 1732, 1733, 1889, 1890, 1891, 1892,
        88, 89, 98, 183, 184, 185, 186, 187, 188, 397, 398, 399, 678, 679, 680, 740, 741, 742, 1619, 1620,
        1701, 1702, 1703, 1705, 1706, 1707, 1708, 1709, 1710, 1734, 1735, 1736,
    };
    return s;
}

std::unordered_set<int> const& portalIds() {
    static std::unordered_set<int> const s = {
        10, 11, 12, 13, 45, 46, 47, 99, 101, 111, 200, 201, 202, 203, 286, 287, 660, 745, 747, 749,
        1331, 1334, 1933, 2926, 31,
    };
    return s;
}

struct PreviewObj {
    float x, y;
    int id;
};

// レベルの文字列からオブジェクトの ID と位置を取り出す
std::vector<PreviewObj> parseLevel(GJGameLevel* level) {
    std::vector<PreviewObj> out;
    std::string raw = level->m_levelString;
    if (raw.empty()) return out;
    std::string data = raw;
    if (!raw.starts_with("k") && raw.find(';') == std::string::npos) data = ZipUtils::decompressString(raw, false, 0);
    if (data.empty()) return out;
    size_t pos = data.find(';'); // 最初の区切りまではレベルの設定
    if (pos == std::string::npos) return out;
    ++pos;
    while (pos < data.size()) {
        size_t end = data.find(';', pos);
        if (end == std::string::npos) end = data.size();
        std::string_view obj(data.data() + pos, end - pos);
        int id = 0;
        float x = 0.f, y = 0.f;
        bool hasId = false;
        size_t i = 0;
        while (i < obj.size()) {
            size_t c1 = obj.find(',', i);
            if (c1 == std::string_view::npos) break;
            size_t c2 = obj.find(',', c1 + 1);
            if (c2 == std::string_view::npos) c2 = obj.size();
            auto key = obj.substr(i, c1 - i);
            auto val = std::string(obj.substr(c1 + 1, c2 - c1 - 1));
            if (key == "1") { id = std::atoi(val.c_str()); hasId = true; }
            else if (key == "2") x = float(std::atof(val.c_str()));
            else if (key == "3") y = float(std::atof(val.c_str()));
            i = c2 + 1;
        }
        if (hasId) out.push_back({x, y, id});
        pos = end + 1;
    }
    return out;
}

class PreviewPopup : public Popup {
    bool init(GJGameLevel* level) {
        if (!Popup::init(440.f, 200.f, "GJ_square05.png")) return false;
        auto size = m_mainLayer->getContentSize();
        auto title = CCLabelBMFont::create(fmt::format("{}: {}", ja() ? "プレビュー" : "Preview", std::string(level->m_levelName)).c_str(), "goldFont.fnt");
        title->setScale(0.55f);
        float maxW = size.width - 60.f;
        if (title->getScaledContentSize().width > maxW) title->setScale(0.55f * maxW / title->getScaledContentSize().width);
        title->setPosition({size.width / 2, size.height - 18.f});
        m_mainLayer->addChild(title);

        auto objs = parseLevel(level);
        if (objs.empty()) {
            auto l = CCLabelBMFont::create(tr("先にレベルをダウンロードしてください", "Download the level first"), "chatFont.fnt");
            l->setScale(0.7f);
            l->setPosition({size.width / 2, size.height / 2});
            m_mainLayer->addChild(l);
            return true;
        }

        // 範囲を求めて、枠いっぱいに縮めて描く
        float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
        for (auto const& o : objs) {
            minX = std::min(minX, o.x); maxX = std::max(maxX, o.x);
            minY = std::min(minY, o.y); maxY = std::max(maxY, o.y);
        }
        minY = std::min(minY, 0.f);
        float areaW = size.width - 30.f, areaH = size.height - 70.f;
        float sx = areaW / std::max(1.f, maxX - minX), sy = areaH / std::max(300.f, maxY - minY);

        auto bg = CCLayerColor::create({0, 0, 0, 140}, areaW + 10.f, areaH + 10.f);
        bg->setPosition({10.f, 30.f});
        m_mainLayer->addChild(bg);

        auto draw = CCDrawNode::create();
        draw->setPosition({15.f, 35.f});
        m_mainLayer->addChild(draw);
        auto const& hazards = hazardIds();
        auto const& portals = portalIds();
        // 描く数が多すぎないように間引く（最大 30,000 点）
        size_t step = std::max<size_t>(1, objs.size() / 30000);
        for (size_t i = 0; i < objs.size(); i += step) {
            auto const& o = objs[i];
            CCPoint p{(o.x - minX) * sx, (o.y - minY) * sy};
            ccColor4F col{1.f, 1.f, 1.f, 0.35f};
            float r = 0.6f;
            if (hazards.contains(o.id)) { col = {1.f, 0.3f, 0.3f, 0.9f}; r = 0.8f; }
            else if (portals.contains(o.id)) { col = {0.4f, 0.8f, 1.f, 1.f}; r = 1.4f; }
            draw->drawDot(p, r, col);
        }

        auto info = CCLabelBMFont::create(
            (ja() ? fmt::format("オブジェクト {} 個   白: ブロックなど  赤: トゲ・ノコギリ  青: ポータル・開始位置", objs.size())
                  : fmt::format("{} objects   white: blocks  red: hazards  blue: portals / start pos", objs.size())).c_str(),
            "chatFont.fnt");
        info->setScale(0.45f);
        info->setColor({170, 170, 185});
        info->setPosition({size.width / 2, 16.f});
        m_mainLayer->addChild(info);
        return true;
    }

public:
    static PreviewPopup* create(GJGameLevel* level) {
        auto ret = new PreviewPopup();
        if (ret->init(level)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

} // namespace

void jpOpenLevelPreview(GJGameLevel* level) {
    if (!level) return;
    if (auto p = PreviewPopup::create(level)) p->show();
}

void jpOpenClickFolder() {
    utils::file::openFolder(clickDir().string());
}

// クリック音の候補の名前（メニューの表示用）
std::string jpClickSoundName() {
    int i = int(Mod::get()->getSettingValue<int64_t>("click-sound"));
    if (i <= 0 || i >= int(std::size(kClickSounds))) return ja() ? "なし" : "Off";
    if (i == 1) return ja() ? "カスタム" : "Custom";
    std::string n = kClickSounds[i];
    return n.substr(0, n.find('.'));
}

int jpClickSoundCount() { return int(std::size(kClickSounds)); }

class $modify(CSBaseLayer, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
        if (!down || button != 1 || !PlayLayer::get()) return;
        auto path = clickSoundPath();
        if (path.empty()) return;
        float vol = float(Mod::get()->getSettingValue<double>("click-volume"));
        FMODAudioEngine::sharedEngine()->playEffect(path, 1.f, 0.f, vol);
    }
};

class $modify(BGMenuGameLayer, MenuGameLayer) {
    bool init() {
        if (!MenuGameLayer::init()) return false;
        applyMenuBackground(this);
        return true;
    }
};
