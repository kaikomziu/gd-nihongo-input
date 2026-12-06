// ホーム画面のカスタム（ボタンの並べ替え・非表示）
//
// ホーム画面（MenuLayer）の各メニューにあるボタンを、ほかの MOD が足したものも含めて集めておき、
// karuwaka menu から「隠す」「並べ替え」を選べるようにする。保存は saved value:
//   home-hidden            … 隠すボタンの「メニュー名/ボタンID」の一覧
//   home-order:<メニュー名> … そのメニューのボタンIDの並び
#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/ui/Layout.hpp>

#include <algorithm>

#include "Cfg.hpp"
#include "Menu.hpp"

using namespace geode::prelude;

namespace {

// 並べ替え・非表示の対象にするメニュー
constexpr char const* kMenus[] = {
    "main-menu", "bottom-menu", "right-side-menu", "profile-menu", "social-media-menu", "more-games-menu", "close-menu",
};

struct Seen {
    std::string menu;
    std::string id;
};
std::vector<Seen> g_seen; // 最後にホーム画面を開いたときにあったボタン

std::vector<std::string> hiddenList() { return Mod::get()->getSavedValue<std::vector<std::string>>("home-hidden", {}); }

std::vector<std::string> orderOf(std::string const& menu) {
    return Mod::get()->getSavedValue<std::vector<std::string>>("home-order:" + menu, {});
}

// いまのボタンの並び（保存した並び → まだ並びにないもの の順）
std::vector<std::string> currentOrder(std::string const& menu) {
    auto saved = orderOf(menu);
    std::vector<std::string> out;
    for (auto const& id : saved) {
        bool exists = std::any_of(g_seen.begin(), g_seen.end(), [&](Seen const& s) { return s.menu == menu && s.id == id; });
        if (exists) out.push_back(id);
    }
    for (auto const& s : g_seen) {
        if (s.menu == menu && std::find(out.begin(), out.end(), s.id) == out.end()) out.push_back(s.id);
    }
    return out;
}

void collect(MenuLayer* layer) {
    g_seen.clear();
    for (auto menuId : kMenus) {
        auto menu = layer->getChildByID(menuId);
        if (!menu) continue;
        for (auto child : CCArrayExt<CCNode*>(menu->getChildren())) {
            auto const& id = child->getID();
            if (id.empty()) continue;
            g_seen.push_back({menuId, id});
        }
    }
}

void apply(MenuLayer* layer) {
    auto hidden = hiddenList();
    for (auto menuId : kMenus) {
        auto menu = layer->getChildByID(menuId);
        if (!menu) continue;
        // 並び: 保存した順に z を振る（ないものは後ろ）
        auto order = currentOrder(menuId);
        int z = 0;
        for (auto const& id : order) {
            if (auto node = menu->getChildByID(id)) menu->reorderChild(node, z);
            ++z;
        }
        // 非表示
        for (auto child : CCArrayExt<CCNode*>(menu->getChildren())) {
            auto key = std::string(menuId) + "/" + child->getID();
            bool hide = std::find(hidden.begin(), hidden.end(), key) != hidden.end();
            // 自分で隠したものだけ戻す（ほかの MOD が隠したものには触らない）
            if (hide) {
                if (child->isVisible()) child->setUserObject("hidden-by-karuwaka"_spr, CCBool::create(true));
                child->setVisible(false);
            }
            else if (child->getUserObject("hidden-by-karuwaka"_spr)) {
                child->setUserObject("hidden-by-karuwaka"_spr, nullptr);
                child->setVisible(true);
            }
        }
        if (auto layout = typeinfo_cast<AxisLayout*>(menu->getLayout())) layout->ignoreInvisibleChildren(true);
        menu->sortAllChildren();
        menu->updateLayout();
    }
}

MenuLayer* currentMenuLayer() {
    auto scene = CCDirector::sharedDirector()->getRunningScene();
    return scene ? scene->getChildByType<MenuLayer>(0) : nullptr;
}

} // namespace

// ---------- メニューから使う ----------

// ボタンの一覧（メニュー名・ID・隠しているか）。メニューの中の並び順

std::vector<JpHomeButton> jpHomeButtons() {
    std::vector<JpHomeButton> out;
    auto hidden = hiddenList();
    for (auto menuId : kMenus) {
        for (auto const& id : currentOrder(menuId)) {
            auto key = std::string(menuId) + "/" + id;
            out.push_back({menuId, id, std::find(hidden.begin(), hidden.end(), key) != hidden.end()});
        }
    }
    return out;
}

void jpHomeSetHidden(std::string const& menu, std::string const& id, bool hide) {
    auto list = hiddenList();
    auto key = menu + "/" + id;
    std::erase(list, key);
    if (hide) list.push_back(key);
    Mod::get()->setSavedValue("home-hidden", list);
    if (auto layer = currentMenuLayer()) apply(layer);
}

// dir: -1 で前（左・上）へ、+1 で後ろへ
void jpHomeMove(std::string const& menu, std::string const& id, int dir) {
    auto order = currentOrder(menu);
    auto it = std::find(order.begin(), order.end(), id);
    if (it == order.end()) return;
    auto i = size_t(it - order.begin());
    auto j = int(i) + dir;
    if (j < 0 || j >= int(order.size())) return;
    std::swap(order[i], order[size_t(j)]);
    Mod::get()->setSavedValue("home-order:" + menu, order);
    if (auto layer = currentMenuLayer()) apply(layer);
}

void jpHomeReset() {
    Mod::get()->setSavedValue("home-hidden", std::vector<std::string>{});
    for (auto menuId : kMenus) Mod::get()->setSavedValue("home-order:" + std::string(menuId), std::vector<std::string>{});
    if (auto layer = currentMenuLayer()) apply(layer);
}

// ほかの MOD がボタンを足し終わってから集めて当てはめる（いちばん外側で包む）
class $modify(HLMenuLayer, MenuLayer) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("MenuLayer::init", Priority::First);
    }

    bool init() {
        if (!MenuLayer::init()) return false;
        collect(this);
        apply(this);
        // MOD によっては次のフレームでボタンを足すので、もう一度
        Loader::get()->queueInMainThread([self = WeakRef(this)] {
            auto layer = self.lock();
            if (!layer) return;
            collect(layer.data());
            apply(layer.data());
        });
        return true;
    }
};
