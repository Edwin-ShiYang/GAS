#pragma once

#include <cstddef>

#include "Game/GameHitResponse.hpp"

#include "Engine/AbilitySystem/GameplayTagManager.hpp"
#include "Engine/GameFramework/ActorHandle.hpp"
#include "Engine/Math/Vec3.hpp"

#include <functional>
#include <string>
#include <vector>

class Character;
class Game;
class GameplayEffectDefinition;

using AOESourceResolver = std::function< bool( Character*&, std::string& ) >;

namespace AOEExecution
{
	bool ValidatePayload( float radius, std::vector< GameplayEffectDefinition const* > const& effects, GameplayTag const& cueTag, bool requireCue, std::string& error );
	bool ValidateResources( float radius, std::vector< GameplayEffectDefinition const* > const& effects, GameplayTag const& cueTag, bool requireCue, std::string& error );
	std::vector< ActorHandle > SnapshotTargets( Game& game, Character const& source, Vec3 const& center, float radius );
	bool Execute( Game& game, Vec3 const& center, float radius, std::vector< GameplayEffectDefinition const* > const& effects, GameplayTag const& cueTag, std::vector< ActorHandle > const& targets, AOESourceResolver const& resolveSource, ActorHandle const& effectCauser, std::string& error, KnockbackSettings const& knockback = {} );
}
