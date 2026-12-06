#pragma once

// karuwaka menu（F2 で開く設定画面）
void jpOpenMenu();

// 隠れた名作ガチャ（Gems.cpp）
void jpOpenGems();

// 記録のまとめ・スクショのフォルダ（Stats.cpp）
#include <string>
std::string jpStatsSummary();
void jpOpenScreenshotFolder();

// Discord のステータスを今の設定で送り直す（Discord.cpp）
void jpRefreshDiscord();

// エディターの書き換えを設定に合わせる・メモを開く（Editor.cpp）
void jpApplyEditorPatches();
void jpOpenEditorMemo();

// クリック音・プレビュー（Extras2.cpp）
std::string jpClickSoundName();
int jpClickSoundCount();
void jpOpenClickFolder();

// Level Thumbnails を入れる（LtHelper.cpp）
void jpOpenLevelThumbnails();
void jpTakeLevelThumbnail(); // LtLink.cpp: プレイ中なら Level Thumbnails でサムネイルを撮る
std::string jpLtShotProblem(); // LtLink.cpp: いまのレベルで撮れない理由（撮れるなら空）

// メニューを開くキーか（設定「menu-key」、初期値 F2）
#include <Geode/cocos/robtop/keyboard_dispatcher/CCKeyboardDelegate.h>
bool jpIsMenuKey(cocos2d::enumKeyCodes key);

// GitHub で新しいバージョンを確認する（Updater.cpp）。manual なら「最新です」も知らせる
void jpCheckUpdate(bool manual);

// 練習モードの曲の設定を、遊んでいる最中のレベルに反映する（PracticeMusic.cpp）
void jpApplyPracticeMusic();

// 当たり判定の設定を、遊んでいる最中のレベルに反映する（Hitbox.cpp）
void jpApplyHitboxes();

// 「日本語入力」の設定が変わったとき、いま選んでいる入力欄に反映する（InputHook.cpp）
void jpApplyImeSetting();

// ModConflicts.cpp: ほかの MOD とかぶる機能の状態（-1: その MOD・機能なし / 0: OFF / 1: ON）
#include <string>
#include <vector>
struct JpOverlapRow {
    std::string key;
    int eclipse;
    int qol;
    int toasty;
};
std::vector<JpOverlapRow> jpOverlapRows();

// Presets.cpp: 設定のプリセット
#include <functional>
std::vector<std::string> jpPresetNames();
void jpPresetSave(std::string const& name);
bool jpPresetApply(std::string const& name);
void jpPresetDelete(std::string const& name);
std::string jpPresetCurrent();
void jpPresetAskAndSave(std::function<void()> after);

// HomeLayout.cpp: ホーム画面のボタンの並べ替え・非表示
struct JpHomeButton {
    std::string menu;
    std::string id;
    bool hidden;
};
std::vector<JpHomeButton> jpHomeButtons();
void jpHomeSetHidden(std::string const& menu, std::string const& id, bool hide);
void jpHomeMove(std::string const& menu, std::string const& id, int dir);
void jpHomeReset();

// WorkTime.cpp: エディターの作業時間
std::vector<std::pair<std::string, int64_t>> jpWorkTimeTop(size_t count);
std::string jpFormatWorkTime(int64_t secs);
