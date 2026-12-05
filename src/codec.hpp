#pragma once
// 日本語 <-> ASCII 変換（サーバーに送れて、MOD がない人にはローマ字で読める形）
//
// 「{」「}」で囲んだ区間（ラン）の中:
//   ひらがな → ローマ字の小文字   例: こんにちは → konnichiha
//   カタカナ → ローマ字の大文字   例: ゲーム → GE-MU
//   、。！？「」全角空白 → , . ! ? [ ] _
//   それ以外（漢字・記号・絵文字など） → (読み:コード)
//     読みは表示用（MOD がない人向け）で、MOD は「コード」から元の文字に戻す。
//     コードは 1 文字につき [0-9A-Za-z] の 3 文字。
// 例: 「今日はいい天気」 → "{(kyou:5FK6mj)haii(tenki:5w97CJ)}"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace jp {

constexpr char kOpen = '{';  // ランの始まり
constexpr char kClose = '}'; // ランの終わり

// 読み付きの文字列（group は readings の番号。-1 は読みなし）
struct Char {
    char32_t cp;
    int group = -1;
};

struct Text {
    std::vector<Char> chars;
    std::vector<std::string> readings; // ローマ字の読み（空のこともある）

    static Text plain(std::u32string_view s);
    std::u32string str() const;
};

// デコード後の 1 文字と、生文字列上の範囲
struct Unit {
    char32_t cp;
    size_t rawStart; // 生文字列上の開始位置
    size_t rawEnd;   // 終了位置（この位置は含まない）
    bool encoded;    // ランの中から来た文字か
    int group;       // 読みのグループ（-1 はなし）
};

struct Parsed {
    std::vector<Unit> units;
    std::vector<std::string> readings;
    bool changed = false; // 見た目が変わる（ランか非 ASCII を含む）か

    Text text() const;
};

struct EditResult {
    std::string text;
    size_t cursor; // 編集後のカーソル位置（生文字列上）
};

// 高速チェック: デコードが必要かもしれない文字列か
bool mayNeedDecode(std::string_view s);

Parsed parse(std::string_view raw);

std::string toUtf8(std::u32string_view text);
std::u32string fromUtf8(std::string_view text);
std::u32string fromUtf16(std::u16string_view text);

std::string encode(Text const& text);
std::string decodeToUtf8(std::string_view raw);

// IME の確定文字と読み（文節ごと）から、読み付きの文字列を作る
struct Clause {
    std::u32string text;
    std::u32string reading; // カタカナ（半角でも可）。空なら読みなし
};
Text annotate(std::vector<Clause> const& clauses);

// カーソル位置に文字を入れる（全体を作り直すのでランは自動でまとまる）
EditResult insertText(std::string_view raw, size_t cursor, Text const& ins);
// カーソルの前の 1 文字を消す。前の文字が日本語（複数バイト）のときだけ値を返す
std::optional<EditResult> deleteBefore(std::string_view raw, size_t cursor);

} // namespace jp
