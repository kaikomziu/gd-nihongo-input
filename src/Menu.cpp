// karuwaka menu: F2（変更可）で開くこの MOD の設定画面
//
// 左: タブ。右: 見出し＋「1 行 1 項目」のカードの一覧（多いときはスクロール）。
// カードには名前と短い説明を並べ、カードのどこを押してもチェックが切り替わる。
#include <Geode/Geode.hpp>
#include <Geode/binding/CCMenuItemToggler.hpp>
#include <Geode/binding/FLAlertLayer.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/ui/NineSlice.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/BasedButtonSprite.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/Scrollbar.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <functional>
#include <vector>

#include "Menu.hpp"
#include "Translate.hpp"
#include "Cfg.hpp"
#include "StartPos.hpp"

using namespace geode::prelude;

namespace {

constexpr char const* kMenuId = "karuwaka-menu"_spr;
constexpr float kWidth = 440.f;
constexpr float kHeight = 290.f;
constexpr float kSideW = 118.f;  // 左のタブ列の幅
constexpr float kPad = 10.f;
constexpr float kHeaderH = 44.f; // 右側の見出しの高さ

ccColor3B const kAccent{255, 120, 170}; // 選択中のタブ・強調の色
ccColor3B const kSubText{170, 170, 185}; // 説明文の色

// メニューの表示言語は「日本語化」の設定に合わせる
bool ja() { return jp::translateEnabled(); }
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

// フォントの候補（矢印で順に切り替える）
constexpr std::array<char const*, 5> kFonts{
    "Meiryo", "Yu Gothic UI", "BIZ UDGothic", "MS Gothic", "Meiryo UI",
};

enum class Tab { Search, General, Display, Play, Practice, Editor, Cheats, Level, Friends, About, Link };

// チェックの項目の一覧表（タブ・見出し・名前・説明）。検索とお気に入りもこの表を使う
struct ToggleDef {
    char const* key;
    Tab tab;
    char const* secJa;
    char const* secEn;
    char const* ja;
    char const* en;
    char const* dJa;
    char const* dEn;
    char const* parent = nullptr; // 子の項目なら親の設定名（親が ON のときだけ出る）
};

ToggleDef const kToggles[] = {
    {"translate", Tab::General, "言葉", "Language", "日本語化", "Japanese UI",
     "GD と Geode のメニューやボタンを日本語にする", "Translate GD and Geode menus into Japanese"},
    {"ime", Tab::General, "言葉", "Language", "日本語入力", "Japanese input",
     "入力欄で IME（日本語入力）を使えるようにする", "Use the IME (Japanese input) in text fields"},
    {"update-check", Tab::General, "アップデート", "Updates", "起動時に更新を確認", "Check for updates on start",
     "GitHub に新しいバージョンがあれば知らせる", "Tell me when a new version is on GitHub"},

    {"auto-song-download", Tab::Level, "レベル画面", "Level page", "曲の自動ダウンロード", "Auto song download",
     "レベル画面を開いたら曲と効果音を自動でダウンロード", "Download the song and SFX when you open a level"},

    {"lt-hide-overlay", Tab::Link, "撮影", "Taking thumbnails", "撮影のときにこの MOD の表示を隠す", "Hide this mod in thumbnails",
     "FPS・キー表示・死んだ位置の × などをサムネイルに写さない", "Keep FPS, inputs and death markers out of thumbnails"},
    {"lt-suggest", Tab::Link, "撮影", "Taking thumbnails", "クリア時に撮影をすすめる", "Suggest thumbnails on clear",
     "サムネイルがなさそうなレベルをクリアしたら知らせる", "Tell me when a level I beat seems to have no thumbnail"},

    {"my-levels", Tab::Level, "マイレベル", "My levels", "公式レベルのあとにマイレベル", "My levels pages",
     "登録したレベルを公式レベルと同じページで並べ、最後に「＋」のページを出す", "Registered levels as pages after the official ones, with a + page"},
    {"auto-ldm", Tab::Level, "レベル画面", "Level page", "自動で低画質モード", "Auto low detail mode",
     "低画質モードがあるレベルは最初から ON にする", "Turn on LDM automatically when a level has it"},
    {"discord-status", Tab::General, "Discord", "Discord", "Discord のステータス表示", "Discord status",
     "いま遊んでいるレベルを Discord のステータスに出す", "Show the level you're playing on Discord"},

    {"icon-hack", Tab::Cheats, "見た目", "Cosmetic", "アイコンハック", "Icon hack",
     "まだ手に入れていないアイコンや色も選べる", "Use icons and colors you haven't unlocked"},
    {"outline", Tab::Display, "日本語の文字", "Japanese text", "黒いフチ", "Outline",
     "日本語の文字に黒いフチを付ける", "Draw a black outline around Japanese text"},

    {"show-hitboxes", Tab::Play, "表示", "Display", "当たり判定を表示", "Show hitboxes",
     "プレイ中に当たり判定を表示する", "Show hitboxes while playing"},
    {"hitboxes-practice-only", Tab::Play, "表示", "Display", "練習モードでのみ表示", "Practice mode only",
     "当たり判定を練習モードのときだけ出す", "Only show hitboxes in practice mode", "show-hitboxes"},
    {"always-trail", Tab::Play, "表示", "Display", "トレイルを常に表示", "Always show trail",
     "プレイヤーの軌跡をいつも出す", "Always draw the player's trail"},
    {"accurate-percent", Tab::Play, "表示", "Display", "細かい％表示", "Accurate percentage",
     "パーセントを小数点第二位まで表示（例: 45.67%）", "Show two decimals (e.g. 45.67%)"},
    {"show-fps", Tab::Play, "表示", "Display", "FPS 表示", "Show FPS",
     "プレイ中、左上に FPS を表示する", "Show the frame rate in the top left"},
    {"show-mode", Tab::Play, "表示", "Display", "ゲームモードと速さを表示", "Show game mode",
     "左上に「シップ  2x  ミニ」のように今の状態を出す（デュアルは 2 人分）", "Show e.g. \"Ship 2x Mini\" in the top left (both players in dual)"},
    {"show-safe-label", Tab::Play, "表示", "Display", "「記録されません」を表示", "Show \"Not recorded\"",
     "Noclip・スピードハック・リプレイ中に上に出す（mp4 には出さない）", "Shown during noclip / speedhack / replays (never in mp4)"},
    {"plat-splits", Tab::Play, "プラットフォーマー", "Platformer", "区間タイムと理論値", "Split times",
     "チェックポイントごとにタイムとベストとの差、クリアで理論値を出す", "Time and diff vs best at each checkpoint; sum of best on clear"},
    {"plat-speed", Tab::Play, "プラットフォーマー", "Platformer", "速さメーター", "Speed meter",
     "右下に横と縦の速さ（ブロック/秒）を出す", "Show horizontal / vertical speed (blocks/s) at the bottom right"},
    {"plat-jump", Tab::Play, "プラットフォーマー", "Platformer", "ジャンプの記録", "Jump record",
     "右下に直前のジャンプの高さと空中にいた時間を出す", "Show the last jump's height and air time at the bottom right"},
    {"plat-coins", Tab::Play, "プラットフォーマー", "Platformer", "取っていないコインの方向", "Coin arrows",
     "画面の外のまだ取っていないコインを、端に矢印と距離で出す", "Arrows at the screen edge to coins you haven't collected"},
    {"show-keys", Tab::Play, "表示", "Display", "押しているキーを表示", "Show inputs",
     "ジャンプ（プラットフォーマーは ←・→ も）を押すと光る。2P は 2 段", "Lights up jump (and left / right in platformer). 2 rows in 2P"},
    {"keys-cps", Tab::Play, "表示", "Display", "CPS とクリック数", "Clicks per second",
     "キーの下に 1 秒あたりのクリック数と、この挑戦のクリック数を出す", "Show CPS and clicks this attempt under the inputs", "show-keys"},
    {"best-marker", Tab::Play, "表示", "Display", "ベストの位置の線", "Best marker",
     "進行バーの上に自己ベストの位置を線で出す", "Show your best % as a line on the progress bar"},
    {"death-markers", Tab::Play, "表示", "Display", "死んだ位置の表示", "Death markers",
     "このレベルで死んだ場所に × の印を置く", "Mark where you died with an ×"},

    {"instant-respawn", Tab::Play, "死んだとき", "On death", "すぐリスポーン", "Instant respawn",
     "死んだらすぐにやり直す", "Respawn right after you die"},
    {"no-death-effect", Tab::Play, "死んだとき", "On death", "死亡エフェクトなし", "No death effect",
     "死んだときの爆発のエフェクトを出さない", "Don't show the death explosion"},

    {"practice-music", Tab::Practice, "練習", "Practice", "練習で本来の曲", "Real song in practice",
     "練習モードでもレベル本来の曲を流す", "Play the level's own song in practice mode"},
    {"checkpoint-input-fix", Tab::Practice, "練習", "Practice", "チェックポイントの押しっぱなしリセット", "Checkpoint input fix",
     "再開時に押しっぱなし状態で始まって詰むのを防ぐ", "Don't respawn in a stuck held-button state"},
    {"practice-complete", Tab::Practice, "練習", "Practice", "練習の一発クリア", "Practice one-run clear",
     "0% からチェックポイントなしで一発クリアしたら通常クリア", "A clear from 0% without checkpoints counts"},

    {"startpos-switcher", Tab::Practice, "開始位置", "Start position", "開始位置の切り替え", "StartPos switcher",
     "プレイ中に Q / E で開始位置を前・次に切り替える", "Press Q / E to switch start positions"},
    {"startpos-tools", Tab::Practice, "開始位置", "Start position", "開始位置を自分で置く", "Place your own start positions",
     "F6 で今の場所に置く、F7 で一覧、F8 で死んだ所の手前に置く。開始位置のないレベルでも使える", "F6 place here, F7 list, F8 before your last death. Works in any level"},
    {"startpos-label", Tab::Practice, "開始位置", "Start position", "今の開始位置をずっと表示", "Always show the label",
     "", "", "startpos-tools"},
    {"startpos-markers", Tab::Practice, "開始位置", "Start position", "進行バーに印を出す", "Marks on the progress bar",
     "", "", "startpos-tools"},
    {"startpos-remember", Tab::Practice, "開始位置", "Start position", "前回の開始位置から始める", "Start from the last one used",
     "", "", "startpos-tools"},
    {"startpos-random", Tab::Practice, "開始位置", "Start position", "死ぬたびに別の開始位置へ", "Random start after each death",
     "", "", "startpos-tools"},
    {"startpos-section", Tab::Practice, "開始位置", "Start position", "次の開始位置まで来たら戻る（区間練習）", "Loop to the next start position",
     "", "", "startpos-tools"},
    {"smart-startpos", Tab::Practice, "開始位置", "Start position", "スマート開始位置", "Smart StartPos",
     "ゲームモード・速さ・重力などを手前のポータルに合わせる", "Match gamemode, speed, gravity to the portals"},

    {"clear-card", Tab::Play, "スクリーンショット", "Screenshots", "クリアの記念カード", "Clear card",
     "クリアしたら、レベル名・挑戦回数・時間・アイコン入りの画像を作る", "Make an image with the level, attempts, time and your icon on a clear"},
    {"auto-screenshot", Tab::Play, "スクリーンショット", "Screenshots", "クリア時に自動スクショ", "Auto screenshot on clear",
     "クリアした瞬間の画面を PNG で保存する", "Save a PNG when you beat a level"},

    {"plat-practice-tools", Tab::Practice, "プラットフォーマー", "Platformer", "場所のメモと区間ループ", "Notes and section loop",
     "ポーズ画面に「メモを置く」「ここまでループ」を出す", "Adds Place note / Loop to here to the pause menu"},
    {"plat-autocp", Tab::Practice, "プラットフォーマー", "Platformer", "チェックポイントの自動配置", "Auto checkpoints",
     "練習モードで地面にいるとき、決めた秒数ごとにチェックポイントを置く", "Place a checkpoint every few seconds on the ground in practice"},
    {"timing-judge", Tab::Practice, "リプレイ", "Replays", "早い・遅いの判定", "Early / late judge",
     "自分のクリアのリプレイを手本に、ジャンプが何 ms 早い・遅いかを出す", "Shows how many ms early/late your jumps are vs. your clear replay"},
    {"replay-viewer", Tab::Practice, "リプレイ", "Replays", "リプレイの再生バー", "Replay controls",
     "再生中に下へ再生バーと、一時停止・5 秒送り・速さのボタンを出す", "Seek bar plus pause / skip 5s / speed buttons while watching"},
    {"save-replays", Tab::Practice, "リプレイ", "Replays", "クリアのリプレイを保存", "Save clear replays",
     "0% から通常クリアしたら入力を保存。レベル画面の「リプレイ」で再生", "Save your inputs on a clear; play from the level page"},
    {"replay-mic", Tab::Practice, "リプレイ", "Replays", "マイクの音も入れる", "Record microphone too",
     "遊んでいるあいだのマイクの音を録って、リプレイと一緒に保存・再生する", "Record your mic while playing and play it back with the replay", "save-replays"},

    {"no-slider-limit", Tab::Editor, "編集", "Editing", "スライダー制限なし", "No slider limit",
     "スライダーをいつもの最小・最大より先まで動かせる", "Let sliders go past their min and max"},

    {"editor-zoom-unlimited", Tab::Editor, "編集", "Editing", "ズーム上限解除", "No zoom limit",
     "エディターで 10 倍より大きくズームできる", "Zoom in past 10x in the editor"},
    {"editor-object-unlimited", Tab::Editor, "編集", "Editing", "オブジェクト制限解除", "No object limit",
     "エディターに 80,000 個より多く置ける", "Place more than 80,000 objects"},
    {"editor-object-count", Tab::Editor, "編集", "Editing", "オブジェクトの数を表示", "Object count",
     "画面の上に、選んだ数・全部の数・選んだもののグループに入っている数を出す", "Show selected / total / same-group object counts at the top"},
    {"editor-worktime", Tab::Editor, "保存", "Saving", "作業時間を記録", "Track editor time",
     "レベルごとにエディターで作った時間を数える（GD が前にあるときだけ）", "Count time spent per level (only while GD is in front)"},
    {"editor-autobackup", Tab::Editor, "保存", "Saving", "自動バックアップ", "Auto backup",
     "決めた分数ごとにレベルを保存。エディターのポーズ画面の「バックアップ」から戻せる", "Back up every few minutes; restore from Backups in the editor pause menu"},
    {"editor-clipboard", Tab::Editor, "編集", "Editing", "コピペ拡張", "Clipboard copy/paste",
     "Ctrl+Shift+C / V で PC のクリップボード経由でコピペ", "Ctrl+Shift+C / V through the PC clipboard"},

    {"speedhack", Tab::Cheats, "記録に残らない", "Not recorded", "スピードハック", "Speedhack",
     "ゲームの速さを変える（下で速さを選ぶ）。記録に残らない", "Change game speed (set below). Not recorded"},
    {"noclip", Tab::Cheats, "記録に残らない", "Not recorded", "Noclip（壁抜け）", "Noclip",
     "当たっても死なない。助かった挑戦は記録に残らない", "You won't die. Saved runs are not recorded"},
};

ToggleDef const* findToggle(std::string_view key) {
    for (auto const& d : kToggles) if (key == d.key) return &d;
    return nullptr;
}

// Level Thumbnails 本体のチェック項目（設定名の前に lt: をつける）
ToggleDef const kLtToggles[] = {
    {"lt:enable-thumbnail-taking", Tab::Level, "", "", "ゲーム内でサムネイル撮影", "In-game thumbnail taking",
     "ポーズ画面に撮影ボタンを出す（キーで撮るのにも必要）", "Show the screenshot button in the pause menu (needed for the key too)"},
    {"lt:show-in-browser", Tab::Level, "", "", "一覧にサムネイルを出す", "Thumbnails in lists",
     "レベルの一覧の各行にサムネイルを出す", "Show thumbnails in level lists"},
    {"lt:level-bg", Tab::Level, "", "", "レベル画面の背景", "Level page background",
     "レベル画面の背景にサムネイルを出す", "Use the thumbnail as the level page background"},
    {"lt:level-bg-blur", Tab::Level, "", "", "背景をぼかす", "Blur the background",
     "レベル画面の背景のサムネイルをぼかす", "Blur the level page background"},
    {"lt:thumbnailButton", Tab::Level, "", "", "レベル画面のサムネイルボタン", "Thumbnail button",
     "レベル画面の左にサムネイルを大きく見るボタンを出す", "Button on the level page to view the thumbnail"},
};

Mod* ltMod() { return Loader::get()->getLoadedMod("cdc.level_thumbnails"); }

// 「連携」タブで扱う MOD（入っているものだけ小タブになる）。ほかの MOD はここに足していく
struct LinkMod {
    char const* id;
    char const* name;
    char const* dJa;
    char const* dEn;
};
LinkMod const kLinkMods[] = {
    {"cdc.level_thumbnails", "Level Thumbnails", "レベルの画像（サムネイル）を表示・撮影する MOD", "Shows and takes level thumbnails"},
    {"eclipse.eclipse-menu", "Eclipse", "チート・便利機能のメニュー", "Hack / utility menu"},
    {"thesillydoggo.qolmod", "QOLMod", "チート・便利機能のメニュー", "Hack / utility menu"},
    {"dankmeme.globed2", "Globed", "みんなで同じレベルを遊べるオンライン MOD", "Play levels online together"},
    {"b1rtek.gddlintegration", "GDDL", "デーモンの難しさ（Tier）を表示する MOD", "Shows demon difficulty tiers"},
    {"toastexgd.toastyreplay-lite", "ToastyReplay", "マクロ・Noclip・スピードハックの MOD", "Macro / noclip / speedhack mod"},
    {"elohmrow.death_tracker", "Death Tracker", "％ごとの死亡回数を記録する MOD", "Tracks deaths per percent"},
};

// 「ほかの MOD 優先」のチェック項目（連携タブの全般に出す）
ToggleDef const kDeferToggle{"defer-other-mods", Tab::Link, "", "", "ほかの MOD で ON の機能は動かさない", "Let other mods win",
    "Eclipse・QOLMod・ToastyReplay で同じ機能が ON なら、この MOD の側は止める", "If Eclipse or QOLMod already has the same feature on, this mod's version stays off"};

// 設定名から、メニューでの名前を探す
std::string toggleName(std::string_view key) {
    for (auto const& d : kToggles) {
        if (key == d.key) return ja() ? d.ja : d.en;
    }
    return std::string(key);
}

std::vector<LinkMod const*> loadedLinkMods() {
    std::vector<LinkMod const*> out;
    for (auto const& m : kLinkMods) {
        if (Loader::get()->getLoadedMod(m.id)) out.push_back(&m);
    }
    return out;
}

// チェックの今の値（lt: なら Level Thumbnails の設定）
bool flagFor(std::string const& key) {
    if (key.starts_with("lt:")) {
        auto lt = ltMod();
        return lt && lt->getSettingValue<bool>(key.substr(3));
    }
    return jp::rawFlag(key);
}

// キーの候補（F キー・Insert など・A〜Z・0〜9）
struct MenuKey {
    std::string name;
    enumKeyCodes code;
};
std::vector<MenuKey> const& keyList() {
    static std::vector<MenuKey> list = [] {
        std::vector<MenuKey> v = {
            {"F1", KEY_F1}, {"F2", KEY_F2}, {"F3", KEY_F3}, {"F4", KEY_F4}, {"F5", KEY_F5}, {"F6", KEY_F6},
            {"F7", KEY_F7}, {"F8", KEY_F8}, {"F9", KEY_F9}, {"F10", KEY_F10}, {"F11", KEY_F11}, {"F12", KEY_F12},
            {"Insert", KEY_Insert}, {"Home", KEY_Home}, {"End", KEY_End}, {"PageUp", KEY_PageUp}, {"PageDown", KEY_PageDown},
        };
        for (auto const& k : std::vector<MenuKey>{{"Left", KEY_Left}, {"Right", KEY_Right}, {"Up", KEY_Up}, {"Down", KEY_Down},
                                                   {"Space", KEY_Space}, {"Shift", KEY_Shift}}) v.push_back(k);
        for (int c = 'A'; c <= 'Z'; ++c) v.push_back({std::string(1, char(c)), enumKeyCodes(KEY_A + (c - 'A'))});
        for (int c = '0'; c <= '9'; ++c) v.push_back({std::string(1, char(c)), enumKeyCodes(KEY_Zero + (c - '0'))});
        return v;
    }();
    return list;
}

// キーを変えられる項目（設定名・標準のキー・名前）。メニューのキー（tag 2）と撮影キー（tag 9）は別に扱う
struct KeyDef {
    char const* key;
    char const* def;
    char const* ja;
    char const* en;
    char const* dJa;
    char const* dEn;
};
KeyDef const kKeyDefs[] = {
    {"startpos-prev-key", "Q", "開始位置: 前へ", "Start pos: previous", "プレイ中に前の開始位置へ", "Previous start position while playing"},
    {"startpos-next-key", "E", "開始位置: 次へ", "Start pos: next", "プレイ中に次の開始位置へ", "Next start position while playing"},
    {"startpos-place-key", "F6", "開始位置: ここに置く", "Start pos: place here", "プレイ中に、今の場所に開始位置を置く", "Place a start position where you are"},
    {"startpos-panel-key", "F7", "開始位置: 一覧", "Start pos: list", "プレイ中に、開始位置の一覧を開く", "Open the start position list while playing"},
    {"startpos-death-key", "F8", "開始位置: 死んだ所の手前", "Start pos: before death", "最後に死んだ所の少し手前に置く", "Place one just before your last death"},
    {"startpos-first-key", "", "開始位置: レベルの最初へ", "Start pos: level start", "開始位置を使わず最初から始める（なし＝使わない）", "Go back to the level start (none = off)"},
    {"startpos-random-key", "", "開始位置: ランダム", "Start pos: random", "どれかの開始位置へ行く（なし＝使わない）", "Go to a random start position (none = off)"},
    {"memo-key", "M", "エディターのメモ", "Editor notes", "エディターで Ctrl+Shift と一緒に押す", "Press with Ctrl+Shift in the editor"},
    {"clip-copy-key", "C", "PC へコピー", "Copy to PC", "エディターで Ctrl+Shift と一緒に押す", "Press with Ctrl+Shift in the editor"},
    {"clip-paste-key", "V", "PC から貼り付け", "Paste from PC", "エディターで Ctrl+Shift と一緒に押す", "Press with Ctrl+Shift in the editor"},
    {"plat-left-key", "", "プラットフォーマー: 左", "Platformer: left", "GD のキーに足して使うキー（なし＝使わない）", "Extra key besides GD's (none = off)"},
    {"plat-right-key", "", "プラットフォーマー: 右", "Platformer: right", "GD のキーに足して使うキー（なし＝使わない）", "Extra key besides GD's (none = off)"},
    {"plat-jump-key", "", "プラットフォーマー: ジャンプ", "Platformer: jump", "GD のキーに足して使うキー（なし＝使わない）", "Extra key besides GD's (none = off)"},
};

// 設定のキーの名前（空なら標準）
std::string keyNameOf(char const* key, char const* def) {
    auto const& v = jp::text(key);
    return v.empty() ? std::string(def) : v;
}

// 表示用（空は「なし」）
std::string keyLabel(std::string const& name) { return name.empty() ? std::string(jp::flag("translate") ? "なし" : "None") : name; }

// 名前を一覧で 1 つ前・後ろにずらす
std::string stepKey(std::string const& cur, int dir) {
    auto const& list = keyList();
    int n = int(list.size()), i = 0;
    for (int k = 0; k < n; ++k) if (cur == list[k].name) i = k;
    return list[(i + dir + n) % n].name;
}

std::string menuKeyName() {
    auto name = jp::text("menu-key");
    for (auto const& k : keyList()) if (name == k.name) return name;
    return "F2";
}

// お気に入り（設定名の一覧）
std::vector<std::string> favorites() {
    return Mod::get()->getSavedValue<std::vector<std::string>>("favorites", {});
}

bool isFavorite(std::string const& key) {
    auto f = favorites();
    return std::find(f.begin(), f.end(), key) != f.end();
}

// 大文字小文字を無視した部分一致（日本語はそのまま比べる）
std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// 角の丸い板（暗い半透明）
NineSlice* panel(float w, float h, GLubyte opacity, ccColor3B color = {0, 0, 0}) {
    auto p = NineSlice::create("square02b_001.png");
    p->setContentSize({w, h});
    p->setColor(color);
    p->setOpacity(opacity);
    p->setAnchorPoint({0.f, 0.f});
    return p;
}

// 幅に収まるように文字を縮める
void fitWidth(CCLabelBMFont* label, float maxW, float scale) {
    label->setScale(scale);
    float w = label->getContentSize().width * scale;
    if (w > maxW && w > 0.f) label->setScale(scale * maxW / w);
}

CCLabelBMFont* makeLabel(char const* text, char const* font, float scale, float maxW, ccColor3B color = {255, 255, 255}) {
    auto l = CCLabelBMFont::create(text, font);
    l->setAnchorPoint({0.f, 0.5f});
    fitWidth(l, maxW, scale);
    l->setColor(color);
    return l;
}

// 横にスクロールできる小タブの段（連携タブ）
// 見えている範囲だけを表示し、ドラッグ・マウスホイールで横に動かす。押したかどうかは自分で判定する
// （隠れているタブを押してしまわないように）。
class LinkTabBar : public CCLayer {
    CCNode* m_content = nullptr;
    std::vector<std::pair<float, float>> m_spans; // タブの左端と幅
    float m_viewW = 0.f, m_h = 0.f, m_contentW = 0.f;
    float m_offset = 0.f;
    CCPoint m_touchStart{};
    float m_offsetStart = 0.f;
    bool m_moved = false;
    std::function<void(int)> m_onSelect;
    std::function<void(float)> m_onScroll;

public:
    static LinkTabBar* create(std::vector<std::string> const& names, int selected, float viewW, float offset,
                              std::function<void(int)> onSelect, std::function<void(float)> onScroll) {
        auto ret = new LinkTabBar();
        if (ret->init()) {
            ret->autorelease();
            ret->setup(names, selected, viewW, offset, std::move(onSelect), std::move(onScroll));
            return ret;
        }
        delete ret;
        return nullptr;
    }

