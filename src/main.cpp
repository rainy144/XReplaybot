#include <Geode/Geode.hpp>
#include <asp/fs/std.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <fstream>
#include <map>

using namespace geode::prelude;

struct Input { int frame; int button; bool p1; bool down; };

namespace bot {
    enum class Mode { Off, Record, Play };
    Mode mode = Mode::Off;
    std::vector<Input> macro;
    size_t next = 0;
    bool injecting = false, noclip = false, cheated = false;
    float speed = 1.f;
    std::string name = "macro";
          std::filesystem::path path() {
        return (Mod::get()->getSaveDir() / (name + ".rbot")).toStdPath();
          }
    bool save() {
        std::ofstream f(path());
        for (auto& i : macro)
            f << i.frame << ' ' << i.button << ' ' << i.p1 << ' ' << i.down << '\n';
        return f.good();
    }
    bool load() {
        std::ifstream f(path());
        if (!f) return false;
        macro.clear();
        Input i;
        while (f >> i.frame >> i.button >> i.p1 >> i.down) macro.push_back(i);
        next = 0;
        return true;
    }
    // called after a restart or checkpoint respawn
    void sync(int frame) {
        if (mode == Mode::Record) {
            std::erase_if(macro, [&](Input const& i) { return i.frame >= frame; });
            std::map<std::pair<int, bool>, bool> held;
            for (auto& i : macro) held[{i.button, i.p1}] = i.down;
            for (auto& [key, down] : held)
                if (down) macro.push_back({frame, key.first, key.second, false});
        }
        next = 0;
        while (next < macro.size() && macro[next].frame < frame) next++;
    }
}

class $modify(GJBaseGameLayer) {
    void handleButton(bool down, int button, bool p1) {
        if (PlayLayer::get()) {
            // ignore real clicks while the bot is playing
            if (bot::mode == bot::Mode::Play && !bot::injecting) return;
            if (bot::mode == bot::Mode::Record)
                bot::macro.push_back({(int)m_gameState.m_currentProgress, button, p1, down});
        }
        GJBaseGameLayer::handleButton(down, button, p1);
    }

    void processQueuedButtons(float dt, bool clearQueue) {
        if (PlayLayer::get() && bot::mode == bot::Mode::Play) {
            int frame = (int)m_gameState.m_currentProgress;
            while (bot::next < bot::macro.size() && bot::macro[bot::next].frame <= frame) {
                auto i = bot::macro[bot::next++];
                bot::injecting = true;
                this->handleButton(i.down, i.button, i.p1);
                bot::injecting = false;
            }
        }
        GJBaseGameLayer::processQueuedButtons(dt, clearQueue);
    }
};

class $modify(PlayLayer) {
    void resetLevel() {
        PlayLayer::resetLevel();
        bot::cheated = bot::noclip || bot::mode == bot::Mode::Play;
        bot::sync((int)m_gameState.m_currentProgress);
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (bot::noclip && object != m_anticheatSpike) return;
        bool old = m_isTestMode;
        if (bot::cheated) m_isTestMode = true;
        PlayLayer::destroyPlayer(player, object);
        m_isTestMode = old;
    }

    void levelComplete() {
        bool old = m_isTestMode;
        if (bot::cheated) m_isTestMode = true;
        PlayLayer::levelComplete();
        m_isTestMode = old;
    }

    void onQuit() {
        bot::mode = bot::Mode::Off;
        PlayLayer::onQuit();
    }
};

class BotPopup : public geode::Popup {
    TextInput* m_name = nullptr;
    CCLabelBMFont* m_status = nullptr;

    bool init() {
        if (!Popup::init(320.f, 240.f)) return false;
        this->setTitle("ReplayBot");

        m_status = CCLabelBMFont::create("", "bigFont.fnt");
        m_status->setScale(.4f);
        m_status->setPosition({160, 195});
        m_mainLayer->addChild(m_status);

        button("Record", {65, 165}, menu_selector(BotPopup::onRecord));
        button("Play", {160, 165}, menu_selector(BotPopup::onPlay));
        button("Stop", {255, 165}, menu_selector(BotPopup::onStop));

        m_name = TextInput::create(200.f, "macro name");
        m_name->setFilter("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-");
        m_name->setString(bot::name);
        m_name->setPosition({160, 125});
        m_mainLayer->addChild(m_name);

        button("Save", {110, 85}, menu_selector(BotPopup::onSave));
        button("Load", {210, 85}, menu_selector(BotPopup::onLoad));
        button("Speed -", {65, 50}, menu_selector(BotPopup::onSlower));
        button("Speed +", {160, 50}, menu_selector(BotPopup::onFaster));

        auto toggle = CCMenuItemToggler::createWithStandardSprites(
            this, menu_selector(BotPopup::onNoclip), .7f);
        toggle->toggle(bot::noclip);
        toggle->setPosition({240, 50});
        m_buttonMenu->addChild(toggle);
        auto label = CCLabelBMFont::create("Noclip", "bigFont.fnt");
        label->setScale(.35f);
        label->setPosition({280, 50});
        m_mainLayer->addChild(label);

        refresh();
        return true;
    }

    void button(char const* text, CCPoint pos, SEL_MenuHandler cb) {
        auto spr = ButtonSprite::create(text);
        spr->setScale(.65f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, cb);
        btn->setPosition(pos);
        m_buttonMenu->addChild(btn);
    }

    void refresh() {
        char const* m = bot::mode == bot::Mode::Record ? "Recording"
                      : bot::mode == bot::Mode::Play ? "Playing" : "Off";
        m_status->setString(
            fmt::format("{} | {} inputs | {:.2f}x", m, bot::macro.size(), bot::speed).c_str());
    }

    void readName() {
        std::string s = m_name->getString();
        if (!s.empty()) bot::name = s;
    }
    void toast(bool ok, char const* good) {
        Notification::create(ok ? good : "Failed",
            ok ? NotificationIcon::Success : NotificationIcon::Error)->show();
    }

    void onRecord(CCObject*) {
        bot::mode = bot::Mode::Record;
        bot::macro.clear();
        toast(true, "Restart the level to record");
        refresh();
    }
    void onPlay(CCObject*) {
        bot::mode = bot::Mode::Play;
        bot::cheated = true;
        toast(true, "Restart the level to play");
        refresh();
    }
    void onStop(CCObject*) { bot::mode = bot::Mode::Off; refresh(); }
    void onSave(CCObject*) { readName(); toast(bot::save(), "Saved"); }
    void onLoad(CCObject*) { readName(); toast(bot::load(), "Loaded"); refresh(); }
    void onSlower(CCObject*) { bot::speed = std::max(.1f, bot::speed - .1f); refresh(); }
    void onFaster(CCObject*) { bot::speed = std::min(3.f, bot::speed + .1f); refresh(); }
    void onNoclip(CCObject*) {
        bot::noclip = !bot::noclip;
        if (bot::noclip) bot::cheated = true;
    }

public:
    static BotPopup* create() {
        auto ret = new BotPopup();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

class $modify(BotPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        auto spr = ButtonSprite::create("Bot");
        spr->setScale(.7f);
        auto btn = CCMenuItemSpriteExtra::create(
            spr, this, menu_selector(BotPauseLayer::onBot));
        auto menu = CCMenu::createWithItem(btn);
        menu->setPosition({40.f, CCDirector::get()->getWinSize().height - 30.f});
        this->addChild(menu, 10);
    }
    void onBot(CCObject*) { BotPopup::create()->show(); }
};

class $modify(CCScheduler) {
    void update(float dt) {
        CCScheduler::update(PlayLayer::get() ? dt * bot::speed : dt);
    }
};
