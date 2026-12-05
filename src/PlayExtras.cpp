// 細かいパーセント表示と、エディターのスライダー制限なし
#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/SliderTouchLogic.hpp>

using namespace geode::prelude;

// ---------- パーセントを小数点第二位まで表示 ----------
class $modify(APPlayLayer, PlayLayer) {
    void updateProgressbar() {
        PlayLayer::updateProgressbar();
        if (!m_percentageLabel || m_isPlatformer) return;
        if (!Mod::get()->getSettingValue<bool>("accurate-percent")) return;
        float pct = std::clamp(this->getCurrentPercent(), 0.f, 100.f);
        m_percentageLabel->setString(fmt::format("{:.2f}%", pct).c_str());
    }
};

// ---------- エディターのスライダー制限なし ----------
// GD のスライダーは、ドラッグ中につまみの位置を溝の端から端までに押し込めている
// （SliderTouchLogic::ccTouchMoved）。エディターの中では、押し込めずにそのまま動かす。
class $modify(NLSliderTouchLogic, SliderTouchLogic) {
    void ccTouchMoved(CCTouch* touch, CCEvent* event) {
        if (!m_thumb || !LevelEditorLayer::get() || !Mod::get()->getSettingValue<bool>("no-slider-limit")) {
            return SliderTouchLogic::ccTouchMoved(touch, event);
        }

        auto p = this->convertTouchToNodeSpace(touch) - m_position;
        float v = m_rotated ? p.y : p.x;
        m_thumb->setPosition(m_rotated ? CCPoint{0.f, v} : CCPoint{v, 0.f});

        // スナップ（決まった刻み）があるスライダーは、その値に合わせる
        float value = m_thumb->getValue();
        if (value != m_thumb->getRawValue()) m_thumb->setValue(value);

        if (m_activateThumb) m_thumb->activate();
        if (m_slider) m_slider->updateBar();
    }
};