    void setup(std::vector<std::string> const& names, int selected, float viewW, float offset,
               std::function<void(int)> onSelect, std::function<void(float)> onScroll) {
        m_onSelect = std::move(onSelect);
        m_onScroll = std::move(onScroll);
        m_viewW = viewW;
        m_h = 20.f;
        this->setContentSize({viewW, m_h});
        this->ignoreAnchorPointForPosition(false);
        this->setAnchorPoint({0.f, 0.f});

        // 見える範囲で切り取る
        auto stencil = CCLayerColor::create({255, 255, 255, 255}, viewW, m_h + 4.f);
        stencil->setPosition({0.f, -2.f});
        auto clip = CCClippingNode::create(stencil);
        this->addChild(clip);
        m_content = CCNode::create();
        clip->addChild(m_content);

        float x = 0.f;
        for (int i = 0; i < int(names.size()); ++i) {
            bool sel = i == selected;
            auto label = makeLabel(names[i].c_str(), "bigFont.fnt", 0.28f, 130.f, sel ? ccColor3B{255, 255, 255} : ccColor3B{175, 175, 190});
            float w = label->getScaledContentSize().width + 16.f;
            auto plate = panel(w, m_h, sel ? 220 : 80, sel ? ccColor3B{45, 42, 60} : ccColor3B{0, 0, 0});
            plate->setPosition({x, 0.f});
            m_content->addChild(plate);
            if (sel) {
                auto line = CCLayerColor::create({kAccent.r, kAccent.g, kAccent.b, 255}, w - 10.f, 2.f);
                line->setPosition({x + 5.f, 2.f});
                m_content->addChild(line);
            }
            label->setPosition({x + 8.f, m_h / 2 + 1.f});
            m_content->addChild(label);
            m_spans.push_back({x, w});
            x += w + 4.f;
        }
        m_contentW = std::max(0.f, x - 4.f);
        // 選んでいるタブが見えるように
        m_offset = offset;
        if (selected >= 0 && selected < int(m_spans.size())) {
            auto [sx, sw] = m_spans[selected];
            if (sx < m_offset) m_offset = sx;
            if (sx + sw > m_offset + m_viewW) m_offset = sx + sw - m_viewW;
        }
        this->applyOffset();

        // はみ出しているときは、端に「まだある」の印
        if (m_contentW > m_viewW) {
            auto hint = makeLabel(jp::translateEnabled() ? "ドラッグ・ホイールで横に動かせます" : "Drag or scroll to see more", "chatFont.fnt", 0.4f, viewW, {140, 140, 155});
            hint->setAnchorPoint({1.f, 0.5f});
            hint->setPosition({viewW, -6.f});
            this->addChild(hint);
        }
        this->setTouchEnabled(true);
        this->setMouseEnabled(true);
    }

    void applyOffset() {
        m_offset = std::clamp(m_offset, 0.f, std::max(0.f, m_contentW - m_viewW));
        m_content->setPositionX(-m_offset);
        if (m_onScroll) m_onScroll(m_offset);
    }

    void registerWithTouchDispatcher() override {
        CCTouchDispatcher::get()->addTargetedDelegate(this, -520, true);
    }

    bool inside(CCPoint world) {
        auto p = this->convertToNodeSpace(world);
        return p.x >= 0 && p.x <= m_viewW && p.y >= -2.f && p.y <= m_h + 2.f;
    }

    // いちばん上にある画面がこのメニューのときだけ反応する
    bool onTop() {
        auto scene = CCDirector::sharedDirector()->getRunningScene();
        if (!scene || !scene->getChildren() || scene->getChildrenCount() == 0) return false;
        CCNode* top = nullptr;
        for (auto child : CCArrayExt<CCNode*>(scene->getChildren())) {
            if (child->isVisible() && (!top || child->getZOrder() >= top->getZOrder())) top = child;
        }
        for (CCNode* n = this; n; n = n->getParent()) if (n == top) return true;
        return false;
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
        if (!this->isVisible() || !inside(touch->getLocation()) || !onTop()) return false;
        m_touchStart = touch->getLocation();
        m_offsetStart = m_offset;
        m_moved = false;
        return true;
    }

    void ccTouchMoved(CCTouch* touch, CCEvent*) override {
        float dx = touch->getLocation().x - m_touchStart.x;
        if (std::abs(dx) > 4.f) m_moved = true;
        if (m_moved) {
            m_offset = m_offsetStart - dx;
            this->applyOffset();
        }
    }

