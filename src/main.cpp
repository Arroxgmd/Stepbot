#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <sstream>
#include <vector>

using namespace geode::prelude;

namespace {
    struct Input {
        int tick;
        int button;
        bool down;
        bool player1;
    };

    enum class Mode { Off, Record, Play };

    Mode mode = Mode::Off;
    Mode pending = Mode::Off; // takes effect on the next restart
    std::vector<Input> macro;
    size_t nextInput = 0;
    bool injecting = false;
    bool resetting = false;

    void notify(char const* text) {
        Notification::create(text, NotificationIcon::Info)->show();
    }

    auto macroPath() {
        int id = PlayLayer::get()->m_level->m_levelID.value();
        return Mod::get()->getSaveDir() / fmt::format("{}.txt", id);
    }

    void saveMacro() {
        std::ostringstream out;
        for (auto const& in : macro) {
            out << in.tick << ' ' << in.button << ' ' << in.down << ' ' << in.player1 << '\n';
        }
        auto result = utils::file::writeString(macroPath(), out.str());
        notify(result.isOk() ? "Macro saved" : "Save failed");
    }

    void loadMacro() {
        auto result = utils::file::readString(macroPath());
        if (result.isErr()) return notify("No saved macro for this level");

        std::istringstream data(result.unwrap());
        macro.clear();
        Input in;
        while (data >> in.tick >> in.button >> in.down >> in.player1) {
            macro.push_back(in);
        }
        notify("Macro loaded");
    }
}

class $modify(BotGameLayer, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool player1) {
        if (PlayLayer::get() && !resetting) {
            // Ignore your own clicks during playback
            if (mode == Mode::Play && !injecting) return;
            if (mode == Mode::Record) {
                macro.push_back({ static_cast<int>(m_gameState.m_currentProgress), button, down, player1 });
            }
        }
        GJBaseGameLayer::handleButton(down, button, player1);
    }

    void processQueuedButtons(float dt, bool clearInputQueue) {
        GJBaseGameLayer::processQueuedButtons(dt, clearInputQueue);

        if (mode != Mode::Play || !PlayLayer::get()) return;

        int tick = static_cast<int>(m_gameState.m_currentProgress);
        while (nextInput < macro.size() && macro[nextInput].tick <= tick) {
            auto const in = macro[nextInput++];
            injecting = true;
            this->handleButton(in.down, in.button, in.player1);
            injecting = false;
        }
    }
};

class $modify(BotPlayLayer, PlayLayer) {
    void resetLevel() {
        resetting = true;
        PlayLayer::resetLevel();
        resetting = false;

        if (pending != Mode::Off) {
            mode = pending;
            pending = Mode::Off;
            if (mode == Mode::Record) macro.clear();
        }

        int tick = static_cast<int>(m_gameState.m_currentProgress);

        // Practice mode: forget everything after the checkpoint
        if (mode == Mode::Record) {
            std::erase_if(macro, [tick](Input const& in) { return in.tick >= tick; });
        }

        nextInput = 0;
        while (nextInput < macro.size() && macro[nextInput].tick < tick) ++nextInput;
    }

    void onQuit() {
        mode = pending = Mode::Off;
        macro.clear();
        nextInput = 0;
        PlayLayer::onQuit();
    }
};

class $modify(BotPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();

        auto menu = CCMenu::create();
        auto size = CCDirector::get()->getWinSize();
        menu->setPosition({ 45.f, size.height / 2 });

        auto add = [&](char const* label, SEL_MenuHandler handler, float y) {
            auto sprite = ButtonSprite::create(label);
            sprite->setScale(0.6f);
            auto item = CCMenuItemSpriteExtra::create(sprite, this, handler);
            item->setPosition({ 0.f, y });
            menu->addChild(item);
        };

        add("Record", menu_selector(BotPauseLayer::onRecord), 60.f);
        add("Play", menu_selector(BotPauseLayer::onPlay), 30.f);
        add("Stop", menu_selector(BotPauseLayer::onStop), 0.f);
        add("Save", menu_selector(BotPauseLayer::onSave), -30.f);
        add("Load", menu_selector(BotPauseLayer::onLoad), -60.f);

        this->addChild(menu, 10);
    }

    void onRecord(CCObject*) {
        mode = Mode::Off;
        pending = Mode::Record;
        notify("Restart from the beginning to record");
    }

    void onPlay(CCObject*) {
        if (macro.empty()) return notify("Nothing to play: record or load first");
        mode = Mode::Off;
        pending = Mode::Play;
        notify("Restart from the beginning to play");
    }

    void onStop(CCObject*) {
        mode = pending = Mode::Off;
        notify("Bot stopped");
    }

    void onSave(CCObject*) { saveMacro(); }
    void onLoad(CCObject*) { loadMacro(); }
};
