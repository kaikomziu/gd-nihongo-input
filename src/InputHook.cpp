// 入力側: Windows の IME で確定した文字を受け取り、選択中の入力欄に入れる。
// 入力欄の中身はエンコード済み（ASCII）の形で持つので、サーバーにもそのまま送れる。
#include <Geode/Geode.hpp>
#include <Geode/modify/CCIMEDispatcher.hpp>
#include <Geode/modify/CCTextInputNode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/utils/Keyboard.hpp>

#include <Windows.h>
#include <imm.h>

#include <atomic>

#include "codec.hpp"
#include "Menu.hpp"

using namespace geode::prelude;

namespace {

constexpr UINT WM_JP_SETIME = WM_APP + 0x4A50; // IME の有効・無効を窓のスレッドで切り替える
constexpr ULONGLONG kKeyGuardMs = 200;         // 変換確定の直後に来るキーを無視する時間

HWND g_hwnd = nullptr;
WNDPROC g_origProc = nullptr;
std::atomic<bool> g_composing{false};
std::atomic<ULONGLONG> g_lastCompEnd{0};
std::atomic<int> g_compX{-1};
std::atomic<int> g_compY{-1};
char16_t g_pendingHigh = 0; // WM_CHAR で来たサロゲートの前半

CCIMEDelegate* g_imeDelegate = nullptr; // いま文字を受け取っている相手

void onCommit(jp::Text text);

// ---------- 窓のスレッドで動く部分 ----------

std::atomic<int> g_compH{24}; // 入力欄の高さ（ピクセル）
bool g_caretMade = false;

// 変換窓を出す位置（クライアント座標）。入力欄が分からなければマウスの位置
POINT compositionPoint(HWND hwnd) {
    int x = g_compX.load(), y = g_compY.load();
    if (x < 0 || y < 0) {
        POINT p{0, 0};
        if (GetCursorPos(&p)) ScreenToClient(hwnd, &p);
        return p;
    }
    return {x, y};
}

void setCompositionPos(HWND hwnd) {
    POINT pt = compositionPoint(hwnd);
    int h = g_compH.load();

    // TSF 系の IME（Google 日本語入力、新しい Microsoft IME など）は
    // システムキャレットの位置を見るので、見えないキャレットを置いておく
    if (!g_caretMade) g_caretMade = CreateCaret(hwnd, nullptr, 1, h) != 0;
    if (g_caretMade) SetCaretPos(pt.x, pt.y - h);

    HIMC himc = ImmGetContext(hwnd);
    if (!himc) return;
    COMPOSITIONFORM cf{};
    cf.dwStyle = CFS_POINT;
    cf.ptCurrentPos = {pt.x, pt.y - h};
    ImmSetCompositionWindow(himc, &cf);
    CANDIDATEFORM cand{};
    cand.dwIndex = 0;
    cand.dwStyle = CFS_CANDIDATEPOS;
    cand.ptCurrentPos = pt;
    ImmSetCandidateWindow(himc, &cand);
    ImmReleaseContext(hwnd, himc);
}

void destroyCaret() {
    if (g_caretMade) {
        DestroyCaret();
        g_caretMade = false;
    }
}

// TSF 系の IME からの「どこに候補を出せばいい？」という問い合わせに答える
LRESULT answerImeRequest(HWND hwnd, WPARAM wParam, LPARAM lParam, bool& handled) {
    handled = false;
    POINT pt = compositionPoint(hwnd);
    int h = g_compH.load();
    switch (wParam) {
        case IMR_QUERYCHARPOSITION: {
            auto pos = reinterpret_cast<IMECHARPOSITION*>(lParam);
            if (!pos || pos->dwSize < sizeof(IMECHARPOSITION)) return 0;
            POINT top{pt.x, pt.y - h};
            ClientToScreen(hwnd, &top);
            pos->pt = top;
            pos->cLineHeight = h;
            RECT rc;
            GetClientRect(hwnd, &rc);
            MapWindowPoints(hwnd, nullptr, reinterpret_cast<POINT*>(&rc), 2);
            pos->rcDocument = rc;
            handled = true;
            return 1;
        }
        case IMR_COMPOSITIONWINDOW: {
            auto cf = reinterpret_cast<COMPOSITIONFORM*>(lParam);
            if (!cf) return 0;
            cf->dwStyle = CFS_POINT;
            cf->ptCurrentPos = {pt.x, pt.y - h};
            handled = true;
            return 1;
        }
        case IMR_CANDIDATEWINDOW: {
            auto cand = reinterpret_cast<CANDIDATEFORM*>(lParam);
            if (!cand) return 0;
            cand->dwStyle = CFS_CANDIDATEPOS;
            cand->ptCurrentPos = pt;
            handled = true;
            return 1;
        }
        default:
            return 0;
    }
}

// UTF-16 の 1 単位を受け取り、サロゲートをまとめてから入れる
void pushUtf16(char16_t c) {
    if (c >= 0xD800 && c <= 0xDBFF) {
        g_pendingHigh = c;
        return;
    }
    std::u16string s;
    if (c >= 0xDC00 && c <= 0xDFFF) {
        if (!g_pendingHigh) return;
        s += g_pendingHigh;
    }
    g_pendingHigh = 0;
    s += c;
    auto text = jp::Text::plain(jp::fromUtf16(s));
    queueInMainThread([text = std::move(text)] { onCommit(text); });
}

std::u16string compString(HIMC himc, DWORD index) {
    LONG bytes = ImmGetCompositionStringW(himc, index, nullptr, 0);
    if (bytes <= 0) return {};
    std::u16string buf(bytes / sizeof(char16_t), u'\0');
    ImmGetCompositionStringW(himc, index, buf.data(), bytes);
    return buf;
}

std::vector<DWORD> compClauses(HIMC himc, DWORD index) {
    LONG bytes = ImmGetCompositionStringW(himc, index, nullptr, 0);
    if (bytes <= 0) return {};
    std::vector<DWORD> buf(bytes / sizeof(DWORD));
    ImmGetCompositionStringW(himc, index, buf.data(), bytes);
    return buf;
}

// 確定文字と、その読み（文節ごと）を取り出す。読みは MOD がない人向けのローマ字に使う
jp::Text readResult(HIMC himc) {
    auto result = compString(himc, GCS_RESULTSTR);
    if (result.empty()) return {};
    auto reading = compString(himc, GCS_RESULTREADSTR);
    auto clauses = compClauses(himc, GCS_RESULTCLAUSE);
    auto readClauses = compClauses(himc, GCS_RESULTREADCLAUSE);

    std::vector<jp::Clause> list;
    bool useClauses = !reading.empty() && clauses.size() >= 2 && clauses.size() == readClauses.size() &&
        clauses.back() <= result.size() && readClauses.back() <= reading.size();
    if (useClauses) {
        for (size_t k = 0; k + 1 < clauses.size(); ++k) {
            if (clauses[k] > clauses[k + 1] || readClauses[k] > readClauses[k + 1]) {
                useClauses = false;
                break;
            }
            list.push_back({
                jp::fromUtf16(std::u16string_view(result).substr(clauses[k], clauses[k + 1] - clauses[k])),
                jp::fromUtf16(std::u16string_view(reading).substr(readClauses[k], readClauses[k + 1] - readClauses[k])),
            });
        }
    }
    if (!useClauses) {
        list.clear();
        list.push_back({jp::fromUtf16(result), jp::fromUtf16(reading)});
    }
    return jp::annotate(list);
}

LRESULT CALLBACK jpWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_JP_SETIME:
            if (wParam) {
                ImmAssociateContextEx(hwnd, nullptr, IACE_DEFAULT);
                setCompositionPos(hwnd);
            }
            else {
                ImmAssociateContextEx(hwnd, nullptr, 0); // IME を切る（ゲーム操作の邪魔をしない）
                destroyCaret();
            }
            return 0;

