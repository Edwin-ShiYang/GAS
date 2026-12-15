#pragma once

#include "Engine/AbilitySystem/GameplayCueNotify_Static.hpp"
#include "Engine/Core/Vertex.hpp"

#include <array>
#include <cstdint>
#include <vector>

class Camera;
class ParticleEffectDefinition;

struct LightningStormStyle
{
    float                referenceRadius{};
    float                leaderSeconds{};
    float                stormSeconds{};
    std::vector< float > startTimes{};
    int                  pathPoints{};
    int                  branchCount{};
    int                  firstBranchPoint{};
    int                  branchStride{};
    int                  fragmentCount{};
    float                landingRadius{};
    float                jitterX{};
    float                jitterY{};
    float                channelHeight{};
    float                channelFloor{};
    float                branchFirstX{};
    float                branchFirstJitter{};
    float                branchSecondX{};
    float                branchSecondJitter{};
    float                branchLateralJitter{};
    float                branchFirstDrop{};
    float                branchSecondDrop{};
    float                fragmentSpeed{};
    float                fragmentSpeedJitter{};
    float                fragmentLift{};
    float                fragmentLiftJitter{};
    float                fragmentLife{};
    float                fragmentLifeJitter{};
    float                glowWidth{};
    float                coreWidth{};
    Rgba8                glowColor{};
    Rgba8                coreColor{};
    float                glowOpacity{};
    float                leaderOpacity{};
    float                firstFlashOpacity{};
    float                branchLeftProbability{};
    float                firstFlashSeconds{};
    float                afterFlashSeconds{};
    float                afterFlashOpacity{};
    float                secondFlashSeconds{};
    float                secondFlashOpacity{};
    float                fadeEndSeconds{};
    float                fadeDuration{};
    float                channelSeconds{};
    float                branchOpacity{};
    float                branchWidth{};
    float                impactSeconds{};
    float                impactFloor{};
    float                flashDecay{};
    float                starSeconds{};
    float                starGrowth{};
    int                  starPoints{};
    float                starPhase{};
    float                starOuterRadius{};
    float                starInnerRadius{};
    Rgba8                starColor{};
    float                starGlowScale{};
    Rgba8                starGlowColor{};
    float                starGlowOpacity{};
    float                fragmentTailSeconds{};
    float                fragmentGravity{};
    int                  darkFragmentPeriod{};
    Rgba8                darkFragmentColor{};
    Rgba8                brightFragmentColor{};
    float                fragmentWidth{};
    float                arcStartSeconds{};
    float                arcEndSeconds{};
    float                arcFadeDuration{};
    int                  arcCount{};
    float                arcStartRadius{};
    float                arcBendRadius{};
    float                arcBendOffset{};
    float                arcEndRadius{};
    Rgba8                arcColor{};
    float                arcOpacity{};
    float                arcWidth{};
    float                materialEmissive{};
    Rgba8                materialTint{};
};

class GameplayCue_LightningAOE : public GameplayCueNotify_Static
{
public:
    GameplayCue_LightningAOE() = default;
    ~GameplayCue_LightningAOE() override = default;

    void OnExecute( Actor* targetActor, GameplayCueParameters const& params ) override;
    void Update( float deltaSeconds );
    void Render( Camera const& camera ) const;
    void Clear();
    bool Play( ParticleEffectDefinition const& definition, Vec3 const& center, float radius, std::string& error );
    bool IsFinished() const { return m_storms.empty(); }
    std::size_t GetActiveCount() const { return m_storms.size(); }

private:
    void DrawMesh( LightningStormStyle const& material ) const;

    struct Strike
    {
        float                                m_startTime = 0.f;
        Vec3                                 m_landingPosition;
        std::vector< Vec3 >                  m_path;
        std::vector< std::array< Vec3, 3 > > m_branches;
        std::vector< Vec3 >                  m_fragmentVelocities;
        std::vector< float >                 m_fragmentLifetimes;
    };

    struct Storm
    {
        double                m_elapsedSeconds = 0.0;
        float                 m_scale          = 1.f;
        LightningStormStyle   m_style;
        std::vector< Strike > m_strikes;
    };

    std::vector< Storm >          m_storms;
    std::uint32_t                 m_randomState = 0x61C88647u;
    mutable std::vector< Vertex > m_glowVertices;
    mutable std::vector< Vertex > m_coreVertices;
    mutable std::vector< Vertex > m_impactVertices;
};
