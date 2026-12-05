// GD の画面の英語を日本語にする辞書
#include <Geode/Geode.hpp>

#include <cctype>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <unordered_set>
#include <unordered_map>

#include "Translate.hpp"
#include "codec.hpp"

using namespace geode::prelude;

namespace {

// 完全一致で置き換える表（英語 → 日本語）
std::pair<char const*, char const*> const kDict[] = {
    // ---- Geode（MOD 一覧・MOD の画面） ----
    {"Geode", "Geode"},
    {"Geode Mods", "Geode の MOD"},
    {"Mods", "MOD"},
    {"Installed", "インストール済み"},
    {"Not Installed", "未インストール"},
    {"Install", "インストール"},
    {"Uninstall", "アンインストール"},
    {"Get", "入手"},
    {"Recommended", "おすすめ"},
    {"Recommended by ", "おすすめ: "},
    {"From Developer", "同じ開発者"},
    {"Developer", "開発者"},
    {"Developers", "開発者"},
    {"Developer Name", "開発者名"},
    {"About", "このMODについて"},
    {"Details", "詳細"},
    {"Changelog", "更新履歴"},
    {"Tags", "タグ"},
    {"Category", "カテゴリ"},
    {"Dependencies", "必要なMOD"},
    {"Missing dependencies", "必要なMODが足りません"},
    {"Incompatibilities", "相性の悪いMOD"},
    {"Restart", "再起動"},
    {"Restart Now", "今すぐ再起動"},
    {"Restart Required", "再起動が必要です"},
    {"Restart Geometry Dash", "Geometry Dash を再起動"},
    {"Restarting...", "再起動中..."},
    {"Re-Enable", "再び有効にする"},
    {"Re-Disable", "再び無効にする"},
    {"Enabled Only", "有効なものだけ"},
    {"Enabled First", "有効なものを先に"},
    {"Update All", "すべて更新"},
    {"Update Found", "更新があります"},
    {"Up to Date!", "最新です！"},
    {"No Updates Found", "更新はありません"},
    {"Show Updates", "更新を表示"},
    {"Hide Updates", "更新を隠す"},
    {"Show Update", "更新を表示"},
    {"Hide Update", "更新を隠す"},
    {"Checking for updates", "更新を確認中"},
    {"There is an update available!", "更新があります！"},
    {"Outdated", "古いバージョン"},
    {"Deprecated", "非推奨"},
    {"Unsupported", "非対応"},
    {"Unavailable", "使えません"},
    {"Universal", "共通"},
    {"Paid Content", "有料コンテンツ"},
    {"Search Mods", "MODを検索"},
    {"Search Filters", "検索フィルター"},
    {"Search Sorting", "並び順"},
    {"Search settings...", "設定を検索..."},
    {"Search keybinds...", "キー割り当てを検索..."},
    {"Most Downloads", "ダウンロード数順"},
    {"Recently Updated", "最近更新"},
    {"Recently Published", "最近公開"},
    {"Recently Installed", "最近インストール"},
    {"Recently installed", "最近インストール"},
    {"Released", "公開日"},
    {"Updated", "更新日"},
    {"Updated at", "更新日"},
    {"No mods found :(", "MODが見つかりません :("},
    {"No description provided", "説明はありません"},
    {"No changelog provided", "更新履歴はありません"},
    {"No tags found", "タグはありません"},
    {"Loading mod...", "MODを読み込み中..."},
    {"Mod has been installed", "MODをインストールしました"},
    {"Mod has been uninstalled", "MODをアンインストールしました"},
    {"Mod Uninstalled", "MODをアンインストールしました"},
    {"Error Loading Mod", "MODの読み込みエラー"},
    {"Error loading mods", "MODの読み込みエラー"},
    {"Error Toggling Mod", "MODの切り替えエラー"},
    {"Error Uninstalling", "アンインストールのエラー"},
    {"Error Uninstalling Mod", "MODのアンインストールのエラー"},
    {"Invalid mods", "壊れたMOD"},
    {"Show Errors", "エラーを表示"},
    {"Show Errors Only", "エラーだけ表示"},
    {"Hide Errors Only", "エラーだけ表示をやめる"},
    {"Safe Mode Enabled", "セーフモード中"},
    {"Confirm Install", "インストールの確認"},
    {"Download Errors", "ダウンロードのエラー"},
    {"Preparing", "準備中"},
    {"Preparing Download...", "ダウンロードの準備中..."},
    {"Cancelled", "キャンセルしました"},
    {"Cancelled!", "キャンセルしました！"},
    {"Dismiss", "閉じる"},
    {"Discard", "破棄"},
    {"Unsaved Changes", "保存していない変更"},
    {"No changes have been made.", "変更はありません。"},
    {"Are you sure you want to do this?", "本当にしますか？"},
    {"Hold Up!", "ちょっと待って！"},
    {"Reset All", "すべてリセット"},
    {"Open Folder", "フォルダを開く"},
    {"Clear Caches", "キャッシュを消去"},
    {"Manage", "管理"},
    {"Mod Keybinds", "MODのキー割り当て"},
    {"Press a key...", "キーを押してください..."},
    {"Select Color", "色を選ぶ"},
    {"Select All", "すべて選択"},
    {"Selected", "選択中"},
    {"Unselected", "未選択"},
    {"Join Discord", "Discord に参加"},
    {"Join", "参加"},
    {"Switch Theme", "テーマを切り替え"},
    {"Go to Page", "ページへ移動"},
    {"Enable the mod to use these buttons", "このボタンを使うにはMODを有効にしてください"},
    {"Delete the Mod's save data", "MODのセーブデータを削除"},
    {"No File Selected", "ファイルが選ばれていません"},
    {"No Folder Selected", "フォルダが選ばれていません"},
    {"Small", "小"},
    {"Big", "大"},
    {"Large", "大"},
    {"Huge", "特大"},
    {"Text", "テキスト"},

    // ---- 共通のボタン・言葉 ----
    {"OK", "OK"},
    {"Ok", "OK"},
    {"Yes", "はい"},
    {"No", "いいえ"},
    {"Cancel", "キャンセル"},
    {"Close", "閉じる"},
    {"Back", "戻る"},
    {"Done", "完了"},
    {"Next", "次へ"},
    {"Prev", "前へ"},
    {"Previous", "前へ"},
    {"Exit", "終了"},
    {"Quit", "やめる"},
    {"Confirm", "確認"},
    {"Accept", "承認"},
    {"I Accept", "同意する"},
    {"Apply", "適用"},
    {"Applied", "適用しました"},
    {"Reset", "リセット"},
    {"Clear", "クリア"},
    {"Clear All", "すべてクリア"},
    {"Delete", "削除"},
    {"Delete All", "すべて削除"},
    {"Remove", "外す"},
    {"Add", "追加"},
    {"Edit", "編集"},
    {"Copy", "コピー"},
    {"Paste", "貼り付け"},
    {"Copied", "コピーしました"},
    {"Copied to clipboard", "クリップボードにコピーしました"},
    {"Save", "保存"},
    {"Saved", "保存しました"},
    {"Load", "読み込む"},
    {"Loading", "読み込み中"},
    {"Loading...", "読み込み中..."},
    {"Please wait", "お待ちください"},
    {"Please wait...", "お待ちください..."},
    {"Search", "検索"},
    {"Filter", "フィルター"},
    {"Filters", "フィルター"},
    {"Info", "情報"},
    {"Help", "ヘルプ"},
    {"Options", "オプション"},
    {"Settings", "設定"},
    {"More", "もっと"},
    {"Open", "開く"},
    {"Share", "共有"},
    {"Upload", "アップロード"},
    {"Update", "更新"},
    {"Download", "ダウンロード"},
    {"Downloads", "ダウンロード数"},
    {"Refresh", "更新"},
    {"View", "表示"},
    {"Hide", "隠す"},
    {"Show", "表示"},
    {"Enable", "有効にする"},
    {"Disable", "無効にする"},
    {"Enabled", "有効"},
    {"Disabled", "無効"},
    {"On", "オン"},
    {"Off", "オフ"},
    {"None", "なし"},
    {"All", "すべて"},
    {"Default", "初期設定"},
    {"Custom", "カスタム"},
    {"Error", "エラー"},
    {"Failed", "失敗しました"},
    {"Success", "成功"},
    {"Warning", "警告"},
    {"Notice", "お知らせ"},
    {"Alert", "注意"},
    {"Unlock", "解放"},
    {"Unlocked", "解放済み"},
    {"Locked", "ロック中"},
    {"Lock", "ロック"},
    {"Buy", "買う"},
    {"Purchase", "購入"},
    {"Free", "無料"},
    {"Coming Soon!", "近日公開！"},
    {"Coming soon!", "近日公開！"},
    {"Not now", "今はしない"},
    {"Not yet", "まだ"},
    {"Nothing found", "見つかりませんでした"},
    {"No results", "結果なし"},
    {"Empty", "空"},
    {"Rename", "名前を変更"},
    {"Replace", "置き換え"},
    {"Import", "読み込み"},
    {"Export", "書き出し"},
    {"Report", "通報"},
    {"Block", "ブロック"},
    {"Blocked", "ブロック中"},
    {"Unblock", "ブロック解除"},
    {"Ignore", "無視"},
    {"Send", "送信"},
    {"Reply", "返信"},
    {"Retry", "リトライ"},
    {"Try Again", "もう一度"},
    {"Continue", "続ける"},
    {"Continue?", "続けますか？"},
    {"Start", "スタート"},
    {"Stop", "ストップ"},
    {"Pause", "ポーズ"},
    {"Paused", "ポーズ中"},
    {"Resume", "再開"},
    {"Restart", "やり直す"},
    {"Restart Level", "最初からやり直す"},
    {"Exit Level", "レベルを出る"},
    {"Practice", "練習"},
    {"Normal", "ノーマル"},
    {"Normal Mode", "ノーマルモード"},
    {"Practice Mode", "練習モード"},
    {"Menu", "メニュー"},
    {"Level", "レベル"},
    {"Levels", "レベル"},
    {"List", "リスト"},
    {"Lists", "リスト"},
    {"Name", "名前"},
    {"Description", "説明"},
    {"Password", "パスワード"},
    {"Username", "ユーザー名"},
    {"Email", "メールアドレス"},
    {"Total", "合計"},
    {"Page", "ページ"},
    {"Progress", "進行度"},
    {"Unknown", "不明"},

    // ---- メインメニュー ----
    {"Play", "プレイ"},
    {"Online", "オンライン"},
    {"Create", "作る"},
    {"Created", "作成済み"},
    {"Saved Levels", "保存したレベル"},
    {"My Levels", "自分のレベル"},
    {"My Lists", "自分のリスト"},
    {"My Online Levels", "自分のオンラインレベル"},
    {"My Online Lists", "自分のオンラインリスト"},
    {"Featured", "注目"},
    {"Gauntlets", "ガントレット"},
    {"Gauntlet", "ガントレット"},
    {"Map Packs", "マップパック"},
    {"Daily Level", "デイリーレベル"},
    {"Weekly Demon", "ウィークリーデーモン"},
    {"Event Level", "イベントレベル"},
    {"Hall of Fame", "殿堂入り"},
    {"Hall Of Fame", "殿堂入り"},
    {"Quests", "クエスト"},
    {"Leaderboards", "ランキング"},
    {"Leaderboard", "ランキング"},
    {"Level Leaderboards", "レベルランキング"},
    {"Top 100", "トップ100"},
    {"Global", "全体"},
    {"Creators", "クリエイター"},
    {"Creator", "クリエイター"},
    {"Friends", "フレンド"},
    {"Friend", "フレンド"},
    {"Achievements", "実績"},
    {"Stats", "統計"},
    {"Statistics", "統計"},
    {"Account", "アカウント"},
    {"Graphics", "グラフィック"},
    {"Profile", "プロフィール"},
    {"Messages", "メッセージ"},
    {"Message", "メッセージ"},
    {"Requests", "リクエスト"},
    {"Friend Requests", "フレンド申請"},
    {"Friend Request", "フレンド申請"},
    {"Notifications", "通知"},
    {"News", "ニュース"},
    {"Shop", "ショップ"},
    {"Community Shop", "コミュニティショップ"},
    {"Mechanic Shop", "メカニックショップ"},
    {"Diamond Shop", "ダイヤモンドショップ"},
    {"The Vault", "金庫"},
    {"Vault", "金庫"},
    {"Treasure Room", "宝物庫"},
    {"Chests", "宝箱"},
    {"Chest", "宝箱"},
    {"Rewards", "報酬"},
    {"Reward", "報酬"},
    {"Reward!", "報酬！"},
    {"New Reward!", "新しい報酬！"},
    {"Quit Game", "ゲームを終了"},
    {"Exit Game", "ゲームを終了"},
    {"More Games", "ほかのゲーム"},
    {"Login", "ログイン"},
    {"Log in", "ログイン"},
    {"Register", "登録"},
    {"Logout", "ログアウト"},
    {"Log out", "ログアウト"},
    {"Login Success", "ログインしました"},
    {"Login failed", "ログインに失敗しました"},
    {"Login required", "ログインが必要です"},
    {"Not logged in", "ログインしていません"},
    {"Manage Account", "アカウント管理"},
    {"Backup", "バックアップ"},
    {"Sync", "同期"},
    {"Main Levels", "メインレベル"},
    {"Tower", "タワー"},
    {"The Tower", "タワー"},

    // ---- オンラインレベル・検索 ----
    {"Online Levels", "オンラインレベル"},
    {"Online Lists", "オンラインリスト"},
    {"Most Downloaded", "ダウンロード数順"},
    {"Most Liked", "いいね順"},
    {"Trending", "トレンド"},
    {"Recent", "新着"},
    {"Magic", "マジック"},
    {"Awarded", "評価済み"},
    {"Followed", "フォロー中"},
    {"Friends Only", "フレンドのみ"},
    {"Search Results", "検索結果"},
    {"Recent Searches", "最近の検索"},
    {"Quick Search", "クイック検索"},
    {"Advanced Options", "詳細オプション"},
    {"Apply Filters", "フィルターを適用"},
    {"Clear Filters", "フィルターを解除"},
    {"Find Level", "レベルを探す"},
    {"Find Users", "ユーザーを探す"},
    {"No levels found", "レベルが見つかりません"},
    {"No lists found", "リストが見つかりません"},
    {"Level not found", "レベルが見つかりません"},
    {"Level Info", "レベル情報"},
    {"Level Stats", "レベルの統計"},
    {"Level Options", "レベルオプション"},
    {"Level Name", "レベル名"},
    {"List Info", "リスト情報"},
    {"List Name", "リスト名"},
    {"Comments", "コメント"},
    {"Comment", "コメント"},
    {"Add Comment", "コメントする"},
    {"More Comments", "コメントをもっと見る"},
    {"Load Comments", "コメントを読み込む"},
    {"No comments", "コメントはありません"},
    {"Like", "いいね"},
    {"Likes", "いいね"},
    {"Like!", "いいね！"},
    {"Liked", "いいね済み"},
    {"Dislike", "よくない"},
    {"Rate", "評価"},
    {"Rating", "評価"},
    {"Favorite", "お気に入り"},
    {"Favorites", "お気に入り"},
    {"Favorite Levels", "お気に入りレベル"},
    {"Favorite Lists", "お気に入りリスト"},
    {"Verify", "検証"},
    {"Verified", "検証済み"},
    {"Unlisted", "限定公開"},
    {"Public", "公開"},
    {"Private", "非公開"},
    {"Original", "オリジナル"},
    {"Song", "曲"},
    {"Songs", "曲"},
    {"Custom Songs", "カスタム曲"},
    {"Downloaded Songs", "ダウンロードした曲"},
    {"No Song", "曲なし"},
    {"Get Audio", "音源を入手"},
    {"Newest", "新しい順"},
    {"Oldest", "古い順"},
    {"Latest", "最新"},
    {"Top", "トップ"},
    {"Following", "フォロー中"},
    {"Followers", "フォロワー"},
    {"Follow", "フォロー"},
    {"Unfollow", "フォロー解除"},
    {"Coins", "コイン"},
    {"Stars", "スター"},
    {"Moons", "ムーン"},
    {"Diamonds", "ダイヤ"},
    {"Orbs", "オーブ"},
    {"Mana Orbs", "マナオーブ"},
    {"Demons", "デーモン"},
    {"Demon", "デーモン"},
    {"Points", "ポイント"},
    {"Secret Coins", "シークレットコイン"},
    {"User Coins", "ユーザーコイン"},
    {"Demon Keys", "デーモンキー"},
    {"Keys", "鍵"},
    {"Length", "長さ"},
    {"Tiny", "極短"},
    {"Short", "短い"},
    {"Medium", "普通"},
    {"Long", "長い"},
    {"XL", "超長い"},
    {"Platformer", "プラットフォーマー"},
    {"Classic", "クラシック"},
    {"Version", "バージョン"},

    // ---- 難易度 ----
    {"Auto", "オート"},
    {"Easy", "かんたん"},
    {"Hard", "むずかしい"},
    {"Harder", "もっとむずかしい"},
    {"Insane", "超むずかしい"},
    {"Easy Demon", "かんたんデーモン"},
    {"Medium Demon", "普通デーモン"},
    {"Hard Demon", "むずかしいデーモン"},
    {"Insane Demon", "超むずかしいデーモン"},
    {"Extreme Demon", "極悪デーモン"},
    {"Unrated", "未評価"},
    {"N/A", "なし"},
    {"Epic", "エピック"},
    {"Legendary", "レジェンダリー"},
    {"Mythic", "ミシック"},

    // ---- プレイ中・結果 ----
    {"Attempts", "挑戦回数"},
    {"Jumps", "ジャンプ数"},
    {"Time", "時間"},
    {"Best", "ベスト"},
    {"New Best!", "ベスト更新！"},
    {"Level Complete!", "レベルクリア！"},
    {"Level Complete", "レベルクリア"},
    {"Practice Complete!", "練習クリア！"},
    {"Checkpoint", "チェックポイント"},
    {"Game Over", "ゲームオーバー"},
    {"Good Job!", "よくできました！"},
    {"Awesome!", "すごい！"},
    {"Amazing!", "最高！"},
    {"Incredible!", "信じられない！"},
    {"Brilliant!", "見事！"},
    {"Impressive!", "やるね！"},
    {"Not bad!", "悪くない！"},
    {"Nice try", "惜しい"},
    {"Go again", "もう一回"},
    {"Give up", "あきらめる"},
    {"Normal: ", "ノーマル: "},
    {"Practice: ", "練習: "},

    // ---- 設定 ----
    {"Music", "音楽"},
    {"Sound", "効果音"},
    {"SFX", "効果音"},
    {"Audio", "オーディオ"},
    {"Volume", "音量"},
    {"Controls", "操作"},
    {"Keyboard", "キーボード"},
    {"Mouse", "マウス"},
    {"Controller", "コントローラー"},
    {"Keybinds", "キー割り当て"},
    {"Fullscreen", "フルスクリーン"},
    {"Borderless", "ボーダーレス"},
    {"Resolution", "解像度"},
    {"Quality", "画質"},
    {"Low Detail", "低画質"},
    {"Low Detail Mode", "低画質モード"},
    {"Gameplay", "ゲームプレイ"},
    {"Advanced", "詳細"},
    {"Other", "その他"},
    {"Performance", "パフォーマンス"},
    {"Privacy", "プライバシー"},
    {"Parental Control", "保護者による制限"},
    {"Parental Controls", "保護者による制限"},
    {"Credits", "クレジット"},
    {"Music Credits", "音楽クレジット"},
    {"Tutorial", "チュートリアル"},
    {"How To Play", "遊び方"},
    {"Rate Game", "ゲームを評価"},
    {"Game Options", "ゲームオプション"},
    {"Account Settings", "アカウント設定"},
    {"Show Cursor In-Game", "ゲーム中もカーソルを表示"},
    {"Show Percentage", "パーセントを表示"},
    {"Show Progress Bar", "進行バーを表示"},
    {"Show Orb Guide", "オーブのガイドを表示"},
    {"Flip Pause Button", "ポーズボタンを反対側に"},
    {"Auto-Retry", "自動リトライ"},
    {"Auto-Checkpoints", "自動チェックポイント"},
    {"Fast Practice Reset", "練習のリセットを速く"},
    {"Hide Attempts", "挑戦回数を隠す"},
    {"Disable Shake", "画面の揺れをなくす"},
    {"Percentage Decimals", "パーセントの小数を表示"},
    {"Increase Draw Capacity", "描画上限を増やす"},
    {"Lock Cursor In-Game", "ゲーム中はカーソルを固定"},
    {"Vertical Sync", "垂直同期"},
    {"Show FPS", "FPS を表示"},
    {"Smooth Fix", "スムーズ補正"},
    {"Change Background", "背景を変える"},
    {"Change Ground", "地面を変える"},
    {"Reset Scores", "スコアをリセット"},
    {"Clear Data", "データを消去"},
    {"Load Data", "データを読み込む"},
    {"Save Data", "データを保存"},

    // ---- 設定画面（オプション）の項目 ----
    {"Visual", "見た目"},
    {"Keys", "キー"},
    {"Effect", "エフェクト"},
    {"Faster Reset", "リセットを速く"},
    {"Percentage", "パーセント"},
    {"Show Time", "時間を表示"},
    {"Disable Portal Guide", "ポータルのガイドを消す"},
    {"Click Between Steps", "ステップ間のクリック"},
    {"Click On Steps", "ステップごとのクリック"},
    {"Disable Thumbstick", "スティックを無効にする"},
    {"Progress Bar", "進行バー"},
    {"Creator Controls", "作者の操作設定"},
    {"Default Mini Icon", "ミニのアイコンを標準に"},
    {"Teleport Color", "テレポートの色"},
    {"Fire Color", "炎の色"},
    {"Trail Color", "軌跡の色"},
    {"Orb Guide", "オーブのガイド"},
    {"Disable Orb Scale", "オーブの拡大をなくす"},
    {"Orb Scale", "オーブの拡大"},
    {"Shake", "揺れ"},
    {"Hide Practice Buttons", "練習ボタンを隠す"},
    {"For Start Pos", "開始位置でも"},
    {"Quick-Checkpoints", "チェックポイントを多めに"},
    {"Hide Playtest Text", "テストプレイの文字を隠す"},
    {"Hitbox On Death", "死亡時に当たり判定を表示"},
    {"On Death", "死亡時"},
    {"Highlight", "強調"},
    {"Disable Checkpoints", "チェックポイントを無効にする"},
    {"Draw Trigger Boxes", "トリガーの範囲を表示"},
    {"Playtest No UI", "テストプレイで UI を隠す"},
    {"Playtest Music", "テストプレイで音楽"},
    {"Effect Lines", "エフェクトの線"},
    {"Duration Lines", "長さの線"},
    {"Grid On Top", "グリッドを手前に"},
    {"Skip Death Triggers", "死亡トリガーを飛ばす"},
    {"Practice Music Sync", "練習で音楽を合わせる"},
    {"Music Offset", "音楽のずれ"},
    {"Gameplay Offset", "操作のずれ"},
    {"Hide Background", "背景を隠す"},
    {"Hide Ground", "地面を隠す"},
    {"Low Detail Mode", "低画質モード"},
    {"Hitbox Trail", "当たり判定の軌跡"},
    {"Practice Hitboxes", "練習で当たり判定を表示"},
    {"Enable Player Squeeze", "プレイヤーのつぶれを有効に"},

    // ---- 記録から見つけた画面の文字 ----
    {"Search name or title", "名前やタイトルで検索"},
    {"Enter a level, user or id", "レベル名・ユーザー名・ID を入力"},
    {"Insert comment", "コメントを入力"},
    {"New", "新規"},
    {"Invites", "招待"},
    {"Legacy", "旧形式"},
    {"No messages yet", "まだメッセージはありません"},
    {"Old messages are in Legacy", "古いメッセージは「旧形式」にあります"},
    {"Press New to start one", "「新規」で始められます"},
    {"Hyped", "注目度"},
    {"Plat.", "プラット"},
    {"No Internet connection!", "インターネットに接続していません！"},
    {"Something went wrong...", "問題が発生しました..."},
    {"No Best Time", "ベストタイムなし"},
    {"Song Title", "曲名"},
    {"Artist Name", "アーティスト名"},
    {"Song ID", "曲ID"},
    {"(Unnamed)", "（名前なし）"},
    {"(None)", "（なし）"},
    {"Player", "プレイヤー"},
    {"High Objects", "オブジェクト多め"},
    {"Session", "今回"},
    {"Day", "日"},
    {"Week", "週"},
    {"Month", "月"},
    {"Apply Changes", "変更を適用"},
    {"Discard Changes", "変更を破棄"},
    {"Presets", "プリセット"},
    {"Enable CBS", "CBS を有効にする"},
    {"Disable CBS", "CBS を無効にする"},
    {"Create a copy of this level?", "このレベルのコピーを作りますか？"},
    {"NO", "いいえ"},
    {"YES", "はい"},
    {"Rate Stars", "スターを評価"},
    {"Submit", "送信"},
    {"Level is up to date.", "レベルは最新です。"},
    {"Are you sure you want to quit?", "本当にやめますか？"},
    {"Get It", "入手"},
    {"Connect", "接続"},
    {"Music by:", "音楽:"},
    {"Level by:", "レベル制作:"},
    {"Special Thanks", "スペシャルサンクス"},

    // ---- アイコン（ガレージ） ----
    {"Icon", "アイコン"},
    {"Icons", "アイコン"},
    {"Garage", "ガレージ"},
    {"Cube", "キューブ"},
    {"Ship", "シップ"},
    {"Ball", "ボール"},
    {"UFO", "UFO"},
    {"Wave", "ウェーブ"},
    {"Robot", "ロボット"},
    {"Spider", "スパイダー"},
    {"Swing", "スイング"},
    {"Jetpack", "ジェットパック"},
    {"Trail", "軌跡"},
    {"Death Effect", "死亡エフェクト"},
    {"Color", "色"},
    {"Colors", "色"},
    {"Color 1", "色1"},
    {"Color 2", "色2"},
    {"Glow", "光彩"},
    {"Main Color", "メインの色"},
    {"Detail Color", "サブの色"},

    // ---- エディター ----
    {"Editor", "エディター"},
    {"Level Editor", "レベルエディター"},
    {"Edit Level", "レベルを編集"},
    {"Exit Editor", "エディターを出る"},
    {"Playtest", "テストプレイ"},
    {"Build", "配置"},
    {"Delete Level", "レベルを削除"},
    {"Clone Level", "レベルを複製"},
    {"Edit Object", "オブジェクトを編集"},
    {"Edit Group", "グループを編集"},
    {"Edit Special", "特殊設定を編集"},
    {"Edit Color", "色を編集"},
    {"Object", "オブジェクト"},
    {"Objects", "オブジェクト"},
    {"Group", "グループ"},
    {"Layer", "レイヤー"},
    {"Undo", "元に戻す"},
    {"Redo", "やり直し"},
    {"Deselect All", "選択をすべて解除"},
    {"Select All", "すべて選択"},
    {"Duplicate", "複製"},
    {"Rotate", "回転"},
    {"Rotation", "回転"},
    {"Flip X", "左右反転"},
    {"Flip Y", "上下反転"},
    {"Scale", "拡大縮小"},
    {"Move", "移動"},
    {"Move Up", "上へ"},
    {"Move Down", "下へ"},
    {"Move Left", "左へ"},
    {"Move Right", "右へ"},
    {"Opacity", "不透明度"},
    {"Speed", "速度"},
    {"Background", "背景"},
    {"Ground", "地面"},
    {"Mode", "モード"},
    {"Mini Mode", "ミニモード"},
    {"Dual Mode", "デュアルモード"},
    {"Mirror Mode", "ミラーモード"},
    {"Upload Level", "レベルをアップロード"},
    {"Level Saved.", "レベルを保存しました。"},
    {"Save and Exit", "保存して出る"},
    {"Save and Play", "保存してプレイ"},
    {"Exit without saving", "保存せずに出る"},
    {"Resume Editing", "編集を続ける"},
    {"Keybind Settings", "キー割り当て設定"},
    {"Guidelines", "ガイドライン"},
    {"Preview Mode", "プレビューモード"},
    {"Start Pos", "開始位置"},
    {"Create Loop", "ループを作る"},
    {"Create Extras", "追加作成"},
    {"Create Gradient", "グラデーションを作る"},
    {"Align X", "X をそろえる"},
    {"Align Y", "Y をそろえる"},
    {"Unlock", "解放"},
};

// 「〇〇: 値」の〇〇だけを訳す表
std::pair<char const*, char const*> const kLabels[] = {
    {"Best", "ベスト"},
    {"Attempts", "挑戦回数"},
    {"Attempt", "挑戦"},
    {"Jumps", "ジャンプ数"},
    {"Time", "時間"},
    {"Points", "ポイント"},
    {"Stars", "スター"},
    {"Moons", "ムーン"},
    {"Diamonds", "ダイヤ"},
    {"Coins", "コイン"},
    {"Length", "長さ"},
    {"Downloads", "ダウンロード数"},
    {"Likes", "いいね"},
    {"Song", "曲"},
    {"Version", "バージョン"},
    {"Normal", "ノーマル"},
    {"Practice", "練習"},
    {"Objects", "オブジェクト数"},
    {"Name", "名前"},
    {"Password", "パスワード"},
    {"Username", "ユーザー名"},
    {"Email", "メールアドレス"},
    {"Description", "説明"},
    {"Mode", "モード"},
    {"Speed", "速度"},
    {"Opacity", "不透明度"},
    {"Rotation", "回転"},
    {"Scale", "拡大縮小"},
    {"Duration", "時間"},
    {"Easing", "イージング"},
    {"Color", "色"},
    {"Global", "全体"},
    {"Uploaded", "アップロード"},
    {"Updated", "更新"},
    {"Created", "作成"},
    {"Total Attempts", "合計挑戦回数"},
    {"Total Jumps", "合計ジャンプ数"},
    {"Clicks (best att.)", "クリック数（ベスト時）"},
    {"Time (best att.)", "時間（ベスト時）"},
    {"Game Version", "ゲームバージョン"},
    {"Progress", "進行度"},
    {"Stars Requested", "希望スター"},
    {"ID", "ID"},
    {"SongID", "曲ID"},
    {"Size", "サイズ"},
    {"Songs", "曲"},
    {"SFX", "効果音"},
    {"Artist", "アーティスト"},
    {"Level ID", "レベルID"},
    {"Account ID", "アカウントID"},
    {"User ID", "ユーザーID"},
};

using Map = std::unordered_map<std::string_view, std::string_view>;

Map const& dict() {
    static Map const m = [] {
        Map r;
        for (auto const& [en, ja] : kDict) r.emplace(en, ja);
        return r;
    }();
    return m;
}

Map const& labels() {
    static Map const m = [] {
        Map r;
        for (auto const& [en, ja] : kLabels) r.emplace(en, ja);
        return r;
    }();
    return m;
}

bool allDigits(std::string_view s) {
    if (s.empty()) return false;
    for (char c : s) if (!std::isdigit(static_cast<unsigned char>(c))) return false;
    return true;
}

} // namespace