        case WM_IME_REQUEST: {
            bool handled = false;
            LRESULT r = answerImeRequest(hwnd, wParam, lParam, handled);
            if (handled) return r;
            break;
        }

        case WM_IME_STARTCOMPOSITION:
            g_composing = true;
            setCompositionPos(hwnd);
            break;

        case WM_IME_ENDCOMPOSITION:
            g_composing = false;
            g_lastCompEnd = GetTickCount64();
            break;

        case WM_IME_COMPOSITION:
            if (lParam & GCS_RESULTSTR) {
                HIMC himc = ImmGetContext(hwnd);
                if (himc) {
                    auto text = readResult(himc);
                    if (!text.chars.empty()) {
                        queueInMainThread([text = std::move(text)] { onCommit(text); });
                    }
                    ImmReleaseContext(hwnd, himc);
                }
                g_lastCompEnd = GetTickCount64();
                // 確定文字は自分で入れたので、WM_IME_CHAR / WM_CHAR を作らせない
                lParam &= ~(GCS_RESULTSTR | GCS_RESULTREADSTR | GCS_RESULTCLAUSE | GCS_RESULTREADCLAUSE);
                if (lParam == 0) return 0;
            }
            break;

        case WM_IME_CHAR:
            // 上で確定文字は取り除いているので、ここに来るのは IME が直接送ってきた文字
            // （TSF 系の IME は確定文字をこの形で送ってくることがある）
            if (wParam >= 0x80) {
                pushUtf16(static_cast<char16_t>(wParam));
            }
            else {
                // 半角の文字は普通の入力としてゲームに渡す
                CallWindowProcW(g_origProc, hwnd, WM_CHAR, wParam, lParam);
            }
            return 0;

