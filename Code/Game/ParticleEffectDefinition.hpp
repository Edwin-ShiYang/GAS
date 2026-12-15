#pragma once

#include "Engine/ParticleSystem/ParticleEmitter.hpp"

#include <cstddef>
#include <string>
#include <vector>
#include <variant>

inline constexpr char FROST_AOE_PARTICLE_EFFECT_ID[]           = "77e8fc46-3d6c-4b18-91dd-dc687f6dbe41";
inline constexpr char FIRE_AOE_PARTICLE_EFFECT_ID[]            = "e725a300-6015-4686-b621-feb614eed421";
inline constexpr char POISON_AOE_PARTICLE_EFFECT_ID[]          = "9b863df1-3a8d-41d4-ae0d-0eb1f82b32d6";
inline constexpr char ENEMY_BIRTH_PARTICLE_EFFECT_ID[]         = "686c2c0c-6286-4550-a539-08233772106d";
inline constexpr char HIT_IMPACT_PARTICLE_EFFECT_ID[]          = "811b8db2-6c18-4d6a-8c12-08a8f202572a";
inline constexpr char HEAVY_HIT_IMPACT_PARTICLE_EFFECT_ID[]    = "b37763b5-f3f3-44b8-a8b5-caf2c5f4a6b7";
inline constexpr char CRITICAL_HIT_IMPACT_PARTICLE_EFFECT_ID[] = "31a6a9d1-f661-4d9e-8f58-d3e2f7d4d8ab";
inline constexpr char BURNING_PARTICLE_EFFECT_ID[]             = "b5f421d7-3e8c-44ae-ab31-48379a048c22";
inline constexpr char POISONED_PARTICLE_EFFECT_ID[]            = "0ec8df05-6459-4bd1-8de2-f45a70b86701";
inline constexpr char FROST_PARTICLE_EFFECT_ID[]               = "8eddba38-f9ca-4223-aadc-46f9207bab8a";
inline constexpr char SHOCK_PARTICLE_EFFECT_ID[]               = "802357a4-284d-4540-9bcb-c9837fc58e01";
inline constexpr char WEAPON_FIRE_PARTICLE_EFFECT_ID[]         = "8ce85681-7f85-4dc3-9300-8ab49eedcc86";
inline constexpr char WEAPON_POISON_PARTICLE_EFFECT_ID[]       = "b08815f4-dd30-4254-ab20-9002d9cb57a2";
inline constexpr char WEAPON_FROST_PARTICLE_EFFECT_ID[]        = "6606b09f-e5f9-4e80-9c07-29e10cb7b707";
inline constexpr char WEAPON_LIGHTNING_PARTICLE_EFFECT_ID[]    = "0ac7452b-e8cb-4a2e-a4ac-251d15a69e29";
inline constexpr char WEAPON_WIND_PARTICLE_EFFECT_ID[]         = "9606306b-0ba3-4c44-a855-39f43fed5b7a";
inline constexpr char FIRE_PROJECTILE_PARTICLE_EFFECT_ID[]     = "055b65b2-e075-4b6d-bad3-bba6c7d5d410";
inline constexpr char POISON_PROJECTILE_PARTICLE_EFFECT_ID[]   = "a34d2094-aed4-4b77-958b-477a9a7038f0";
inline constexpr char FROST_PROJECTILE_PARTICLE_EFFECT_ID[]    = "753c3008-6583-4321-a74a-6f3a6b45eb9d";
inline constexpr char LIGHTNING_PROJECTILE_PARTICLE_EFFECT_ID[] = "745fd6ce-d2bd-4b8d-8dae-9c8476198a29";
inline constexpr char WIND_PROJECTILE_PARTICLE_EFFECT_ID[]    = "52e79be1-b789-41c8-b2b1-ecf7c2c127fc";
inline constexpr char WIND_BLADE_PARTICLE_EFFECT_ID[]         = "13bd4d3f-5c7f-4a36-afde-ab0ffd11c691";
inline constexpr char BREATH_PARTICLE_EFFECT_ID[]             = "17f83c12-3335-45b4-a300-dbbe478511aa";
inline constexpr char WIND_DISPLACEMENT_PARTICLE_EFFECT_ID[]  = "86b3aba8-7d04-4649-9409-fbb63c95e1fd";
inline constexpr char WIND_AOE_PARTICLE_EFFECT_ID[]           = "6fb159c9-9244-461d-860f-5cf2c6b119a0";
inline constexpr char LIGHTNING_ARC_PARTICLE_EFFECT_ID[]      = "baae839a-a07f-4dab-9cf8-771f1cb15a35";
inline constexpr char LIGHTNING_AOE_PARTICLE_EFFECT_ID[]      = "6273ab04-d4d7-4d40-a55f-c619ef87f478";
inline constexpr std::size_t PARTICLE_EFFECT_MAX_LAYERS = 64;

