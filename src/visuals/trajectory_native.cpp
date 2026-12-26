#include "trajectory_native.hpp"
#include <Geode/Geode.hpp>
#include <Geode/ObjectIDs.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/RingObject.hpp>
#include <unordered_map>

using namespace geode::prelude;

namespace trbot::prediction {
namespace {
using Type = GameObjectType;
using Objects = std::vector<GameObject*>;
constexpr auto jump = PlayerButton::Jump;

struct Clock {
    GJBaseGameLayer* owner = nullptr;
    float delta = 0;
};
thread_local Clock lastStep;

bool safeguardsReady() {
    static const auto required = [] {
        std::vector<geode::Hook*> result;
        const auto hooks = Mod::get()->getHooks();
        for (auto name : {"GJBaseGameLayer::collisionCheckObjects", "GJBaseGameLayer::gameEventTriggered",
                          "GJBaseGameLayer::playerTouchedTrigger", "PlayLayer::destroyPlayer",
                          "LevelEditorLayer::playerTookDamage", "PlayerObject::incrementJumps"}) {
            auto it = std::find_if(hooks.begin(),hooks.end(),[&](auto* hook){ return hook->getDisplayName()==name; });
            if (it == hooks.end()) {
                log::warn("Trajectory disabled because {} is unavailable", name);
                return std::vector<geode::Hook*>{};
            }
            result.push_back(*it);
        }
        return result;
    }();
    return !required.empty() && std::all_of(required.begin(),required.end(),[](auto* hook){ return hook->isEnabled(); });
}

bool ring(Type type) {
    switch (type) {
        case Type::YellowJumpRing: case Type::PinkJumpRing: case Type::RedJumpRing:
        case Type::GravityRing: case Type::GreenRing: case Type::DropRing:
        case Type::DashRing: case Type::GravityDashRing: case Type::SpiderOrb:
        case Type::TeleportOrb:
            return true;
        default: return false;
    }
}

bool interactive(GameObject* obj) {
    switch (obj->m_objectType) {
        case Type::YellowJumpPad: case Type::PinkJumpPad: case Type::RedJumpPad:
        case Type::GravityPad: case Type::SpiderPad:
        case Type::InverseGravityPortal: case Type::NormalGravityPortal: case Type::GravityTogglePortal:
        case Type::RegularSizePortal: case Type::MiniSizePortal:
        case Type::CubePortal: case Type::ShipPortal: case Type::BallPortal:
        case Type::UfoPortal: case Type::WavePortal: case Type::RobotPortal:
        case Type::SpiderPortal: case Type::SwingPortal: case Type::TeleportPortal:
            return true;
        case Type::Modifier:
            switch (obj->m_objectID) {
                case ObjectID::SlowSpeedPortal: case ObjectID::NormalSpeedPortal:
                case ObjectID::FastSpeedPortal: case ObjectID::FasterSpeedPortal:
                case ObjectID::FastestSpeedPortal: case ObjectID::AllowWaveDragModifier:
                case ObjectID::StopJumpBufferModifier: case ObjectID::StopDashModifier:
                case ObjectID::AllowHeadCollisionModifier: case ObjectID::GravityFlipModifier:
                    return true;
                default: return false;
            }
        default: return ring(obj->m_objectType);
    }
}

template<class T>
T* as(GameObject* object) { return geode::cast::typeinfo_cast<T*>(object); }

bool configure(GameObject* obj, GameObject* source) {
    if (!obj || obj->m_objectType != source->m_objectType) return false;
    obj->setStartPos(source->getStartPos());
    obj->setPosition(source->getPosition());
    obj->setRotation(source->getRotation());
    obj->setFlipX(source->m_isFlipX);
    obj->setFlipY(source->m_isFlipY);
    obj->setScaleX(source->getScaleX());
    obj->setScaleY(source->getScaleY());
    obj->m_positionX = source->m_positionX;
    obj->m_positionY = source->m_positionY;
    obj->m_lastPosition = source->m_lastPosition;
    obj->m_objectRadius = source->m_objectRadius;
    obj->m_objectRect = source->getObjectRect();
    obj->m_isObjectRectDirty = false;
    obj->m_isOrientedBoxDirty = true;
    obj->m_isActivated = source->m_isActivated;
    obj->m_isDisabled = source->m_isDisabled;
    obj->m_isDisabled2 = source->m_isDisabled2;
    obj->m_isRingPoweredOn = source->m_isRingPoweredOn;
    obj->m_hasNoEffects = true;
    if (auto* s = as<EnhancedGameObject>(source)) {
        auto* d = as<EnhancedGameObject>(obj);
        if (!d) return false;
        d->m_activated = s->m_activated;
        d->m_activatedByPlayer1 = s->m_activatedByPlayer1;
        d->m_activatedByPlayer2 = s->m_activatedByPlayer2;
        d->m_isMultiActivate = s->m_isMultiActivate;
        d->m_isNoMultiActivate = s->m_isNoMultiActivate;
    }
    if (auto* s = as<EffectGameObject>(source)) {
        auto* d = as<EffectGameObject>(obj);
        if (!d) return false;
        d->m_isReverse = s->m_isReverse;
        d->m_isMultiTriggered = s->m_isMultiTriggered;
        d->m_gravityMod = s->m_gravityMod;
        d->m_gravityValue = s->m_gravityValue;
        d->m_cameraIsFreeMode = s->m_cameraIsFreeMode;
        d->m_cameraDisableGridSnap = s->m_cameraDisableGridSnap;
        d->m_cameraEditCameraSettings = s->m_cameraEditCameraSettings;
        d->m_cameraEasingValue = s->m_cameraEasingValue;
        d->m_cameraPaddingValue = s->m_cameraPaddingValue;
        d->m_speedModType = s->m_speedModType;
        d->m_targetGroupID = s->m_targetGroupID;
        d->m_centerGroupID = s->m_centerGroupID;
        d->m_isTouchTriggered = false;
        d->m_activateGroup = false;
        d->m_canSpawnTriggers = false;
    }
    if (auto* s = as<RingObject>(source)) {
        auto* d = as<RingObject>(obj);
        if (!d) return false;
        d->m_claimTouch = s->m_claimTouch;
        d->m_isSpawnOnly = s->m_isSpawnOnly;
    }
    if (auto* s = as<DashRingObject>(source)) {
        auto* d = as<DashRingObject>(obj);
        if (!d) return false;
        d->m_dashSpeed = s->m_dashSpeed;
        d->m_endBoost = s->m_endBoost;
        d->m_maxDuration = s->m_maxDuration;
        d->m_allowCollide = s->m_allowCollide;
        d->m_stopSlide = s->m_stopSlide;
    }
    if (auto* s = as<TeleportPortalObject>(source)) {
        auto* d = as<TeleportPortalObject>(obj);
        if (!d) return false;
        d->m_isYellowPortal = s->m_isYellowPortal;
        d->m_teleportYOffset = s->m_teleportYOffset;
        d->m_teleportEase = false;
        d->m_staticForceEnabled = s->m_staticForceEnabled;
        d->m_staticForce = s->m_staticForce;
        d->m_redirectForceEnabled = s->m_redirectForceEnabled;
        d->m_redirectForceMod = s->m_redirectForceMod;
        d->m_redirectForceMin = s->m_redirectForceMin;
        d->m_redirectForceMax = s->m_redirectForceMax;
        d->m_saveOffset = s->m_saveOffset;
        d->m_ignoreX = s->m_ignoreX;
        d->m_ignoreY = s->m_ignoreY;
        d->m_gravityMode = s->m_gravityMode;
        d->m_staticForceAdditive = s->m_staticForceAdditive;
        d->m_redirectDash = s->m_redirectDash;
        d->m_teleportPosition = s->m_teleportPosition;
    }
    return true;
}

struct ObjectCopy {
    Ref<TeleportPortalObject> exit;
    Ref<GameObject> object;
    uint64_t generation = 0;
};

struct Workspace {
    Ref<CCLayer> hidden;
    Ref<PlayerObject> actors[2];
    std::unordered_map<int,ObjectCopy> copies;
    uint64_t generation = 0;

