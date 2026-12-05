#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace jp {

// GD の英語の表示文字列を日本語にする。辞書にないときは nullopt
std::optional<std::string> translateUi(std::string_view en);

// 「日本語化」が ON か
bool translateEnabled();

} // namespace jp

// 今の画面のラベルを、日本語化の設定に合わせて書き直す（LabelHook.cpp）
void jpRetranslateScene();
