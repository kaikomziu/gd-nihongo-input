#pragma once

// 開始位置の機能（StartPos.cpp）と、その一覧画面（StartPosPanel.cpp）の受け渡し
#include <string>
#include <vector>

namespace sp {

// 一覧の 1 行
struct Row {
    int index = 0;         // 並び順の番号（左から 0, 1, 2...）
    std::string name;      // 名前（なければ空）
    std::string info;      // 「シップ 2x 逆さ」など
    double percent = -1.0; // 場所（％）。プラットフォーマーなどわからないときは -1
    bool mine = false;     // この MOD で置いたもの（名前の変更・削除ができる）
    bool active = false;   // いまの開始位置
    int tries = 0, best = 0, passes = 0;
};

std::vector<Row> rows();
bool usable();        // いま使えるか（プレイ中で、リプレイの再生中ではない）
bool platformer();
bool atLevelStart();  // いまレベルの最初から遊んでいるか

void go(int index);              // その開始位置から始める（-1 はレベルの最初）
void step(int dir);              // 前・次へ
void goRandom();
void remove(int index);
void removeAllMine();
void rename(int index, std::string const& name);

// 置く。うまくいったら空、だめなら理由
std::string placeHere();
std::string placeBeforeLastDeath();
std::string placeBeforeWorst();
std::string placeAtPercent(double percent);
int placeEvery(int percentStep); // 置いた数

int worstPercent(); // いちばん死んでいる場所（わからなければ -1）

} // namespace sp

void jpOpenStartPosPanel(); // StartPosPanel.cpp