    bool prepare(GJBaseGameLayer* layer) {
        if (!hidden) {
            hidden = CCLayer::create();
            if (!hidden) return false;
            hidden->setVisible(false);
        }
        for (int i=0; i<2; ++i) {
            auto& actor = actors[i];
            if (actor) continue;
            actor = PlayerObject::create(1,1,layer,hidden,true);
            if (!actor) return false;
            actor->m_playEffects = false;
            actor->m_isSecondPlayer = i == 1;
            actor->setVisible(false);
            if (!actor->getParent()) hidden->addChild(actor);
        }
        return true;
    }
};

class Branch;
thread_local Branch* current = nullptr;

struct SavedPlayer {
    PlayerObject* source = nullptr;
    Ref<PlayerCheckpoint> state;

    bool capture(PlayerObject* obj) {
        source = obj;
        state = PlayerCheckpoint::create();
        if (!source || !state) return false;
        source->saveToCheckpoint(state);
        return true;
    }
};

class Branch {
    Workspace& room;
    const SavedPlayer* saved;
    int count;
    PlayerBox deaths[2]{};
    bool teleported[2]{};
    bool abort = false;

    ScopedValue<GJGameState> game;
    ScopedValue<PlayerObject*> one, two;
    ScopedValue<bool> died, ended, disableParticles, skipArt;
    ScopedValue<bool> recordInputs, replay, ignoreDamage;
    ScopedValue<std::vector<PlayerButtonCommand>> buttons;
    ScopedValue<uint64_t> seed;
    ScopedValue<int> stepIndex, tickIndex;
    ScopedValue<Objects> solids, hazards;
    ScopedValue<Objects> nearby;
    ScopedValue<int> nearbySize;
    ScopedValue<int> solidCount, solidCursor, hazardCount, hazardCursor;
    ScopedValue<Branch*> scope;