        case WM_CHAR:
            // ASCII 以外（IME の直接入力・絵文字パネルなど）はゲームに渡さず自分で入れる
            if (wParam >= 0x80) {
                pushUtf16(static_cast<char16_t>(wParam));
                return 0;
            }
            break;

        default:
            break;
    }
    return CallWindowProcW(g_origProc, hwnd, msg, wParam, lParam);
}

BOOL CALLBACK findWindowProc(HWND hwnd, LPARAM out) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != GetCurrentProcessId()) return TRUE;
    wchar_t cls[64]{};
    GetClassNameW(hwnd, cls, 64);
    if (std::wstring_view(cls).starts_with(L"GLFW")) {
        *reinterpret_cast<HWND*>(out) = hwnd;
        return FALSE;
    }
    return TRUE;
}

void installWndProc() {
    if (g_hwnd) return;
    HWND hwnd = nullptr;
    EnumWindows(&findWindowProc, reinterpret_cast<LPARAM>(&hwnd));
    if (!hwnd) {
        log::warn("ゲームのウィンドウが見つからないため、IME 入力は使えません");
        return;
    }
    g_hwnd = hwnd;
    g_origProc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&jpWndProc))
    );
    PostMessageW(g_hwnd, WM_JP_SETIME, 0, 0);
    log::info("IME フックを設定しました");
}

void setIme(bool enabled) {
    if (g_hwnd) PostMessageW(g_hwnd, WM_JP_SETIME, enabled ? 1 : 0, 0);
}

// ---------- メインスレッドの部分 ----------

// 文字の入力欄か（数字だけ・パスワード・英数字だけの欄は対象外）
bool acceptsJapanese(CCTextInputNode* node) {
    if (!node || node->m_numberInput || node->m_usePasswordChar) return false;
    auto const& allowed = node->m_allowedChars;
    if (allowed.empty()) return true;
    bool letters = allowed.find('a') != std::string::npos && allowed.find('Z') != std::string::npos;
    bool symbols = allowed.find_first_of("!?.,") != std::string::npos;
    return letters && symbols;
}

