#include "Game/GameResources.hpp"

//-----------------------------------------------------------------------------------------------
#include "Game/CharacterAssetLibrary.hpp"
#include "Game/CharacterDefinition.hpp"
#include "Game/GameCommon.hpp"
#include "Game/EquipmentDefinition.hpp"
#include "Game/ParticleEffectDefinition.hpp"
#include "Game/ProjectileDefinition.hpp"
#include "Game/SkeletalMeshDefinition.hpp"
#include "Game/SpawnDefinition.hpp"
#include "Game/StaticMeshDefinition.hpp"

//-----------------------------------------------------------------------------------------------
#include "Engine/Animation/AnimationSetDefinition.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/Core/ErrorWarningAssert.hpp"
#include "Engine/Model/ModelAssets.hpp"
#include "Engine/Renderer/Renderer.hpp"

//-----------------------------------------------------------------------------------------------
GameResources::~GameResources()
{
    Shutdown();
    ParticleEffectDefinition::ClearDefinitions();
}

//-----------------------------------------------------------------------------------------------
void GameResources::Startup( AbilityAssetLibrary const& assets )
{
    if ( m_isStarted )
    {
        return;
    }

    m_isStarted = true;
    try
    {
        std::string particleError;
        if ( !ParticleEffectDefinition::InitializeDefinitions( "Data/Assets/Particles", particleError, FROST_AOE_PARTICLE_EFFECT_ID ) )
        {
            DebuggerPrintf( "Particle effect asset refresh failed: %s\n", particleError.c_str() );
        }
        SpawnDefinition::InitializeDefinitions();
        EquipmentDefinition::InitializeDefinitions();
        StaticMeshDefinition::InitializeDefinitions();
        SkeletalMeshDefinition::InitializeDefinitions();
        ProjectileDefinition::InitializeDefinitions();
        std::string characterError;
        std::string const characterDirectory = g_gameConfigBlackboard.GetValue( "characterAssets", CharacterAssetLibrary::DIRECTORY );
        CharacterAssetLibrary characterAssets( characterDirectory );
        GUARANTEE_OR_DIE( characterAssets.Refresh( characterError ), "Failed to load character assets: " + characterError );
        CharacterDefinition::InitializeDefinitions( assets, characterAssets );

        for ( auto const& [name, skeletalMeshDef] : SkeletalMeshDefinition::s_definitions )
        {
            if ( skeletalMeshDef )
            {
                g_engine->m_modelAssets->CreateOrGetSkeletalModel( skeletalMeshDef->m_filePath );
            }
        }

        for ( AnimationSetDefinition const* animationSet : AnimationSetDefinition::s_definitions )
        {
            if ( !animationSet )
            {
                continue;
            }
            for ( AnimationSequenceDefinition const& sequence : animationSet->m_sequenceDefs )
            {
                g_engine->m_modelAssets->CreateOrGetAnimation( sequence.m_animation );
            }
        }

        for ( auto const& [name, staticMeshDef] : StaticMeshDefinition::s_definitions )
        {
            if ( staticMeshDef )
            {
                g_engine->m_modelAssets->CreateOrGetStaticModel( staticMeshDef->m_filePath );
            }
        }

        for ( ProjectileDefinition const* projectileDef : ProjectileDefinition::s_definitions )
        {
            if ( !projectileDef )
            {
                continue;
            }

            if ( projectileDef->m_visualType == ProjectileVisualType::BILLBOARD )
            {
                g_engine->m_render->CreateOrGetTextureFromFile( projectileDef->m_spriteSheetPath.c_str(), true );
            }
            else if ( projectileDef->m_visualType == ProjectileVisualType::MESH )
            {
                StaticMeshDefinition const& staticMeshDef = StaticMeshDefinition::GetDefinitionById( projectileDef->m_staticMeshId );
                g_engine->m_modelAssets->CreateOrGetStaticModel( staticMeshDef.m_filePath );
            }
        }
    }
    catch ( ... )
    {
        Shutdown();
        throw;
    }
}

//-----------------------------------------------------------------------------------------------
void GameResources::Shutdown()
{
    if ( !m_isStarted )
    {
        return;
    }

    CharacterDefinition::ClearDefinitions();
    ProjectileDefinition::ClearDefinitions();
    SkeletalMeshDefinition::ClearDefinitions();
    StaticMeshDefinition::ClearDefinitions();
    EquipmentDefinition::ClearDefinitions();
    SpawnDefinition::ClearDefinitions();
    m_isStarted = false;
}