    PlayerObject* actor(int index) const { return room.actors[index]; }

    void mapActivation(GameObject* source, GameObject* obj) {
        auto& table = layer->m_gameState.m_activatedObjectIDs;
        for (int i=0; i<count; ++i) {
            auto* real = saved[i].source;
            auto* clone = actor(i);
            const int key = source->m_uniqueID, copy = obj->m_uniqueID;
            auto it = table.find({key,real->m_uniqueID});
            if (it != table.end()) table[{copy,clone->m_uniqueID}] = it->second;
            if (real->m_usedRings.contains(key)) clone->m_usedRings.insert(copy);
            if (real->m_touchedRings.contains(key)) clone->m_touchedRings.insert(copy);
        }
    }

    bool restore(int i) {
        auto* p = actor(i);
        auto* src = saved[i].source;
        p->stopAllActions();
        if (p->m_actionManager && p->m_actionManager != src->m_actionManager)
            p->m_actionManager->stopAllInternalActions();
        p->m_playEffects = false;
        p->m_isSecondPlayer = i == 1;
        p->m_isDead = false;
        p->m_isOutOfBounds = false;
        p->m_isPlatformer = src->m_isPlatformer;
        p->loadFromCheckpoint(saved[i].state);
        p->setPosition(src->getPosition());
        p->setRotation(src->getRotation());
        p->setVisible(false);
        p->m_playEffects = false;
        p->m_isSecondPlayer = i == 1;
        p->m_totalTime = src->m_totalTime;
        p->m_lastJumpTime = src->m_lastJumpTime;
        p->m_lastLandTime = src->m_lastLandTime;
        p->m_lastFlipTime = src->m_lastFlipTime;
        p->m_holdingButtons = src->m_holdingButtons;
        p->m_jumpBuffered = src->m_jumpBuffered;
        p->m_stateRingJump = src->m_stateRingJump;
        p->m_statePreJump = src->m_statePreJump;
        p->m_stateJumpBuffered = src->m_stateJumpBuffered;
        p->m_wasJumpBuffered = src->m_wasJumpBuffered;
        p->m_wasRobotJump = src->m_wasRobotJump;
        p->m_ringJumpedSincePress = src->m_ringJumpedSincePress;
        p->m_yVelocity = src->m_yVelocity;
        p->m_isOnGround = src->m_isOnGround;
        p->m_touchingGround = src->m_touchingGround;
        p->m_isOnSlope = src->m_isOnSlope;
        p->m_speedMultiplier = src->m_speedMultiplier;
        p->m_yStart = src->m_yStart;
        p->m_gravity = src->m_gravity;
        p->m_gravityMod = src->m_gravityMod;
        p->m_playerSpeed = src->m_playerSpeed;
        p->m_isGoingLeft = src->m_isGoingLeft;
        p->m_isSideways = src->m_isSideways;
        p->m_isUpsideDown = src->m_isUpsideDown;
        p->m_usedRings = src->m_usedRings;
        p->m_touchedRings = src->m_touchedRings;
        p->m_hasEverJumped = src->m_hasEverJumped;
        p->m_hasEverHitRing = src->m_hasEverHitRing;
        p->m_controlsDisabled = src->m_controlsDisabled;
        p->m_inputsLocked = src->m_inputsLocked;
        p->m_enable22Changes = src->m_enable22Changes;
        p->m_enableImpulseFix = src->m_enableImpulseFix;
        p->m_fixRobotJump = src->m_fixRobotJump;
        p->m_canPlaceCheckpoint = false;
        p->m_shouldTryPlacingCheckpoint = false;
        p->m_ignoreDamage = false;
        return p->m_touchingRings && p->m_touchingRings != src->m_touchingRings;
    }

public:
    GJBaseGameLayer* layer;
    Branch(GJBaseGameLayer* owner, Workspace& w, const SavedPlayer* source, int n) :
        room(w), saved(source), count(n),
        game(owner->m_gameState,owner->m_gameState),
        one(owner->m_player1,w.actors[0]), two(owner->m_player2,w.actors[1]),
        died(owner->m_playerDied,false), ended(owner->m_levelEndAnimationStarted,false),
        disableParticles(owner->m_disableCustomParticles,true), skipArt(owner->m_skipArtReload,true),
        recordInputs(owner->m_recordInputs,false), replay(owner->m_useReplay,false),
        ignoreDamage(owner->m_ignoreDamage,false), buttons(owner->m_queuedButtons,{}),
        seed(owner->m_randomSeed,owner->m_randomSeed),
        stepIndex(owner->m_currentStep,owner->m_currentStep), tickIndex(owner->m_tickIndex,owner->m_tickIndex),
        solids(owner->m_solidCollisionObjects,owner->m_solidCollisionObjects),
        hazards(owner->m_hazardCollisionObjects,owner->m_hazardCollisionObjects),
        nearby(owner->m_calcNonEffectObjects,owner->m_calcNonEffectObjects),
        nearbySize(owner->m_calcNonEffectObjectsSize,owner->m_calcNonEffectObjectsSize),
        solidCount(owner->m_solidCollisionObjectsCount,owner->m_solidCollisionObjectsCount),
        solidCursor(owner->m_solidCollisionObjectsIndex,owner->m_solidCollisionObjectsIndex),
        hazardCount(owner->m_hazardCollisionObjectsCount,owner->m_hazardCollisionObjectsCount),
        hazardCursor(owner->m_hazardCollisionObjectsIndex,owner->m_hazardCollisionObjectsIndex),
        scope(current,this), layer(owner) {
        ++room.generation;
        owner->m_gameState.m_gameEventTriggers.clear();
        owner->m_gameState.m_stateObjects.clear();
    }
    Branch(const Branch&) = delete;