CCTextInputNode* nodeFor(CCIMEDelegate* d) {
    if (!d) return nullptr;
    auto field = dynamic_cast<CCTextFieldTTF*>(d);
    if (!field) return nullptr;
    return dynamic_cast<CCTextInputNode*>(field->getDelegate());
}

// IME の変換窓を入力欄の下あたりに出す
void updateCompositionPos(CCTextInputNode* node) {
    g_compX = -1;
    g_compY = -1;
    if (!node || !g_hwnd) return;
    RECT rc;
    if (!GetClientRect(g_hwnd, &rc)) return;
    auto win = CCDirector::get()->getWinSize();
    if (win.width <= 0 || win.height <= 0) return;
    // CCTextInputNode は中心が原点なので、上下の端をワールド座標にする
    auto size = node->getContentSize();
    float halfW = size.width / 2, halfH = std::max(size.height, 10.f) / 2;
    auto bottomLeft = node->convertToWorldSpace({-halfW, -halfH});
    auto topLeft = node->convertToWorldSpace({-halfW, halfH});
    float cw = float(rc.right - rc.left), ch = float(rc.bottom - rc.top);
    int bottom = int((1.f - bottomLeft.y / win.height) * ch);
    int top = int((1.f - topLeft.y / win.height) * ch);
    g_compX = std::max(0, int(bottomLeft.x / win.width * cw));
    g_compY = std::max(0, bottom);
    g_compH = std::clamp(bottom - top, 12, 120);
}

size_t cursorOf(CCTextInputNode* node, std::string const& text) {
    int pos = node->m_textField ? node->m_textField->m_uCursorPos : -1;
    if (pos < 0 || static_cast<size_t>(pos) > text.size()) return text.size();
    return static_cast<size_t>(pos);
}

// 入力欄の中身を書き換える（文字の制限で「~」などが消されないよう一時的に許可）
void applyToNode(CCTextInputNode* node, jp::EditResult const& r, bool wasAtEnd) {
    auto saved = node->m_allowedChars;
    if (!saved.empty()) {
        node->m_allowedChars += "{}()[]:,.!?_-'0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    }
    node->setString(r.text);
    node->m_allowedChars = saved;

    if (node->m_textField) {
        bool atEnd = wasAtEnd || r.cursor >= r.text.size();
        node->m_textField->m_uCursorPos = atEnd ? -1 : static_cast<int>(r.cursor);
        node->refreshLabel();
    }
    if (node->m_delegate) node->m_delegate->textChanged(node);
}

void insertIntoNode(CCTextInputNode* node, jp::Text const& ins) {
    if (!acceptsJapanese(node)) {
        Notification::create("この入力欄は日本語に対応していません", NotificationIcon::Warning)->show();
        return;
    }
    jp::Text text = ins;
    std::erase_if(text.chars, [&](jp::Char const& c) {
        return c.cp == U'\r' || (c.cp == U'\n' && !node->m_allowNewlines);
    });
    if (text.chars.empty()) return;

    auto current = node->getString();
    size_t cursor = cursorOf(node, current);
    auto r = jp::insertText(current, cursor, text);
    if (node->m_maxLabelLength > 0 && r.text.size() > static_cast<size_t>(node->m_maxLabelLength)) {
        Notification::create("文字数の上限をこえるので入れられません", NotificationIcon::Warning)->show();
        return;
    }
    applyToNode(node, r, cursor == current.size());
}

void onCommit(jp::Text text) {
    if (text.chars.empty() || !Mod::get()->getSettingValue<bool>("ime")) return;
    if (!g_imeDelegate) return;
    if (auto node = nodeFor(g_imeDelegate)) {
        insertIntoNode(node, text);
        return;
    }
    // Geode 製の入力欄など: エンコードした文字を普通の入力として送る
    auto enc = jp::encode(text);
    CCIMEDispatcher::sharedDispatcher()->dispatchInsertText(
        enc.c_str(), static_cast<int>(enc.size()), KEY_None
    );
}

bool hasNonAscii(std::string const& s) {
    for (char c : s) if (static_cast<unsigned char>(c) >= 0x80) return true;
    return false;
}

$on_mod(Loaded) {
    // 変換中の Enter / Backspace / 矢印などがゲーム側に届かないようにする
    KeyboardInputEvent().listen([](KeyboardInputData& data) {
        if (data.action == KeyboardInputData::Action::Release) return ListenerResult::Propagate;

        // F2 で karuwaka menu を開く（変換中は IME 側の操作なので開かない）
        if (jpIsMenuKey(data.key) && data.action == KeyboardInputData::Action::Press && !g_composing) {
            jpOpenMenu();
            return ListenerResult::Stop;
        }

        // 日本語を含むクリップボードの貼り付け
        if (data.key == KEY_V && (data.modifiers & KeyboardModifier::Control)) {
            if (auto node = nodeFor(g_imeDelegate)) {
                auto clip = utils::clipboard::read();
                if (hasNonAscii(clip)) {
                    insertIntoNode(node, jp::Text::plain(jp::fromUtf8(clip)));
                    return ListenerResult::Stop;
                }
            }
            return ListenerResult::Propagate;
        }

        bool guard = g_composing || GetTickCount64() - g_lastCompEnd.load() < kKeyGuardMs;
        if (!guard) return ListenerResult::Propagate;
        switch (data.key) {
            case KEY_Enter:
            case KEY_Backspace:
            case KEY_Delete:
            case KEY_Escape:
            case KEY_Tab:
            case KEY_Space:
            case KEY_Left:
            case KEY_Right:
            case KEY_Up:
            case KEY_Down:
                return ListenerResult::Stop;
            default:
                return ListenerResult::Propagate;
        }
    }).leak();
}

} // namespace

