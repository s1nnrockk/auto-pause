#include <Geode/Geode.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/loader/Dirs.hpp>
#include <Geode/loader/ModMetadata.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/utils/general.hpp>
#include <thread>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include <filesystem>

using namespace geode::prelude;

namespace {
    constexpr char const* kEnabledKey = "enabled";
    constexpr char const* kPercentagesKey = "percentages";

    constexpr char const* kVersionUrl =
        "https://github.com/s1nnrockk/auto-pause/releases/latest/download/version.txt";
    constexpr char const* kPackageUrl =
        "https://github.com/s1nnrockk/auto-pause/releases/latest/download/Auto-Pause.geode";

    std::string trim(std::string value) {
        auto first = value.find_first_not_of(" \\t\\r\\n");
        if (first == std::string::npos) return {};
        auto last = value.find_last_not_of(" \\t\\r\\n");
        return value.substr(first, last - first + 1);
    }

    void removeFile(std::string const& path) {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }

    bool copyFile(std::string const& from, std::string const& to, std::string& error) {
        std::error_code ec;
        if (!std::filesystem::copy_file(from, to, std::filesystem::copy_options::overwrite_existing, ec)) {
            error = ec ? ec.message() : "file was not copied";
            return false;
        }
        return true;
    }

    void showUpdateOffer(std::string version) {
        createQuickPopup(
            "Auto Pause Update",
            fmt::format("A new version <cy>{}</c> is available.\\nWould you like to download and install it now?", version),
            "Later", "Update",
            [version](FLAlertLayer*, bool accepted) {
                if (!accepted) return;

                Notification::create("Downloading Auto Pause...", NotificationIcon::Loading)->show();
                const std::string tempPath = dirs::getTempDir().string() + "/auto-pause-update.geode";

                std::thread([tempPath, version] {
                    auto response = web::WebRequest().timeout(asp::Duration::fromSecs(90)).getSync(kPackageUrl);
                    std::string error;
                    if (!response.ok()) {
                        error = fmt::format("GitHub download failed (HTTP {})", response.code());
                    } else if (auto result = response.into(tempPath); !result) {
                        error = fmt::format("Could not save update: {}", result.unwrapErr());
                    }

                    queueInMainThread([tempPath, version, error] {
                        if (!error.empty()) {
                            FLAlertLayer::create("Auto Pause", error, "OK")->show();
                            return;
                        }

                        auto metadata = ModMetadata::createFromGeodeFile(tempPath);
                        if (metadata.hasErrors()) {
                            removeFile(tempPath);
                            FLAlertLayer::create("Auto Pause", "The downloaded file is not a valid Geode mod.", "OK")->show();
                            return;
                        }

                        auto announcedVersion = VersionInfo::parse(version);
                        if (!announcedVersion || metadata.getID() != Mod::get()->getID() ||
                            metadata.getVersion() != announcedVersion.unwrap()) {
                            removeFile(tempPath);
                            FLAlertLayer::create("Auto Pause", "The downloaded package does not match the announced update.", "OK")->show();
                            return;
                        }

                        auto platformCheck = metadata.checkPlatformSupported();
                        if (!platformCheck) {
                            removeFile(tempPath);
                            FLAlertLayer::create("Auto Pause", platformCheck.unwrapErr(), "OK")->show();
                            return;
                        }

                        auto targetCheck = metadata.checkTargetVersions();
                        if (!targetCheck) {
                            removeFile(tempPath);
                            FLAlertLayer::create("Auto Pause", targetCheck.unwrapErr(), "OK")->show();
                            return;
                        }

                        auto zip = file::Unzip::create(tempPath);
                        std::string binaryName;
#if defined(GEODE_IS_WINDOWS)
                        binaryName = std::string(Mod::get()->getID()) + ".dll";
#elif defined(GEODE_IS_ANDROID64)
                        binaryName = std::string(Mod::get()->getID()) + ".android64.so";
#elif defined(GEODE_IS_ANDROID32)
                        binaryName = std::string(Mod::get()->getID()) + ".android32.so";
#elif defined(GEODE_IS_MACOS)
                        binaryName = std::string(Mod::get()->getID()) + ".dylib";
#endif
                        if (!zip || (!binaryName.empty() && !zip.unwrap().hasEntry(binaryName))) {
                            removeFile(tempPath);
                            FLAlertLayer::create("Auto Pause", "This package does not contain a compatible game binary.", "OK")->show();
                            return;
                        }

                        const std::string packagePath = Mod::get()->getPackagePath().string();
                        const std::string backupPath = packagePath + ".backup";
                        removeFile(backupPath);

                        std::string fileError;
                        if (!copyFile(packagePath, backupPath, fileError)) {
                            removeFile(tempPath);
                            FLAlertLayer::create("Auto Pause", fmt::format("Could not back up the current version: {}", fileError), "OK")->show();
                            return;
                        }

                        std::error_code removeError;
                        if (!std::filesystem::remove(packagePath, removeError) || removeError) {
                            removeFile(tempPath);
                            FLAlertLayer::create("Auto Pause", fmt::format("Could not prepare the update: {}", removeError.message()), "OK")->show();
                            return;
                        }

                        if (!copyFile(tempPath, packagePath, fileError)) {
                            std::string restoreError;
                            copyFile(backupPath, packagePath, restoreError);
                            removeFile(tempPath);
                            FLAlertLayer::create("Auto Pause", fmt::format("Could not install the update: {}", fileError), "OK")->show();
                            return;
                        }

                        removeFile(tempPath);
                        createQuickPopup(
                            "Update Installed",
                            fmt::format("Auto Pause {} is ready. Restart Geometry Dash to finish updating.", version),
                            "Later", "Restart",
                            [](FLAlertLayer*, bool restart) {
                                if (restart) utils::game::restart(true, false);
                            }
                        );
                    });
                }).detach();
            }
        );
    }