    void ccTouchEnded(CCTouch* touch, CCEvent*) override {
        if (m_moved) return;
        // 押した場所のタブ
        float x = this->convertToNodeSpace(touch->getLocation()).x + m_offset;
        for (int i = 0; i < int(m_spans.size()); ++i) {
            if (x >= m_spans[i].first && x <= m_spans[i].first + m_spans[i].second) {
                if (m_onSelect) m_onSelect(i);
                return;
            }
        }
    }

    bool scrollWheel(float y, float x) override {
        if (!this->isVisible() || !inside(geode::cocos::getMousePos()) || m_contentW <= m_viewW) return false;
        m_offset += (std::abs(x) > std::abs(y) ? x : y) * 0.6f;
        this->applyOffset();
        return true;
    }
};

class KaruwakaMenu : public Popup, public LevelManagerDelegate, public UploadActionDelegate {
protected:
    Tab m_tab = Tab::General;
    CCNode* m_side = nullptr;
    CCNode* m_body = nullptr;
    ScrollLayer* m_scroll = nullptr;
    Scrollbar* m_scrollbar = nullptr;
    float m_topReserve = 0.f;

    // 一覧を作るときの材料（高さと、置く処理）
    struct Item {
        float h;
        std::function<void(CCNode* parent, CCMenu* menu, float top, float w)> place;
    };
    std::vector<Item> m_items;

    // フレンドタブ
    TextInput* m_nameInput = nullptr;
    TextInput* m_msgInput = nullptr;
    std::string m_query;          // 最後に検索した名前
    std::string m_message;        // 申請に付けるメッセージ
    std::string m_status;         // 「検索中...」などの表示
    Ref<CCArray> m_users;         // 検索結果（GJUserScore）
    int m_sendingTo = 0;          // 申請を送っている相手の accountID

    bool init() {
        if (!Popup::init(kWidth, kHeight, "GJ_square05.png")) return false;
        this->setID(kMenuId);
        this->rebuild();
        return true;
    }

    void rebuild() {
        this->buildSide();
        this->buildBody();
    }

    // ---------- 左: タブ ----------
    void buildSide() {
        if (m_side) m_side->removeFromParent();
        m_side = CCNode::create();
        m_mainLayer->addChild(m_side);

        float h = kHeight - kPad * 2;
        auto bg = panel(kSideW, h, 110);
        bg->setPosition({kPad, kPad});
        m_side->addChild(bg);

        // 上: アイコンと MOD の名前
        float cx = kPad + kSideW / 2;
        auto icon = CCSprite::create("kmenu.png"_spr);
        if (icon) {
            icon->setScale(22.f / std::max(1.f, icon->getContentSize().height));
            icon->setPosition({kPad + 20.f, kHeight - kPad - 22.f});
            m_side->addChild(icon);
        }
        auto name = makeLabel("karuwaka", "goldFont.fnt", 0.5f, kSideW - 44.f);
        name->setPosition({kPad + 36.f, kHeight - kPad - 17.f});
        m_side->addChild(name);
        auto sub = makeLabel("menu", "bigFont.fnt", 0.3f, kSideW - 44.f, kSubText);
        sub->setPosition({kPad + 37.f, kHeight - kPad - 31.f});
        m_side->addChild(sub);

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_side->addChild(menu);

        struct TabItem { Tab tab; char const* jaText; char const* enText; };
        TabItem const items[] = {
            {Tab::General, "一般", "General"},
            {Tab::Display, "表示", "Display"},
            {Tab::Play, "プレイ", "Gameplay"},
            {Tab::Practice, "練習", "Practice"},
            {Tab::Editor, "エディター", "Editor"},
            {Tab::Cheats, "チート", "Cheats"},
            {Tab::Level, "レベル", "Levels"},
            {Tab::Link, "連携", "Mod links"},
            {Tab::Friends, "フレンド", "Friends"},
        };

        // 名前の下: 検索と情報の小さなボタン
        {
            float bw = (kSideW - 18.f) / 2;
            struct Small { Tab tab; char const* ja; char const* en; float x; };
            Small const smalls[] = {
                {Tab::Search, "検索", "Search", kPad + 6.f + bw / 2},
                {Tab::About, "情報", "About", kPad + 12.f + bw * 1.5f},
            };
            for (auto const& sm : smalls) {
                bool sel = sm.tab == m_tab;
                auto node = CCNode::create();
                node->setContentSize({bw, 18.f});
                node->addChild(panel(bw, 18.f, sel ? 210 : 90, sel ? ccColor3B{45, 42, 60} : ccColor3B{0, 0, 0}));
                auto l = makeLabel(ja() ? sm.ja : sm.en, "bigFont.fnt", 0.3f, bw - 8.f, sel ? ccColor3B{255, 120, 170} : ccColor3B{175, 175, 190});
                l->setAnchorPoint({0.5f, 0.5f});
                l->setPosition({bw / 2, 9.f});
                node->addChild(l);
                auto btn = CCMenuItemSpriteExtra::create(node, this, menu_selector(KaruwakaMenu::onTab));
                btn->setTag(static_cast<int>(sm.tab));
                btn->m_scaleMultiplier = 1.03f;
                btn->setPosition({sm.x, kHeight - kPad - 50.f});
                menu->addChild(btn);
            }
        }

        float w = kSideW - 12.f, hh = 19.f;
        float y = kHeight - kPad - 74.f;
        for (auto const& it : items) {
            bool sel = it.tab == m_tab;
            auto node = CCNode::create();
            node->setContentSize({w, hh});
            node->addChild(panel(w, hh, sel ? 210 : 70, sel ? ccColor3B{45, 42, 60} : ccColor3B{0, 0, 0}));
            if (sel) {
                auto bar = CCLayerColor::create({kAccent.r, kAccent.g, kAccent.b, 255}, 3.f, hh - 10.f);
                bar->setPosition({5.f, 5.f});
                node->addChild(bar);
            }
            auto label = makeLabel(ja() ? it.jaText : it.enText, "bigFont.fnt", 0.4f, w - 26.f,
                sel ? ccColor3B{255, 255, 255} : ccColor3B{175, 175, 190});
            label->setPosition({15.f, hh / 2});
            node->addChild(label);

            auto btn = CCMenuItemSpriteExtra::create(node, this, menu_selector(KaruwakaMenu::onTab));
            btn->setTag(static_cast<int>(it.tab));
            btn->m_scaleMultiplier = 1.03f;
            btn->setPosition({kPad + 6.f + w / 2, y});
            menu->addChild(btn);
            y -= hh + 2.f;
        }

        // 下: バージョンと開くキー（タブが 9 個になったので 1 行にまとめる）
        auto verText = fmt::format("{}  ·  {}", Mod::get()->getVersion().toVString(), menuKeyName());
        auto ver = makeLabel(verText.c_str(), "chatFont.fnt", 0.45f, kSideW - 16.f, kSubText);
        ver->setAnchorPoint({0.5f, 0.5f});
        ver->setPosition({cx, kPad + 10.f});
        m_side->addChild(ver);
    }

    // ---------- 右: 見出しと一覧 ----------
    float bodyX() const { return kPad * 2 + kSideW; }
    float bodyW() const { return kWidth - bodyX() - kPad; }

    void buildBody() {
        // 作り直すとき、スクロール位置を覚えておく（同じタブのときだけ戻す）
        static Tab s_lastTab = Tab::General;
        float keepScroll = (m_scroll && s_lastTab == m_tab) ? m_scroll->getScrollFromTop() : 0.f;
        s_lastTab = m_tab;

        if (m_body) m_body->removeFromParent();
        m_body = CCNode::create();
        m_mainLayer->addChild(m_body);
        m_scroll = nullptr;
        m_scrollbar = nullptr;
        m_nameInput = nullptr;
        m_msgInput = nullptr;
        m_items.clear();

        auto bg = panel(bodyW(), kHeight - kPad * 2, 110);
        bg->setPosition({bodyX(), kPad});
        m_body->addChild(bg);

        struct Head { char const* jaT; char const* enT; char const* jaS; char const* enS; };
        Head head{};
        switch (m_tab) {
            case Tab::Search: head = {"検索", "Search", "設定を名前でさがす", "Find a setting by name"}; break;
            case Tab::General: head = {"一般", "General", "お気に入り・言葉・メニューの設定", "Favorites, language and menu"}; break;
            case Tab::Display: head = {"表示", "Display", "日本語の文字の見た目", "How Japanese text looks"}; break;
            case Tab::Play: head = {"プレイ", "Gameplay", "プレイ中の表示・死んだとき・クリック音", "On-screen info, death and click sounds"}; break;
            case Tab::Practice: head = {"練習", "Practice", "練習・開始位置・リプレイ", "Practice, start positions and replays"}; break;
            case Tab::Editor: head = {"エディター", "Editor", "エディターの便利機能とメモ", "Editor tools and notes"}; break;
            case Tab::Cheats: head = {"チート", "Cheats", "使った挑戦は記録に残りません", "Runs using these are not recorded"}; break;
            case Tab::Level: head = {"レベル", "Levels", "レベル画面と、おすすめのレベル", "Level page and level discovery"}; break;
            case Tab::Friends: head = {"フレンド", "Friends", "名前で探してフレンド申請を送る", "Find players and send friend requests"}; break;
            case Tab::About: head = {"情報", "About", "この MOD について", "About this mod"}; break;
            case Tab::Link: head = {"連携", "Mod links", "ほかの MOD と組み合わせて使う機能", "Features that work with other mods"}; break;
        }
        auto title = makeLabel(ja() ? head.jaT : head.enT, "goldFont.fnt", 0.62f, bodyW() - 24.f);
        title->setPosition({bodyX() + 12.f, kHeight - kPad - 16.f});
        m_body->addChild(title);
        auto subtitle = makeLabel(ja() ? head.jaS : head.enS, "chatFont.fnt", 0.55f, bodyW() - 24.f, kSubText);
        subtitle->setPosition({bodyX() + 12.f, kHeight - kPad - 33.f});
        m_body->addChild(subtitle);
        auto line = CCLayerColor::create({255, 255, 255, 30}, bodyW() - 20.f, 1.f);
        line->setPosition({bodyX() + 10.f, kHeight - kPad - kHeaderH + 2.f});
        m_body->addChild(line);

        // 一覧の上に固定で置く部分（入力欄）
        m_topReserve = 0.f;
        if (m_tab == Tab::Friends) m_topReserve = this->buildFriendInputs();
        if (m_tab == Tab::Search) m_topReserve = this->buildSearchInput();
        if (m_tab == Tab::Link) m_topReserve = this->buildLinkTabs();
        this->buildList(keepScroll);
    }

    // スクロールする一覧だけを作り直す
    void buildList(float keepScroll = -1.f) {
        if (keepScroll < 0.f) keepScroll = m_scroll ? m_scroll->getScrollFromTop() : 0.f;
        if (m_scroll) m_scroll->removeFromParent();
        if (m_scrollbar) m_scrollbar->removeFromParent();
        m_scroll = nullptr;
        m_scrollbar = nullptr;
        m_items.clear();

        switch (m_tab) {
            case Tab::Search: this->listSearch(); break;
            case Tab::General: this->listGeneral(); break;
            case Tab::Display: this->listDisplay(); break;
            case Tab::Play: this->listPlay(); break;
            case Tab::Practice: this->listPractice(); break;
            case Tab::Editor: this->listEditor(); break;
            case Tab::Cheats: this->listCheats(); break;
            case Tab::Level: this->listLevel(); break;
            case Tab::Friends: this->listFriends(); break;
            case Tab::About: this->listAbout(); break;
            case Tab::Link: this->listLink(); break;
        }

        // スクロールする一覧
        float viewX = bodyX() + 8.f;
        float viewY = kPad + 6.f;
        float viewW = bodyW() - 16.f;
        float viewH = kHeight - kPad - kHeaderH - m_topReserve - viewY;
        float listW = viewW - 10.f; // 右はスクロールバーの場所

        float total = 0.f;
        for (auto const& it : m_items) total += it.h;
        float contentH = std::max(total, viewH);

        m_scroll = ScrollLayer::create({viewW, viewH});
        // Geode v6 の ScrollLayer は位置の基準が中央なので、左下を基準にする
        m_scroll->ignoreAnchorPointForPosition(false);
        m_scroll->setAnchorPoint({0.f, 0.f});
        m_scroll->setPosition({viewX, viewY});
        m_scroll->m_contentLayer->setContentSize({viewW, contentH});
        m_body->addChild(m_scroll);

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        menu->setContentSize({viewW, contentH});
        menu->ignoreAnchorPointForPosition(false);
        menu->setAnchorPoint({0, 0});
        m_scroll->m_contentLayer->addChild(menu, 2);

        float top = contentH;
        for (auto const& it : m_items) {
            it.place(m_scroll->m_contentLayer, menu, top, listW);
            top -= it.h;
        }

        m_scroll->scrollToTop();
        if (keepScroll > 0.f && total > viewH) m_scroll->scrollToFromTop(std::min(keepScroll, total - viewH));

        if (total > viewH) {
            m_scrollbar = Scrollbar::create(m_scroll);
            m_scrollbar->setPosition({viewX + viewW - 4.f, viewY + viewH / 2});
            m_body->addChild(m_scrollbar);
        }

        handleTouchPriority(this);
    }

    // ---------- 一覧の部品 ----------
    // 見出し
    void section(char const* text) {
        std::string t = text;
        m_items.push_back({22.f, [t](CCNode* parent, CCMenu*, float top, float w) {
            auto l = makeLabel(t.c_str(), "bigFont.fnt", 0.32f, w - 10.f, kAccent);
            l->setPosition({4.f, top - 12.f});
            parent->addChild(l);
        }});
    }

    // チェックの項目（カード全体を押しても切り替わる）。child なら上の項目の子として一段下げて開く
    void toggle(ToggleDef const& def, bool child = false) {
        std::string s = def.key;
        std::string t = ja() ? def.ja : def.en;
        std::string d = child ? "" : (ja() ? def.dJa : def.dEn);
        float indent = child ? 26.f : 0.f;
        float h = child ? 30.f : 38.f;
        m_items.push_back({h + 4.f, [this, s, t, d, indent, child, h](CCNode* parent, CCMenu* menu, float top, float w) {
            float x = indent, cw = w - indent, y = top - 2.f - h;
            if (child) {
                // 親とつなぐ線
                auto line = CCLayerColor::create({255, 255, 255, 70}, 2.f, h / 2 + 6.f);
                line->setPosition({indent - 10.f, y + h / 2});
                parent->addChild(line);
                auto tick = CCLayerColor::create({255, 255, 255, 70}, 8.f, 2.f);
                tick->setPosition({indent - 10.f, y + h / 2});
                parent->addChild(tick);
            }
            auto plate = panel(cw, h, child ? 60 : 85, child ? ccColor3B{25, 25, 40} : ccColor3B{0, 0, 0});
            plate->setPosition({x, y});
            parent->addChild(plate, 0);

            auto off = CCSprite::createWithSpriteFrameName("GJ_checkOff_001.png");
            auto on = CCSprite::createWithSpriteFrameName("GJ_checkOn_001.png");
            auto toggler = CCMenuItemToggler::create(off, on, this, menu_selector(KaruwakaMenu::onCheck));
            toggler->setScale(child ? 0.42f : 0.5f);
            toggler->toggle(flagFor(s));
            toggler->setUserObject(CCString::create(s));
            toggler->setPosition({x + 16.f, y + h / 2});
            menu->addChild(toggler); // 先に置いたものが優先されるので、チェックと★をカードより先に置く

            float starSpace = 0.f;
            if (!child && !s.starts_with("lt:")) {
                // お気に入りの★（右端）
                auto star = CCSprite::createWithSpriteFrameName("GJ_starsIcon_001.png");
                star->setScale(0.6f);
                bool fav = isFavorite(s);
                star->setColor(fav ? ccColor3B{255, 214, 70} : ccColor3B{90, 90, 100});
                star->setOpacity(fav ? 255 : 160);
                auto starBtn = CCMenuItemSpriteExtra::create(star, this, menu_selector(KaruwakaMenu::onStar));
                starBtn->setUserObject(CCString::create(s));
                starBtn->setPosition({x + cw - 14.f, y + h / 2});
                menu->addChild(starBtn);
                starSpace = 24.f;
            }

            // カード全体のボタン（押すとチェックを切り替える）
            auto hit = CCNode::create();
            hit->setContentSize({cw - starSpace, h});
            auto cardBtn = CCMenuItemSpriteExtra::create(hit, this, menu_selector(KaruwakaMenu::onCardTap));
            cardBtn->m_scaleMultiplier = 1.f;
            cardBtn->setPosition({x + (cw - starSpace) / 2, y + h / 2});
            cardBtn->setUserObject(toggler);
            menu->addChild(cardBtn);

            float tx = x + 32.f, tw = cw - 40.f - starSpace;
            if (d.empty()) {
                auto tl = makeLabel(t.c_str(), "bigFont.fnt", child ? 0.3f : 0.36f, tw);
                tl->setPosition({tx, y + h / 2});
                parent->addChild(tl, 1);
            }
            else {
                auto tl = makeLabel(t.c_str(), "bigFont.fnt", 0.36f, tw);
                tl->setPosition({tx, y + h / 2 + 7.f});
                parent->addChild(tl, 1);
                auto dl = makeLabel(d.c_str(), "chatFont.fnt", 0.5f, tw, kSubText);
                dl->setPosition({tx, y + h / 2 - 8.f});
                parent->addChild(dl, 1);
            }
        }});
    }

