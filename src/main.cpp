#include <Geode/Geode.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <algorithm>
#include <cctype>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace geode::prelude;

namespace {
    constexpr char const* kEnabledKey = "enabled";
    constexpr char const* kPercentagesKey = "percentages";

    std::vector<int> parsePercentages(std::string const& raw) {
        std::vector<int> values;
        std::stringstream stream(raw);
        std::string part;
        while (std::getline(stream, part, ',')) {
            try {
                size_t used = 0;
                int value = std::stoi(part, &used);
                bool trailingSpaceOnly = std::all_of(
                    part.begin() + static_cast<std::ptrdiff_t>(used),
                    part.end(),
                    [](unsigned char ch) { return std::isspace(ch); }
                );
                if (used == 0 || !trailingSpaceOnly || value < 1 || value > 100) continue;
                values.push_back(value);
            } catch (...) {}
        }
        std::sort(values.begin(), values.end());
        values.erase(std::unique(values.begin(), values.end()), values.end());
        return values;
    }

    std::string currentPercentages() {
        return Mod::get()->getSavedValue<std::string>(kPercentagesKey, "25,50,75");
    }

    bool isEnabled() {
        return Mod::get()->getSavedValue<bool>(kEnabledKey, true);
    }

    std::string formatPercentages(std::vector<int> const& values) {
        std::string result;
        for (size_t i = 0; i < values.size(); ++i) {
            if (i) result += ", ";
            result += std::to_string(values[i]) + "%";
        }
        return result.empty() ? "No percentages configured" : result;
    }

    class AutoPausePopup : public Popup {
    protected:
        TextInput* m_percentInput = nullptr;
        CCLabelBMFont* m_enabledLabel = nullptr;
        CCLabelBMFont* m_currentListLabel = nullptr;

        bool init() {
            if (!Popup::init(300.f, 205.f)) return false;
            this->setTitle("Auto Pause");

            auto hint = CCLabelBMFont::create("Enter percentages separated by commas", "goldFont.fnt");
            hint->setScale(.42f);
            hint->setPosition({150.f, 151.f});
            m_mainLayer->addChild(hint);

            m_percentInput = TextInput::create(245.f, "25, 50, 75");
            m_percentInput->setCommonFilter(CommonFilter::Any);
            m_percentInput->setString(currentPercentages());
            m_percentInput->setPosition({150.f, 119.f});
            m_mainLayer->addChild(m_percentInput);

            m_currentListLabel = CCLabelBMFont::create("", "bigFont.fnt");
            m_currentListLabel->setScale(.42f);
            m_currentListLabel->setPosition({150.f, 87.f});
            m_mainLayer->addChild(m_currentListLabel);
            this->refreshListLabel();

            auto menu = CCMenu::create();
            menu->setPosition({150.f, 43.f});
            m_mainLayer->addChild(menu);

            auto enabledText = CCLabelBMFont::create(isEnabled() ? "Auto Pause: ON" : "Auto Pause: OFF", "bigFont.fnt");
            enabledText->setScale(.55f);
            auto toggle = CCMenuItemSpriteExtra::create(enabledText, this, menu_selector(AutoPausePopup::onToggle));
            toggle->setPosition({-65.f, 0.f});
            menu->addChild(toggle);
            m_enabledLabel = enabledText;

            auto save = CCMenuItemSpriteExtra::create(
                ButtonSprite::create("Save"), this, menu_selector(AutoPausePopup::onSave)
            );
            save->setPosition({65.f, 0.f});
            menu->addChild(save);
            return true;
        }

        void refreshListLabel() {
            if (!m_currentListLabel) return;
            auto values = parsePercentages(currentPercentages());
            m_currentListLabel->setString(formatPercentages(values).c_str());
        }

        void onToggle(CCObject*) {
            bool next = !isEnabled();
            Mod::get()->setSavedValue<bool>(kEnabledKey, next);
            if (m_enabledLabel) m_enabledLabel->setString(next ? "Auto Pause: ON" : "Auto Pause: OFF");
        }

        void onSave(CCObject*) {
            auto values = parsePercentages(m_percentInput->getString());
            if (values.empty()) {
                FLAlertLayer::create("Auto Pause", "Enter at least one valid percentage from 1 to 100.", "OK")->show();
                return;
            }
            std::string normalized;
            for (size_t i = 0; i < values.size(); ++i) {
                if (i) normalized += ",";
                normalized += std::to_string(values[i]);
            }
            Mod::get()->setSavedValue<std::string>(kPercentagesKey, normalized);
            this->refreshListLabel();
            Notification::create("Percentages saved", NotificationIcon::Success)->show();
        }

    public:
        static AutoPausePopup* create() {
            auto ret = new AutoPausePopup();
            if (ret->init()) {
                ret->autorelease();
                return ret;
            }
            delete ret;
            return nullptr;
        }
    };
}

class $modify(AutoPausePauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        auto mainLayer = this->getChildByID("main-layer");
        if (!mainLayer) return;

        auto menu = mainLayer->getChildByID("left-button-menu");
        if (!menu) return;

        auto label = CCLabelBMFont::create("AUTO PAUSE", "goldFont.fnt");
        label->setScale(.43f);
        auto button = CCMenuItemSpriteExtra::create(
            label, this, menu_selector(AutoPausePauseLayer::onAutoPause)
        );
        if (!button) return;

        button->setID("auto-pause-button"_spr);
        button->setPosition({
            menu->getContentSize().width / 2.f,
            button->getContentSize().height / 2.f
        });
        menu->addChild(button);
        menu->updateLayout();
    }

    void onAutoPause(CCObject*) {
        AutoPausePopup::create()->show();
    }
};

class $modify(AutoPausePlayLayer, PlayLayer) {
    void update(float dt) {
        PlayLayer::update(dt);
        if (!isEnabled() || this->m_playerDied) return;

        static PlayLayer* lastLayer = nullptr;
        static float lastPercent = 0.f;
        static std::set<int> triggered;

        if (lastLayer != this) {
            lastLayer = this;
            lastPercent = 0.f;
            triggered.clear();
        }

        float percent = this->getCurrentPercent();
        if (percent + 0.5f < lastPercent) triggered.clear();
        lastPercent = percent;

        for (int target : parsePercentages(currentPercentages())) {
            if (percent >= static_cast<float>(target) && !triggered.contains(target)) {
                triggered.insert(target);
                this->pauseGame(false);
                break;
            }
        }
    }
};