    bool initialize() {
        for (int i=0; i<count; ++i) if (!restore(i)) return false;
        for (int i=0; i<count; ++i) {
            auto* p = actor(i);
            auto* src = saved[i].source;
            auto* rings = src->m_touchingRings;
            p->m_touchingRings->removeAllObjects();
            if (rings) for (unsigned j=0; j<rings->count(); ++j) {
                auto* item = static_cast<GameObject*>(rings->objectAtIndex(j));
                if (!item || !ring(item->m_objectType)) continue;
                if (auto* clone = proxy(item)) p->m_touchingRings->addObject(clone);
            }
            if (src->m_isDashing && src->m_dashRing) {
                auto* dash = proxy(src->m_dashRing);
                if (!dash || !(p->m_dashRing = as<DashRingObject>(dash))) return false;
            } else p->m_dashRing = nullptr;
        }
        return true;
    }

    GameObject* proxy(GameObject* source) {
        auto& entry = room.copies[source->m_uniqueID];
        if (entry.generation == room.generation) return entry.object;
        entry.generation = room.generation;
        if (!entry.object || entry.object->m_objectID != source->m_objectID) {
            entry.object = GameObject::createWithKey(source->m_objectID);
            entry.exit = nullptr;
        }
        auto* obj = entry.object.data();
        if (!configure(obj,source)) {
            entry.object = nullptr;
            return nullptr;
        }
        mapActivation(source,obj);
        if (source->m_objectType == Type::TeleportPortal) {
            auto* entrance = as<TeleportPortalObject>(source);
            auto* target = as<TeleportPortalObject>(obj);
            if (entrance && target && !entrance->m_isYellowPortal && entrance->m_orangePortal) {
                if (!target->m_orangePortal) {
                    auto* exit = GameObject::createWithKey(entrance->m_orangePortal->m_objectID);
                    if (exit) entry.exit = as<TeleportPortalObject>(exit);
                    target->m_orangePortal = entry.exit;
                }
                if (!configure(target->m_orangePortal,entrance->m_orangePortal)) {
                    entry.object = nullptr;
                    return nullptr;
                }
            }
        }
        return obj;
    }

