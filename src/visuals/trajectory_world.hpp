#pragma once

#include "trajectory_timing.hpp"
#include <Geode/Geode.hpp>
#include <Geode/ObjectIDs.hpp>
#include <numbers>
#include <unordered_map>
#include <unordered_set>

namespace trbot::prediction {
using XY = cocos2d::CCPoint;

inline bool physicalTrigger(int id) {
    switch (id) {
        case ObjectID::MoveTrigger: case ObjectID::RotateTrigger: case ObjectID::FollowTrigger:
        case ObjectID::SpawnTrigger: case ObjectID::ToggleTrigger: case ObjectID::StopTrigger:
        case ObjectID::GravityTrigger: case ObjectID::TimeWarpTrigger: case ObjectID::TouchTrigger:
            return true;
        default: return false;
    }
}

template<class Visit>
void groupIDs(GameObject* obj, Visit visit) {
    if (!obj->m_groups) return;
    for (int i=0; i<std::min<int>(obj->m_groupCount,obj->m_groups->size()); ++i) {
        auto id = (*obj->m_groups)[i];
        if (id>0) visit(id);
    }
}

struct LevelIndex {
    using Entry = std::pair<float,EffectGameObject*>;
    std::vector<Entry> automatic, touch;
    std::vector<std::pair<float,GameObject*>> interactive;
    std::unordered_map<int,std::vector<EffectGameObject*>> spawned;
    std::unordered_map<int,std::vector<GameObject*>> colliders;
    std::unordered_map<int,GameObject*> centers;
    std::unordered_map<int,std::unordered_set<int>> triggerIDs;
    std::unordered_set<int> requiredCenters;
    bool affectsPhysics(int group) const { return colliders.contains(group) || requiredCenters.contains(group); }
    cocos2d::CCArray* objects = nullptr;
    unsigned count = 0;

    template<class Collider,class Special>
    void prepare(GJBaseGameLayer* layer, Collider collider, Special special) {
        auto* list = layer->m_objects;
        if (list == objects && list->count() == count) return;
        *this = {};
        objects = list;
        count = list->count();
        for (unsigned i=0; i<count; ++i) {
            auto* obj = static_cast<GameObject*>(list->objectAtIndex(i));
            if (!obj) continue;
            bool canHit = collider(obj);
            if (canHit && special(obj)) interactive.emplace_back(obj->getPositionX(),obj);
            groupIDs(obj,[&](int id){
                centers.try_emplace(id,obj);
                if (canHit) colliders[id].push_back(obj);
            });
            if (!physicalTrigger(obj->m_objectID)) continue;
            auto* trigger = geode::cast::typeinfo_cast<EffectGameObject*>(obj);
            if (!trigger) continue;
            groupIDs(trigger,[&](int id){triggerIDs[id].insert(trigger->m_uniqueID);});
            if (trigger->m_centerGroupID>0) requiredCenters.insert(trigger->m_centerGroupID);
            if (trigger->m_useMoveTarget) requiredCenters.insert(trigger->m_targetGroupID);
            if (trigger->m_isSpawnTriggered)
                groupIDs(trigger,[&](int id){spawned[id].push_back(trigger);});
            else if (trigger->m_isTouchTriggered)
                touch.emplace_back(trigger->getPositionX(),trigger);
            else automatic.emplace_back(trigger->getPositionX(),trigger);
        }
        for (auto& command : layer->m_effectManager->m_unkVector560)
            if (command.m_centerGroupID>0) requiredCenters.insert(command.m_centerGroupID);
        std::stable_sort(interactive.begin(),interactive.end(),[](auto& a,auto& b){return a.first<b.first;});
        for (auto* events : {&automatic,&touch})
            std::stable_sort(events->begin(),events->end(),[](auto& a,auto& b){return a.first<b.first;});
        for (auto& [id,events] : spawned)
            std::stable_sort(events.begin(),events.end(),[](auto* a,auto* b){return a->m_spawnOrder < b->m_spawnOrder;});
    }
};

struct FuturePose {
    XY position, last;
    float angle;
    explicit FuturePose(GameObject* obj) : position(obj->getPosition()), last(position), angle(obj->getRotation()) {}
};

class FutureWorld {
    struct Spawn { int group; EffectGameObject* trigger; };
    const LevelIndex& level;
    GJBaseGameLayer* layer;
    GJEffectManager* effects;
    std::vector<GroupCommandObject2> commands;
    SpawnQueue<Spawn> pending;
    std::unordered_set<int> fired, toggled;
    std::unordered_set<GameObject*> touching, nextTouching;
    std::unordered_map<GameObject*,FuturePose> poses;
    std::unordered_set<GameObject*> extraSet;
    std::vector<GameObject*> extras;
    void include(GameObject* obj) {
        if (extraSet.insert(obj).second) extras.push_back(obj);
    }
    XY previous;
    bool valid = true;

