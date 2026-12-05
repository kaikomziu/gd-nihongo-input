// Level Thumbnails（cdc.level_thumbnails）を入れる手伝い
//
// Level Thumbnails は GD のバージョンごとに作られる MOD で、別の GD 用の版は読み込めない（読み込ませると落ちる）。
// ここでは Geode の MOD 一覧に「今の GD に対応した版」があるかを調べ、あれば Geode のインストール画面を開く。
// 入れてあるのに読み込めていないときは、対応版が出たら起動時にお知らせする。
#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/web.hpp>

#include "Cfg.hpp"

using namespace geode::prelude;

namespace {

constexpr char const* kLtId = "cdc.level_thumbnails";
constexpr char const* kLtPage = "https://github.com/Level-Thumbnails/level-thumbs-mod";

bool ja() { return jp::flag("translate"); }
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

// Geode の MOD 一覧に、今の GD（Windows）で使える版があるか調べる。結果の版（なければ空）を done に渡す
void checkCompatible(std::function<void(std::string)> done) {
    auto url = fmt::format("https://api.geode-sdk.org/v1/mods/{}/versions/latest?gd={}&platforms=win", kLtId, GEODE_GD_VERSION_STRING);
    web::WebRequest req;
    req.userAgent("karuwaka-super-mod");
    req.timeout(asp::Duration::fromSecs(15));
    async::spawn(req.get(url), [done](web::WebResponse res) {
        std::string version;
        if (res.ok()) {
            if (auto json = res.json()) {
                version = json.unwrap()["payload"]["version"].asString().unwrapOr("");
            }
        }
        done(version);
    });
}

} // namespace

void jpOpenLevelThumbnails() {
    Notification::create(tr("Level Thumbnails の対応版を確認中...", "Checking Level Thumbnails..."), NotificationIcon::Loading)->show();
    checkCompatible([](std::string version) {
        if (!version.empty()) {
            // Geode のインストール画面（必要な MOD もまとめて入れてくれる）
            (void)geode::openInfoPopup(kLtId);
            return;
        }
        auto text = ja()
            ? fmt::format("Level Thumbnails には、まだ GD {} に対応した版がありません\n（今あるのは GD 2.2081 用です）。\n対応版が出たら、ここから入れられます。", GEODE_GD_VERSION_STRING)
            : fmt::format("Level Thumbnails has no version for GD {} yet\n(the current one is for GD 2.2081).\nYou can install it from here once it's updated.", GEODE_GD_VERSION_STRING);
        createQuickPopup("Level Thumbnails", text, tr("閉じる", "Close"), tr("GitHub を開く", "Open GitHub"),
            [](FLAlertLayer*, bool open) {
                if (open) utils::web::openLinkInBrowser(kLtPage);
            });
    });
}

// 入れてあるのに読み込めていないとき、対応版が出たら起動時に一度だけ知らせる
class $modify(LTMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        static bool checked = false;
        auto loader = Loader::get();
        if (!checked && loader->isModInstalled(kLtId) && !loader->isModLoaded(kLtId)) {
            checked = true;
            checkCompatible([](std::string version) {
                if (version.empty()) return;
                Notification::create(ja() ? fmt::format("Level Thumbnails の GD 対応版（{}）が出ました。karuwaka menu の「レベル」から入れられます", version)
                                          : fmt::format("Level Thumbnails {} now supports your GD. Get it from karuwaka menu > Levels", version),
                    NotificationIcon::Info, 6.f)->show();
            });
        }
        return true;
    }
};