    int index(PlayerObject* player) const {
        if (player == actor(0)) return 0;
        return player == actor(1) ? 1 : -1;
    }

    bool hit(PlayerObject* player) {
        const int i = index(player);
        if (i < 0) return false;
        if (!deaths[i].valid()) {
            const auto& box = player->getObjectRect();
            deaths[i] = {box.getMidX(),box.getMidY(),box.size.width,box.size.height,player->getRotation()};
        }
        abort = true;
        return true;
    }
    void truncate() { abort = true; }
    int players() const { return count; }
    PlayerBox death(int i) const { return deaths[i]; }
    bool finished() const { return abort || layer->m_levelEndAnimationStarted; }
    Point position(int i) const {
        const auto xy = actor(i)->getPosition();
        return {xy.x,xy.y,teleported[i]};
    }
    bool held(int i) const {
        const auto& buttons = actor(i)->m_holdingButtons;
        const auto it = buttons.find(static_cast<int>(jump));
        return it != buttons.end() && it->second;
    }
    void button(int i, bool down) {
        if (down) actor(i)->pushButton(jump);
        else actor(i)->releaseButton(jump);
    }
    void beginTick(float delta) {
        auto& state = layer->m_gameState;
        if (state.m_timeModRelated > 0) layer->updateTimeMod(state.m_timeModRelated,true,true);
        ++state.m_commandIndex;
        ++layer->m_currentStep;
        ++layer->m_tickIndex;
        state.m_totalTime += delta/60.;
        state.m_levelTime += delta/60.;
    }
    void step(int i, float delta) {
        auto* p = actor(i);
        const auto prev = p->getPosition();
        p->m_totalTime += delta/60.;
        p->resetTouchedRings(false);
        p->resetCollisionLog(false);
        p->updateInternalActions(delta);
        p->update(delta);
        if (!finished()) layer->checkCollisions(p,delta,false);
        if (!finished() && (p->m_isDead || layer->m_playerDied || p->m_isOutOfBounds)) hit(p);
        if (!finished()) {
            p->m_unkUnused3 = p->getRotation();
            p->updateRotation(delta);
            p->m_shipRotation = p->getPosition();
        }
        const auto pos = p->getPosition();
        teleported[i] = p->m_wasTeleported || std::hypot(pos.x-prev.x,pos.y-prev.y)>30.f;
    }
};
}

bool simulating() { return current != nullptr; }
bool simulating(GJBaseGameLayer* layer) { return current && current->layer == layer; }
bool interceptDeath(PlayerObject* player) { return current && current->hit(player); }

void observeDelta(PlayerObject* player, float delta) {
    auto* owner = player->m_gameLayer;
    if (!current && owner && player == owner->m_player1 && std::isfinite(delta) && delta>0 && delta<=1.f)
        lastStep = {owner,delta};
}

float playerDelta(GJBaseGameLayer* layer) { return layer == lastStep.owner ? lastStep.delta : 0.f; }

struct Simulator::Storage : Workspace {};
Simulator::Simulator() = default;
Simulator::~Simulator() = default;
void Simulator::reset() { data.reset(); }

bool Simulator::run(GJBaseGameLayer* layer, const TrajectoryOptions& opts, float delta, Forecast& paths) {
    const int steps = tickCount(opts.seconds,delta);
    if (!steps || current || !layer || !layer->m_player1 || !layer->m_objects || !safeguardsReady()) return false;
    const int count = layer->m_gameState.m_isDualMode ? 2 : 1;
    if (count == 2 && !layer->m_player2) return false;
    if (!data) data = std::make_unique<Storage>();
    if (!data->prepare(layer)) return false;
    SavedPlayer source[2];
    if (!source[0].capture(layer->m_player1) || (count==2 && !source[1].capture(layer->m_player2))) return false;
    auto run = [&](bool hold, Paths& out) {
        Branch branch(layer,*data,source,count);
        if (!branch.initialize()) return false;
        trace(branch,hold,delta,steps,out);
        return true;
    };
    if (opts.hold && !run(true,paths.hold)) return false;
    if (opts.release && !run(false,paths.release)) return false;
    if (data->copies.size() > 128)
        std::erase_if(data->copies,[&](auto& it) { return it.second.generation+4 < data->generation; });
    return true;
}
}

