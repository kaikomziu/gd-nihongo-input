// エディターのオブジェクトの数の表示
//   「選択 12  ／  全部 3,456  ／  グループ 5: 30」を画面の上に出す（0.3 秒ごとに数え直す）
#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>

#include "Cfg.hpp"

using namespace geode::prelude;

namespace {

bool ja() { return jp::flag("translate"); }

// 3 桁ごとにカンマ
std::string withCommas(unsigned n) {
    auto s = std::to_string(n);
    for (int i = int(s.size()) - 3; i > 0; i -= 3) s.insert(size_t(i), ",");
    return s;
}

class ObjectCounter : public CCNode {
    CCLabelBMFont* m_label = nullptr;
    std::string m_text;

public:
    static ObjectCounter* create() {
        auto ret = new ObjectCounter();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool init() override {
        if (!CCNode::init()) return false;
        this->setID("object-count"_spr);
        auto win = CCDirector::sharedDirector()->getWinSize();
        m_label = CCLabelBMFont::create("", "chatFont.fnt");
        m_label->setScale(0.55f);
        m_label->setOpacity(210);
        m_label->setPosition({win.width / 2, win.height - 34.f});
        this->addChild(m_label);
        this->schedule(schedule_selector(ObjectCounter::tick), 0.3f);
        this->tick(0.f);
        return true;
    }

    void tick(float) {
        bool on = jp::flag("editor-object-count");
        this->setVisible(on);
        if (!on) return;
        auto lel = LevelEditorLayer::get();
        auto ui = EditorUI::get();
        if (!lel || !ui) return;

        unsigned total = lel->m_objects ? lel->m_objects->count() : 0;
        unsigned selected = 0;
        GameObject* first = nullptr;
        if (auto sel = ui->getSelectedObjects(); sel && sel->count() > 0) {
            selected = sel->count();
            first = static_cast<GameObject*>(sel->objectAtIndex(0));
        }
        else if (ui->m_selectedObject) {
            selected = 1;
            first = ui->m_selectedObject;
        }

        bool j = ja();
        auto text = fmt::format("{} {}   /   {} {}", j ? "選択" : "Selected", withCommas(selected), j ? "全部" : "Total", withCommas(total));

        // 選んだオブジェクトの最初のグループに入っている数
        if (first && first->m_groups && first->m_groupCount > 0) {
            short group = (*first->m_groups)[0];
            if (group > 0) {
                unsigned inGroup = 0;
                for (auto obj : CCArrayExt<GameObject*>(lel->m_objects)) {
                    if (!obj->m_groups) continue;
                    for (int g = 0; g < obj->m_groupCount && g < 10; ++g) {
                        if ((*obj->m_groups)[g] == group) {
                            ++inGroup;
                            break;
                        }
                    }
                }
                text += fmt::format("   /   {} {}: {}", j ? "グループ" : "Group", group, withCommas(inGroup));
            }
        }
        if (text != m_text) {
            m_text = text;
            m_label->setString(text.c_str());
        }
    }
};

} // namespace

class $modify(ECEditorUI, EditorUI) {
    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;
        if (auto c = ObjectCounter::create()) this->addChild(c, 100);
        return true;
    }
};