    GameObject* anchor(int group) const {
        auto found = level.centers.find(group);
        return found==level.centers.end() ? nullptr : found->second;
    }
    XY position(GameObject* obj) const {
        auto it = poses.find(obj);
        return it==poses.end() ? obj->getPosition() : it->second.position;
    }
    template<class Apply>
    void transform(int group, Apply apply) {
        auto* pivot = anchor(group);
        auto it = level.colliders.find(group);
        if (it!=level.colliders.end()) for (auto* obj : it->second) {
            apply(poses.try_emplace(obj,obj).first->second);
            include(obj);
            if (obj==pivot) pivot = nullptr;
        }
        if (pivot) apply(poses.try_emplace(pivot,pivot).first->second);
    }
    void translate(int group, XY offset) {
        if (offset.x==0 && offset.y==0) return;
        transform(group,[&](FuturePose& p){p.position += offset;});
    }
    void command(EffectGameObject* obj) {
        const int group = obj->m_targetGroupID;
        const int center = obj->m_centerGroupID;
        if (!level.affectsPhysics(group)) return;
        auto& motion = commands.emplace_back();
        motion.m_targetGroupID = group;
        motion.m_centerGroupID = center;
        motion.m_triggerUniqueID = obj->m_uniqueID;
        motion.m_controlID = obj->m_controlID;
        double duration = std::max(0.f,obj->m_duration);
        int ease = static_cast<int>(obj->m_easingType);
        if (obj->m_objectID==ObjectID::MoveTrigger) {
            XY delta = obj->m_moveOffset;
            if (obj->m_useMoveTarget && anchor(group) && anchor(center)) {
                delta = position(anchor(center))-position(anchor(group));
                if (obj->m_moveTargetMode==MoveTargetType::XOnly) delta.y = 0;
                if (obj->m_moveTargetMode==MoveTargetType::YOnly) delta.x = 0;
            }
            motion.runMoveCommand(delta,duration,ease,obj->m_easingRate,obj->m_lockToPlayerX,
                obj->m_lockToPlayerY,obj->m_lockToCameraX,obj->m_lockToCameraY,obj->m_moveModX,obj->m_moveModY);
        } else if (obj->m_objectID==ObjectID::RotateTrigger) {
            motion.runRotateCommand(obj->m_rotationDegrees,duration,ease,obj->m_easingRate,obj->m_lockObjectRotation,0);
        } else {
            motion.runFollowCommand(obj->m_followXMod,obj->m_followYMod,duration);
        }
    }