namespace forecast = trbot::prediction;

class $modify(TRBotForecastCollisions, GJBaseGameLayer) {
    void collisionCheckObjects(PlayerObject* player, std::vector<GameObject*>* objects, int count, float dt) {
        if (!forecast::simulating(this)) return GJBaseGameLayer::collisionCheckObjects(player,objects,count,dt);
        auto& branch = *forecast::current;
        if (!objects || branch.index(player)<0 || count<=0 || branch.finished()) return;
        std::vector<GameObject*> selected;
        const auto size = std::min(size_t(count),objects->size());
        selected.reserve(size);
        for (size_t i=0; i<size; ++i) {
            auto* obj = (*objects)[i];
            if (!obj || obj->m_isNoTouch || obj->m_isGroupDisabled || obj->m_isGroupDisabledTemp) continue;
            switch (obj->m_objectType) {
                case GameObjectType::Solid: case GameObjectType::Hazard:
                case GameObjectType::AnimatedHazard: case GameObjectType::Slope:
                    if (!obj->m_isTrigger) selected.push_back(obj);
                    break;
                case GameObjectType::DualPortal: case GameObjectType::SoloPortal:
                    if (!obj->m_isDisabled && !obj->m_isDisabled2 &&
                        (obj->m_objectType == GameObjectType::DualPortal) != m_gameState.m_isDualMode &&
                        obj->getObjectRect().intersectsRect(player->getObjectRect())) branch.truncate();
                    break;
                default:
                    if (forecast::interactive(obj) || obj->m_objectType == GameObjectType::Breakable) {
                        if (auto* copy = branch.proxy(obj)) selected.push_back(copy);
                    }
                    break;
            }
        }
        if (!selected.empty() && !branch.finished())
            GJBaseGameLayer::collisionCheckObjects(player,&selected,static_cast<int>(selected.size()),dt);
    }

    void playerTouchedTrigger(PlayerObject* p, EffectGameObject* obj) {
        if (!forecast::simulating(this)) GJBaseGameLayer::playerTouchedTrigger(p,obj);
    }
    void gameEventTriggered(GJGameEvent event, int material, int playerID) {
        if (!forecast::simulating(this)) GJBaseGameLayer::gameEventTriggered(event,material,playerID);
    }
    void destroyObject(GameObject* obj) {
        if (!forecast::simulating(this)) GJBaseGameLayer::destroyObject(obj);
    }
    void checkCameraLimitAfterTeleport(PlayerObject* p, float offset) {
        if (!forecast::simulating(this)) GJBaseGameLayer::checkCameraLimitAfterTeleport(p,offset);
    }
    void toggleDualMode(GameObject* obj, bool dual, PlayerObject* p, bool silent) {
        if (forecast::simulating(this)) return forecast::current->truncate();
        GJBaseGameLayer::toggleDualMode(obj,dual,p,silent);
    }
};

class $modify(TRBotForecastPlayer, PlayerObject) {
    void update(float dt) {
        forecast::observeDelta(this,dt);
        PlayerObject::update(dt);
    }
    void incrementJumps() {
        if (!forecast::simulating()) PlayerObject::incrementJumps();
    }
    void playSpiderDashEffect(CCPoint from, CCPoint to) {
        if (!forecast::simulating()) PlayerObject::playSpiderDashEffect(from,to);
    }
    void playBumpEffect(int type, GameObject* obj) {
        if (!forecast::simulating()) PlayerObject::playBumpEffect(type,obj);
    }
    void spawnCircle() {
        if (!forecast::simulating()) PlayerObject::spawnCircle();
    }
};

class $modify(TRBotForecastRing, RingObject) {
    void spawnCircle() {
        if (!forecast::simulating()) RingObject::spawnCircle();
    }
    void triggerActivated(float x) {
        if (!forecast::simulating()) RingObject::triggerActivated(x);
    }
};

class $modify(TRBotForecastView, PlayLayer) {
    void playGravityEffect(bool flip) {
        if (!forecast::simulating(this)) PlayLayer::playGravityEffect(flip);
    }
    void toggleGlitter(bool visible) {
        if (!forecast::simulating(this)) PlayLayer::toggleGlitter(visible);
    }
    void playEndAnimationToPos(CCPoint position) {
        if (forecast::simulating(this)) return forecast::current->truncate();
        PlayLayer::playEndAnimationToPos(position);
    }
};