using ParticleRecipeValue = std::variant< float, int, bool, FloatRange, Vec3, Rgba8, std::vector<float>, std::string >;

struct ParticleRecipeParameter
{
    std::string         m_name;
    ParticleRecipeValue m_value;
};

struct ParticleEffectRecipe
{
    std::string                          m_kind;
    std::vector<ParticleRecipeParameter> m_parameters;

    ParticleRecipeParameter const* FindParam( std::string const& name ) const;
};

bool        ParseParticleRecipeValue( ParticleRecipeValue const& prototype, std::string const& text, ParticleRecipeValue& out, std::string& error );
char const* GetParticleRecipeTypeName( ParticleRecipeValue const& value );
std::string FormatParticleRecipeValue( ParticleRecipeValue const& value );
bool        EqualParticleRecipeValues( ParticleRecipeValue const& first, ParticleRecipeValue const& second );

struct ParticleEffectAssetInfo
{
    std::string m_id;
    std::string m_name;
    std::string m_path;
};

enum class ParticleEmissionMode
{
    Burst,
    Rate,
    UntilRemoved
};

enum class ParticleGameplayIssue
{
    None,
    Emission,
    Attachment,
    Motion,
    Render
};

struct ParticleEffectLayer
{
    std::string           m_name;
    Vec3                  m_offset = Vec3::ZERO;
    ParticleEmitterConfig m_config;
    int                   m_burstCount = 0;

    ParticleEmissionMode GetEmissionMode() const;
    bool                 Validate( std::string& error ) const;
};

bool ValidateParticleEffectRecipe( ParticleEffectRecipe const& recipe, std::vector<ParticleEffectLayer> const& layers, std::string& error );

class ParticleEffectDefinition
{
public:
    static bool                                   InitializeDefinitions( std::string const& directory, std::string& error, std::string const& requiredId = {} );
    static ParticleEffectDefinition const*        FindById( std::string const& id );
    static std::vector< ParticleEffectAssetInfo > GetAssets();
    static bool                                   ParseXml( std::string const& source, std::string& id, ParticleEffectDefinition& definition, std::string& error );
    static bool                                   ValidateGameplayLayer( std::string const& assetId, ParticleEffectLayer const& layer, std::string& error,
                                                                         ParticleGameplayIssue* issue = nullptr );
    static bool                                   ApplyXml( std::string const& expectedId, std::string const& source, std::string& error );
    static void                                   ClearDefinitions();

    ParticleEffectRecipe const&               GetRecipe() const;
    std::string const&                        GetAssetId() const;
    std::string const&                        GetName() const;
    std::string const&                        GetSourceXml() const;
    std::vector< ParticleEffectLayer > const& GetLayers() const;

private:
    std::string                        m_assetId;
    std::string                        m_name;
    std::vector< ParticleEffectLayer > m_layers;
    std::string                        m_sourceXml;
    ParticleEffectRecipe               m_recipe;
    std::string                        m_path;
};