    void advanceMotion(float dt, XY playerMove) {
        for (auto& [obj,p] : poses) p.last = p.position;
        for (auto& action : commands) {
            if (action.m_finished || action.m_disabled || action.m_commandType>1) continue;
            action.resetDelta(false);
            action.step(dt);
            if (action.m_commandType==0) {
                XY move{float(action.m_deltaX),float(action.m_deltaY)};
                if (action.m_lockToPlayerX) move.x = float(playerMove.x*action.m_moveModX);
                if (action.m_lockToPlayerY) move.y = float(playerMove.y*action.m_moveModY);
                translate(action.m_targetGroupID,move);
            } else {
                float angle = float(action.m_currentRotateOrTransformDelta);
                if (!angle) continue;
                auto* pivot = anchor(action.m_centerGroupID);
                const XY center = pivot ? position(pivot) : XY{};
                const float rad = -angle*std::numbers::pi_v<float>/180.f;
                const float c = std::cos(rad), s = std::sin(rad);
                transform(action.m_targetGroupID,[&](FuturePose& p){
                    if (pivot) {
                        auto d = p.position-center;
                        p.position = center+XY{d.x*c-d.y*s,d.x*s+d.y*c};
                    }
                    if (!action.m_lockObjectRotation) p.angle += angle;
                });
            }
        }
        for (auto& action : commands) {
            if (action.m_finished || action.m_disabled || action.m_commandType!=2) continue;
            action.step(dt);
            auto it = poses.find(anchor(action.m_centerGroupID));
            if (it==poses.end()) continue;
            const auto delta = it->second.position-it->second.last;
            translate(action.m_targetGroupID,{float(delta.x*action.m_followXMod),float(delta.y*action.m_followYMod)});
        }
        for (auto& [obj,p] : poses) {
            if (!std::isfinite(p.position.x) || !std::isfinite(p.position.y) || !std::isfinite(p.angle)) valid = false;
        }
    }

    void fire(EffectGameObject* obj, int playerID = 1) {
        if (!obj || !enabled(obj) || obj->m_isDisabled || obj->m_isDisabled2) return;
        if (!obj->m_isMultiTriggered && (obj->m_activated || !fired.insert(obj->m_uniqueID).second)) return;
        const int group = obj->m_targetGroupID;
        switch (obj->m_objectID) {
            case ObjectID::MoveTrigger: case ObjectID::RotateTrigger: case ObjectID::FollowTrigger:
                command(obj);
                break;
            case ObjectID::ToggleTrigger:
                toggle(group,obj->m_activateGroup);
                break;
            case ObjectID::SpawnTrigger:
                schedule(group,obj->m_spawnTriggerDelay);
                break;
            case ObjectID::StopTrigger: {
                auto set = level.triggerIDs.find(group);
                for (auto& action : commands)
                    if (obj->m_targetControlID ? action.m_controlID==group :
                        set!=level.triggerIDs.end() && set->second.contains(action.m_triggerUniqueID))
                        action.m_disabled = true;
                break;
            }
            case ObjectID::TouchTrigger:
                effects->runTouchTriggerCommand(group,obj->m_touchHoldMode,obj->m_touchToggleMode,
                    obj->m_touchPlayerMode,obj->m_isDualMode,{},obj->m_uniqueID,obj->m_controlID);
                break;
            case ObjectID::GravityTrigger:
                if (std::isfinite(obj->m_gravityValue)) layer->triggerGravityChange(obj,playerID);
                break;
            case ObjectID::TimeWarpTrigger:
                if (obj->m_timeWarpTimeMod>0) layer->m_gameState.m_timeWarp = obj->m_timeWarpTimeMod;
                break;
        }
    }

    void touch(PlayerObject* p) {
        auto rect = p->getObjectRect();
        crossed(level.touch,rect.getMinX()-64,rect.getMaxX()+64,[&](auto* obj){
            if (!rect.intersectsRect(obj->getObjectRect())) return;
            if (nextTouching.insert(obj).second && !touching.contains(obj)) fire(obj,p->m_isSecondPlayer ? 2 : 1);
        });
    }

public:
    FutureWorld(const LevelIndex& index, GJBaseGameLayer* owner, GJEffectManager* manager) :
        level(index), layer(owner), effects(manager), previous(owner->m_player1->getPosition()) {
        auto* src = owner->m_effectManager;
        effects->m_unkVector438 = src->m_unkVector438;
        effects->m_unkMap460 = src->m_unkMap460;
        effects->m_unkMap498 = src->m_unkMap498;
        effects->m_unkVector1e0 = src->m_unkVector1e0;
        effects->m_spawnTriggerActions.clear();
        effects->m_triggerEffectDelegate = layer;
        for (auto& cmd : src->m_unkVector560)
            if (!cmd.m_finished && !cmd.m_disabled && cmd.m_keyframes.empty() &&
                cmd.m_commandType>=0 && cmd.m_commandType<=2 &&
                level.affectsPhysics(cmd.m_targetGroupID))
                commands.push_back(cmd);
        for (auto& item : src->m_spawnTriggerActions) {
            if (item.m_finished || item.m_disabled) continue;
            const auto time = item.m_duration-item.m_deltaTime;
            if (item.m_gameObject) {
                if (physicalTrigger(item.m_gameObject->m_objectID))
                    valid &= pending.schedule({0,geode::cast::typeinfo_cast<EffectGameObject*>(item.m_gameObject)},time);
            } else schedule(item.m_targetGroupID,time);
        }
    }

