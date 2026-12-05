#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace jp {

// GD の英語の表示文字列を日本語にする。辞書にないときは nullopt
std::optional<std::string> translateUi(std::string_view en);

// 「日本語化」が ON か
bool translateEnabled();

// 訳せなかった英語を記録する（MOD のセーブフォルダの untranslated.txt）。batched はまとめ描きのラベル
void noteUntranslated(std::string_view en, bool batched = false);

// 辞書の日本語で使っている文字の一覧（Geode 用の日本語フォントを作るときに使う）
std::vector<char32_t> dictChars();

} // namespace jp

// 今の画面のラベルを、日本語化の設定に合わせて書き直す（LabelHook.cpp）
void jpRetranslateScene();

namespace cocos2d { class CCNode; }
// Geode のラベル（geode::Label）を作り直す（GeodeHook.cpp）
void jpRetranslateGeodeLabel(cocos2d::CCNode* node);
