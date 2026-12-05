// クリック音のカスタム・メニュー背景の変更
//
// クリック音: ジャンプボタンを押したときに音を鳴らす。GD に入っている効果音か、
//   MOD のセーブフォルダの clicks に置いた click.ogg / click.wav / click.mp3（カスタム）から選ぶ。
// メニュー背景: ホーム画面の背景の絵を、GD の背景 1〜59 番かランダムに変える。
#include <Geode/Geode.hpp>

#include "Cfg.hpp"
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/MenuGameLayer.hpp>
#include <Geode/ui/Notification.hpp>

#include <filesystem>
#include <random>
#include <unordered_set>

using namespace geode::prelude;

namespace {

bool ja() { return jp::flag("translate"); }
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
    int i = int(jp::integer("click-sound"));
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
    int bg = int(jp::integer("menu-bg"));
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

} // namespace

void jpOpenClickFolder() {
    utils::file::openFolder(clickDir().string());
}

// クリック音の候補の名前（メニューの表示用）
std::string jpClickSoundName() {
    int i = int(jp::integer("click-sound"));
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
        float vol = float(jp::num("click-volume"));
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
