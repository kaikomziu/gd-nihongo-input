#pragma once

// karuwaka menu（F2 で開く設定画面）
void jpOpenMenu();

// GitHub で新しいバージョンを確認する（Updater.cpp）。manual なら「最新です」も知らせる
void jpCheckUpdate(bool manual);

// 「日本語入力」の設定が変わったとき、いま選んでいる入力欄に反映する（InputHook.cpp）
void jpApplyImeSetting();