    // 一覧表から、そのタブの項目を見出しつきで並べる
    void listFromTable(Tab tab) {
        char const* lastSec = nullptr;
        for (auto const& d : kToggles) {
            if (d.tab != tab) continue;
            if (d.parent && !jp::rawFlag(d.parent)) continue;
            // Level Thumbnails 連携の項目は、Level Thumbnails が入っているときだけ
            if (std::string_view(d.key).starts_with("lt-") && !ltMod()) continue;
            if (!lastSec || std::string_view(lastSec) != d.secJa) {
                this->section(ja() ? d.secJa : d.secEn);
                lastSec = d.secJa;
            }
            this->toggle(d, d.parent != nullptr);
        }
    }

    // 横に並んだボタンの行
    void buttonRow(std::vector<std::pair<std::string, SEL_MenuHandler>> buttons, char const* bg = "GJ_button_04.png") {
        m_items.push_back({34.f, [this, buttons, bg](CCNode*, CCMenu* menu, float top, float w) {
            float y = top - 17.f;
            float step = w / float(buttons.size());
            for (size_t i = 0; i < buttons.size(); ++i) {
                auto spr = ButtonSprite::create(buttons[i].first.c_str(), "goldFont.fnt", bg, 0.8f);
                spr->setScale(0.55f);
                auto btn = CCMenuItemSpriteExtra::create(spr, this, buttons[i].second);
                btn->setPosition({step * (i + 0.5f), y});
                menu->addChild(btn);
            }
        }});
    }

    // 「名前  ◀ 値 ▶」の項目
    void stepper(char const* title, char const* desc, std::string value, int tag) {
        std::string t = title, d = desc ? desc : "";
        float h = 38.f;
        m_items.push_back({h + 4.f, [this, t, d, value, tag, h](CCNode* parent, CCMenu* menu, float top, float w) {
            float y = top - 2.f - h;
            auto plate = panel(w, h, 85);
            plate->setPosition({0.f, y});
            parent->addChild(plate, 0);

            float ctrlW = 110.f;
            float tw = w - ctrlW - 20.f;
            auto tl = makeLabel(t.c_str(), "bigFont.fnt", 0.36f, tw);
            tl->setPosition({10.f, y + h / 2 + (d.empty() ? 0.f : 7.f)});
            parent->addChild(tl, 1);
            if (!d.empty()) {
                auto dl = makeLabel(d.c_str(), "chatFont.fnt", 0.5f, tw, kSubText);
                dl->setPosition({10.f, y + h / 2 - 8.f});
                parent->addChild(dl, 1);
            }

            // 右側: ◀ 値 ▶
            float cx = w - ctrlW / 2 - 6.f;
            auto box = panel(ctrlW - 28.f, 22.f, 120, {20, 20, 30});
            box->setPosition({cx - (ctrlW - 28.f) / 2, y + h / 2 - 11.f});
            parent->addChild(box, 0);
            auto vl = makeLabel(value.c_str(), "bigFont.fnt", 0.32f, ctrlW - 36.f);
            vl->setAnchorPoint({0.5f, 0.5f});
            vl->setPosition({cx, y + h / 2});
            parent->addChild(vl, 1);
            for (int dir : {-1, 1}) {
                auto spr = CCSprite::createWithSpriteFrameName("GJ_arrow_03_001.png");
                spr->setScale(0.3f);
                if (dir > 0) spr->setFlipX(true);
                auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(KaruwakaMenu::onStep));
                btn->setTag(tag * 2 + (dir > 0 ? 1 : 0));
                btn->setPosition({cx + dir * (ctrlW / 2 - 6.f), y + h / 2});
                menu->addChild(btn);
            }
        }});
    }

    // 文章（複数行は \n で区切る）
    void text(std::string body, float scale = 0.55f, ccColor3B color = {230, 230, 235}) {
        std::vector<std::string> lines;
        size_t i = 0;
        while (true) {
            auto j = body.find('\n', i);
            lines.push_back(body.substr(i, j == std::string::npos ? std::string::npos : j - i));
            if (j == std::string::npos) break;
            i = j + 1;
        }
        float lh = 16.f * scale / 0.55f;
        m_items.push_back({lines.size() * lh + 4.f, [lines, scale, color, lh](CCNode* parent, CCMenu*, float top, float w) {
            float y = top - 2.f - lh / 2;
            for (auto const& l : lines) {
                auto label = makeLabel(l.c_str(), "chatFont.fnt", scale, w - 10.f, color);
                label->setPosition({6.f, y});
                parent->addChild(label);
                y -= lh;
            }
        }});
    }

    void gap(float h) {
        m_items.push_back({h, [](CCNode*, CCMenu*, float, float) {}});
    }

    // ---------- 各タブの中身 ----------
    void listGeneral() {
        // お気に入り
        auto favs = favorites();
        this->section(tr("お気に入り", "Favorites"));
        int shown = 0;
        for (auto const& key : favs) {
            if (auto d = findToggle(key); d && !d->parent) {
                this->toggle(*d);
                ++shown;
            }
        }
        if (shown == 0) {
            this->text(tr("各項目の右の ★ を押すと、ここに並びます", "Press the ★ on any item to pin it here"), 0.5f, kSubText);
        }

        this->listFromTable(Tab::General);
        this->text(tr("Discord の表示には「アプリケーション ID」が必要です。\nDiscord Developer Portal でアプリを作り、その ID を入れてください。",
                      "Discord status needs an application ID.\nCreate an app in the Discord Developer Portal and enter its ID."), 0.45f, kSubText);
        this->buttonRow({{tr("ID を入力（Geode の設定）", "Enter ID (Geode settings)"), menu_selector(KaruwakaMenu::onModSettings)}});

        this->listPresets();

        this->section(tr("記録", "Stats"));
        this->text(jpStatsSummary(), 0.5f, {220, 220, 230});
        this->buttonRow({{tr("スクショのフォルダを開く", "Open screenshot folder"), menu_selector(KaruwakaMenu::onShotFolder)}});

        // キー設定: この MOD のキーをまとめて変える
        this->section(tr("キー設定", "Keys"));
        this->stepper(tr("メニューを開くキー", "Menu key"), tr("karuwaka menu を開く・閉じるキー", "Key to open / close karuwaka menu"),
            menuKeyName(), 2);
        this->stepper(tr("サムネイル撮影キー", "Thumbnail key"), tr("Level Thumbnails で撮る（入っているとき）", "Take a Level Thumbnails thumbnail (if installed)"),
            keyNameOf("lt-shot-key", "F9"), 9);
        for (int i = 0; i < int(std::size(kKeyDefs)); ++i) {
            auto const& k = kKeyDefs[i];
            this->stepper(tr(k.ja, k.en), tr(k.dJa, k.dEn), keyLabel(keyNameOf(k.key, k.def)), 30 + i);
        }
        {
            // 同じキーが 2 つの機能にかぶっていたら知らせる（エディターの 3 つは Ctrl+Shift つきなので別に数える）
            std::vector<std::pair<std::string, std::string>> plain = {
                {menuKeyName(), tr("メニュー", "Menu")}, {keyNameOf("lt-shot-key", "F9"), tr("撮影", "Thumbnail")},
                {keyNameOf("startpos-prev-key", "Q"), tr("開始位置: 前", "Start pos prev")}, {keyNameOf("startpos-next-key", "E"), tr("開始位置: 次", "Start pos next")},
                {keyNameOf("startpos-place-key", "F6"), tr("開始位置: 置く", "Start pos place")}, {keyNameOf("startpos-panel-key", "F7"), tr("開始位置: 一覧", "Start pos list")},
                {keyNameOf("startpos-death-key", "F8"), tr("開始位置: 死んだ所", "Start pos death")}, {keyNameOf("startpos-first-key", ""), tr("開始位置: 最初", "Start pos first")},
                {keyNameOf("startpos-random-key", ""), tr("開始位置: ランダム", "Start pos random")},
            };
            std::vector<std::pair<std::string, std::string>> ctrlShift = {
                {keyNameOf("memo-key", "M"), tr("メモ", "Notes")}, {keyNameOf("clip-copy-key", "C"), tr("コピー", "Copy")}, {keyNameOf("clip-paste-key", "V"), tr("貼り付け", "Paste")},
            };
            std::string warn;
            for (auto* group : {&plain, &ctrlShift}) {
                for (size_t a = 0; a < group->size(); ++a)
                    for (size_t b = a + 1; b < group->size(); ++b)
                        if (!(*group)[a].first.empty() && (*group)[a].first == (*group)[b].first)
                            warn += fmt::format("{}{} = {} / {}", warn.empty() ? "" : "\n", (*group)[a].first, (*group)[a].second, (*group)[b].second);
            }
            if (!warn.empty()) this->text(std::string(tr("同じキーになっています: ", "Same key used twice: ")) + warn, 0.48f, {255, 150, 150});
        }

        this->section(tr("設定の書き出し・読み込み", "Export / import settings"));
        this->text(tr("書き出すと設定がクリップボードにコピーされます。\n友だちに送ったり、別の PC で「読み込み」で使えます。",
                      "Export copies your settings to the clipboard.\nShare them or load them on another PC with Import."), 0.48f, kSubText);
        this->buttonRow({
            {tr("書き出し", "Export"), menu_selector(KaruwakaMenu::onExport)},
            {tr("読み込み", "Import"), menu_selector(KaruwakaMenu::onImport)},
        });
    }

    void listDisplay() {
        auto mod = Mod::get();
        this->listFromTable(Tab::Display);
        this->stepper(tr("文字の大きさ", "Text size"), tr("いつもの文字に対する大きさ", "Size compared to normal text"),
            fmt::format("{:.2f}", jp::num("font-scale")), 0);
        this->stepper(tr("ホーム画面の背景", "Menu background"), tr("次にホーム画面を開いたときに変わる", "Applies next time the home screen opens"),
            [&] {
                int bg = int(jp::integer("menu-bg"));
                if (bg == 0) return std::string(tr("標準", "Default"));
                if (bg < 0) return std::string(tr("ランダム", "Random"));
                return fmt::format("#{}", bg);
            }(), 6);
        this->stepper(tr("フォント", "Font"), tr("日本語を描く Windows のフォント", "Windows font used for Japanese"),
            jp::text("font"), 1);
        this->listHome();
    }

    // ---------- ホーム画面のボタン ----------
    std::vector<JpHomeButton> m_homeButtons;

    static std::string homeButtonName(std::string const& id) {
        struct N { char const* id; char const* ja; char const* en; };
        static N const names[] = {
            {"play-button", "プレイ", "Play"}, {"icon-kit-button", "アイコン", "Icon kit"}, {"editor-button", "エディター", "Editor"},
            {"achievements-button", "実績", "Achievements"}, {"settings-button", "設定", "Settings"}, {"stats-button", "統計", "Stats"},
            {"newgrounds-button", "Newgrounds", "Newgrounds"}, {"daily-chest-button", "宝箱", "Chests"}, {"profile-button", "プロフィール", "Profile"},
            {"robtop-logo-button", "RobTop ロゴ", "RobTop logo"}, {"facebook-button", "Facebook", "Facebook"}, {"twitter-button", "X (Twitter)", "X (Twitter)"},
            {"youtube-button", "YouTube", "YouTube"}, {"twitch-button", "Twitch", "Twitch"}, {"discord-button", "Discord", "Discord"},
            {"more-games-button", "その他のゲーム", "More games"}, {"close-button", "終了", "Quit"},
            {"geode.loader/geode-button", "Geode", "Geode"}, {"karuwaka.nihongo-input/karuwaka-menu-button", "karuwaka menu", "karuwaka menu"},
        };
        for (auto const& n : names) if (id == n.id) return ja() ? n.ja : n.en;
        // ほかの MOD のボタン: 「ボタン名 (MOD の ID)」
        auto slash = id.find('/');
        if (slash != std::string::npos) return fmt::format("{} ({})", id.substr(slash + 1), id.substr(0, slash));
        return id;
    }

    static char const* homeMenuName(std::string const& menu) {
        if (menu == "main-menu") return tr("中央", "Center");
        if (menu == "bottom-menu") return tr("下", "Bottom");
        if (menu == "right-side-menu") return tr("右", "Right");
        if (menu == "profile-menu") return tr("プロフィール", "Profile");
        if (menu == "social-media-menu") return "SNS";
        if (menu == "more-games-menu") return tr("その他", "More");
        if (menu == "close-menu") return tr("終了", "Quit");
        return "";
    }