namespace jp {

std::vector<char32_t> dictChars() {
    std::vector<char32_t> out;
    auto add = [&](char const* s) {
        for (char32_t c : jp::fromUtf8(s)) out.push_back(c);
    };
    for (auto const& [en, ja] : kDict) add(ja);
    for (auto const& [en, ja] : kLabels) add(ja);
    return out;
}

bool translateEnabled() {
    return Mod::get()->getSettingValue<bool>("translate");
}


std::optional<std::string> translateUiCore(std::string_view en);

// 「〇〇: 値」を項目名だけ訳す
std::optional<std::string> translatePair(std::string_view part) {
    auto pos = part.find(':');
    if (pos == std::string_view::npos || pos == 0) return std::nullopt;
    auto const& l = labels();
    if (auto it = l.find(part.substr(0, pos)); it != l.end()) {
        return std::string(it->second) + std::string(part.substr(pos));
    }
    return std::nullopt;
}

std::optional<std::string> translateUi(std::string_view en) {
    if (en.empty() || en.size() > 120) return std::nullopt;
    for (char c : en) {
        if (static_cast<unsigned char>(c) >= 0x80 || c == '\n' || c == '{') return std::nullopt;
    }
    // 前後の空白を外して引き、空白は付け直す
    size_t a = en.find_first_not_of(' ');
    if (a == std::string_view::npos) return std::nullopt;
    size_t b = en.find_last_not_of(' ');
    auto core = en.substr(a, b - a + 1);
    auto res = translateUiCore(core);
    if (!res) {
        noteUntranslated(core);
        return std::nullopt;
    }
    return std::string(en.substr(0, a)) + *res + std::string(en.substr(b + 1));
}

std::optional<std::string> translateUiCore(std::string_view en) {
    if (en.empty() || en.size() > 120) return std::nullopt;
    for (char c : en) {
        // すでに日本語・改行入りは触らない
        if (static_cast<unsigned char>(c) >= 0x80 || c == '\n' || c == '{') return std::nullopt;
    }

    auto const& d = dict();
    if (auto it = d.find(en); it != d.end()) return std::string(it->second);

    // 末尾の「:」「: 」「!」「...」を外して引く
    for (std::string_view tail : {": ", ":", "!", "...", " "}) {
        if (en.size() > tail.size() && en.ends_with(tail)) {
            auto base = en.substr(0, en.size() - tail.size());
            if (auto it = d.find(base); it != d.end()) {
                std::string out(it->second);
                if (tail == ":" || tail == ": ") out += tail;
                else if (tail == "!") out += "！";
                else if (tail == "...") out += "...";
                return out;
            }
        }
    }

    // 「〇〇: 値」→ 〇〇だけ訳す
    if (auto pos = en.find(": "); pos != std::string_view::npos && pos > 0 && en.find("  ") == std::string_view::npos) {
        auto const& l = labels();
        if (auto it = l.find(en.substr(0, pos)); it != l.end()) {
            return std::string(it->second) + std::string(en.substr(pos));
        }
    }

    // 「Attempt 12」→「挑戦 12」
    if (en.starts_with("Attempt ") && allDigits(en.substr(8))) {
        return "挑戦 " + std::string(en.substr(8));
    }

    // 「By 名前」「By: 名前」（名前に空白がないときだけ）
    for (std::string_view pre : {"By: ", "By "}) {
        if (en.starts_with(pre) && en.size() > pre.size() && en.substr(pre.size()).find(' ') == std::string_view::npos) {
            return "作者: " + std::string(en.substr(pre.size()));
        }
    }

    // 「1 to 10 of 9999」→「9999 件中 1〜10」
    {
        auto to = en.find(" to "), of = en.find(" of ");
        if (to != std::string_view::npos && of != std::string_view::npos && to < of) {
            auto x = en.substr(0, to), y = en.substr(to + 4, of - to - 4), z = en.substr(of + 4);
            if (allDigits(x) && allDigits(y) && allDigits(z)) {
                return fmt::format("{} 件中 {}〜{}", z, x, y);
            }
        }
    }

    // 「5 minutes ago」→「5分前」
    if (en.ends_with(" ago")) {
        auto body = en.substr(0, en.size() - 4);
        auto sp = body.find(' ');
        if (sp != std::string_view::npos && allDigits(body.substr(0, sp))) {
            auto unit = body.substr(sp + 1);
            if (unit.ends_with("s")) unit.remove_suffix(1);
            static std::pair<char const*, char const*> const units[] = {
                {"second", "秒"}, {"minute", "分"}, {"hour", "時間"}, {"day", "日"},
                {"week", "週間"}, {"month", "か月"}, {"year", "年"},
            };
            for (auto const& [u, j] : units) {
                if (unit == u) return std::string(body.substr(0, sp)) + j + "前";
            }
        }
    }

    // 「Songs: 1  SFX: 7  Size: 2.7 MB」のように 2 つ空白で区切られた「項目: 値」の並び
    if (en.find("  ") != std::string_view::npos && en.find(':') != std::string_view::npos) {
        std::string out;
        bool any = false;
        size_t i = 0;
        while (i <= en.size()) {
            auto j = en.find("  ", i);
            auto part = en.substr(i, j == std::string_view::npos ? std::string_view::npos : j - i);
            if (auto t = translatePair(part)) { out += *t; any = true; }
            else out += part;
            if (j == std::string_view::npos) break;
            auto k = en.find_first_not_of(' ', j);
            out += std::string(en.substr(j, (k == std::string_view::npos ? en.size() : k) - j));
            if (k == std::string_view::npos) break;
            i = k;
        }
        if (any) return out;
    }

    return std::nullopt;
}

void noteUntranslated(std::string_view en, bool batched) {
    // 英字が 2 文字以上ある ASCII だけ（数字だけ・記号だけは記録しない）
    if (en.size() < 2 || en.size() > 120) return;
    int letters = 0;
    for (char c : en) {
        auto u = static_cast<unsigned char>(c);
        if (u >= 0x80 || c == '{' || c == '\n') return;
        if (std::isalpha(u)) ++letters;
    }
    if (letters < 2) return;

    static std::mutex mtx;
    static std::unordered_set<std::string> seen;
    static int written = 0;
    std::lock_guard lock(mtx);
    std::string line = batched ? "[batched] " + std::string(en) : std::string(en);
    if (!seen.insert(line).second || written >= 5000) return;
    ++written;

    static auto path = std::filesystem::path(Mod::get()->getSaveDir().native()) / "untranslated.txt";
    static bool first = true;
    // 起動ごとに作り直す
    std::ofstream out(path, first ? std::ios::binary | std::ios::trunc : std::ios::binary | std::ios::app);
    first = false;
    out << line << "\n";
}

} // namespace jp
