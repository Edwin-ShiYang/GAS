#include "Game/AbilityPreviewSession.hpp"

#include "Game/Character.hpp"
#include "Game/ConfiguredAbilityAnimation.hpp"
#include "Game/ConfiguredAbilityDefinition.hpp"
#include "Game/EquipmentDefinition.hpp"
#include "Game/Game.hpp"
#include "Game/GameplayAbility_Configured.hpp"
#include "Game/GameplayCue_LightningAOE.hpp"
#include "Game/SkeletalMeshDefinition.hpp"
#include "Game/StaticMeshDefinition.hpp"

#include "Engine/AbilitySystem/GameplayCueManager.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"
#include "Engine/Animation/AnimationGraphDefinition.hpp"
#include "Engine/Animation/AnimationSetDefinition.hpp"
#include "Engine/Animation/Animator.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/Renderer/Camera.hpp"
#include "Engine/Renderer/RendererTexture.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <optional>
#include <set>
#include <string_view>
#include <utility>

struct AbilityPreviewRequest
{
    std::string m_xml;
    std::string m_casterId;
    std::string m_targetId;
    float       m_distance = 1.25f;
};

struct AbilityPreviewDefinitions
{
    std::string                     m_abilityTag;
    ConfiguredAbilityDefinition      m_ability;
    AbilitySystemComponentDefinition m_casterASC;
    AbilitySystemComponentDefinition m_targetASC;
    CharacterDefinition              m_caster;
    CharacterDefinition              m_target;
};

enum class AbilityPreviewCommand
{
    None,
    Play,
    ResetTargets,
    Stop
};

struct AbilityPreviewSession::State
{
    explicit State( GameEditor& editor );
    void                        DestroyWorld();
    bool                        Start( AbilityPreviewRequest const& request, bool activate, std::string& error );
    void                        UpdateStatus();
    void                        UpdateCamera();
    Character*                  Resolve( ActorHandle handle ) const;
    GameplayAbility_Configured* GetAbility() const;

    GameEditor&                                  m_editor;
    std::unique_ptr< AbilityPreviewDefinitions > m_definitions;
    std::unique_ptr< Game >                      m_world;
    ActorHandle                                  m_caster  = ActorHandle::INVALID;
    ActorHandle                                  m_target  = ActorHandle::INVALID;
    std::optional< AbilityPreviewRequest >       m_lastRequest;
    AbilityPreviewRequest                        m_request;
    AbilityPreviewCommand                        m_command = AbilityPreviewCommand::None;
    AbilityPreviewStatus                         m_status;
    Camera                                       m_camera;
    Vec3                                         m_focus;
    Vec3                                         m_targetPosition;
    std::unique_ptr< RenderTexture >             m_output;
    IntVec2                                      m_outputSize;
    bool                                         m_visible = false;
};

//-----------------------------------------------------------------------------------------------
static bool PreviewError( std::string& error, std::string message )
{
    error = std::move( message );
    return false;
}