    void listHome() {
        this->section(tr("ホーム画面のボタン", "Home screen buttons"));
        m_homeButtons = jpHomeButtons();
        if (m_homeButtons.empty()) {
            this->text(tr("ホーム画面を一度開くと、ここにボタンが並びます", "Open the home screen once to list its buttons here"), 0.48f, kSubText);
            return;
        }
        this->text(tr("チェックを外すと隠れます。◀ ▶ で同じ場所の中の順番を変えます（すぐ反映）",
                      "Uncheck to hide. Use ◀ ▶ to reorder within the same area (applies right away)"), 0.45f, kSubText);
        std::string lastMenu;
        for (int i = 0; i < int(m_homeButtons.size()); ++i) {
            auto const& b = m_homeButtons[i];
            if (b.menu != lastMenu) {
                lastMenu = b.menu;
                this->text(homeMenuName(b.menu), 0.45f, kAccent);
            }
            float h = 26.f;
            std::string name = homeButtonName(b.id);
            bool shown = !b.hidden;
            m_items.push_back({h + 3.f, [this, i, name, shown, h](CCNode* parent, CCMenu* menu, float top, float w) {
                float y = top - 2.f - h;
                auto plate = panel(w, h, shown ? 85 : 50);
                plate->setPosition({0.f, y});
                parent->addChild(plate, 0);
                auto off = CCSprite::createWithSpriteFrameName("GJ_checkOff_001.png");
                auto on = CCSprite::createWithSpriteFrameName("GJ_checkOn_001.png");
                auto tog = CCMenuItemToggler::create(off, on, this, menu_selector(KaruwakaMenu::onHomeShow));
                tog->setScale(0.42f);
                tog->toggle(shown);
                tog->setTag(i);
                tog->setPosition({16.f, y + h / 2});
                menu->addChild(tog);
                auto label = makeLabel(name.c_str(), "bigFont.fnt", 0.32f, w - 110.f, shown ? ccColor3B{235, 235, 240} : ccColor3B{130, 130, 140});
                label->setPosition({32.f, y + h / 2});
                parent->addChild(label, 1);
                for (int d : {-1, 1}) {
                    auto spr = CCSprite::createWithSpriteFrameName("navArrowBtn_001.png");
                    spr->setScale(0.32f);
                    if (d < 0) spr->setFlipX(true);
                    auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(KaruwakaMenu::onHomeMove));
                    btn->setTag(i * 2 + (d > 0 ? 1 : 0));
                    btn->setPosition({w - (d < 0 ? 46.f : 18.f), y + h / 2});
                    menu->addChild(btn);
                }
            }});
        }
        this->buttonRow({{tr("ホーム画面のボタンを元に戻す", "Reset home screen buttons"), menu_selector(KaruwakaMenu::onHomeReset)}});
    }

    void onHomeShow(CCObject* sender) {
        int i = static_cast<CCNode*>(sender)->getTag();
        if (i < 0 || i >= int(m_homeButtons.size())) return;
        // toggle される前に呼ばれるので、今の逆が新しい状態（チェック＝表示）
        bool show = !static_cast<CCMenuItemToggler*>(sender)->isToggled();
        jpHomeSetHidden(m_homeButtons[i].menu, m_homeButtons[i].id, !show);
        Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
    }

    void onHomeMove(CCObject* sender) {
        int tag = static_cast<CCNode*>(sender)->getTag();
        int i = tag / 2, dir = (tag % 2) ? 1 : -1;
        if (i < 0 || i >= int(m_homeButtons.size())) return;
        jpHomeMove(m_homeButtons[i].menu, m_homeButtons[i].id, dir);
        Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
    }

    void onHomeReset(CCObject*) {
        jpHomeReset();
        Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
    }

    void listPlay() {
        this->listFromTable(Tab::Play);
        {
            char const* modes[4][2] = {{"GD のまま", "GD default"}, {"後から押したほう", "Last pressed"}, {"止まる", "Neutral (stop)"}, {"先に押したほう", "First pressed"}};
            int m = std::clamp(int(jp::integer("plat-socd")), 0, 3);
            this->stepper(tr("左右の同時押し", "Left + right together"), tr("プラットフォーマーで左右を一緒に押したとき", "When both are held in platformer"),
                tr(modes[m][0], modes[m][1]), 19);
            this->text(tr("プラットフォーマーの左右・ジャンプのキーは「一般」タブのキー設定で足せます",
                          "Add platformer left / right / jump keys in General > Keys"), 0.42f, kSubText);
        }
        if (jp::rawFlag("show-keys")) {
            this->section(tr("キー表示", "Input display"));
            char const* corners[4][2] = {{"左下", "Bottom left"}, {"右下", "Bottom right"}, {"左上", "Top left"}, {"右上", "Top right"}};
            int corner = std::clamp(int(jp::integer("keys-pos")), 0, 3);
            this->stepper(tr("キー表示の位置", "Input position"), tr("画面の四隅から選ぶ", "Pick a corner of the screen"),
                tr(corners[corner][0], corners[corner][1]), 7);
            this->stepper(tr("キー表示の大きさ", "Input size"), tr("0.50〜2.00", "0.50 - 2.00"),
                fmt::format("{:.2f}", jp::num("keys-scale")), 8);
        }
        this->section(tr("クリック音", "Click sound"));
        this->stepper(tr("クリック音", "Click sound"), tr("ジャンプを押したときに鳴らす音", "Sound when you press jump"), jpClickSoundName(), 4);
        this->stepper(tr("クリック音の大きさ", "Click volume"), tr("0.00〜1.00", "0.00 - 1.00"),
            fmt::format("{:.2f}", jp::num("click-volume")), 5);
        this->text(tr("「カスタム」は、下のフォルダに click.ogg / click.wav / click.mp3 を置くと鳴ります",
                      "\"Custom\" plays click.ogg / .wav / .mp3 from the folder below"), 0.45f, kSubText);
        this->buttonRow({{tr("カスタム音のフォルダを開く", "Open custom sound folder"), menu_selector(KaruwakaMenu::onClickFolder)}});
    }

    void listPractice() {
        this->listFromTable(Tab::Practice);
        if (jp::rawFlag("startpos-tools")) {
            this->section(tr("開始位置の細かい設定", "Start position options"));
            this->stepper(tr("死んだ所の何秒前に置くか", "Seconds before death"), tr("「死んだ所の手前」「いちばん死ぬ所の手前」で使う", "Used by the \"before death\" buttons"),
                ja() ? fmt::format("{} 秒", jp::integer("startpos-before")) : fmt::format("{}s", jp::integer("startpos-before")), 21);
            if (jp::rawFlag("startpos-section")) {
                char const* modes[3][2] = {{"動かない", "Stay"}, {"次へ進む", "Next"}, {"前へ戻る", "Previous"}};
                int m = std::clamp(int(jp::integer("startpos-auto")), 0, 2);
                this->stepper(tr("続けて成功したら", "After a streak"), tr("「前へ戻る」は後ろの区間から順に練習する", "\"Previous\" practices from the end backwards"),
                    tr(modes[m][0], modes[m][1]), 22);
                if (m > 0) this->stepper(tr("何回続けて成功したら動くか", "Streak needed"), nullptr, fmt::format("{}", jp::integer("startpos-goal")), 23);
            }
            this->buttonRow({{tr("開始位置の一覧（プレイ中）", "Start position list (in a level)"), menu_selector(KaruwakaMenu::onStartPosPanel)}});
            this->text(tr("開始位置から始めた挑戦は、GD の記録に残りません（テストモードになります）",
                          "Attempts from a start position don't count (GD's test mode)"), 0.42f, kSubText);
        }
        if (jp::rawFlag("plat-autocp")) {
            this->stepper(tr("自動チェックポイントの間隔", "Auto checkpoint interval"), tr("何秒ごとに置くか（3 ブロック以上動いたときだけ）", "Seconds between checkpoints (only after moving 3+ blocks)"),
                ja() ? fmt::format("{} 秒", jp::integer("plat-autocp-sec")) : fmt::format("{}s", jp::integer("plat-autocp-sec")), 20);
        }
        // mp4 の書き出し（レベル画面の「リプレイ」の mp4 ボタン）
        this->section(tr("mp4 の書き出し", "mp4 export"));
        {
            char const* res[3] = {"720p", "1080p", "480p"};
            char const* q[3][2] = {{"ふつう", "Normal"}, {"きれい", "High"}, {"軽い", "Small"}};
            this->stepper(tr("解像度", "Resolution"), tr("1080p はきれいだが重い", "1080p looks better but is heavier"),
                res[std::clamp(int(jp::integer("mp4-res")), 0, 2)], 14);
            this->stepper(tr("fps", "Frame rate"), tr("30 にすると軽くなる", "30 is lighter"),
                jp::integer("mp4-fps") == 1 ? "30" : "60", 15);
            int qi = std::clamp(int(jp::integer("mp4-quality")), 0, 2);
            this->stepper(tr("画質", "Quality"), tr("「軽い」はファイルが小さい", "\"Small\" makes smaller files"), tr(q[qi][0], q[qi][1]), 16);
            char const* sp[3] = {"1x", "2x", "4x"};
            this->stepper(tr("書き出しの速さ", "Export speed"), tr("倍速で録って音を戻す（4x は音が少しこもる）", "Records faster, then slows the sound back (4x sounds a bit muffled)"),
                sp[std::clamp(int(jp::integer("mp4-speed")), 0, 2)], 18);
            this->toggle(ToggleDef{"mp4-hw", Tab::Practice, "", "", "GPU で動画を作る", "Use GPU encoder",
                "NVIDIA・AMD・Intel のエンコーダーがあれば使う（速くて軽い）", "Use the graphics card's encoder when available (faster)"});
        }
        if (jp::rawFlag("save-replays") && jp::rawFlag("replay-mic")) {
            this->stepper(tr("リプレイの声の大きさ", "Replay voice volume"), tr("0.00〜2.00（再生するとき）", "0.00 - 2.00 (when playing back)"),
                fmt::format("{:.2f}", jp::num("replay-mic-volume")), 13);
            this->text(tr("声は、記録した挑戦のあいだだけ録ります（ポーズ中は録りません）。\nリプレイのフォルダに .kpr と同じ名前の .wav で保存されます",
                          "Your voice is recorded only during the recorded attempt (not while paused).\nIt is saved as a .wav next to the .kpr in the replays folder"), 0.45f, kSubText);
        }
        this->gap(4.f);
        this->text(tr("スマート開始位置・練習の一発クリアのアイデア元: QOLMOD（TheSillyDoggo）",
                      "Smart StartPos / Practice one-run idea: QOLMod by TheSillyDoggo"), 0.45f, {140, 140, 155});
    }

    void listEditor() {
        this->listFromTable(Tab::Editor);
        if (jp::rawFlag("editor-worktime")) {
            auto top = jpWorkTimeTop(5);
            if (!top.empty()) {
                this->section(tr("作業時間が長いレベル", "Most worked-on levels"));
                for (auto const& [name, secs] : top) this->text(fmt::format("{}   {}", name, jpFormatWorkTime(secs)), 0.5f, {220, 220, 230});
            }
        }
        if (jp::rawFlag("editor-autobackup")) {
            this->stepper(tr("バックアップの間隔", "Backup interval"), tr("何分ごとに保存するか（1 レベル 10 個まで残す）", "Minutes between backups (keeps 10 per level)"),
                ja() ? fmt::format("{} 分", jp::integer("editor-backup-minutes")) : fmt::format("{} min", jp::integer("editor-backup-minutes")), 17);
        }
        this->section(tr("エディターのメモ", "Editor notes"));
        this->text(tr("レベルごとにメモを残せます。エディターで Ctrl+Shift+M か、\nエディターのポーズ画面の「メモ」から開けます。",
                      "Keep notes per level. Open with Ctrl+Shift+M in the editor\nor the Notes button in the editor pause menu."), 0.45f, kSubText);
        this->buttonRow({{tr("メモを開く", "Open notes"), menu_selector(KaruwakaMenu::onEditorMemo)}});
    }

    void listCheats() {
        this->listFromTable(Tab::Cheats);
        this->stepper(tr("スピード", "Speed"), tr("スピードハックの速さ（1.00 がふつう）", "Speedhack speed (1.00 = normal)"),
            fmt::format("x{:.2f}", jp::num("speed")), 3);
        this->gap(4.f);
        this->text(tr("Noclip・スピードハック・リプレイ再生を使った挑戦は、クリアしても練習クリア扱いになります",
                      "Runs using noclip, speedhack or replay playback end as a practice completion"), 0.45f, {140, 140, 155});
    }

    void listLevel() {
        this->section(tr("おすすめ", "Discover"));
        this->text(tr("DL が少ないのに、いいね率が高いレベルを探して「今日の 1 レベル」にします",
                      "Finds a level with few downloads but a high like rate"), 0.48f, kSubText);
        this->buttonRow({{tr("隠れた名作ガチャ", "Hidden Gems"), menu_selector(KaruwakaMenu::onGems)}}, "GJ_button_01.png");
        this->listFromTable(Tab::Level);
        this->text(tr("レベル画面のピンクの K++ ボタンから、ID コピー・詳細・リプレイ・Layout Map を使えます",
                      "The pink K++ button on a level page has Copy ID, Details, Replays and Layout Map"), 0.45f, kSubText);
    }


    // ---------- プリセット ----------
    std::vector<std::string> m_presetNames;

    void listPresets() {
        this->section(tr("プリセット", "Presets"));
        m_presetNames = jpPresetNames();
        auto current = jpPresetCurrent();
        if (m_presetNames.empty()) {
            this->text(tr("今の設定に名前をつけて保存し、ワンクリックで切り替えられます（例: 練習用・動画用）",
                          "Save your current settings with a name and switch with one click (e.g. Practice, Video)"), 0.48f, kSubText);
        }
        for (int i = 0; i < int(m_presetNames.size()); ++i) {
            std::string name = m_presetNames[i];
            bool using_ = name == current;
            float h = 30.f;
            m_items.push_back({h + 4.f, [this, name, using_, i, h](CCNode* parent, CCMenu* menu, float top, float w) {
                float y = top - 2.f - h;
                auto plate = panel(w, h, using_ ? 140 : 85, using_ ? ccColor3B{45, 30, 50} : ccColor3B{0, 0, 0});
                plate->setPosition({0.f, y});
                parent->addChild(plate, 0);
                auto label = makeLabel(using_ ? fmt::format("{}   {}", name, tr("（使用中）", "(in use)")).c_str() : name.c_str(),
                    "bigFont.fnt", 0.34f, w - 170.f, using_ ? kAccent : ccColor3B{235, 235, 240});
                label->setPosition({10.f, y + h / 2});
                parent->addChild(label, 1);
                struct B { char const* t; SEL_MenuHandler sel; char const* bg; float x; };
                B const btns[] = {
                    {tr("使う", "Use"), menu_selector(KaruwakaMenu::onPresetUse), "GJ_button_01.png", w - 128.f},
                    {tr("上書き", "Update"), menu_selector(KaruwakaMenu::onPresetUpdate), "GJ_button_04.png", w - 72.f},
                    {"x", menu_selector(KaruwakaMenu::onPresetDelete), "GJ_button_06.png", w - 22.f},
                };
                for (auto const& b : btns) {
                    auto spr = ButtonSprite::create(b.t, "bigFont.fnt", b.bg, 0.6f);
                    spr->setScale(0.38f);
                    auto btn = CCMenuItemSpriteExtra::create(spr, this, b.sel);
                    btn->setTag(i);
                    btn->setPosition({b.x, y + h / 2});
                    menu->addChild(btn);
                }
            }});
        }
        this->buttonRow({{tr("今の設定をプリセットに保存", "Save current settings as a preset"), menu_selector(KaruwakaMenu::onPresetNew)}}, "GJ_button_01.png");
    }

    std::string presetAt(CCObject* sender) {
        int i = static_cast<CCNode*>(sender)->getTag();
        return (i >= 0 && i < int(m_presetNames.size())) ? m_presetNames[i] : std::string();
    }

    void onPresetNew(CCObject*) {
        jpPresetAskAndSave([self = Ref(this)] { self->buildList(); });
    }

    void onPresetUse(CCObject* sender) {
        auto name = presetAt(sender);
        if (name.empty() || !jpPresetApply(name)) return;
        Notification::create(ja() ? fmt::format("「{}」に切り替えました", name) : fmt::format("Switched to \"{}\"", name), NotificationIcon::Success, 2.f)->show();
        Loader::get()->queueInMainThread([self = Ref(this)] { self->rebuild(); });
    }

    void onPresetUpdate(CCObject* sender) {
        auto name = presetAt(sender);
        if (name.empty()) return;
        jpPresetSave(name);
        Notification::create(ja() ? fmt::format("「{}」を今の設定で上書きしました", name) : fmt::format("Updated \"{}\"", name), NotificationIcon::Success, 2.f)->show();
        Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
    }

    void onPresetDelete(CCObject* sender) {
        auto name = presetAt(sender);
        if (name.empty()) return;
        Ref<KaruwakaMenu> self = this;
        createQuickPopup(tr("プリセットを消す", "Delete preset"),
            ja() ? fmt::format("「{}」を消しますか？", name) : fmt::format("Delete \"{}\"?", name),
            tr("やめる", "Cancel"), tr("消す", "Delete"), [self, name](FLAlertLayer*, bool yes) {
                if (!yes) return;
                jpPresetDelete(name);
                self->buildList();
            });
    }

    // ---------- 連携 ----------
    int m_linkSub = 0; // 連携タブで選んでいる MOD（入っているものの中の番号）

    // 連携タブの上の小タブ（入っている MOD ごと）
    float m_linkScroll = 0.f; // 小タブの段の横のスクロール位置（作り直しても戻す）

    float buildLinkTabs() {
        // 先頭は「全般」（nullptr）、そのあとに入っている MOD
        auto mods = loadedLinkMods();
        mods.insert(mods.begin(), nullptr);
        if (m_linkSub >= int(mods.size())) m_linkSub = 0;
        std::vector<std::string> names;
        for (auto m : mods) names.push_back(m ? m->name : tr("全般", "General"));
        float x = bodyX() + 10.f;
        float top = kHeight - kPad - kHeaderH - 4.f;
        float h = 20.f;
        Ref<KaruwakaMenu> self = this;
        auto bar = LinkTabBar::create(names, m_linkSub, bodyW() - 20.f, m_linkScroll,
            [self](int i) {
                if (i == self->m_linkSub) return;
                self->m_linkSub = i;
                Loader::get()->queueInMainThread([self] { self->buildBody(); });
            },
            [this](float off) { m_linkScroll = off; });
        bar->setPosition({x, top - h});
        m_body->addChild(bar, 3);
        return h + 14.f;
    }

    void onLinkSub(CCObject* sender) {
        int i = static_cast<CCNode*>(sender)->getTag();
        if (i == m_linkSub) return;
        m_linkSub = i;
        Loader::get()->queueInMainThread([self = Ref(this)] { self->buildBody(); });
    }

    void listLink() {
        auto mods = loadedLinkMods();
        mods.insert(mods.begin(), nullptr);
        int sub = std::clamp(m_linkSub, 0, int(mods.size()) - 1);
        if (!mods[sub]) return this->listLinkGeneral();
        std::string_view id = mods[sub]->id;
        if (id == "cdc.level_thumbnails") this->listLinkLevelThumbnails();
        else if (id == "eclipse.eclipse-menu") {
            this->listLinkEclipseLabels();
            this->listLinkOverlaps(0);
        }
        else if (id == "dankmeme.globed2") {
            this->section("Globed");
            this->toggle(ToggleDef{"globed-no-cheats", Tab::Link, "", "", "Globed 中はチート系を止める", "No cheats in Globed",
                "オンラインで遊んでいるあいだは Noclip・スピードハックを止める", "Turn off noclip and speedhack while playing online"});
            this->toggle(ToggleDef{"globed-discord", Tab::Link, "", "", "Discord に「Globed でオンライン」", "Globed in Discord status",
                "Discord のステータスに、Globed で遊んでいることを書き添える", "Adds \"online (Globed)\" to your Discord status"});
        }
        else if (id == "b1rtek.gddlintegration") {
            this->section("GDDL");
            this->toggle(ToggleDef{"gddl-card", Tab::Link, "", "", "記念カードに Tier を入れる", "Tier on clear card",
                "GDDL Integration が知っているレベルなら、クリアの記念カードに「GDDL Tier 12」を入れる", "Adds \"GDDL Tier 12\" to the clear card when known"});
            this->text(tr("Tier は GDDL Integration が保存している一覧から読みます（GDDL の一覧を一度開くと増えます）",
                          "Tiers come from GDDL Integration's saved list (open its list once to fill it)"), 0.42f, kSubText);
        }
        else if (id == "thesillydoggo.qolmod") this->listLinkOverlaps(1);
        else if (id == "toastexgd.toastyreplay-lite") this->listLinkOverlaps(2);
        else if (id == "elohmrow.death_tracker") {
            this->section("Death Tracker");
            this->text(tr("レベル画面の K++ ツールの「成長日記」の右上に「Death Tracker」ボタンが出ます。\nDeath Tracker が記録した％ごとの死亡回数を、棒グラフで見られます（いちばん多い％は赤）",
                          "A \"Death Tracker\" button appears in K++ tools > Diary.\nIt shows Death Tracker's deaths per percent as a bar chart (the worst % in red)"), 0.45f, {220, 220, 230});
        }
    }

    // 全般: ほかの MOD 優先の設定と、いまかぶっている機能
    void listLinkGeneral() {
        this->section(tr("ほかの MOD とかぶる機能", "Features other mods also have"));
        this->toggle(kDeferToggle);
        bool defer = jp::rawFlag("defer-other-mods");
        int shown = 0;
        for (auto const& r : jpOverlapRows()) {
            if (r.eclipse != 1 && r.qol != 1 && r.toasty != 1) continue;
            std::string by;
            for (auto [st, name] : {std::pair{r.eclipse, "Eclipse"}, std::pair{r.qol, "QOLMod"}, std::pair{r.toasty, "ToastyReplay"}}) {
                if (st == 1) by += (by.empty() ? "" : "・") + std::string(name);
            }
            bool mine = jp::rawFlag(r.key);
            std::string state = !mine ? std::string(tr("こちらは OFF", "off here"))
                              : defer ? std::string(tr("こちらは止めています", "stopped here"))
                                      : std::string(tr("両方で動いています（二重）", "running in both"));
            this->text(fmt::format("{}: {} {}  →  {}", toggleName(r.key), by, tr("で ON", "on"), state), 0.5f,
                mine && !defer ? ccColor3B{255, 170, 120} : ccColor3B{220, 220, 230});
            ++shown;
        }
        if (shown == 0) {
            this->text(tr("いま Eclipse・QOLMod で ON になっている、かぶる機能はありません",
                          "No overlapping features are on in Eclipse or QOLMod right now"), 0.48f, kSubText);
        }
        this->text(tr("Noclip・スピードハック・当たり判定・細かい％・すぐリスポーン・死亡エフェクト・トレイル・アイコン・\n開始位置・練習の一発クリア・スライダー・ズーム・曲の自動 DL・自動 LDM などが対象です",
                      "Covers noclip, speedhack, hitboxes, accurate %, respawn, death effect, trail, icons,\nstart positions, practice completion, slider, zoom, song download, auto LDM and more"), 0.42f, kSubText);

        if (!ltMod()) {
            this->section(tr("連携できる MOD", "Supported mods"));
            this->text(tr("下の MOD を入れると、ここにその MOD のタブができます", "Install one of these mods and its tab will show up here"), 0.48f, kSubText);
            for (auto const& m : kLinkMods) {
                this->text(fmt::format("{}: {}", m.name, ja() ? m.dJa : m.dEn), 0.5f, {220, 220, 230});
            }
            this->buttonRow({{tr("Level Thumbnails を入れる", "Get Level Thumbnails"), menu_selector(KaruwakaMenu::onLevelThumbnails)}}, "GJ_button_01.png");
        }
    }

    // Eclipse: ラベルに渡す変数
    void listLinkEclipseLabels() {
        this->section(tr("Eclipse のラベル", "Eclipse labels"));
        this->toggle(ToggleDef{"eclipse-labels", Tab::Link, "", "", "karuwaka の値をラベルに渡す", "Give values to labels",
            "Eclipse のラベルに下の名前を書くと、karuwaka の値が出る", "Write the names below in an Eclipse label to show karuwaka values"});
        this->text(tr("{karuwaka_cps}  1 秒あたりのクリック数\n{karuwaka_clicks}  この挑戦のクリック数\n{karuwaka_mode}  ゲームモードと速さ\n{karuwaka_timing}  早い・遅いの平均（ms）\n{karuwaka_timing_count}  判定した回数",
                      "{karuwaka_cps}  clicks per second\n{karuwaka_clicks}  clicks this attempt\n{karuwaka_mode}  game mode and speed\n{karuwaka_timing}  avg early/late (ms)\n{karuwaka_timing_count}  judged presses"), 0.45f, {220, 220, 230});
    }

    // Eclipse・QOLMod: かぶる機能と、その MOD での ON/OFF
    // which: 0 = Eclipse, 1 = QOLMod, 2 = ToastyReplay
    void listLinkOverlaps(int which) {
        char const* name = which == 0 ? "Eclipse" : which == 1 ? "QOLMod" : "ToastyReplay";
        this->section(ja() ? fmt::format("{} とかぶる機能", name).c_str() : fmt::format("Features shared with {}", name).c_str());
        bool defer = jp::rawFlag("defer-other-mods");
        for (auto const& r : jpOverlapRows()) {
            int st = which == 0 ? r.eclipse : which == 1 ? r.qol : r.toasty;
            if (st < 0) continue;
            bool mine = jp::rawFlag(r.key);
            std::string here = !mine ? std::string(tr("OFF", "off")) : (st == 1 && defer) ? std::string(tr("止めています", "stopped")) : std::string(tr("ON", "on"));
            this->text(fmt::format("{}   {}: {}   karuwaka: {}", toggleName(r.key), name, st == 1 ? "ON" : "OFF", here), 0.5f,
                st == 1 ? ccColor3B{255, 214, 120} : ccColor3B{200, 200, 210});
        }
        this->text(tr("「全般」の「ほかの MOD で ON の機能は動かさない」が ON なら、ここで ON のものは karuwaka 側では動きません",
                      "With \"Let other mods win\" on (General), features that are on here stay off in karuwaka"), 0.42f, kSubText);
    }

    void listLinkLevelThumbnails() {
        auto lt = ltMod();
        if (!lt) return;

        // プレイ中なら、いまのレベルで撮れるかを出す
        if (PlayLayer::get()) {
            this->section(tr("いまのレベル", "This level"));
            auto why = jpLtShotProblem();
            if (why.empty()) this->text(tr("撮れます。ポーズ画面の右のボタンか、撮影キーで撮れます", "You can take a thumbnail here (pause menu button or the key)"), 0.5f, {120, 230, 140});
            else this->text(why, 0.5f, {255, 150, 150});
        }

        // 連携（この MOD の設定）
        this->listFromTable(Tab::Link);
        this->stepper(tr("サムネイル撮影キー", "Thumbnail key"), tr("プレイ中に押すと Level Thumbnails で撮る", "Press while playing to take a thumbnail"),
            jp::text("lt-shot-key").empty() ? std::string("F9") : jp::text("lt-shot-key"), 9);
        this->buttonRow({{tr("いま撮る（プレイ中）", "Take now (while playing)"), menu_selector(KaruwakaMenu::onLtShot)}});

        // Level Thumbnails 本体の設定
        this->section(tr("Level Thumbnails の設定", "Level Thumbnails settings"));
        for (auto const& d : kLtToggles) this->toggle(d);
        this->stepper(tr("背景の暗さ", "Background darkening"), tr("1〜255（大きいほど暗い）", "1 - 255 (higher = darker)"),
            fmt::format("{}", lt->getSettingValue<int64_t>("darkening")), 10);
        this->stepper(tr("ぼかしの強さ", "Blur strength"), tr("1〜10", "1 - 10"),
            fmt::format("{}", lt->getSettingValue<int64_t>("blur-strength")), 11);
        this->stepper(tr("背景の画質", "Background quality"), tr("低いほど読み込みが速い", "Lower loads faster"),
            [&] {
                auto q = lt->getSettingValue<std::string>("level-bg-quality");
                if (!ja()) return q;
                return std::string(q == "Low" ? "低" : q == "Medium" ? "中" : "高");
            }(), 12);
        this->buttonRow({
            {tr("Level Thumbnails の設定を開く", "Open its settings"), menu_selector(KaruwakaMenu::onLtSettings)},
            {tr("キャッシュを消す", "Clear cache"), menu_selector(KaruwakaMenu::onLtClearCache)},
        });
        this->section(tr("クリアの記念カード", "Clear card"));
        this->toggle(ToggleDef{"lt-card-bg", Tab::Link, "", "", "サムネイルをカードの背景に", "Thumbnail as card background",
            "そのレベルの画像を保存していれば、記念カードの背景にする（ImagePlus が必要）", "Use the saved level image as the clear card background (needs ImagePlus)"});
        this->text(tr("撮影ボタンは、ダウンロードしたオンラインのレベルのポーズ画面にだけ出ます（自分のエディターのレベルや公式レベルには出ません）",
                      "The button only appears in the pause menu of downloaded online levels (not your own or official levels)"), 0.45f, kSubText);
    }

    // ---------- 検索 ----------
    std::string m_search; // 検索している言葉

    float buildSearchInput() {
        float x = bodyX() + 8.f, w = bodyW() - 16.f;
        float top = kHeight - kPad - kHeaderH - 2.f;
        float rowH = 28.f;
        float y = top - rowH;
        auto p = panel(w, rowH, 85);
        p->setPosition({x, y});
        m_body->addChild(p);
        auto c = makeLabel(tr("さがす", "Search"), "bigFont.fnt", 0.3f, 60.f);
        c->setPosition({x + 8.f, y + rowH / 2});
        m_body->addChild(c);
        float inW = (w - 72.f) / 0.65f;
        auto input = TextInput::create(inW, "", "chatFont.fnt");
        input->setScale(0.65f);
        input->setPosition({x + 64.f + inW * 0.65f / 2, y + rowH / 2});
        input->setMaxCharCount(40);
        input->setString(m_search);
        // 打つたびに一覧だけ作り直す（入力欄はそのまま）
        input->setCallback([this](std::string const& v) {
            m_search = v;
            Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
        });
        m_body->addChild(input, 2);
        return (top - y) + 6.f;
    }

    void listSearch() {
        auto q = lower(m_search);
        q.erase(0, q.find_first_not_of(' '));
        while (!q.empty() && q.back() == ' ') q.pop_back();
        if (q.empty()) {
            this->text(tr("設定の名前や説明の言葉で探せます（例: 当たり判定、練習、FPS）",
                          "Search by name or description (e.g. hitbox, practice, FPS)"), 0.5f, kSubText);
            return;
        }
        int n = 0;
        for (auto const& d : kToggles) {
            std::string hay = lower(std::string(d.key) + " " + d.ja + " " + d.en + " " + d.dJa + " " + d.dEn);
            if (hay.find(q) != std::string::npos) ++n;
        }
        this->section((ja() ? fmt::format("見つかった項目: {}", n) : fmt::format("Results: {}", n)).c_str());
        for (auto const& d : kToggles) {
            std::string hay = lower(std::string(d.key) + " " + d.ja + " " + d.en + " " + d.dJa + " " + d.dEn);
            if (hay.find(q) != std::string::npos) this->toggle(d);
        }
        if (n == 0) this->text(tr("見つかりませんでした", "Nothing found"), 0.5f, kSubText);
    }

    // ---------- 操作（★・書き出し・読み込み） ----------
    void onStar(CCObject* sender) {
        std::string key = static_cast<CCString*>(static_cast<CCNode*>(sender)->getUserObject())->getCString();
        auto f = favorites();
        auto it = std::find(f.begin(), f.end(), key);
        if (it != f.end()) f.erase(it);
        else f.push_back(key);
        Mod::get()->setSavedValue("favorites", f);
        Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
    }

    // 書き出す設定（チェックの項目すべて＋文字・キーの設定）
    void onExport(CCObject*) {
        auto mod = Mod::get();
        std::string json = "{\"karuwaka-super-mod\":1";
        for (auto const& d : kToggles) {
            json += fmt::format(",\"{}\":{}", d.key, jp::rawFlag(d.key) ? "true" : "false");
        }
        json += fmt::format(",\"font\":\"{}\"", jp::text("font"));
        json += fmt::format(",\"font-scale\":{:.2f}", jp::num("font-scale"));
        json += fmt::format(",\"menu-key\":\"{}\"", menuKeyName());
        json += "}";
        if (utils::clipboard::write(json)) {
            Notification::create(tr("設定をクリップボードにコピーしました", "Settings copied to clipboard"), NotificationIcon::Success)->show();
        }
        else {
            Notification::create(tr("コピーできませんでした", "Could not copy"), NotificationIcon::Error)->show();
        }
    }

    void onImport(CCObject*) {
        auto parsed = matjson::parse(utils::clipboard::read());
        if (!parsed || !parsed.unwrap().contains("karuwaka-super-mod")) {
            FLAlertLayer::create(tr("読み込めません", "Can't import"),
                tr("クリップボードに karuwaka super mod++ の\n設定が入っていません。", "The clipboard doesn't contain\nkaruwaka super mod++ settings."), "OK")->show();
            return;
        }
        auto v = parsed.unwrap();
        auto mod = Mod::get();
        int count = 0;
        for (auto const& d : kToggles) {
            if (!v.contains(d.key)) continue;
            if (auto b = v[d.key].asBool()) {
                mod->setSettingValue<bool>(d.key, b.unwrap());
                ++count;
            }
        }
        if (auto s = v["font"].asString()) mod->setSettingValue<std::string>("font", s.unwrap());
        if (auto n = v["font-scale"].asDouble()) mod->setSettingValue<double>("font-scale", std::clamp(n.unwrap(), 0.5, 2.0));
        if (auto k = v["menu-key"].asString()) mod->setSettingValue<std::string>("menu-key", k.unwrap());

        // 反映
        jpApplyImeSetting();
        jpApplyHitboxes();
        jpApplyPracticeMusic();
        jpRetranslateScene();
        Notification::create(ja() ? fmt::format("{} 個の設定を読み込みました", count)
                                  : fmt::format("Imported {} settings", count), NotificationIcon::Success)->show();
        Loader::get()->queueInMainThread([self = Ref(this)] { self->rebuild(); });
    }

    void listAbout() {
        auto mod = Mod::get();
        // 名前とバージョンのカード
        m_items.push_back({52.f, [mod](CCNode* parent, CCMenu*, float top, float w) {
            float y = top - 50.f;
            auto plate = panel(w, 48.f, 85);
            plate->setPosition({0.f, y});
            parent->addChild(plate);
            if (auto icon = CCSprite::create("kmenu.png"_spr)) {
                icon->setScale(34.f / std::max(1.f, icon->getContentSize().height));
                icon->setPosition({26.f, y + 24.f});
                parent->addChild(icon);
            }
            auto name = makeLabel("karuwaka super mod++", "goldFont.fnt", 0.55f, w - 60.f);
            name->setPosition({50.f, y + 31.f});
            parent->addChild(name);
            auto info = makeLabel(fmt::format("{} {}   {} かるわか", tr("バージョン", "Version"),
                mod->getVersion().toVString(), tr("作者", "Author")).c_str(), "chatFont.fnt", 0.55f, w - 60.f, kSubText);
            info->setPosition({50.f, y + 13.f});
            parent->addChild(info);
        }});
        this->gap(4.f);
        this->text(tr("GD で日本語を入力・表示できるようにする MOD。\nMOD がない人には、日本語がローマ字で見えます。\nGD と Geode の画面の日本語化、プレイの便利機能も入っています。",
                      "Type and show Japanese in GD.\nPlayers without this mod see romaji.\nAlso translates GD and Geode, and adds gameplay tools."));
        this->gap(4.f);
        this->text(tr("クレジット: スマート開始位置・練習の一発クリアは\nQOLMOD（TheSillyDoggo）の機能がアイデア元です。",
                      "Credits: Smart StartPos and Practice one-run clear\nare based on ideas from QOLMod by TheSillyDoggo."), 0.48f, {150, 150, 165});
        this->gap(6.f);

        // ボタンの行
        m_items.push_back({36.f, [this](CCNode* parent, CCMenu* menu, float top, float w) {
            float y = top - 18.f;
            auto gh = ButtonSprite::create("GitHub", "goldFont.fnt", "GJ_button_04.png", 0.8f);
            gh->setScale(0.62f);
            auto ghBtn = CCMenuItemSpriteExtra::create(gh, this, menu_selector(KaruwakaMenu::onGithub));
            ghBtn->setPosition({w / 2 - 60.f, y});
            menu->addChild(ghBtn);
            auto upd = ButtonSprite::create(tr("更新を確認", "Check update"), "goldFont.fnt", "GJ_button_01.png", 0.8f);
            upd->setScale(0.62f);
            auto updBtn = CCMenuItemSpriteExtra::create(upd, this, menu_selector(KaruwakaMenu::onCheckUpdate));
            updBtn->setPosition({w / 2 + 55.f, y});
            menu->addChild(updBtn);
        }});
    }

    // ---------- フレンド ----------
    // 一覧の上に固定で置く入力欄（スクロールの中に入力欄を入れると操作しにくいため）。使った高さを返す
    float buildFriendInputs() {
        float x = bodyX() + 8.f, w = bodyW() - 16.f;
        float top = kHeight - kPad - kHeaderH - 2.f;
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_body->addChild(menu, 3);

        // 1 行目: ユーザー名 [入力] [検索]
        float rowH = 28.f;
        float y1 = top - rowH;
        auto p1 = panel(w, rowH, 85);
        p1->setPosition({x, y1});
        m_body->addChild(p1);
        auto c1 = makeLabel(tr("ユーザー名", "Username"), "bigFont.fnt", 0.3f, 70.f);
        c1->setPosition({x + 8.f, y1 + rowH / 2});
        m_body->addChild(c1);
        m_nameInput = TextInput::create(150.f, "");
        m_nameInput->setScale(0.65f);
        m_nameInput->setPosition({x + 82.f + 150.f * 0.65f / 2, y1 + rowH / 2});
        m_nameInput->setMaxCharCount(20);
        m_nameInput->setString(m_query);
        m_nameInput->setCallback([this](std::string const& v) { m_query = v; });
        m_body->addChild(m_nameInput, 2);
        auto searchSpr = ButtonSprite::create(tr("検索", "Search"), "bigFont.fnt", "GJ_button_01.png", 0.6f);
        searchSpr->setScale(0.5f);
        auto searchBtn = CCMenuItemSpriteExtra::create(searchSpr, this, menu_selector(KaruwakaMenu::onSearchUser));
        searchBtn->setPosition({x + w - 30.f, y1 + rowH / 2});
        menu->addChild(searchBtn);

        // 2 行目: メッセージ [入力]
        float y2 = y1 - 4.f - rowH;
        auto p2 = panel(w, rowH, 85);
        p2->setPosition({x, y2});
        m_body->addChild(p2);
        auto c2 = makeLabel(tr("メッセージ", "Message"), "bigFont.fnt", 0.3f, 70.f);
        c2->setPosition({x + 8.f, y2 + rowH / 2});
        m_body->addChild(c2);
        float msgW = (w - 92.f) / 0.65f;
        m_msgInput = TextInput::create(msgW, "", "chatFont.fnt");
        m_msgInput->setScale(0.65f);
        m_msgInput->setPosition({x + 82.f + msgW * 0.65f / 2, y2 + rowH / 2});
        m_msgInput->setMaxCharCount(140);
        m_msgInput->setString(m_message);
        m_msgInput->setCallback([this](std::string const& v) { m_message = v; });
        m_body->addChild(m_msgInput, 2);

        return (top - y2) + 6.f;
    }

    void listFriends() {
        this->text(m_status.empty() ? std::string(tr("名前を入れて「検索」。メッセージはなくても送れます", "Enter a name and press Search. The message is optional"))
                                    : m_status, 0.5f, kSubText);
        if (!m_users) return;
        int myId = GJAccountManager::sharedState()->m_accountID;
        int shown = 0;
        for (auto user : CCArrayExt<GJUserScore*>(m_users)) {
            if (shown++ >= 10) break;
            std::string name = user->m_userName;
            int id = user->m_accountID;
            bool canAdd = id > 0 && id != myId;
            m_items.push_back({30.f, [this, name, id, canAdd](CCNode* parent, CCMenu* menu, float top, float w) {
                float h = 26.f, y = top - 2.f - h;
                auto plate = panel(w, h, 85);
                plate->setPosition({0.f, y});
                parent->addChild(plate);
                auto nl = makeLabel(name.c_str(), "goldFont.fnt", 0.45f, w - 130.f);
                nl->setPosition({10.f, y + h / 2});
                parent->addChild(nl);

                auto viewSpr = ButtonSprite::create(tr("見る", "View"), "bigFont.fnt", "GJ_button_02.png", 0.6f);
                viewSpr->setScale(0.4f);
                auto viewBtn = CCMenuItemSpriteExtra::create(viewSpr, this, menu_selector(KaruwakaMenu::onViewProfile));
                viewBtn->setTag(id);
                viewBtn->setPosition({w - 90.f, y + h / 2});
                menu->addChild(viewBtn);
                if (canAdd) {
                    auto reqSpr = ButtonSprite::create(tr("申請", "Add"), "bigFont.fnt", "GJ_button_01.png", 0.6f);
                    reqSpr->setScale(0.4f);
                    auto reqBtn = CCMenuItemSpriteExtra::create(reqSpr, this, menu_selector(KaruwakaMenu::onRequestFriend));
                    reqBtn->setTag(id);
                    reqBtn->setUserObject(CCString::create(name));
                    reqBtn->setPosition({w - 36.f, y + h / 2});
                    menu->addChild(reqBtn);
                }
            }});
        }
    }

    void refreshFriends() {
        if (m_tab != Tab::Friends) return;
        Loader::get()->queueInMainThread([self = Ref(this)] { self->buildBody(); });
    }

    void onSearchUser(CCObject*) {
        auto query = m_nameInput ? std::string(m_nameInput->getString()) : m_query;
        query.erase(0, query.find_first_not_of(' '));
        while (!query.empty() && query.back() == ' ') query.pop_back();
        if (query.empty()) return;
        m_query = query;
        m_users = nullptr;

        auto glm = GameLevelManager::sharedState();
        auto obj = GJSearchObject::create(SearchType::Users, query);
        if (auto stored = glm->getStoredOnlineLevels(obj->getKey())) {
            this->showUsers(stored);
            return;
        }
        m_status = tr("検索中...", "Searching...");
        glm->m_levelManagerDelegate = this;
        glm->getUsers(obj);
        this->refreshFriends();
    }

    void showUsers(CCArray* users) {
        m_users = users;
        int n = users ? int(users->count()) : 0;
        if (n == 0) m_status = tr("見つかりませんでした", "No users found");
        else m_status = ja() ? fmt::format("{} 人見つかりました", n) : fmt::format("Found {} user(s)", n);
        this->refreshFriends();
    }

    // GameLevelManager からの検索結果
    void loadLevelsFinished(CCArray* levels, char const* key) override { this->onUsersLoaded(levels); }
    void loadLevelsFinished(CCArray* levels, char const* key, int) override { this->onUsersLoaded(levels); }
    void loadLevelsFailed(char const* key) override { this->onUsersFailed(); }
    void loadLevelsFailed(char const* key, int) override { this->onUsersFailed(); }
    void setupPageInfo(std::string, char const*) override {}

    void onUsersLoaded(CCArray* levels) {
        auto glm = GameLevelManager::sharedState();
        if (glm->m_levelManagerDelegate == this) glm->m_levelManagerDelegate = nullptr;
        this->showUsers(levels);
    }

    void onUsersFailed() {
        auto glm = GameLevelManager::sharedState();
        if (glm->m_levelManagerDelegate == this) glm->m_levelManagerDelegate = nullptr;
        m_users = nullptr;
        m_status = tr("見つかりませんでした", "No users found");
        this->refreshFriends();
    }

    void onViewProfile(CCObject* sender) {
        int id = static_cast<CCNode*>(sender)->getTag();
        if (id > 0) ProfilePage::create(id, id == GJAccountManager::sharedState()->m_accountID)->show();
    }

    void onRequestFriend(CCObject* sender) {
        if (GJAccountManager::sharedState()->m_accountID <= 0) {
            FLAlertLayer::create(tr("ログインが必要です", "Login required"),
                tr("フレンド申請を送るには\nGD のアカウントにログインしてください。", "Log in to your GD account\nto send friend requests."), "OK")->show();
            return;
        }
        int id = static_cast<CCNode*>(sender)->getTag();
        std::string name = static_cast<CCString*>(static_cast<CCNode*>(sender)->getUserObject())->getCString();
        auto text = ja() ? fmt::format("{} さんにフレンド申請を\n送りますか？", name)
                         : fmt::format("Send a friend request\nto {}?", name);
        createQuickPopup(tr("フレンド申請", "Friend request"), text, tr("やめる", "Cancel"), tr("送る", "Send"),
            [self = Ref(this), id](FLAlertLayer*, bool yes) {
                if (yes) self->sendRequest(id);
            });
    }

    void sendRequest(int accountID) {
        auto glm = GameLevelManager::sharedState();
        m_sendingTo = accountID;
        glm->m_uploadActionDelegate = this;
        if (!glm->uploadFriendRequest(accountID, m_message)) {
            glm->m_uploadActionDelegate = nullptr;
            m_sendingTo = 0;
            Notification::create(tr("今は送れません（少し待ってからもう一度）", "Could not send now, try again later"),
                NotificationIcon::Error)->show();
        }
    }

    // フレンド申請の送信結果
    void uploadActionFinished(int id, int response) override {
        this->clearUploadDelegate();
        Notification::create(tr("フレンド申請を送りました", "Friend request sent"), NotificationIcon::Success)->show();
    }

    void uploadActionFailed(int id, int response) override {
        this->clearUploadDelegate();
        Notification::create(ja() ? fmt::format("送れませんでした（{}）", response)
                                  : fmt::format("Failed to send ({})", response),
            NotificationIcon::Error)->show();
    }

    void clearUploadDelegate() {
        auto glm = GameLevelManager::sharedState();
        if (glm->m_uploadActionDelegate == this) glm->m_uploadActionDelegate = nullptr;
        m_sendingTo = 0;
    }

    // ---------- 操作 ----------
    void onTab(CCObject* sender) {
        auto tab = static_cast<Tab>(static_cast<CCNode*>(sender)->getTag());
        if (tab == m_tab) return;
        m_tab = tab;
        Loader::get()->queueInMainThread([self = Ref(this)] { self->rebuild(); });
    }

    // カードを押したら、そのカードのチェックを押したことにする
    void onCardTap(CCObject* sender) {
        if (auto toggler = typeinfo_cast<CCMenuItemToggler*>(static_cast<CCNode*>(sender)->getUserObject())) {
            toggler->activate();
        }
    }

    void onCheck(CCObject* sender) {
        // toggle される前に呼ばれるので、今の状態の逆が新しい値
        auto toggler = static_cast<CCMenuItemToggler*>(sender);
        std::string setting = static_cast<CCString*>(toggler->getUserObject())->getCString();
        bool next = !toggler->isToggled();
        if (setting.starts_with("lt:")) {
            // Level Thumbnails 本体の設定
            if (auto lt = ltMod()) lt->setSettingValue<bool>(setting.substr(3), next);
            if (setting == "lt:enable-thumbnail-taking" && next && PlayLayer::get()) {
                // 開いているポーズ画面にはボタンが後から出ないので、知らせる
                Notification::create(tr("ポーズ画面を開き直すと撮影ボタンが出ます（撮影キーならそのまま撮れます）",
                                        "Reopen the pause menu to see the button (the key works right away)"), NotificationIcon::Info, 3.f)->show();
            }
            // 「いまのレベル」の表示を更新する
            Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
            return;
        }
        Mod::get()->setSettingValue<bool>(setting, next);

        if (setting == "ime") {
            jpApplyImeSetting();
        }
        else if (setting == "show-hitboxes" || setting == "hitboxes-practice-only") {
            jpApplyHitboxes();
            // 「当たり判定を表示」を切り替えたら、子の項目を開く・閉じる
            if (setting == "show-hitboxes") {
                Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
            }
        }
        else if (setting == "editor-autobackup" || setting == "plat-autocp" || setting == "startpos-tools" || setting == "startpos-section") {
            Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
        }
        else if (setting == "defer-other-mods") {
            jpApplyEditorPatches();
            jpApplyHitboxes();
            Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
        }
        else if (setting == "save-replays" || setting == "replay-mic") {
            // 子の項目（マイク・声の大きさ）を開く・閉じる
            Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
        }
        else if (setting == "show-keys") {
            // 子の項目（CPS・位置・大きさ）を開く・閉じる
            Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
        }
        else if (setting.starts_with("editor-")) {
            jpApplyEditorPatches();
        }
        else if (setting == "discord-status") {
            jpRefreshDiscord();
        }
        else if (setting == "practice-music") {
            jpApplyPracticeMusic();
        }
        else if (setting == "translate" || setting == "outline") {
            // 今の画面のラベルを作り直す。日本語化はメニューの言語も変わる
            jpRetranslateScene();
            if (setting == "translate") {
                Loader::get()->queueInMainThread([self = Ref(this)] { self->rebuild(); });
            }
        }
        // ほかの設定は、次にレベルに入ったとき・次の起動から効く
    }

    void onStep(CCObject* sender) {
        int tag = static_cast<CCNode*>(sender)->getTag();
        int dir = (tag % 2) ? 1 : -1;
        auto mod = Mod::get();
        if (tag / 2 == 4 || tag / 2 == 6) {
            // クリック音（0〜9）とホーム画面の背景（-1〜59）は順に回す
            char const* key = tag / 2 == 4 ? "click-sound" : "menu-bg";
            int lo = tag / 2 == 4 ? 0 : -1, hi = tag / 2 == 4 ? jpClickSoundCount() - 1 : 59;
            int v = int(jp::integer(key)) + dir;
            if (v > hi) v = lo;
            if (v < lo) v = hi;
            mod->setSettingValue<int64_t>(key, v);
            Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
            return;
        }
        if (tag / 2 >= 30 && tag / 2 < 30 + int(std::size(kKeyDefs))) {
            auto const& k = kKeyDefs[tag / 2 - 30];
            auto cur = keyNameOf(k.key, k.def);
            std::string next;
            if (std::string_view(k.def).empty()) {
                // 「なし」→ 先頭 / 最後 → 「なし」
                auto const& list = keyList();
                if (cur.empty()) next = dir > 0 ? list.front().name : list.back().name;
                else if ((dir > 0 && cur == list.back().name) || (dir < 0 && cur == list.front().name)) next = "";
                else next = stepKey(cur, dir);
            }
            else next = stepKey(cur, dir);
            mod->setSettingValue<std::string>(k.key, next);
            Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
            return;
        }
        if (tag / 2 == 17) {
            int64_t v = std::clamp<int64_t>(jp::integer("editor-backup-minutes") + dir, 1, 60);
            mod->setSettingValue<int64_t>("editor-backup-minutes", v);
            Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
            return;
        }
        if (tag / 2 >= 21 && tag / 2 <= 23) {
            // 開始位置: 死んだ所の何秒前か・続けて成功したらどうするか・何回続けるか
            if (tag / 2 == 21) mod->setSettingValue<int64_t>("startpos-before", std::clamp<int64_t>(jp::integer("startpos-before") + dir, 1, 5));
            else if (tag / 2 == 22) mod->setSettingValue<int64_t>("startpos-auto", (jp::integer("startpos-auto") + dir + 3) % 3);
            else mod->setSettingValue<int64_t>("startpos-goal", std::clamp<int64_t>(jp::integer("startpos-goal") + dir, 1, 20));
            Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
            return;
        }
        if (tag / 2 == 20) {
            int64_t v = std::clamp<int64_t>(jp::integer("plat-autocp-sec") + dir, 1, 10);
            mod->setSettingValue<int64_t>("plat-autocp-sec", v);
            Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
            return;
        }
        if (tag / 2 == 19) {
            int v = (int(jp::integer("plat-socd")) + dir + 4) % 4;
            mod->setSettingValue<int64_t>("plat-socd", v);
            Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
            return;
        }
        if (tag / 2 == 18) {
            int v = (int(jp::integer("mp4-speed")) + dir + 3) % 3;
            mod->setSettingValue<int64_t>("mp4-speed", v);
            Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
            return;
        }
        if (tag / 2 >= 14 && tag / 2 <= 16) {
            char const* key = tag / 2 == 14 ? "mp4-res" : tag / 2 == 15 ? "mp4-fps" : "mp4-quality";
            int n = tag / 2 == 15 ? 2 : 3;
            int v = (int(jp::integer(key)) + dir + n) % n;
            mod->setSettingValue<int64_t>(key, v);
            Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
            return;
        }
        if (tag / 2 == 13) {
            double v = std::clamp(std::round((jp::num("replay-mic-volume") + dir * 0.1) * 100.0) / 100.0, 0.0, 2.0);
            mod->setSettingValue<double>("replay-mic-volume", v);
            Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
            return;
        }
        if (tag / 2 == 9) {
            auto cur = jp::text("lt-shot-key");
            if (cur.empty()) cur = "F9";
            mod->setSettingValue<std::string>("lt-shot-key", stepKey(cur, dir));
            Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
            return;
        }
        if (tag / 2 >= 10 && tag / 2 <= 12) {
            auto lt = ltMod();
            if (!lt) return;
            if (tag / 2 == 10) {
                auto v = std::clamp<int64_t>(lt->getSettingValue<int64_t>("darkening") + dir * 15, 1, 255);
                lt->setSettingValue<int64_t>("darkening", v);
            }
            else if (tag / 2 == 11) {
                auto v = std::clamp<int64_t>(lt->getSettingValue<int64_t>("blur-strength") + dir, 1, 10);
                lt->setSettingValue<int64_t>("blur-strength", v);
            }
            else {
                char const* qs[3] = {"Low", "Medium", "High"};
                auto cur = lt->getSettingValue<std::string>("level-bg-quality");
                int i = 2;
                for (int k = 0; k < 3; ++k) if (cur == qs[k]) i = k;
                i = (i + dir + 3) % 3;
                lt->setSettingValue<std::string>("level-bg-quality", qs[i]);
            }
            Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
            return;
        }
        if (tag / 2 == 7) {
            int v = (int(jp::integer("keys-pos")) + dir + 4) % 4;
            mod->setSettingValue<int64_t>("keys-pos", v);
            Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
            return;
        }
        if (tag / 2 == 8) {
            double v = std::clamp(std::round((jp::num("keys-scale") + dir * 0.1) * 100.0) / 100.0, 0.5, 2.0);
            mod->setSettingValue<double>("keys-scale", v);
            Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
            return;
        }
        if (tag / 2 == 5) {
            double v = std::clamp(std::round((jp::num("click-volume") + dir * 0.1) * 100.0) / 100.0, 0.0, 1.0);
            mod->setSettingValue<double>("click-volume", v);
            Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
            return;
        }
        if (tag / 2 == 3) {
            double v = jp::num("speed") + dir * (jp::num("speed") < 1.0 || (dir < 0 && jp::num("speed") <= 1.0) ? 0.05 : 0.1);
            v = std::clamp(std::round(v * 100.0) / 100.0, 0.1, 3.0);
            mod->setSettingValue<double>("speed", v);
            Loader::get()->queueInMainThread([self = Ref(this)] { self->buildList(); });
            return;
        }
        if (tag / 2 == 2) {
            auto cur = menuKeyName();
            mod->setSettingValue<std::string>("menu-key", stepKey(cur, dir));
            Loader::get()->queueInMainThread([self = Ref(this)] { self->rebuild(); });
            return;
        }
        if (tag / 2 == 0) {
            double v = jp::num("font-scale") + dir * 0.05;
            v = std::clamp(v, 0.5, 2.0);
            mod->setSettingValue<double>("font-scale", std::round(v * 100.0) / 100.0);
        }
        else {
            auto cur = jp::text("font");
            int i = 0;
            for (int k = 0; k < int(kFonts.size()); ++k) if (cur == kFonts[k]) i = k;
            i = (i + dir + int(kFonts.size())) % int(kFonts.size());
            mod->setSettingValue<std::string>("font", kFonts[i]);
        }
        jpRetranslateScene();
        Loader::get()->queueInMainThread([self = Ref(this)] { self->buildBody(); });
    }

    void onClose(CCObject* sender) override {
        auto glm = GameLevelManager::sharedState();
        if (glm->m_levelManagerDelegate == this) glm->m_levelManagerDelegate = nullptr;
        if (glm->m_uploadActionDelegate == this) glm->m_uploadActionDelegate = nullptr;
        Popup::onClose(sender);
    }

    void onCheckUpdate(CCObject*) { jpCheckUpdate(true); }

    void onGems(CCObject*) { jpOpenGems(); }
    void onEditorMemo(CCObject*) { jpOpenEditorMemo(); }
    void onClickFolder(CCObject*) { jpOpenClickFolder(); }
    void onLevelThumbnails(CCObject*) { jpOpenLevelThumbnails(); }

    void onStartPosPanel(CCObject*) {
        if (PlayLayer::get()) this->close();
        Loader::get()->queueInMainThread([] { jpOpenStartPosPanel(); });
    }

    void onLtShot(CCObject*) {
        if (!PlayLayer::get()) {
            Notification::create(tr("プレイ中に使えます", "Use this while playing"), NotificationIcon::Info, 2.f)->show();
            return;
        }
        this->close();
        Loader::get()->queueInMainThread([] { jpTakeLevelThumbnail(); });
    }

    void onLtSettings(CCObject*) {
        if (auto lt = ltMod()) geode::openSettingsPopup(lt);
    }

    void onLtClearCache(CCObject*) {
        auto lt = ltMod();
        if (!lt) return;
        createQuickPopup(tr("キャッシュを消す", "Clear cache"),
            tr("Level Thumbnails が保存したサムネイルの画像を消します。\nGD を再起動すると反映されます。",
               "Deletes the thumbnail images Level Thumbnails saved.\nRestart GD to apply."),
            tr("やめる", "Cancel"), tr("消す", "Delete"),
            [](FLAlertLayer*, bool yes) {
                if (!yes) return;
                auto lt = ltMod();
                if (!lt) return;
                std::error_code ec;
                auto dir = std::filesystem::path(lt->getSaveDir().native()) / "cache";
                std::filesystem::remove_all(dir, ec);
                Notification::create(ec ? tr("消せませんでした", "Couldn't delete it") : tr("消しました（再起動で反映）", "Deleted (restart to apply)"),
                    ec ? NotificationIcon::Error : NotificationIcon::Success, 2.5f)->show();
            });
    }
    void onShotFolder(CCObject*) { jpOpenScreenshotFolder(); }
    void onModSettings(CCObject*) { geode::openSettingsPopup(Mod::get()); }

    void onGithub(CCObject*) {
        utils::web::openLinkInBrowser("https://github.com/kaikomziu/gd-nihongo-input");
    }