    void checkForUpdates() {
        static bool checkedThisSession = false;
        if (checkedThisSession) return;
        checkedThisSession = true;

        std::thread([] {
            auto response = web::WebRequest().timeout(asp::Duration::fromSecs(20)).getSync(kVersionUrl);
            if (!response.ok()) {
                log::info("Auto Pause: update check unavailable (HTTP {})", response.code());
                return;
            }

            auto body = response.string();
            if (!body) return;

            const std::string latestText = trim(body.unwrap());
            auto latest = VersionInfo::parse(latestText);
            if (!latest || latest.unwrap() <= Mod::get()->getVersion()) {
                log::info("Auto Pause: no newer release found");
                return;
            }

            queueInMainThread([latestText] {
                showUpdateOffer(latestText);
            });
        }).detach();
    }

    std::vector<int> parsePercentages(std::string const& raw) {
        std::vector<int> values;
        std::stringstream stream(raw);
        std::string part;
        while (std::getline(stream, part, ',')) {
            try {
                size_t used = 0;
                double value = std::stod(part, &used);
                bool trailingSpaceOnly = std::all_of(
                    part.begin() + static_cast<std::ptrdiff_t>(used),
                    part.end(),
                    [](unsigned char ch) { return std::isspace(ch); }
                );
                // Store hundredths as integers: 55.05% becomes 5505.
                double scaled = value * 100.0;
                int hundredths = static_cast<int>(std::round(scaled));
                if (used == 0 || !trailingSpaceOnly || value < 1.0 || value > 100.0 ||
                    std::abs(scaled - hundredths) > 0.0001) continue;
                values.push_back(hundredths);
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
            int whole = values[i] / 100;
            int fraction = values[i] % 100;
            result += std::to_string(whole);
            if (fraction != 0) {
                result += ".";
                if (fraction < 10) result += "0";
                result += std::to_string(fraction);
                if (fraction % 10 == 0) result.pop_back();
            }
            result += "%";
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

            auto hint = CCLabelBMFont::create("Enter percentages (up to 2 decimals), separated by commas", "goldFont.fnt");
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
                FLAlertLayer::create("Auto Pause", "Enter a percentage from 1 to 100. Decimals like 55.05 are supported (up to 2 decimal places). Separate values with commas.", "OK")->show();
                return;
            }
            std::string normalized;
            for (size_t i = 0; i < values.size(); ++i) {
                if (i) normalized += ",";
                int whole = values[i] / 100;
                int fraction = values[i] % 100;
                normalized += std::to_string(whole);
                if (fraction != 0) {
                    normalized += ".";
                    if (fraction < 10) normalized += "0";
                    normalized += std::to_string(fraction);
                    if (fraction % 10 == 0) normalized.pop_back();
                }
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

class $modify(AutoPauseMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        checkForUpdates();
        return true;
    }
};

class $modify(AutoPausePauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        auto mainLayer = this->getChildByID("main-layer");
        if (!mainLayer) return;

        auto leftMenu = mainLayer->getChildByID("left-button-menu");
        if (!leftMenu) return;

        // A visible Geode button with its own menu keeps the stock pause
        // buttons and their layout unchanged.
        auto buttonSprite = ButtonSprite::create("AUTO PAUSE");
        if (!buttonSprite) return;

        auto button = CCMenuItemSpriteExtra::create(
            buttonSprite, this, menu_selector(AutoPausePauseLayer::onAutoPause)
        );
        if (!button) return;
        button->setID("auto-pause-button"_spr);

        auto buttonMenu = CCMenu::create();
        if (!buttonMenu) return;

        // Keep the control compact and place it at a predictable,
        // fully visible position near the bottom-center of the pause layer.
        buttonSprite->setScale(0.58f);

        buttonMenu->setPosition({
            mainLayer->getContentSize().width / 2.f,
            mainLayer->getContentSize().height * 0.12f
        });
        button->setPosition(CCPointZero);
        buttonMenu->addChild(button);
        mainLayer->addChild(buttonMenu, 100);
    }

    void onAutoPause(CCObject*) {
        AutoPausePopup::create()->show();
    }
};

class $modify(AutoPausePlayLayer, PlayLayer) {
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (!isEnabled() || this->m_playerDied || this->m_isPaused || this->m_hasCompletedLevel) return;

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
            if (percent * 100.f + 0.001f >= static_cast<float>(target) && !triggered.contains(target)) {
                triggered.insert(target);

                // postUpdate runs after the gameplay frame has completed.
                // Pause directly here so the pause state cannot be deferred
                // or lost by the main-thread queue.
                this->pauseGame(false);
                break;
            }
        }
    }
};
