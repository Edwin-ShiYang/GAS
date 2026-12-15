#pragma once

#include "Game/GameHitReaction.hpp"

#include <array>
#include <string>
#include <vector>

#include "Engine/Core/XmlUtils.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"

class AnimationSetDefinition;
class AbilitySystemComponentDefinition;
class AnimationGraphDefinition;
class EquipmentDefinition;
class AbilityAssetLibrary;
class CharacterAssetLibrary;

struct MovementCastBoneWeight
{
	std::string m_bone;
	float       m_weight = 1.f;
};

enum class MovementCastRotationReferenceMode
{
	Moving,
	Always
};

struct MovementCastRotationReference
{
	std::string                           m_sequenceId;
	std::string                           m_referenceSequenceId;
	std::string                           m_rootBone;
	float                                 m_blendSeconds = 0.12f;
	MovementCastRotationReferenceMode     m_mode = MovementCastRotationReferenceMode::Moving;
	std::vector< MovementCastBoneWeight > m_boneWeights;
};

struct MovementCastAnimationSettings
{
	std::string m_locomotionSequenceId;
	std::string m_idleSequenceId;
	std::string m_upperBodyRoot;
	float       m_blendSeconds = 0.10f;
	float       m_blendOutSeconds = 0.15f;
	float       m_referenceSpeed = 0.f;
	std::vector< MovementCastBoneWeight >        m_boneWeights;
	std::vector< MovementCastRotationReference > m_rotationReferences;
};

struct LocomotionAnimationSample
{
	std::string m_sequenceId;
	float       m_phaseOffset = 0.f;
};

struct LocomotionAnimationSettings
{
	std::string                                m_stateId;
	float                                      m_blendSeconds = 0.12f;
	std::array< LocomotionAnimationSample, 4 > m_samples;
};

class CharacterDefinition
{
public:
	CharacterDefinition() = default;
	~CharacterDefinition() = default;

	void                                       LoadFromXmlElement( XmlElement const& element, AbilityAssetLibrary const& assets );
	void                                       LoadWeaponDefsFromXmlElement( XmlElement const* element );

	static void                                InitializeDefinitions( AbilityAssetLibrary const& abilityAssets, CharacterAssetLibrary const& characterAssets );
	static void                                ClearDefinitions();
	static CharacterDefinition const& GetDefinitionById( std::string const& id );
	static std::vector< CharacterDefinition* > s_definitions;

	std::string                                m_id;
	std::string                                m_assetId;
	std::string                                m_sourcePath;
	std::string                                m_skeletalMesh;
	GameplayTag                                m_factionTag;
	HitReactionSettings                        m_hitReaction;
	MovementCastAnimationSettings              m_movementCasting;
	LocomotionAnimationSettings                m_locomotion;

	AbilitySystemComponentDefinition const* m_ascDef = nullptr;
	AnimationSetDefinition* m_animationSetDef = nullptr;
	AnimationGraphDefinition const* m_animationGraphDef = nullptr;
	std::vector< EquipmentDefinition const* >  m_weaponDefs;
	std::string                                m_primaryAbility;
	std::string                                m_primaryAbilityAssetId;

	bool                                       m_isElite = false;
	std::string                                m_eliteDisplayName = "ELITE";
	Rgba8                                      m_eliteColor = Rgba8( 235, 190, 90, 255 );
	float                                      m_eliteRimWidth = 0.55f;
	float                                      m_eliteGlowIntensity = 0.65f;
	float                                      m_eliteHudHeight = 2.f;

	bool                                       m_aiEnabled = false;
	float                                      m_sightRadius = 0.f;
	float                                      m_combatDistance = 0.f;
	float                                      m_resumeDistance = 0.f;
	float                                      m_slowdownDistance = 0.f;
	std::string                                m_attackType;

	float                                      m_runSpeed = 0.f;
	float                                      m_turnSpeed = 0.f;
	float                                      m_attackRange = 0.f;
	float                                      m_physicsRadius = 0.f;
	float                                      m_physicsHeight = 0.f;

	Vec3                                       m_projectileSpawnOffset = Vec3::ZERO;
	Vec3                                       m_breathOriginOffset = Vec3::ZERO;

private:
	void LoadLocomotionFromXmlElement( XmlElement const& element );
	void LoadMovementCastingFromXmlElement( XmlElement const& element );
};