//-----------------------------------------------------------------------------------------------
static bool ReadPreviewNumber( XmlElement const& element, char const* name, double& value, std::string& error )
{
    char const* text = element.Attribute( name );
    if ( !text )
    {
        return true;
    }
    char const* end    = text + std::string_view( text ).size();
    auto const  result = std::from_chars( text, end, value );
    if ( result.ec != std::errc{} || result.ptr != end || !std::isfinite( value ) || !std::isfinite( static_cast< float >( value ) ) )
    {
        return PreviewError( error, std::string( name ) + " must be a finite number." );
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ReadPreviewBool( XmlElement const& element, char const* name, bool& value, std::string& error )
{
    char const* text = element.Attribute( name );
    if ( !text )
    {
        return true;
    }
    std::string_view const word( text );
    if ( word != "true" && word != "false" && word != "1" && word != "0" )
    {
        return PreviewError( error, std::string( name ) + " must be true, false, 1 or 0." );
    }
    value = word == "true" || word == "1";
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ReadPreviewTags( XmlElement const& root, char const* name, std::vector< GameplayTag >& tags, std::string& error )
{
    XmlElement const* group = root.FirstChildElement( name );
    if ( !group )
    {
        return true;
    }
    if ( group->NextSiblingElement( name ) )
    {
        return PreviewError( error, std::string( "Duplicate tag list: " ) + name );
    }
    for ( XmlElement const* child = group->FirstChildElement(); child; child = child->NextSiblingElement() )
    {
        std::string const text = ParseXmlAttribute( *child, "name", "" );
        GameplayTag const tag  = GameplayTagManager::Get().RequestTag( text );
        if ( std::string_view( child->Name() ) != "Tag" || child->FirstChildElement() || !tag.IsValid() )
        {
            return PreviewError( error, std::string( name ) + " requires registered Tag names: " + text );
        }
        tags.push_back( tag );
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool IsPreviewTagName( std::string_view name, std::string_view prefix )
{
    if ( name.size() <= prefix.size() || name.substr( 0, prefix.size() ) != prefix )
    {
        return false;
    }
    bool emptySegment = true;
    for ( std::size_t index = prefix.size(); index < name.size(); ++index )
    {
        char const character = name[index];
        if ( character == '.' )
        {
            if ( emptySegment )
            {
                return false;
            }
            emptySegment = true;
            continue;
        }
        bool const letter = ( character >= 'A' && character <= 'Z' ) || ( character >= 'a' && character <= 'z' );
        if ( !letter && !( character >= '0' && character <= '9' ) && character != '_' )
        {
            return false;
        }
        emptySegment = false;
    }
    return !emptySegment;
}

//-----------------------------------------------------------------------------------------------
static bool ReadPreviewAbility( std::string const& xml, ConfiguredAbilityDefinition& ability, std::string& tagName, std::string& error )
{
    XmlDocument document;
    if ( xml.find( '\0' ) != std::string::npos || document.Parse( xml.data(), xml.size() ) != tinyxml2::XML_SUCCESS )
    {
        return PreviewError( error, "The preview snapshot contains invalid XML." );
    }
    XmlElement const* root = document.RootElement();
    if ( !root || root->NextSiblingElement() || std::string_view( root->Name() ) != "GameplayAbilityDefinition" ||
         ParseXmlAttribute( *root, "type", "" ) != "Configured" || root->Attribute( "effect" ) )
    {
        return PreviewError( error, "Preview requires one Configured ability with its effects in Actions." );
    }

    GameplayTagManager& tags   = GameplayTagManager::Get();
    tagName                    = ParseXmlAttribute( *root, "tag", "" );
    ability.m_type             = "Configured";
    ability.m_animationTrigger = ParseXmlAttribute( *root, "animationTrigger", "" );
    if ( !IsPreviewTagName( tagName, "Ability." ) )
    {
        return PreviewError( error, "Choose a complete Ability.* tag with letters, digits and underscores in non-empty segments." );
    }
    if ( ability.m_animationTrigger.empty() )
    {
        return PreviewError( error, "Choose an animation trigger for the preview." );
    }

    double duration = 0.0;
    double rate     = 1.0;
    double range    = 0.0;
    double radius   = 0.0;
    if ( !ReadPreviewNumber( *root, "cooldownDuration", duration, error ) ||
         !ReadPreviewNumber( *root, "animationPlaybackRate", rate, error ) ||
         !ReadPreviewNumber( *root, "range", range, error ) || !ReadPreviewNumber( *root, "radius", radius, error ) ||
         !ReadPreviewBool( *root, "useAttackSpeed", ability.m_useAttackSpeed, error ) ||
         !ReadPreviewBool( *root, "canBeCanceled", ability.m_canBeCanceled, error ) ||
         !ReadPreviewBool( *root, "allowMovementWhileCasting", ability.m_allowMovementWhileCasting, error ) )
    {
        return false;
    }
    if ( duration < 0.0 || !ConfiguredAbilityDefinition::IsValidAnimationPlaybackRate( rate ) )
    {
        return PreviewError( error, "Cooldown must be non-negative and animation playback rate must be from 0.1 to 4." );
    }
    ability.m_cooldownDuration      = static_cast< float >( duration );
    ability.m_animationPlaybackRate = static_cast< float >( rate );
    ability.m_range                 = static_cast< float >( range );
    ability.m_radius                = static_cast< float >( radius );

    std::string const cooldown = ParseXmlAttribute( *root, "cooldownTag", "" );
    if ( ( duration > 0.0 && cooldown.empty() ) || ( !cooldown.empty() && !IsPreviewTagName( cooldown, "Cooldown." ) ) )
    {
        return PreviewError( error, "A positive cooldown requires a complete Cooldown.* tag." );
    }
    if ( !ReadPreviewTags( *root, "ActivationBlockedTags", ability.m_activationBlockedTags, error ) ||
         !ReadPreviewTags( *root, "CancelAbilitiesWithTags", ability.m_cancelAbilitiesWithTags, error ) ||
         !ConfiguredAbilityDefinition::ParseActions( *root, ability.m_actions, error ) )
    {
        return false;
    }
    if ( ability.RequiresDyingSource() != ( tagName == "Ability.Death" ) )
    {
        return PreviewError( error, "The character's death transition requires Ability.Death with a dying-source behavior." );
    }
    for ( AbilityActionDefinition const& action : ability.m_actions )
    {
        if ( !action.m_definition->ValidateResources( error ) )
        {
            return false;
        }
    }
    if ( !tags.RequestTag( tagName ).IsValid() )
    {
        tags.RegisterTag( tagName );
    }
    ability.m_tag = tags.RequestTag( tagName );
    if ( !cooldown.empty() )
    {
        if ( !tags.RequestTag( cooldown ).IsValid() )
        {
            tags.RegisterTag( cooldown );
        }
        ability.m_cooldownTag = tags.RequestTag( cooldown );
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool HasPreviewAsset( std::string const& path, char const* extension )
{
    std::error_code error;
    return !path.empty() && ( std::filesystem::is_regular_file( path + extension, error ) ||
                              std::filesystem::is_regular_file( path + ".fbx", error ) );
}

//-----------------------------------------------------------------------------------------------
static bool HasPreviewAxes( std::map< std::string, Axis > const& axes )
{
    return axes.count( "x" ) && axes.count( "y" ) && axes.count( "z" );
}

//-----------------------------------------------------------------------------------------------
static bool PreparePreviewCharacter( std::string const& id, CharacterDefinition& character, AbilitySystemComponentDefinition& asc,
                                     ConfiguredAbilityDefinition const* ability, std::string& error )
{
    CharacterDefinition const* source = nullptr;
    for ( CharacterDefinition const* entry : CharacterDefinition::s_definitions )
    {
        if ( entry && entry->m_id == id )
        {
            source = entry;
            break;
        }
    }
    if ( !source || !source->m_ascDef || !source->m_animationGraphDef || !source->m_animationSetDef )
    {
        return PreviewError( error, "The selected character needs a loaded ability system, animation graph and animation set: " + id );
    }
    auto const& attributes = source->m_ascDef->m_initialAttributeValues;
    auto const  health     = attributes.find( GameAttributes::Health );
    auto const  maxHealth  = attributes.find( GameAttributes::MaxHealth );
    if ( health == attributes.end() || !std::isfinite( health->second ) || health->second <= 0.f ||
         maxHealth == attributes.end() || !std::isfinite( maxHealth->second ) || maxHealth->second <= 0.f )
    {
        return PreviewError( error, "The selected character needs positive Health and MaxHealth: " + id );
    }
    SkeletalMeshDefinition const* mesh = SkeletalMeshDefinition::GetDefinitionById( source->m_skeletalMesh );
    if ( !mesh || !HasPreviewAxes( mesh->m_axes ) || !HasPreviewAsset( mesh->m_filePath, ".skmesh" ) )
    {
        return PreviewError( error, "Missing skeletal mesh for " + id + ": " + source->m_skeletalMesh );
    }
    SkeletalModel const& model = g_engine->m_modelAssets->CreateOrGetSkeletalModel( mesh->m_filePath );
    if ( model.m_nodes.empty() )
    {
        return PreviewError( error, "The selected skeletal mesh has no root node: " + id );
    }
    for ( EquipmentDefinition const* equipment : source->m_weaponDefs )
    {
        if ( !equipment )
        {
            continue;
        }
        auto const found = StaticMeshDefinition::s_definitions.find( equipment->m_staticMeshId );
        if ( found == StaticMeshDefinition::s_definitions.end() || !found->second || !HasPreviewAxes( found->second->m_axes ) ||
             !HasPreviewAsset( found->second->m_filePath, ".mesh" ) || model.m_skeleton.GetJointIndexByName( equipment->m_socketName ) < 0 )
        {
            return PreviewError( error, "Missing equipment mesh or socket for " + id + ": " + equipment->m_id );
        }
    }
    std::set< std::string > clips;
    for ( AnimationSequenceDefinition const& clip : source->m_animationSetDef->m_sequenceDefs )
    {
        if ( !HasPreviewAsset( clip.m_animation, ".anim" ) )
        {
            return PreviewError( error, "Missing animation for " + id + ": " + clip.m_animation );
        }
        clips.insert( clip.m_id );
    }
    bool hasDefault = false;
    for ( AnimationStateDefinition const& state : source->m_animationGraphDef->m_animationStateDefs )
    {
        if ( !clips.count( state.m_id ) )
        {
            return PreviewError( error, "Missing clip for animation state " + state.m_id + " on " + id );
        }
        hasDefault = hasDefault || state.m_isDefaultState;
    }
    if ( !hasDefault )
    {
        return PreviewError( error, "The selected character has no default animation state: " + id );
    }
    if ( ability )
    {
        Animator                animator( &model );
        ConfiguredAnimationPlan plan;
        animator.Initialize( source->m_animationGraphDef, source->m_animationSetDef );
        if ( !ConfiguredAbilityAnimation::BuildPlan( animator, *ability, source->m_movementCasting, plan, error ) )
        {
            return false;
        }
    }
    asc = *source->m_ascDef;
    asc.m_grantedAbilityDefs.clear();
    if ( ability )
    {
        asc.m_grantedAbilityDefs.push_back( { ability } );
    }
    character             = *source;
    character.m_ascDef    = &asc;
    character.m_aiEnabled = false;
    character.m_primaryAbility.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
AbilityPreviewSession::State::State( GameEditor& editor )
    : m_editor( editor )
{
    m_camera.SetCameraToRenderTransform( Mat44::MakeCameraToRenderTransform() );
}

//-----------------------------------------------------------------------------------------------
Character* AbilityPreviewSession::State::Resolve( ActorHandle handle ) const
{
    return m_world ? dynamic_cast< Character* >( m_world->GetActorByHandle( handle ) ) : nullptr;
}

//-----------------------------------------------------------------------------------------------
GameplayAbility_Configured* AbilityPreviewSession::State::GetAbility() const
{
    Character* caster = Resolve( m_caster );
    if ( !caster || !m_definitions )
    {
        return nullptr;
    }
    for ( GameplayAbilitySpec const& spec : caster->m_asc->m_grantedAbilitySpecs )
    {
        if ( spec.m_definition == &m_definitions->m_ability )
        {
            return dynamic_cast< GameplayAbility_Configured* >( spec.m_instance );
        }
    }
    return nullptr;
}

//-----------------------------------------------------------------------------------------------
void AbilityPreviewSession::State::DestroyWorld()
{
    if ( m_world )
    {
        for ( Actor* actor : m_world->m_actors )
        {
            if ( AbilitySystemComponent* asc = actor ? AbilitySystemComponent::GetAbilitySystemComponentFromActor( actor ) : nullptr )
            {
                asc->CancelActiveAbility();
            }
        }
        m_world.reset();
    }
    m_definitions.reset();
    m_caster = ActorHandle::INVALID;
    m_target = ActorHandle::INVALID;
    m_status = {};
}

//-----------------------------------------------------------------------------------------------
bool AbilityPreviewSession::State::Start( AbilityPreviewRequest const& request, bool activate, std::string& error )
{
    if ( !std::isfinite( request.m_distance ) || request.m_distance <= 0.f )
    {
        return PreviewError( error, "Target distance must be a finite positive number." );
    }
    if ( !std::isfinite( request.m_distance * request.m_distance ) )
    {
        return PreviewError( error, "Target distance exceeds the range supported by world geometry." );
    }
    auto definitions = std::make_unique< AbilityPreviewDefinitions >();
    if ( !ReadPreviewAbility( request.m_xml, definitions->m_ability, definitions->m_abilityTag, error ) )
    {
        return false;
    }
    if ( !g_engine || !g_engine->m_modelAssets || !g_engine->m_render || !g_engine->m_render->m_device ||
         !g_engine->m_abilitySystem || !g_engine->m_vfxSystem || !g_engine->m_particleSystem )
    {
        return PreviewError( error, "The runtime model, renderer, ability, VFX and particle systems must be available for preview." );
    }
    GameplayTagManager& tags   = GameplayTagManager::Get();
    GameplayTag const   player = tags.RequestTag( "Faction.Player" );
    GameplayTag const   enemy  = tags.RequestTag( "Faction.Enemy" );
    if ( !player.IsValid() || !enemy.IsValid() || !tags.RequestTag( "Faction.Neutral" ).IsValid() )
    {
        return PreviewError( error, "Preview targeting requires the registered player, enemy and neutral factions." );
    }
    auto const& cues      = GameplayCueManager::Get().m_staticCues;
    auto const  lightning = cues.find( tags.RequestTag( "GameplayCue.VFX.LightningAOE" ) );
    if ( lightning == cues.end() || !dynamic_cast< GameplayCue_LightningAOE* >( lightning->second.get() ) )
    {
        return PreviewError( error, "The preview world requires the registered Lightning AOE cue." );
    }
    if ( !PreparePreviewCharacter( request.m_casterId, definitions->m_caster, definitions->m_casterASC, &definitions->m_ability, error ) ||
         !PreparePreviewCharacter( request.m_targetId, definitions->m_target, definitions->m_targetASC, nullptr, error ) )
    {
        return false;
    }
    bool const enemyCaster             = definitions->m_caster.m_factionTag == enemy;
    definitions->m_caster.m_factionTag = enemyCaster ? enemy : player;
    definitions->m_target.m_factionTag = enemyCaster ? player : enemy;

    DestroyWorld();
    m_definitions = std::move( definitions );
    m_world       = std::make_unique< Game >( m_editor );
    m_world->StartupPreview();
    Character* caster         = m_world->SpawnPreviewCharacter( m_definitions->m_caster, Vec3::ZERO );
    m_world->m_playerCharacer = caster;
    m_targetPosition          = Vec3( request.m_distance, 0.f, 0.f );
    Character* target         = m_world->SpawnPreviewCharacter( m_definitions->m_target, m_targetPosition );
    if ( !caster || !target )
    {
        DestroyWorld();
        return PreviewError( error, "Could not create the preview caster and target." );
    }
    target->m_orientation.m_yawDegrees = 180.f;
    m_caster                           = caster->m_handle;
    m_target                           = target->m_handle;

    ConfiguredAbilityDefinition const& definition = m_definitions->m_ability;
    GameplayAbility_Configured*        ability    = GetAbility();
    if ( !ability )
    {
        DestroyWorld();
        return PreviewError( error, "The caster could not receive the Configured preview ability." );
    }
    for ( AbilityActionDefinition const& action : definition.m_actions )
    {
        if ( !action.m_definition->ValidateSource( *caster, error ) )
        {
            DestroyWorld();
            return false;
        }
    }
    if ( activate )
    {
        ability->SetTargetActor( m_target );
        if ( definition.RequiresDyingSource() )
        {
            for ( GameplayTag const& tag : definition.m_activationBlockedTags )
            {
                if ( caster->m_asc->HasTag( tag ) )
                {
                    DestroyWorld();
                    return PreviewError( error, "An activation blocked tag on the caster prevents its death ability." );
                }
            }
            if ( definition.m_cooldownTag.IsValid() && caster->m_asc->HasTag( definition.m_cooldownTag ) )
            {
                DestroyWorld();
                return PreviewError( error, "A cooldown tag on the caster prevents its death ability." );
            }
            caster->m_asc->SetNumericAttributeBase( GameAttributes::Health, 0.f );
        }
        else if ( !caster->m_asc->TryActivateAbility( definition.m_tag ) )
        {
            error = ability->GetLastError();
            if ( error.empty() )
            {
                error = "The caster's ability system blocked this activation.";
            }
            DestroyWorld();
            return false;
        }
    }
    m_lastRequest         = request;
    m_status.m_hasWorld   = true;
    m_status.m_abilityTag = m_definitions->m_abilityTag;
    UpdateStatus();
    return true;
}

//-----------------------------------------------------------------------------------------------
void AbilityPreviewSession::State::UpdateStatus()
{
    GameplayAbility_Configured* ability = GetAbility();
    m_status.m_casting                  = ability && ability->m_isActive;
    if ( ability && m_status.m_error.empty() )
    {
        m_status.m_error = ability->GetLastError();
    }
    Character const* target = Resolve( m_target );
    m_status.m_targetHealth = target ? target->m_asc->GetNumericAttribute( GameAttributes::Health ) : 0.f;
    m_status.m_targetAlive  = target && !target->IsDead() && m_status.m_targetHealth > 0.f;
    if ( target )
    {
        m_status.m_targetMaxHealth = target->m_asc->GetNumericAttribute( GameAttributes::MaxHealth );
        m_targetPosition           = target->m_position;
    }
    UpdateCamera();
}

//-----------------------------------------------------------------------------------------------
void AbilityPreviewSession::State::UpdateCamera()
{
    Character const*  caster      = Resolve( m_caster );
    Vec3 const        origin      = caster ? caster->m_position : Vec3::ZERO;
    float const       aspect      = m_outputSize.y > 0 ? static_cast< float >( m_outputSize.x ) / m_outputSize.y : 16.f / 9.f;
    float const       separation  = ( m_targetPosition - origin ).GetLength();
    float const       distance    = ( std::max )( 6.f, ( separation + 4.f ) / ( std::min )( 1.f, aspect ) * 1.12f );
    EulerAngles const orientation( 70.f, 28.f, 0.f );
    m_focus = origin + ( m_targetPosition - origin ) * 0.5f + Vec3( 0.f, 0.f, 0.9f );
    m_camera.SetPerspectiveView( aspect, 52.f, 0.1f, ( std::max )( 100.f, distance * 2.f ) );
    m_camera.SetPositionAndOrientation( m_focus - orientation.GetForwardDir_IFwd_JLeft_KUp() * distance, orientation );
}

//-----------------------------------------------------------------------------------------------
AbilityPreviewSession::AbilityPreviewSession( GameEditor& editor )
    : m_state( std::make_unique< State >( editor ) )
{
}

//-----------------------------------------------------------------------------------------------
AbilityPreviewSession::~AbilityPreviewSession()
{
    Stop();
}

//-----------------------------------------------------------------------------------------------
void AbilityPreviewSession::PrepareFrame( bool hasGame )
{
    m_state->m_visible = false;
    if ( hasGame || !m_state->m_world || !g_engine || !g_engine->m_render || !g_engine->m_window )
    {
        return;
    }
    IntVec2 const size = g_engine->m_window->GetClientDimensions();
    if ( size.x > 0 && size.y > 0 && ( !m_state->m_output || size != m_state->m_outputSize ) )
    {
        m_state->m_output     = g_engine->m_render->CreateRenderTexture( size.x, size.y, DXGI_FORMAT_R8G8B8A8_UNORM );
        m_state->m_outputSize = size;
    }
}

//-----------------------------------------------------------------------------------------------
void AbilityPreviewSession::SetVisible( bool visible )
{
    m_state->m_visible = visible;
}

//-----------------------------------------------------------------------------------------------
void AbilityPreviewSession::RequestPlay( std::string const& xml, std::string const& casterId, std::string const& targetId, float targetDistance )
{
    m_state->m_request = { xml, casterId, targetId, targetDistance };
    m_state->m_command = AbilityPreviewCommand::Play;
}

//-----------------------------------------------------------------------------------------------
void AbilityPreviewSession::RequestResetTargets()
{
    m_state->m_command = AbilityPreviewCommand::ResetTargets;
}

//-----------------------------------------------------------------------------------------------
void AbilityPreviewSession::RequestStop()
{
    m_state->m_command = AbilityPreviewCommand::Stop;
}

//-----------------------------------------------------------------------------------------------
void AbilityPreviewSession::Update( bool hasGame )
{
    AbilityPreviewCommand const command = std::exchange( m_state->m_command, AbilityPreviewCommand::None );
    if ( hasGame || !m_state->m_visible || command == AbilityPreviewCommand::Stop )
    {
        Stop();
        return;
    }
    std::string error;
    if ( command == AbilityPreviewCommand::Play )
    {
        m_state->Start( m_state->m_request, true, error );
    }
    else if ( command == AbilityPreviewCommand::ResetTargets && m_state->m_lastRequest )
    {
        m_state->Start( *m_state->m_lastRequest, false, error );
    }
    if ( !error.empty() )
    {
        m_state->m_status.m_error = std::move( error );
    }
    if ( m_state->m_world )
    {
        m_state->m_world->UpdatePreview();
        m_state->UpdateStatus();
    }
}

//-----------------------------------------------------------------------------------------------
void AbilityPreviewSession::Render() const
{
    if ( m_state->m_visible && m_state->m_world && m_state->m_output && g_engine && g_engine->m_window &&
         g_engine->m_window->GetClientDimensions() == m_state->m_outputSize )
    {
        m_state->m_world->RenderAbilityPreview( m_state->m_camera, m_state->m_focus, *m_state->m_output );
    }
}

//-----------------------------------------------------------------------------------------------
void AbilityPreviewSession::Stop()
{
    m_state->m_command = AbilityPreviewCommand::None;
    m_state->m_request = {};
    m_state->m_lastRequest.reset();
    m_state->DestroyWorld();
}

//-----------------------------------------------------------------------------------------------
AbilityPreviewStatus const& AbilityPreviewSession::GetStatus() const
{
    return m_state->m_status;
}

//-----------------------------------------------------------------------------------------------
ID3D11ShaderResourceView* AbilityPreviewSession::GetImage() const
{
    return m_state->m_output && g_engine && g_engine->m_render ? g_engine->m_render->GetShaderResourceView( *m_state->m_output ) : nullptr;
}

//-----------------------------------------------------------------------------------------------
float AbilityPreviewSession::GetImageAspect() const
{
    return m_state->m_outputSize.y > 0 ? static_cast< float >( m_state->m_outputSize.x ) / m_state->m_outputSize.y : 16.f / 9.f;
}

//-----------------------------------------------------------------------------------------------
Character const* AbilityPreviewSession::GetCaster() const
{
    return m_state->Resolve( m_state->m_caster );
}

//-----------------------------------------------------------------------------------------------
std::vector< Actor* > const& AbilityPreviewSession::GetActors() const
{
    static std::vector< Actor* > const empty;
    return m_state->m_world ? m_state->m_world->m_actors : empty;
}
