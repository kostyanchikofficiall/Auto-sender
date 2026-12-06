// Easter egg: a small half-transparent cat bounces around the main menu (off by default, see the
// "bouncing-cat" setting). Tapping it slides a big picture down from the top; tapping that plays a sound.
#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/binding/FMODAudioEngine.hpp>
#include <Geode/binding/CCMenuItemSpriteExtra.hpp>

#include <cstdlib>

using namespace geode::prelude;

namespace {
    class CatLayer : public CCLayerColor {
    public:
        static CatLayer* create() {
            auto ret = new CatLayer();
            if (ret->init()) {
                ret->autorelease();
                return ret;
            }
            delete ret;
            return nullptr;
        }

    protected:
        bool init() override {
            if (!CCLayerColor::initWithColor({ 0, 0, 0, 200 })) return false;
            auto win = CCDirector::get()->getWinSize();
            this->setTouchEnabled(true);
            this->setKeypadEnabled(true);

            auto picture = CCSprite::create("cat.png"_spr);
            if (!picture) return false;
            // covers the whole screen
            float scale = std::max(win.width / picture->getContentWidth(), win.height / picture->getContentHeight());
            picture->setScale(scale);
            picture->setPosition({ win.width / 2, win.height * 1.5f }); // above the screen
            this->addChild(picture);
            picture->runAction(CCEaseBounceOut::create(CCMoveTo::create(.7f, { win.width / 2, win.height / 2 })));

            auto menu = CCMenu::create();
            menu->setPosition({ 0.f, 0.f });
            auto close = CCMenuItemExt::createSpriteExtra(
                CCSprite::createWithSpriteFrameName("GJ_closeBtn_001.png"), [this](auto) { this->close(); }
            );
            close->setPosition({ 28.f, win.height - 28.f });
            menu->addChild(close);
            this->addChild(menu, 10);
            menu->setTouchPriority(-520);
            return true;
        }

        void registerWithTouchDispatcher() override {
            CCDirector::get()->getTouchDispatcher()->addTargetedDelegate(this, -500, true);
        }

        bool ccTouchBegan(CCTouch*, CCEvent*) override {
            auto path = Mod::get()->getResourcesDir() / "splat.mp3";
            FMODAudioEngine::get()->playEffect(path.string());
            return true; // nothing below the picture can be pressed
        }

        void keyBackClicked() override {
            this->close();
        }

        void close() {
            this->setKeypadEnabled(false);
            this->removeFromParentAndCleanup(true);
        }
    };

    class Bouncer : public CCNode {
    public:
        static Bouncer* create() {
            auto ret = new Bouncer();
            if (ret->init()) {
                ret->autorelease();
                return ret;
            }
            delete ret;
            return nullptr;
        }

    protected:
        CCMenuItemSpriteExtra* m_item = nullptr;
        CCPoint m_speed = { 85.f, 62.f }; // points per second

        bool init() override {
            if (!CCNode::init()) return false;
            auto sprite = CCSprite::create("cat.png"_spr);
            if (!sprite) return false;
            sprite->setScale(60.f / sprite->getContentWidth());
            sprite->setOpacity(128);

            m_item = CCMenuItemExt::createSpriteExtra(sprite, [](auto) {
                if (auto scene = CCDirector::get()->getRunningScene()) {
                    if (auto layer = CatLayer::create()) scene->addChild(layer, 10000);
                }
            });
            auto menu = CCMenu::create();
            menu->setPosition({ 0.f, 0.f });
            menu->addChild(m_item);
            this->addChild(menu);

            auto win = CCDirector::get()->getWinSize();
            m_item->setPosition({ win.width * .3f, win.height * .6f });
            if (std::rand() % 2) m_speed.x = -m_speed.x;
            if (std::rand() % 2) m_speed.y = -m_speed.y;
            this->scheduleUpdate();
            return true;
        }

        void update(float dt) override {
            auto win = CCDirector::get()->getWinSize();
            auto half = m_item->getContentSize() / 2.f;
            auto pos = m_item->getPosition() + m_speed * dt;
            if (pos.x < half.width) { pos.x = half.width; m_speed.x = std::abs(m_speed.x); }
            if (pos.x > win.width - half.width) { pos.x = win.width - half.width; m_speed.x = -std::abs(m_speed.x); }
            if (pos.y < half.height) { pos.y = half.height; m_speed.y = std::abs(m_speed.y); }
            if (pos.y > win.height - half.height) { pos.y = win.height - half.height; m_speed.y = -std::abs(m_speed.y); }
            m_item->setPosition(pos);
        }
    };
}

#include <Geode/modify/MenuLayer.hpp>
class $modify(CatMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        if (Mod::get()->getSettingValue<bool>("bouncing-cat")) {
            if (auto cat = Bouncer::create()) this->addChild(cat, 100);
        }
        return true;
    }
};