public:
    ~KaruwakaMenu() override {
        // 閉じずに消えたときも、GD に自分を呼ばせないようにする
        auto glm = GameLevelManager::sharedState();
        if (glm->m_levelManagerDelegate == this) glm->m_levelManagerDelegate = nullptr;
        if (glm->m_uploadActionDelegate == this) glm->m_uploadActionDelegate = nullptr;
    }

    static KaruwakaMenu* create() {
        auto ret = new KaruwakaMenu();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    void close() { this->onClose(nullptr); }
};

} // namespace

// キーの名前（F9 など）が押したキーと同じか（LtLink.cpp でも使う）
bool jpKeyNameIs(std::string const& name, enumKeyCodes key) {
    for (auto const& k : keyList()) if (name == k.name) return key == k.code;
    return false;
}

bool jpIsMenuKey(enumKeyCodes key) {
    auto name = menuKeyName();
    for (auto const& k : keyList()) if (name == k.name) return key == k.code;
    return key == KEY_F2;
}

void jpOpenMenu() {
    auto scene = CCDirector::sharedDirector()->getRunningScene();
    if (!scene) return;
    // 開いていたら閉じる（F2 で開閉）
    if (auto open = typeinfo_cast<KaruwakaMenu*>(scene->getChildByID(kMenuId))) {
        open->close();
        return;
    }
    if (auto popup = KaruwakaMenu::create()) popup->show();
}

