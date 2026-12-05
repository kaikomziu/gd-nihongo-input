# karuwaka super mod++（Geometry Dash / Geode MOD）

GD の入力欄で IME（Microsoft IME・Google 日本語入力など）を使って日本語を打てるようにし、ゲーム内のテキストで日本語を表示する MOD。
対象: Geode v6.1.0 / GD 2.2091（Windows）

## 導入方法
1. Geometry Dash（Steam 版・Windows）に [Geode](https://geode-sdk.org/) v6.1.0 以降を入れる（GD 2.2091 用）
2. [Releases](https://github.com/kaikomziu/gd-nihongo-input/releases/latest) から `karuwaka.nihongo-input.geode` をダウンロード
3. `Geometry Dash\geode\mods` フォルダに入れて GD を起動
4. コメント欄などの入力欄を選んで、IME をオンにして日本語を打つ

## karuwaka menu（F2）
次のどれかで「karuwaka menu」が開く。
- **F2** キー（もう一度押すと閉じる）
- ホーム画面の下のボタン列にあるピンクの「K++」ボタン
- ポーズ画面の左上のピンクの「K++」ボタン

左のタブで「一般」「表示」「情報」を切り替える。
- 一般 … 日本語化、日本語入力
- 表示 … 黒いフチ、文字の大きさ、フォント
- フレンド … ユーザー名で検索して、フレンド申請を送る（メッセージも付けられる）。「見る」でプロフィールを開く。申請には GD のアカウントへのログインが必要
- 情報 … バージョン、作者、GitHub へのリンク

各項目:
- 日本語化 ON/OFF … GD のメニュー・ボタン・設定などの英語を日本語にする（MOD 設定の「Japanese UI」と同じ）
- 日本語入力 ON/OFF … 入力欄で IME を使うかどうか（MOD 設定の「IME input」と同じ）
- メニュー自体の表示言語は「日本語化」に合わせて日本語／英語が切り替わる
- 初めて起動したとき、Windows の表示言語が日本語なら日本語化は ON になる

## 日本語化のしくみ
- ゲーム内の文字（CCLabelBMFont）に入る英語を、辞書（`src/Translate.cpp`）と完全一致で照らして日本語に置き換える。
  「Best: 50%」のような「項目名: 値」は項目名だけ訳す。
- レベル名・ユーザー名・コメントなどは辞書にないのでそのまま。
- 画像になっている文字（タイトルロゴ、一部のボタンの絵）は変わらない。
- 複数行の説明文（ポップアップの本文など）は行ごとに分かれるので、ほとんど英語のまま。
- 辞書に足したい言葉があれば `kDict` に 1 行足すだけでよい。
- 日本語化が ON のとき、訳せなかった英語は MOD のセーブフォルダの `untranslated.txt` に記録される（起動ごとに作り直し、PC の外には送らない）。辞書を足すときの材料にする。`[batched]` 付きは訳はあるが、まとめ描きのラベルなので日本語を描けないもの。
- Geode の画面（MOD 一覧・MOD の詳細・設定など）も日本語化する。Geode の文字は GD とは別のしくみ（geode::Label）なので、
  Geode.dll の関数をフックして置き換え、日本語の字形は Windows のフォントから作ったビットマップフォント
  （MOD のセーブフォルダの `fonts/`、かな＋第一水準漢字）を予備のフォントとして登録して描く。
  初めて日本語を表示するときに一度だけ作るので、少し止まることがある。フォントを変えたら次の起動から反映。

- 日本語を読むには、相手もこの MOD を入れている必要がある（入れていない人にはローマ字で見える）。
- この MOD は Geode の公式 MOD 一覧（Geode Index）には載っていない。コードの大部分は AI（Claude）で書いている。
- 試験版（ベータ）。不具合があったら Issues へ。

## 送られる形（MOD がない人にはローマ字で見える）
日本語は `{` `}` で囲んだ ASCII の文字列にして入力欄に入れる。サーバーにはこの形で送られる。

| 元の文字 | 送られる形 |
|---|---|
| こんにちは | `{kon'nichiha}` |
| ゲームしようぜ！ | `{GE-MUshiyouze!}`（カタカナは大文字） |
| 「はい」、うん。 | `{[hai],un.}` |
| 今日はいい天気 | `{(kyou:5FK6mj)haii(tenki:5w97CJ)}` |

- かなはローマ字のみ。MOD はそこからかなに戻す。
- 漢字は `(読み:コード)`。読みは MOD がない人向けで、MOD はコードから元の漢字に戻す。
  読みは IME から受け取る（IME が読みを渡さないときは `(:コード)` になる）。
- MOD を入れている人には元の日本語で表示される。

## しくみ
- 表示: CCLabelBMFont（ゲーム中のほとんどの文字）に日本語が入っていたら、ビットマップの文字を隠し、
  Windows のフォント（初期値 Meiryo）を GDI で描いた画像を代わりに表示する（黒フチ・金色にも対応）。
  CCLabelBMFont は CCSpriteBatchNode なので、CCSpriteBatchNode::visit をフックして描いている。
- 入力: ゲームのウィンドウで IME の確定文字（WM_IME_COMPOSITION / WM_IME_CHAR）を受け取り、選択中の入力欄に入れる。
  文字の入力欄を選んでいる間だけ IME を有効にし、それ以外（プレイ中など）は IME を切る。
- Google 日本語入力などの TSF 系 IME 向けに、システムキャレットの位置と WM_IME_REQUEST にも答えて、候補ウィンドウを入力欄の下に出す。
- 変換中の Enter / Backspace / Space / 矢印 / Esc はゲームに渡さない。
- Backspace で日本語を 1 文字ずつ消せる。日本語を含むクリップボードの Ctrl+V にも対応。

## ファイル
- `src/codec.cpp` … 日本語 ⇔ ASCII（ローマ字）の変換、挿入・削除
- `src/LabelHook.cpp` … 表示（GDI で描いた画像に差し替え）
- `src/InputHook.cpp` … IME 入力、入力欄の追跡、Backspace、F2
- `src/Menu.cpp` … karuwaka menu（F2 で開く設定画面）
- `src/Translate.cpp` … 日本語化の辞書
- `src/GeodeHook.cpp` … Geode の画面の日本語化と日本語フォント
- `mod.json` … 設定（IME 入力のオン・オフ、フォント名、文字サイズ、フチ）

## ビルド
`build.bat` を実行（成功すると GD の `geode\mods` に自動でインストールされる）。
必要なもの: VS 2022 Build Tools、LLVM（clang-cl）、`Desktop\Claude\geode-sdk`（v6.1.0）、`geode-bindings`（c6ebc08）、`geode-cli`。

## 制限
- ローマ字にするぶん長くなる（こんにちは＝12 文字、漢字は 1 字 3 文字＋読み）。コメントの 100 文字制限などはこの長さで数えられる。
- レベル名・ユーザー名など英数字だけの欄には入れられない。
- レベル内のテキストオブジェクト、色付き・複数行の TextArea の表示は崩れる場合がある。
- 日本語を含むラベルは全体を Windows のフォントで描くので、英数字部分も見た目が変わる。
- カーソル位置の表示はおおよそ。
- v0.1〜0.2 の `~...~` 形式とは互換性がない。