// 設定の変更を、いま選んでいる入力欄にすぐ反映する
void jpApplyImeSetting() {
    if (!g_imeDelegate) return;
    auto node = nodeFor(g_imeDelegate);
    bool enable = Mod::get()->getSettingValue<bool>("ime") && (node ? acceptsJapanese(node) : true);
    setIme(enable);
}

// ゲームのウィンドウにフックを付ける（最初のメニュー表示時）
class $modify(JPMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        installWndProc();
        return true;
    }
};

// どの入力欄が文字を受け取っているかを追う
class $modify(JPIMEDispatcher, CCIMEDispatcher) {
    bool attachDelegateWithIME(CCIMEDelegate* delegate) {
        bool ok = CCIMEDispatcher::attachDelegateWithIME(delegate);
        if (ok) {
            g_imeDelegate = delegate;
            auto node = nodeFor(delegate);
            bool enable = Mod::get()->getSettingValue<bool>("ime") && (node ? acceptsJapanese(node) : true);
            updateCompositionPos(node);
            setIme(enable);
        }
        return ok;
    }

    bool detachDelegateWithIME(CCIMEDelegate* delegate) {
        bool ok = CCIMEDispatcher::detachDelegateWithIME(delegate);
        if (delegate == g_imeDelegate) {
            g_imeDelegate = nullptr;
            setIme(false);
        }
        return ok;
    }

    void removeDelegate(CCIMEDelegate* delegate) {
        if (delegate == g_imeDelegate) {
            g_imeDelegate = nullptr;
            setIme(false);
        }
        CCIMEDispatcher::removeDelegate(delegate);
    }
};

// Backspace で日本語を 1 文字ずつ消す（エンコードの途中で切れないように）
class $modify(JPTextInputNode, CCTextInputNode) {
    bool onTextFieldDeleteBackward(CCTextFieldTTF* field, char const* text, int len) {
        auto current = this->getString();
        size_t cursor = cursorOf(this, current);
        auto r = jp::deleteBefore(current, cursor);
        if (!r) return CCTextInputNode::onTextFieldDeleteBackward(field, text, len);
        applyToNode(this, *r, cursor == current.size());
        return true; // true を返すと本来の 1 バイト削除は行われない
    }
};