// 初めて起動したとき、Windows が日本語なら日本語化を ON にしておく
$on_mod(Loaded) {
    auto mod = Mod::get();
    if (!mod->getSavedValue<bool>("translate-initialized", false)) {
        mod->setSavedValue<bool>("translate-initialized", true);
        if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_JAPANESE) {
            mod->setSettingValue<bool>("translate", true);
        }
    }
}

// ---------- ホーム画面・ポーズ画面のボタン ----------

namespace {

// ピンクの丸に「K++」のボタン
CCMenuItemSpriteExtra* menuButton(CCObject* target, SEL_MenuHandler cb, CircleBaseSize size) {
    auto spr = CircleButtonSprite::createWithSprite("kmenu.png"_spr, 0.9f, CircleBaseColor::Pink, size);
    auto btn = CCMenuItemSpriteExtra::create(spr, target, cb);
    btn->setID("karuwaka-menu-button"_spr);
    return btn;
}

} // namespace

class $modify(KMMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        // 下のボタン列（実績・設定・統計…）の右に並べる
        if (auto menu = this->getChildByID("bottom-menu")) {
            menu->addChild(menuButton(this, menu_selector(KMMenuLayer::onKaruwakaMenu), CircleBaseSize::MediumAlt));
            menu->updateLayout();
        }
        return true;
    }

    void onKaruwakaMenu(CCObject*) { jpOpenMenu(); }
};

class $modify(KMPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        // 左上の角に置く
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto menu = CCMenu::create();
        menu->setID("karuwaka-pause-menu"_spr);
        menu->setPosition({0, 0});
        auto btn = menuButton(this, menu_selector(KMPauseLayer::onKaruwakaMenu), CircleBaseSize::Small);
        btn->setPosition({30.f, win.height - 30.f});
        menu->addChild(btn);
        this->addChild(menu, 10);
    }

    void onKaruwakaMenu(CCObject*) { jpOpenMenu(); }
};
