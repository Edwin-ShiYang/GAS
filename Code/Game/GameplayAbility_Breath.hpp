#pragma once

#include "Engine/AbilitySystem/GameplayAbility.hpp"
#include "Engine/AbilitySystem/AbilityTypes.hpp"

//-----------------------------------------------------------------------------------------------
class GameplayAbility_Breath : public GameplayAbility
{
public:
    GameplayAbility_Breath()           = default;
    ~GameplayAbility_Breath() override = default;

    bool ActivateAbility() override;
    void EndAbility() override;
    void CancelAbility() override;

private:
    void HandleBreathGameplayEvent( GameplayEventData const& data );

private:
    bool m_isBreathCueActive = false;
};