    void schedule(int id, double delay) {
        if (level.spawned.contains(id)) valid &= pending.schedule({id,nullptr},delay);
    }
    void toggle(int group, bool active) {
        if (group<=0 || group>=int(effects->m_unkVector438.size())) return;
        effects->toggleGroup(group,active);
        toggled.insert(group);
        if (active) {
            auto it = level.colliders.find(group);
            if (it!=level.colliders.end()) for (auto* obj : it->second) include(obj);
        }
    }
    void button(int index, bool down) {
        for (auto& input : effects->m_unkVector1e0) {
            if (input.m_disabled || (!input.m_holdMode && !down)) continue;
            if (input.m_touchTriggerControl==TouchTriggerControl::Player1 && index==1) continue;
            if (input.m_touchTriggerControl==TouchTriggerControl::Player2 && index==0) continue;
            if (index && input.m_touchTriggerControl==TouchTriggerControl::Both && !input.m_dualMode) continue;
            int group = input.m_targetGroupID;
            if (group<=0 || group>=int(effects->m_unkVector438.size())) continue;
            bool next = input.m_holdMode ? down : !effects->isGroupEnabled(group);
            if (input.m_touchTriggerType==TouchTriggerType::ToggleOff) next = !down;
            else if (input.m_touchTriggerType==TouchTriggerType::ToggleOn) next = down;
            toggle(group,next);
        }
    }
    bool enabled(GameObject* obj) const {
        if (toggled.empty()) return !obj->m_isGroupDisabled && !obj->m_isGroupDisabledTemp;
        bool changed = false, on = true;
        groupIDs(obj,[&](int id){
            changed |= toggled.contains(id);
            if (id<int(effects->m_unkVector438.size()) && !effects->isGroupEnabled(id)) on = false;
        });
        return changed ? on : !obj->m_isGroupDisabled && !obj->m_isGroupDisabledTemp;
    }
    bool extra(GameObject* obj) const { return extraSet.contains(obj); }
    bool hasExtras() const { return !extras.empty() || !level.interactive.empty(); }
    const FuturePose* pose(GameObject* obj) const {
        auto it = poses.find(obj);
        return it==poses.end() ? nullptr : &it->second;
    }
    template<class Add>
    void nearby(PlayerObject* player, Add add) const {
        auto pos = player->getPosition();
        crossed(level.interactive,pos.x-96,pos.x+96,[&](auto* obj){
            if (extraSet.contains(obj)) return;
            auto d = obj->getPosition()-pos;
            if (std::abs(d.y)<=96+obj->m_height && std::abs(d.x)<=96+obj->m_width) add(obj);
        });
        for (auto* obj : extras) {
            auto d = position(obj)-pos;
            if (std::abs(d.x)>96+obj->m_width || std::abs(d.y)>96+obj->m_height) continue;
            add(obj);
        }
    }
    bool step(float seconds, bool teleported) {
        auto deliver = [&](Spawn item){
            if (item.trigger) fire(item.trigger);
            else if (auto it=level.spawned.find(item.group); it!=level.spawned.end())
                for (auto* obj : it->second) fire(obj);
        };
        valid &= pending.advance(seconds,deliver);
        const auto now = layer->m_player1->getPosition();
        if (!teleported) crossed(level.automatic,previous.x,now.x,[&](auto* obj){fire(obj);});
        if (!level.touch.empty()) {
            nextTouching.clear();
            touch(layer->m_player1);
            if (layer->m_gameState.m_isDualMode) touch(layer->m_player2);
            touching.swap(nextTouching);
        }
        valid &= pending.advance(0,deliver);
        if (valid && !commands.empty()) advanceMotion(seconds,teleported ? XY{} : now-previous);
        previous = now;
        return valid;
    }
};
}
