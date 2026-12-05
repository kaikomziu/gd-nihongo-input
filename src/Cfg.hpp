#pragma once

// 設定の値の読み出し（軽量化のためにキャッシュする）
//
// Mod::getSettingValue は毎回 JSON から値を取り出すので少し重い。
// 毎フレーム呼ぶ処理が多いので、値を覚えておき、設定が変わったときだけ読み直す。
#include <cstdint>
#include <string>
#include <string_view>

namespace jp {

bool flag(std::string_view key);
double num(std::string_view key);
int64_t integer(std::string_view key);
std::string const& text(std::string_view key);

// 覚えている値を捨てる（設定が変わったときに自動で呼ばれる）
void invalidateSettings();

} // namespace jp
