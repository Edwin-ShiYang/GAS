#pragma once

#include "Game/ParticleEffectDefinition.hpp"

struct DesignerParticleLayerDraft
{
    std::string                          m_name;
    int                                  m_burstCount            = 0;
    float                                m_spawnRate             = 0.f;
    float                                m_emissionDuration      = 0.f;
    FloatRange                           m_sizeRange;
    FloatRange                           m_lifetimeRange;
    FloatRange                           m_spawnRadiusRange;
    FloatRange                           m_radialSpeedRange;
    FloatRange                           m_tangentialSpeedRange;
    FloatRange                           m_verticalSpeedRange;
    FloatRange                           m_spawnOffsetXRange;
    FloatRange                           m_spawnOffsetYRange;
    FloatRange                           m_spawnOffsetZRange;
    FloatRange                           m_yawRange;
    FloatRange                           m_pitchRange;
    FloatRange                           m_rollRange;
    FloatRange                           m_speedRange;
    FloatRange                           m_helixRadiusRange;
    FloatRange                           m_helixAxisRange;
    FloatRange                           m_helixAngularSpeedRange;
    FloatRange                           m_helixAxisSpeedRange;
    ParticleMotionMode                   m_motionMode            = ParticleMotionMode::Directional;
    ParticleRenderMode                   m_renderMode            = ParticleRenderMode::Billboard;
    bool                                 m_looping               = false;
    bool                                 m_useLocalSpace         = false;
    bool                                 m_useLocalTransform     = false;
    float                                m_ribbonWidthStart      = 0.18f;
    float                                m_ribbonWidthEnd        = 0.f;
    float                                m_ribbonPointLifetime   = 0.35f;
    float                                m_ribbonSampleInterval  = 0.02f;
    int                                  m_ribbonMaxPoints       = 32;
    std::vector< ParticleFloatKeyframe > m_sizeKeys;
    std::vector< ParticleFloatKeyframe > m_alphaKeys;
    std::vector< ParticleColorKeyframe > m_colorKeys;
    Rgba8                                m_startColor;
    Rgba8                                m_endColor;
    std::string                          m_texturePath;
    BlendMode                            m_blendMode             = BlendMode::ALPHA;
    float                                m_emissiveIntensity     = 1.f;

    ParticleEmissionMode GetEmissionMode() const;
};

struct DesignerParticlePublicationIssue
{
    ParticleGameplayIssue m_kind = ParticleGameplayIssue::None;
    std::string           m_error;
};

class DesignerParticleDocument
{
public:
    bool                                             Load( std::string const& path, std::string& error );
    bool                                             IsLoaded() const;
    bool                                             HasChanges() const;
    bool                                             IsApplied() const;
    void                                             Discard();
    bool                                             Validate( std::string& error, size_t* issueLayer = nullptr,
                                                               DesignerParticlePublicationIssue* publication = nullptr ) const;
    bool                                             BuildXml( std::string& source, std::string& error ) const;
    bool                                             BuildPreview( ParticleEffectDefinition& definition, std::string& error ) const;
    bool                                             Apply( std::string& error );
    bool                                             Save( std::string& error );

    std::string const&                               GetAssetId() const;
    std::string const&                               GetName() const;
    std::string const&                               GetPath() const;
    std::string const&                               GetBackupPath() const;
    ParticleEffectDefinition const&                  GetSavedDefinition() const;
    std::vector< DesignerParticleLayerDraft >&       GetDraftLayers();
    std::vector< DesignerParticleLayerDraft > const& GetDraftLayers() const;
    std::vector< DesignerParticleLayerDraft > const& GetSavedLayers() const;
    ParticleEffectRecipe&                            GetDraftRecipe();
    ParticleEffectRecipe const&                      GetDraftRecipe() const;
    ParticleEffectRecipe const&                      GetSavedRecipe() const;

private:
    std::string                               m_assetId;
    std::string                               m_path;
    std::string                               m_backupPath;
    ParticleEffectDefinition                  m_savedDefinition;
    std::vector< DesignerParticleLayerDraft > m_draftLayers;
    std::vector< DesignerParticleLayerDraft > m_savedLayers;
    ParticleEffectRecipe                     m_draftRecipe;
};
