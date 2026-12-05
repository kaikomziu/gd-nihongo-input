// GitHub の Releases からこの MOD の新しいバージョンを確認して、入れられるようにする
#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/web.hpp>

#include <filesystem>
#include <fstream>

#include "Menu.hpp"
#include "Translate.hpp"

using namespace geode::prelude;

namespace {

constexpr char const* kApiUrl = "https://api.github.com/repos/kaikomziu/gd-nihongo-input/releases/latest";
constexpr char const* kAssetName = "karuwaka.nihongo-input.geode";

bool ja() { return jp::translateEnabled(); }
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

bool g_checking = false;
bool g_installed = false; // このセッションでもう入れた

web::WebRequest request() {
    web::WebRequest req;
    req.userAgent("karuwaka-super-mod");
    req.header("Accept", "application/vnd.github+json");
    req.timeout(asp::Duration::fromSecs(15));
    req.followRedirects(true);
    return req;
}

void notify(char const* text, NotificationIcon icon) {
    Notification::create(text, icon)->show();
}

// ダウンロードした .geode を MOD フォルダに置く（再起動すると新しい版になる）
void install(std::string const& url, std::string const& tag) {
    notify(tr("ダウンロード中...", "Downloading..."), NotificationIcon::Loading);
    async::spawn(request().get(url), [tag](web::WebResponse res) {
        auto const& data = res.data();
        // .geode は zip。中身が zip で、ある程度の大きさがあるときだけ置き換える
        if (!res.ok() || data.size() < 100 * 1024 || data[0] != 'P' || data[1] != 'K') {
            notify(tr("ダウンロードに失敗しました", "Download failed"), NotificationIcon::Error);
            return;
        }
        auto dir = std::filesystem::path(dirs::getModsDir().native());
        auto dest = dir / kAssetName;
        auto tmp = dir / (std::string(kAssetName) + ".download");
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<char const*>(data.data()), std::streamsize(data.size()));
            if (!out.good()) {
                notify(tr("保存に失敗しました", "Could not save the file"), NotificationIcon::Error);
                return;
            }
        }
        std::error_code ec;
        std::filesystem::rename(tmp, dest, ec);
        if (ec) {
            std::filesystem::remove(tmp, ec);
            notify(tr("保存に失敗しました", "Could not save the file"), NotificationIcon::Error);
            return;
        }
        g_installed = true;
        log::info("{} を入れました", tag);

        auto text = ja() ? fmt::format("{} を入れました。\nGD を再起動すると新しいバージョンになります。", tag)
                         : fmt::format("Installed {}.\nRestart GD to use the new version.", tag);
        createQuickPopup(tr("アップデート", "Update"), text, tr("あとで", "Later"), tr("再起動", "Restart"),
            [](FLAlertLayer*, bool restart) {
                if (restart) utils::game::restart(true);
            });
    });
}

} // namespace

// 更新を確認する。manual のときは「最新です」なども知らせる
void jpCheckUpdate(bool manual) {
    if (g_checking) return;
    if (g_installed) {
        if (manual) notify(tr("再起動すると新しいバージョンになります", "Restart GD to finish updating"), NotificationIcon::Info);
        return;
    }
    g_checking = true;
    if (manual) notify(tr("更新を確認中...", "Checking for updates..."), NotificationIcon::Loading);

    async::spawn(request().get(kApiUrl), [manual](web::WebResponse res) {
        g_checking = false;
        auto fail = [&] {
            if (manual) notify(tr("更新を確認できませんでした", "Could not check for updates"), NotificationIcon::Error);
        };
        if (!res.ok()) return fail();
        auto json = res.json();
        if (!json) return fail();
        auto& j = json.unwrap();

        auto tag = j["tag_name"].asString().unwrapOr("");
        auto latest = VersionInfo::parse(tag);
        if (!latest) return fail();
        auto current = Mod::get()->getVersion();
        if (!(latest.unwrap() > current)) {
            if (manual) notify(tr("最新のバージョンです", "You're on the latest version"), NotificationIcon::Success);
            return;
        }

        std::string assetUrl;
        if (auto assets = j["assets"].asArray()) {
            for (auto const& a : assets.unwrap()) {
                if (a["name"].asString().unwrapOr("") == kAssetName) {
                    assetUrl = a["browser_download_url"].asString().unwrapOr("");
                }
            }
        }
        auto page = j["html_url"].asString().unwrapOr("https://github.com/kaikomziu/gd-nihongo-input/releases/latest");

        auto text = ja()
            ? fmt::format("新しいバージョン {} が出ています。\n（いまは {}）\n入れますか？", tag, current.toVString())
            : fmt::format("Version {} is available.\n(You have {})\nInstall it now?", tag, current.toVString());
        createQuickPopup(tr("アップデートがあります", "Update available"), text, tr("あとで", "Later"),
            assetUrl.empty() ? tr("ページを開く", "Open page") : tr("入れる", "Install"),
            [assetUrl, page, tag](FLAlertLayer*, bool yes) {
                if (!yes) return;
                if (assetUrl.empty()) utils::web::openLinkInBrowser(page);
                else install(assetUrl, tag);
            });
    });
}

// 起動して最初にホーム画面が出たとき、一度だけ確認する
class $modify(UpdMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        static bool checked = false;
        if (!checked && Mod::get()->getSettingValue<bool>("update-check")) {
            checked = true;
            Loader::get()->queueInMainThread([] { jpCheckUpdate(false); });
        }
        return true;
    }
};
