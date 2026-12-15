#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "Game/DesignerParticlePanel.hpp"
#include "Game/DesignerParticleDocument.hpp"
#include "Game/DesignerParticleGraphPanel.hpp"
#include "Game/DesignerUI.hpp"
#include "Game/ParticlePreviewSession.hpp"

#include "ThirdParty/imGUI/imgui.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <locale>
#include <limits>
#include <sstream>
#include <utility>

#ifdef OPAQUE
#undef OPAQUE
#endif

enum ParticleNumberField
{
    BurstCount,
    MinimumSize,
    MaximumSize,
    MinimumLifetime,
    MaximumLifetime,
    EmissiveIntensity,
    MinimumSpawnRadius,
    MaximumSpawnRadius,
    MinimumRadialSpeed,
    MaximumRadialSpeed,
    MinimumTangentialSpeed,
    MaximumTangentialSpeed,
    MinimumVerticalSpeed,
    MaximumVerticalSpeed,
    SpawnRate,
    EmissionDuration,
    MinimumYaw,
    MaximumYaw,
    MinimumPitch,
    MaximumPitch,
    MinimumRoll,
    MaximumRoll,
    MinimumSpeed,
    MaximumSpeed,
    MinimumSpawnOffsetX,
    MaximumSpawnOffsetX,
    MinimumSpawnOffsetY,
    MaximumSpawnOffsetY,
    MinimumSpawnOffsetZ,
    MaximumSpawnOffsetZ,
    MinimumHelixRadius,
    MaximumHelixRadius,
    MinimumHelixAxis,
    MaximumHelixAxis,
    MinimumHelixAngularSpeed,
    MaximumHelixAngularSpeed,
    MinimumHelixAxisSpeed,
    MaximumHelixAxisSpeed,
    RibbonWidthStart,
    RibbonWidthEnd,
    RibbonPointLifetime,
    RibbonSampleInterval,
    RibbonMaxPoints,
    NumberFieldCount
};

static char const* const s_numberLabels[ NumberFieldCount ] =
{
    "Burst count", "Minimum size (m)", "Maximum size (m)", "Minimum lifetime (s)", "Maximum lifetime (s)", "Emissive",
    "Minimum spawn radius (m)", "Maximum spawn radius (m)", "Minimum radial speed (m/s)", "Maximum radial speed (m/s)",
    "Minimum tangential speed (m/s)", "Maximum tangential speed (m/s)", "Minimum vertical speed (m/s)", "Maximum vertical speed (m/s)",
    "Spawn rate (/s)", "Duration (s)",
    "Minimum yaw (deg)", "Maximum yaw (deg)",
    "Minimum pitch (deg)", "Maximum pitch (deg)",
    "Minimum roll (deg)", "Maximum roll (deg)",
    "Minimum speed (m/s)", "Maximum speed (m/s)",
    "Minimum spawn offset X (m)", "Maximum spawn offset X (m)",
    "Minimum spawn offset Y (m)", "Maximum spawn offset Y (m)",
    "Minimum spawn offset Z (m)", "Maximum spawn offset Z (m)",
    "Minimum helix radius (m)", "Maximum helix radius (m)",
    "Minimum axis distance (m)", "Maximum axis distance (m)",
    "Minimum angular speed (deg/s)", "Maximum angular speed (deg/s)",
    "Minimum axis speed (m/s)", "Maximum axis speed (m/s)",
    "Start width (m)", "End width (m)", "Point lifetime (s)", "Sample interval (s)", "Maximum points"
};

struct ParticleMotionRangeField
{
    ParticleNumberField                      m_minimum;
    ParticleNumberField                      m_maximum;
    FloatRange DesignerParticleLayerDraft::* m_range;
    char const*                              m_label;
    ParticleMotionMode                       m_mode;
};

static constexpr ParticleMotionRangeField s_motionRanges[] =
{
    { MinimumSpawnRadius,       MaximumSpawnRadius,       &DesignerParticleLayerDraft::m_spawnRadiusRange,       "Spawn radius (m)",          ParticleMotionMode::Radial },
    { MinimumRadialSpeed,       MaximumRadialSpeed,       &DesignerParticleLayerDraft::m_radialSpeedRange,       "Radial speed (m/s)",        ParticleMotionMode::Radial },
    { MinimumTangentialSpeed,   MaximumTangentialSpeed,   &DesignerParticleLayerDraft::m_tangentialSpeedRange,   "Tangential speed (m/s)",    ParticleMotionMode::Radial },
    { MinimumVerticalSpeed,     MaximumVerticalSpeed,     &DesignerParticleLayerDraft::m_verticalSpeedRange,     "Vertical speed (m/s)",      ParticleMotionMode::Radial },
    { MinimumYaw,               MaximumYaw,               &DesignerParticleLayerDraft::m_yawRange,               "Yaw (deg)",                 ParticleMotionMode::Directional },
    { MinimumPitch,             MaximumPitch,             &DesignerParticleLayerDraft::m_pitchRange,             "Pitch (deg)",               ParticleMotionMode::Directional },
    { MinimumRoll,              MaximumRoll,              &DesignerParticleLayerDraft::m_rollRange,              "Roll (deg)",                ParticleMotionMode::Directional },
    { MinimumSpeed,             MaximumSpeed,             &DesignerParticleLayerDraft::m_speedRange,             "Speed (m/s)",               ParticleMotionMode::Directional },
    { MinimumSpawnOffsetX,      MaximumSpawnOffsetX,      &DesignerParticleLayerDraft::m_spawnOffsetXRange,      "Spawn offset X (m)",        ParticleMotionMode::Directional },
    { MinimumSpawnOffsetY,      MaximumSpawnOffsetY,      &DesignerParticleLayerDraft::m_spawnOffsetYRange,      "Spawn offset Y (m)",        ParticleMotionMode::Directional },
    { MinimumSpawnOffsetZ,      MaximumSpawnOffsetZ,      &DesignerParticleLayerDraft::m_spawnOffsetZRange,      "Spawn offset Z (m)",        ParticleMotionMode::Directional },
    { MinimumHelixRadius,       MaximumHelixRadius,       &DesignerParticleLayerDraft::m_helixRadiusRange,       "Helix radius (m)",          ParticleMotionMode::Helix },
    { MinimumHelixAxis,         MaximumHelixAxis,         &DesignerParticleLayerDraft::m_helixAxisRange,         "Axis distance (m)",         ParticleMotionMode::Helix },
    { MinimumHelixAngularSpeed, MaximumHelixAngularSpeed, &DesignerParticleLayerDraft::m_helixAngularSpeedRange, "Angular speed (deg/s)",     ParticleMotionMode::Helix },
    { MinimumHelixAxisSpeed,    MaximumHelixAxisSpeed,    &DesignerParticleLayerDraft::m_helixAxisSpeedRange,    "Axis speed (m/s)",          ParticleMotionMode::Helix },
};

struct ParticleRibbonFloatField
{
    ParticleNumberField                 m_field;
    float DesignerParticleLayerDraft::* m_value;
};

static constexpr ParticleRibbonFloatField s_ribbonFloats[] =
{
    { RibbonWidthStart,      &DesignerParticleLayerDraft::m_ribbonWidthStart },
    { RibbonWidthEnd,        &DesignerParticleLayerDraft::m_ribbonWidthEnd },
    { RibbonPointLifetime,   &DesignerParticleLayerDraft::m_ribbonPointLifetime },
    { RibbonSampleInterval,  &DesignerParticleLayerDraft::m_ribbonSampleInterval },
};

struct ParticleNumberInput
{
    bool                m_editing = false;
    std::vector< char > m_text;
    std::string         m_error;
};

struct ParticleLayerInputs : std::array< ParticleNumberInput, NumberFieldCount >
{
    int   m_lastBurstCount = 0;
    float m_lastRate       = 0.f;
    float m_lastDuration   = 0.f;
};

struct ParticleCurveKeyInputs
{
    ParticleNumberInput m_time;
    ParticleNumberInput m_value;
};

struct ParticleLayerCurveInputs
{
    std::vector< ParticleCurveKeyInputs > m_size;
    std::vector< ParticleCurveKeyInputs > m_alpha;
};

//-----------------------------------------------------------------------------------------------
static std::string ParticleNumberText( float value )
{
    char buffer[ 64 ];
    auto const result = std::to_chars( buffer, buffer + sizeof( buffer ), value );
    return std::string( buffer, result.ptr );
}

//-----------------------------------------------------------------------------------------------
static int ResizeParticleNumberText( ImGuiInputTextCallbackData* data )
{
    auto& buffer = *static_cast< std::vector< char >* >( data->UserData );
    buffer.resize( static_cast< size_t >( data->BufSize ) );
    data->Buf = buffer.data();
    return 0;
}

//-----------------------------------------------------------------------------------------------
static void BeginParticleField( char const* label )
{
    ImGui::PushID( label );
    ImGuiStyle const& style = ImGui::GetStyle();
    float const available   = ImGui::GetContentRegionAvail().x;
    float const start       = ImGui::GetCursorPosX();
    float const labelWidth  = std::max( ImGui::CalcTextSize( "Maximum lifetime (s)" ).x, ImGui::CalcTextSize( label ).x ) + style.ItemSpacing.x;
    float const resetWidth  = ImGui::CalcTextSize( "Reset" ).x + 2.f * style.FramePadding.x + style.ItemSpacing.x;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted( label );
    if ( available >= labelWidth + resetWidth + ImGui::GetFontSize() * 7.f )
    {
        ImGui::SameLine( start + labelWidth );
    }
    ImGui::SetNextItemWidth( std::clamp( ImGui::GetContentRegionAvail().x - resetWidth, 1.f, 240.f ) );
}

//-----------------------------------------------------------------------------------------------
static bool DrawParticleReset( bool changed )
{
    ImGui::SameLine();
    ImGui::BeginDisabled( !changed );
    bool const reset = ImGui::Button( "Reset" );
    ImGui::EndDisabled();
    return reset;
}

//-----------------------------------------------------------------------------------------------
static bool DrawParticleNumberText( ParticleNumberInput& input, std::string const& initial )
{
    if ( input.m_text.empty() )
    {
        input.m_text.assign( initial.begin(), initial.end() );
        input.m_text.push_back( '\0' );
    }
    ImGui::PushItemFlag( ImGuiItemFlags_LiveEditOnInputText, true );
    bool const changed = ImGui::InputText( "##Value", input.m_text.data(), input.m_text.size(),
        ImGuiInputTextFlags_CallbackResize, ResizeParticleNumberText, &input.m_text );
    input.m_editing = ImGui::IsItemActive();
    ImGui::PopItemFlag();
    return changed;
}

//-----------------------------------------------------------------------------------------------
static void EndParticleNumber( ParticleNumberInput const& input )
{
    if ( !input.m_error.empty() )
    {
        DesignerUI::WrappedText( DesignerUI::Tone::Error, input.m_error.c_str() );
    }
    ImGui::PopID();
}

//-----------------------------------------------------------------------------------------------
static bool KeepParticleInputVisible( ParticleNumberInput const& input )
{
    return input.m_editing || !input.m_error.empty();
}

//-----------------------------------------------------------------------------------------------
static bool DrawParticleCount( ParticleNumberField field, ParticleNumberInput& input, int& value, int saved, bool* resetPressed = nullptr )
{
    if ( resetPressed )
    {
        *resetPressed = false;
    }
    BeginParticleField( s_numberLabels[ field ] );
    bool changed = DrawParticleNumberText( input, std::to_string( value ) );
    if ( changed )
    {
        int candidate = 0;
        std::istringstream reader( input.m_text.data() );
        reader.imbue( std::locale::classic() );
        if ( reader >> candidate && ( reader >> std::ws ).eof() && candidate > 0 &&
             ( field != RibbonMaxPoints || ( candidate >= 2 && candidate <= 256 ) ) )
        {
            input.m_error.clear();
            value = candidate;
        }
        else
        {
            input.m_error = field == RibbonMaxPoints ? "Enter a whole number from 2 to 256." : "Enter a positive whole number.";
        }
    }
    if ( DrawParticleReset( value != saved || !input.m_error.empty() ) )
    {
        if ( resetPressed )
        {
            *resetPressed = true;
        }
        input   = {};
        value   = saved;
        changed = true;
    }
    EndParticleNumber( input );
    return changed;
}

//-----------------------------------------------------------------------------------------------
static bool EditParticleFloat( ParticleNumberField field, ParticleNumberInput& input, float& value )
{
    bool const nonnegative = field == EmissiveIntensity || field == MinimumSpawnRadius || field == MaximumSpawnRadius ||
        field == MinimumHelixRadius || field == MaximumHelixRadius || field == RibbonWidthStart || field == RibbonWidthEnd;
    bool const positive    = field == SpawnRate || field == EmissionDuration || field == RibbonPointLifetime || field == RibbonSampleInterval;
    bool const changed = DrawParticleNumberText( input, ParticleNumberText( value ) );
    if ( changed )
    {
        float candidate = 0.f;
        std::istringstream reader( input.m_text.data() );
        reader.imbue( std::locale::classic() );
        if ( reader >> candidate && ( reader >> std::ws ).eof() && std::isfinite( candidate ) &&
             ( !nonnegative || candidate >= 0.f ) && ( !positive || candidate > 0.f ) )
        {
            value = candidate;
            input.m_error.clear();
        }
        else
        {
            input.m_error = positive ? "Enter a finite, positive number." :
                ( nonnegative ? "Enter a finite, nonnegative number." : "Enter a finite number." );
        }
    }
    return changed;
}

//-----------------------------------------------------------------------------------------------
static bool DrawParticleFloat( ParticleNumberField field, ParticleLayerInputs& inputs, float& value, float saved, bool* resetPressed = nullptr )
{
    if ( resetPressed )
    {
        *resetPressed = false;
    }
    ParticleNumberInput& input = inputs[ field ];
    BeginParticleField( s_numberLabels[ field ] );
    bool changed = EditParticleFloat( field, input, value );
    if ( DrawParticleReset( value != saved || !input.m_error.empty() ) )
    {
        if ( resetPressed )
        {
            *resetPressed = true;
        }
        input   = {};
        value   = saved;
        changed = true;
    }
    EndParticleNumber( input );
    return changed;
}

//-----------------------------------------------------------------------------------------------
static bool DrawParticleRange( char const* label, ParticleNumberField minimumField, ParticleNumberField maximumField,
    ParticleLayerInputs& inputs, FloatRange& value, FloatRange const& saved )
{
    ImGui::PushID( label );
    ImGuiStyle const& style = ImGui::GetStyle();
    float const start      = ImGui::GetCursorPosX();
    float const available  = ImGui::GetContentRegionAvail().x;
    float const labelWidth = std::max( ImGui::CalcTextSize( "Tangential speed (m/s)" ).x, ImGui::CalcTextSize( label ).x ) + style.ItemSpacing.x;
    float const resetWidth = ImGui::CalcTextSize( "Reset" ).x + 2.f * style.FramePadding.x;
    float const prefixes   = ImGui::CalcTextSize( "Min" ).x + ImGui::CalcTextSize( "Max" ).x;
    float const spacing    = 4.f * style.ItemSpacing.x;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted( label );
    if ( available >= labelWidth + resetWidth + prefixes + spacing + ImGui::GetFontSize() * 11.f )
    {
        ImGui::SameLine( start + labelWidth );
    }
    float const inputWidth = std::clamp( ( ImGui::GetContentRegionAvail().x - resetWidth - prefixes - spacing ) * 0.5f, 1.f, 110.f );
    ParticleNumberInput& minimum = inputs[ minimumField ];
    ParticleNumberInput& maximum = inputs[ maximumField ];

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted( "Min" );
    ImGui::SameLine();
    ImGui::PushID( "Min" );
    ImGui::SetNextItemWidth( inputWidth );
    bool changed = EditParticleFloat( minimumField, minimum, value.m_min );
    ImGui::PopID();
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted( "Max" );
    ImGui::SameLine();
    ImGui::PushID( "Max" );
    ImGui::SetNextItemWidth( inputWidth );
    changed |= EditParticleFloat( maximumField, maximum, value.m_max );
    ImGui::PopID();
    if ( DrawParticleReset( value != saved || !minimum.m_error.empty() || !maximum.m_error.empty() ) )
    {
        value   = saved;
        minimum = {};
        maximum = {};
        changed = true;
    }
    if ( !minimum.m_error.empty() )
    {
        DesignerUI::WrappedText( DesignerUI::Tone::Error, ( "Min: " + minimum.m_error ).c_str() );
    }
    if ( !maximum.m_error.empty() )
    {
        DesignerUI::WrappedText( DesignerUI::Tone::Error, ( "Max: " + maximum.m_error ).c_str() );
    }
    ImGui::PopID();
    return changed;
}

//-----------------------------------------------------------------------------------------------
static bool HasParticleRangeChanges( FloatRange const& value, FloatRange const& saved, ParticleLayerInputs const& inputs,
    ParticleNumberField minimumField, ParticleNumberField maximumField )
{
    return value != saved || !inputs[ minimumField ].m_error.empty() || !inputs[ maximumField ].m_error.empty();
}

//-----------------------------------------------------------------------------------------------
static void ClearParticleEmissionInputs( ParticleLayerInputs& inputs )
{
    inputs[ BurstCount ]       = {};
    inputs[ SpawnRate ]        = {};
    inputs[ EmissionDuration ] = {};
}

//-----------------------------------------------------------------------------------------------
static void ResetParticleEmission( DesignerParticleLayerDraft& draft, DesignerParticleLayerDraft const& saved, ParticleLayerInputs& inputs )
{
    draft.m_looping          = saved.m_looping;
    inputs.m_lastBurstCount  = saved.m_burstCount;
    inputs.m_lastRate        = saved.m_spawnRate;
    inputs.m_lastDuration    = saved.m_emissionDuration;
    draft.m_burstCount       = saved.m_burstCount;
    draft.m_spawnRate        = saved.m_spawnRate;
    draft.m_emissionDuration = saved.m_emissionDuration;
    ClearParticleEmissionInputs( inputs );
}

//-----------------------------------------------------------------------------------------------
static void SetParticleEmissionMode( DesignerParticleLayerDraft& draft, DesignerParticleLayerDraft const& saved,
    ParticleLayerInputs& inputs, ParticleEmissionMode mode )
{
    if ( draft.m_burstCount > 0 )         inputs.m_lastBurstCount = draft.m_burstCount;
    if ( draft.m_spawnRate > 0.f )        inputs.m_lastRate       = draft.m_spawnRate;
    if ( draft.m_emissionDuration > 0.f ) inputs.m_lastDuration   = draft.m_emissionDuration;

    int const burstCount = inputs.m_lastBurstCount > 0 ? inputs.m_lastBurstCount : std::max( saved.m_burstCount, 1 );
    float const rate     = inputs.m_lastRate > 0.f ? inputs.m_lastRate : ( saved.m_spawnRate > 0.f ? saved.m_spawnRate : 12.f );
    float const duration = inputs.m_lastDuration > 0.f ? inputs.m_lastDuration : ( saved.m_emissionDuration > 0.f ? saved.m_emissionDuration : 1.f );
    draft.m_looping          = mode == ParticleEmissionMode::UntilRemoved;
    draft.m_burstCount       = mode == ParticleEmissionMode::Burst ? burstCount : 0;
    draft.m_spawnRate        = mode == ParticleEmissionMode::Burst ? 0.f : rate;
    draft.m_emissionDuration = mode == ParticleEmissionMode::Rate ? duration : 0.f;
}

//-----------------------------------------------------------------------------------------------
static std::string ParticleLifetimePercentText( float fraction )
{
    if ( !std::isfinite( fraction ) || fraction < 0.f || fraction > 1.f )
    {
        return "Invalid";
    }
    if ( fraction == 0.f )
    {
        return "0";
    }
    char buffer[ 64 ];
    auto const result = std::to_chars( buffer, buffer + sizeof( buffer ), fraction, std::chars_format::fixed );
    std::string percent( buffer, result.ptr );
    size_t const point = percent.find( '.' );
    if ( point == std::string::npos )
    {
        percent += "00";
    }
    else
    {
        percent.erase( point, 1 );
        size_t const shiftedPoint = point + 2;
        if ( percent.size() <= shiftedPoint )
        {
            percent.append( shiftedPoint - percent.size(), '0' );
        }
        else
        {
            percent.insert( shiftedPoint, 1, '.' );
        }
    }
    size_t firstDigit = percent.find_first_not_of( '0' );
    if ( percent[ firstDigit ] == '.' )
    {
        --firstDigit;
    }
    percent.erase( 0, firstDigit );
    return percent;
}

//-----------------------------------------------------------------------------------------------
static bool EditParticleCurveNumber( ParticleNumberInput& input, float& value, bool timeField, bool alphaCurve )
{
    std::string const initial = timeField ? ParticleLifetimePercentText( value ) : ParticleNumberText( value );
    bool const changed = DrawParticleNumberText( input, initial );
    if ( !changed )
    {
        return false;
    }
    double candidate = 0.0;
    std::istringstream reader( input.m_text.data() );
    reader.imbue( std::locale::classic() );
    double const maximum = timeField ? 100.0 : ( alphaCurve ? 1.0 : static_cast< double >( ( std::numeric_limits< float >::max )() ) );
    if ( reader >> candidate && ( reader >> std::ws ).eof() && std::isfinite( candidate ) && candidate >= 0.0 && candidate <= maximum )
    {
        double const normalized = timeField ? candidate / 100.0 : candidate;
        float const stored = static_cast< float >( normalized );
        if ( normalized == 0.0 || stored > 0.f )
        {
            value = stored;
            input.m_error.clear();
            return true;
        }
    }
    input.m_error = timeField ? "Enter a representable time from 0 to 100%." :
        ( alphaCurve ? "Enter a finite value from 0 to 1." : "Enter a finite, nonnegative size multiplier." );
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ParticleCurveHasInputErrors( std::vector< ParticleCurveKeyInputs > const& inputs )
{
    for ( ParticleCurveKeyInputs const& key : inputs )
    {
        if ( !key.m_time.m_error.empty() || !key.m_value.m_error.empty() )
        {
            return true;
        }
    }
    return false;
}

//-----------------------------------------------------------------------------------------------
static int CountParticleCurveInputErrors( std::vector< ParticleCurveKeyInputs > const& inputs )
{
    int count = 0;
    for ( ParticleCurveKeyInputs const& key : inputs )
    {
        if ( !key.m_time.m_error.empty() )
        {
            ++count;
        }
        if ( !key.m_value.m_error.empty() )
        {
            ++count;
        }
    }
    return count;
}

//-----------------------------------------------------------------------------------------------
static bool ParticleCurveHasChanges( std::vector< ParticleFloatKeyframe > const& keys,
    std::vector< ParticleFloatKeyframe > const& saved, std::vector< ParticleCurveKeyInputs > const& inputs )
{
    if ( keys.size() != saved.size() || ParticleCurveHasInputErrors( inputs ) )
    {
        return true;
    }
    for ( size_t index = 0; index < keys.size(); ++index )
    {
        if ( keys[ index ].m_time != saved[ index ].m_time || keys[ index ].m_value != saved[ index ].m_value )
        {
            return true;
        }
    }
    return false;
}

//-----------------------------------------------------------------------------------------------
static bool ParticleCurveCanPlot( std::vector< ParticleFloatKeyframe > const& keys, bool alphaCurve )
{
    float previous = -1.f;
    for ( ParticleFloatKeyframe const& key : keys )
    {
        if ( !std::isfinite( key.m_time ) || key.m_time < 0.f || key.m_time > 1.f || key.m_time <= previous ||
             !std::isfinite( key.m_value ) || key.m_value < 0.f || ( alphaCurve && key.m_value > 1.f ) )
        {
            return false;
        }
        previous = key.m_time;
    }
    return !keys.empty() && keys.size() <= 64;
}

//-----------------------------------------------------------------------------------------------
static void DrawParticleCurvePreview( ImVec2 const& position, ImVec2 const& size,
    std::vector< ParticleFloatKeyframe > const& keys, bool alphaCurve, bool inputErrors )
{
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    ImVec2 const maximum( position.x + size.x, position.y + size.y );
    drawList->PushClipRect( position, maximum, true );
    drawList->AddRectFilled( position, maximum, IM_COL32( 24, 24, 37, 255 ), 4.f );
    drawList->AddRect( position, maximum, IM_COL32( 69, 71, 90, 255 ), 4.f );
    if ( inputErrors || !ParticleCurveCanPlot( keys, alphaCurve ) )
    {
        drawList->AddText( ImVec2( position.x + 10.f, position.y + 10.f ), IM_COL32( 243, 139, 168, 255 ), "Invalid curve" );
        drawList->PopClipRect();
        return;
    }
    double upperValue = 1.0;
    if ( !alphaCurve )
    {
        for ( ParticleFloatKeyframe const& key : keys )
        {
            upperValue = std::max( upperValue, static_cast< double >( key.m_value ) * 1.1 );
        }
    }
    ImVec2 const origin( position.x + 48.f, maximum.y - 23.f );
    float const width  = std::max( 1.f, size.x - 62.f );
    float const height = std::max( 1.f, size.y - 37.f );
    for ( int grid = 0; grid <= 4; ++grid )
    {
        float const fraction = static_cast< float >( grid ) * 0.25f;
        float const x = origin.x + width * fraction;
        float const y = origin.y - height * fraction;
        drawList->AddLine( ImVec2( x, origin.y ), ImVec2( x, origin.y - height ), IM_COL32( 49, 50, 68, 255 ) );
        drawList->AddLine( ImVec2( origin.x, y ), ImVec2( origin.x + width, y ), IM_COL32( 49, 50, 68, 255 ) );
    }
    char axisMaximum[ 32 ];
    std::snprintf( axisMaximum, sizeof( axisMaximum ), "%.3g", upperValue );
    ImU32 const textColor = IM_COL32( 166, 173, 200, 255 );
    drawList->AddText( ImVec2( position.x + 6.f, origin.y - height ), textColor, axisMaximum );
    drawList->AddText( ImVec2( position.x + 6.f, origin.y - ImGui::GetTextLineHeight() ), textColor, "0" );
    drawList->AddText( ImVec2( origin.x, maximum.y - 18.f ), textColor, "0%" );
    drawList->AddText( ImVec2( origin.x + width - ImGui::CalcTextSize( "100%" ).x, maximum.y - 18.f ), textColor, "100%" );
    ImU32 const curveColor = alphaCurve ? IM_COL32( 148, 226, 213, 255 ) : IM_COL32( 137, 180, 250, 255 );
    ImVec2 previous( origin.x, origin.y - height * static_cast< float >( keys.front().m_value / upperValue ) );
    for ( ParticleFloatKeyframe const& key : keys )
    {
        ImVec2 const point( origin.x + width * key.m_time, origin.y - height * static_cast< float >( key.m_value / upperValue ) );
        drawList->AddLine( previous, point, curveColor, 2.f );
        drawList->AddCircleFilled( point, 3.f, curveColor );
        previous = point;
    }
    drawList->AddLine( previous, ImVec2( origin.x + width, previous.y ), curveColor, 2.f );
    drawList->PopClipRect();
}

//-----------------------------------------------------------------------------------------------
static bool DrawParticleCurveKey( size_t index, ParticleFloatKeyframe& key, ParticleFloatKeyframe const& saved,
    ParticleCurveKeyInputs& input, bool alphaCurve )
{
    ImGui::PushID( static_cast< int >( index ) );
    ImGuiStyle const& style = ImGui::GetStyle();
    std::string const number = std::to_string( index + 1 );
    float const resetWidth = ImGui::CalcTextSize( "Reset" ).x + 2.f * style.FramePadding.x;
    float const labels = ImGui::CalcTextSize( number.c_str() ).x + ImGui::CalcTextSize( "Time (%)" ).x + ImGui::CalcTextSize( "Value" ).x;
    float const inputWidth = std::clamp( ( ImGui::GetContentRegionAvail().x - resetWidth - labels - 6.f * style.ItemSpacing.x ) * 0.5f, 1.f, 110.f );
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted( number.c_str() );
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted( "Time (%)" );
    ImGui::SameLine();
    ImGui::PushID( "Time" );
    ImGui::SetNextItemWidth( inputWidth );
    bool changed = EditParticleCurveNumber( input.m_time, key.m_time, true, alphaCurve );
    ImGui::PopID();
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted( "Value" );
    ImGui::SameLine();
    ImGui::PushID( "Value" );
    ImGui::SetNextItemWidth( inputWidth );
    changed |= EditParticleCurveNumber( input.m_value, key.m_value, false, alphaCurve );
    ImGui::PopID();
    if ( DrawParticleReset( key.m_time != saved.m_time || key.m_value != saved.m_value ||
         !input.m_time.m_error.empty() || !input.m_value.m_error.empty() ) )
    {
        key     = saved;
        input   = {};
        changed = true;
    }
    if ( !input.m_time.m_error.empty() )
    {
        DesignerUI::WrappedText( DesignerUI::Tone::Error, input.m_time.m_error.c_str() );
    }
    if ( !input.m_value.m_error.empty() )
    {
        DesignerUI::WrappedText( DesignerUI::Tone::Error, input.m_value.m_error.c_str() );
    }
    ImGui::PopID();
    return changed;
}

//-----------------------------------------------------------------------------------------------
static bool DrawParticleFloatCurve( char const* channel, std::vector< ParticleFloatKeyframe >& keys,
    std::vector< ParticleFloatKeyframe > const& saved, std::vector< ParticleCurveKeyInputs >& inputs,
    bool alphaCurve, ParticleRenderMode renderMode )
{
    ImGui::PushID( channel );
    DesignerUI::SectionTitle( alphaCurve ? "Alpha (0-1)" : "Size (x)" );
    if ( keys.size() != saved.size() || keys.size() != inputs.size() )
    {
        DesignerUI::Text( DesignerUI::Tone::Error, "Curve key counts are read only." );
        ImGui::PopID();
        return false;
    }
    if ( keys.empty() )
    {
        char const* fallback = "No curve: using start/end size interpolation.";
        if ( alphaCurve )
        {
            fallback = "No curve: alpha multiplier is 1.";
        }
        else if ( renderMode == ParticleRenderMode::Ribbon )
        {
            fallback = "No curve: using start/end ribbon width.";
        }
        DesignerUI::Text( DesignerUI::Tone::Muted, fallback );
        ImGui::PopID();
        return false;
    }
    ImVec2 const position = ImGui::GetCursorScreenPos();
    ImVec2 const size( std::max( 1.f, ImGui::GetContentRegionAvail().x ), ImGui::GetFontSize() * 8.f );
    ImGui::InvisibleButton( "##CurvePlot", size );
    bool changed = false;
    for ( size_t index = 0; index < keys.size(); ++index )
    {
        changed |= DrawParticleCurveKey( index, keys[ index ], saved[ index ], inputs[ index ], alphaCurve );
    }
    DrawParticleCurvePreview( position, size, keys, alphaCurve, ParticleCurveHasInputErrors( inputs ) );
    ImGui::PopID();
    return changed;
}

//-----------------------------------------------------------------------------------------------
static unsigned char ParticleColorByte( float channel )
{
    return static_cast< unsigned char >( std::lround( std::clamp( channel, 0.f, 1.f ) * 255.f ) );
}

//-----------------------------------------------------------------------------------------------
static bool DrawParticleColor( char const* label, Rgba8& color, Rgba8 const& saved )
{
    BeginParticleField( label );
    float channels[ 4 ];
    color.GetAsFloats( channels );
    ImVec4 const swatch( channels[ 0 ], channels[ 1 ], channels[ 2 ], channels[ 3 ] );
    ImVec2 const size( ImGui::CalcItemWidth(), ImGui::GetFrameHeight() );
    if ( ImGui::ColorButton( "##Color", swatch, ImGuiColorEditFlags_AlphaPreviewHalf, size ) )
    {
        ImGui::OpenPopup( "Color picker" );
    }
    bool changed = false;
    if ( ImGui::BeginPopup( "Color picker" ) )
    {
        ImGui::SetNextItemWidth( ImGui::GetFrameHeight() * 12.f );
        ImGuiColorEditFlags const flags = ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoOptions |
                                          ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_AlphaBar;
        if ( ImGui::ColorPicker4( "##Picker", channels, flags ) )
        {
            color = Rgba8( ParticleColorByte( channels[ 0 ] ), ParticleColorByte( channels[ 1 ] ),
                           ParticleColorByte( channels[ 2 ] ), ParticleColorByte( channels[ 3 ] ) );
            changed = true;
        }
        ImGui::EndPopup();
    }
    if ( DrawParticleReset( !( color == saved ) ) )
    {
        color   = saved;
        changed = true;
    }
    ImGui::PopID();
    return changed;
}

//-----------------------------------------------------------------------------------------------
static ParticleGraphModule GameplayIssueModule( ParticleGameplayIssue issue )
{
    switch ( issue )
    {
        case ParticleGameplayIssue::Emission:    return ParticleGraphModule::Spawn;
        case ParticleGameplayIssue::Attachment:
        case ParticleGameplayIssue::Motion:      return ParticleGraphModule::Initialize;
        case ParticleGameplayIssue::Render:      return ParticleGraphModule::Render;
        case ParticleGameplayIssue::None:        return ParticleGraphModule::Emitter;
    }
    return ParticleGraphModule::Emitter;
}

//-----------------------------------------------------------------------------------------------
static char const* ParticleIssueSection( ParticleGraphModule module )
{
    switch ( module )
    {
        case ParticleGraphModule::Spawn:      return " / Spawn";
        case ParticleGraphModule::Initialize: return " / Initialize";
        case ParticleGraphModule::Render:     return " / Render";
        default:                              return " / Settings";
    }
}

//-----------------------------------------------------------------------------------------------
static void PlaceParticleAction( char const* label )
{
    float const width = ImGui::CalcTextSize( label ).x + 2.f * ImGui::GetStyle().FramePadding.x;
    float const right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    if ( ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= right )
    {
        ImGui::SameLine();
    }
}

//-----------------------------------------------------------------------------------------------
static void DrawParticleImage( ParticlePreviewSession const& preview )
{
    ID3D11ShaderResourceView* image = preview.GetImage();
    float const aspect     = preview.GetImageAspect();
    ImVec2 const available = ImGui::GetContentRegionAvail();
    if ( !image || !std::isfinite( aspect ) || aspect <= 0.f || available.x < 1.f || available.y < 1.f )
    {
        return;
    }
    float const width = std::min( available.x, available.y * aspect );
    ImGui::SetCursorPosX( ImGui::GetCursorPosX() + ( available.x - width ) * 0.5f );
    ImGui::Image( reinterpret_cast< ImTextureID >( image ), ImVec2( width, width / aspect ) );
}

//-----------------------------------------------------------------------------------------------
static void AddParticleChange( std::string& list, char const* name )
{
    if ( !list.empty() )
    {
        list += ", ";
    }
    list += name;
}

//-----------------------------------------------------------------------------------------------
static bool IsParticleTextureFile( std::filesystem::path const& path )
{
    std::string extension = path.extension().u8string();
    for ( char& character : extension )
    {
        character = static_cast< char >( std::tolower( static_cast< unsigned char >( character ) ) );
    }
    return extension == ".png" || extension == ".jpg" || extension == ".jpeg" ||
           extension == ".tga" || extension == ".bmp";
}

template< typename T >
struct ParticleChoice
{
    T           m_value;
    char const* m_label;
};

static constexpr ParticleChoice< ParticleEmissionMode > s_emissionChoices[] =
{
    { ParticleEmissionMode::Burst,        "Burst" },
    { ParticleEmissionMode::Rate,         "Rate" },
    { ParticleEmissionMode::UntilRemoved, "Until Removed" }
};

static constexpr ParticleChoice< ParticleMotionMode > s_motionChoices[] =
{
    { ParticleMotionMode::Directional, "Directional" },
    { ParticleMotionMode::Radial,      "Radial" },
    { ParticleMotionMode::Helix,       "Helix" }
};

static constexpr ParticleChoice< ParticleRenderMode > s_renderChoices[] =
{
    { ParticleRenderMode::Billboard,   "Billboard" },
    { ParticleRenderMode::GroundPlane, "Ground plane" },
    { ParticleRenderMode::Ribbon,      "Ribbon" }
};

static constexpr ParticleChoice< bool > s_spaceChoices[]     = { { false, "World" }, { true, "Local" } };
static constexpr ParticleChoice< bool > s_transformChoices[] = { { false, "Disabled" }, { true, "Enabled" } };

//-----------------------------------------------------------------------------------------------
template< typename T, size_t N >
static bool SelectParticleChoice( T& value, ParticleChoice< T > const ( &choices )[ N ] )
{
    char const* current = "Invalid";
    for ( auto const& choice : choices )
    {
        if ( choice.m_value == value ) current = choice.m_label;
    }
    bool changed = false;
    if ( ImGui::BeginCombo( "##Value", current ) )
    {
        for ( auto const& choice : choices )
        {
            bool const selected = choice.m_value == value;
            if ( ImGui::Selectable( choice.m_label, selected ) && !selected )
            {
                value   = choice.m_value;
                changed = true;
            }
            if ( selected ) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    return changed;
}

//-----------------------------------------------------------------------------------------------
template< typename T, size_t N >
static bool DrawParticleChoice( char const* label, T& value, T saved, ParticleChoice< T > const ( &choices )[ N ] )
{
    BeginParticleField( label );
    bool changed = SelectParticleChoice( value, choices );
    if ( DrawParticleReset( value != saved ) )
    {
        value   = saved;
        changed = true;
    }
    ImGui::PopID();
    return changed;
}

//-----------------------------------------------------------------------------------------------
static char const* ParticleBlendLabel( BlendMode blend )
{
    switch ( blend )
    {
        case BlendMode::ALPHA:    return "Alpha";
        case BlendMode::ADDITIVE: return "Additive";
        case BlendMode::OPAQUE:   return "Opaque";
        default:                 return "Invalid";
    }
}

//-----------------------------------------------------------------------------------------------
static bool DrawParticleBlend( BlendMode& blend, BlendMode saved )
{
    BeginParticleField( "Blend" );
    bool changed = false;
    if ( ImGui::BeginCombo( "##Value", ParticleBlendLabel( blend ) ) )
    {
        BlendMode const choices[] = { BlendMode::ALPHA, BlendMode::ADDITIVE, BlendMode::OPAQUE };
        for ( BlendMode choice : choices )
        {
            bool const selected = blend == choice;
            if ( ImGui::Selectable( ParticleBlendLabel( choice ), selected ) && !selected )
            {
                blend   = choice;
                changed = true;
            }
            if ( selected )
            {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    if ( DrawParticleReset( blend != saved ) )
    {
        blend   = saved;
        changed = true;
    }
    ImGui::PopID();
    return changed;
}

//-----------------------------------------------------------------------------------------------
static std::string ParticleParameterLabel( std::string const& name )
{
    std::string label;
    for ( size_t index = 0; index < name.size(); ++index )
    {
        unsigned char const character = static_cast< unsigned char >( name[ index ] );
        if ( character == '_' || character == '.' )
        {
            label += ' ';
            continue;
        }
        if ( index > 0 && std::isupper( character ) && std::islower( static_cast< unsigned char >( name[ index - 1 ] ) ) ) label += ' ';
        label += static_cast< char >( index == 0 ? std::toupper( character ) : std::tolower( character ) );
    }
    if ( name == "referenceRadius" || name == "referenceHeight" || name == "minRadius" || name == "minHeight" ||
         name == "targetHeight" || name == "widthReferenceLength" )
    {
        label += " (m)";
    }
    else if ( name == "yawOffset" || name == "pitchOffset" )
    {
        label += " (deg)";
    }
    return label;
}

//-----------------------------------------------------------------------------------------------
static int ParticleParameterGroup( ParticleRecipeParameter const& parameter )
{
    if ( std::holds_alternative< std::string >( parameter.m_value ) ) return 0;
    if ( std::holds_alternative< Rgba8 >( parameter.m_value ) ) return 3;
    std::string name = parameter.m_name;
    for ( char& character : name ) character = static_cast< char >( std::tolower( static_cast< unsigned char >( character ) ) );
    for ( char const* token : { "seconds", "duration", "lifetime", "starttimes", "delay", "fade", "period", "frequency" } )
    {
        if ( name.find( token ) != std::string::npos ) return 1;
    }
    for ( char const* token : { "width", "height", "radius", "point", "count", "offset", "jitter", "angle", "span", "depth", "heading" } )
    {
        if ( name.find( token ) != std::string::npos ) return 2;
    }
    return 4;
}

//-----------------------------------------------------------------------------------------------
static bool DrawParticleRecipeField( ParticleRecipeParameter& draft, ParticleRecipeParameter const& saved,
    ParticleNumberInput& input, std::vector< DesignerParticleLayerDraft > const& layers )
{
    std::string const label = ParticleParameterLabel( draft.m_name );
    if ( draft.m_value.index() != saved.m_value.index() )
    {
        DesignerUI::WrappedText( DesignerUI::Tone::Error, "Recipe parameter types are read-only." );
        return false;
    }
    if ( Rgba8* color = std::get_if< Rgba8 >( &draft.m_value ) )
    {
        return DrawParticleColor( label.c_str(), *color, std::get< Rgba8 >( saved.m_value ) );
    }
    BeginParticleField( label.c_str() );
    bool changed = false;
    if ( bool* flag = std::get_if< bool >( &draft.m_value ) )
    {
        changed = ImGui::Checkbox( "##Value", flag );
    }
    else if ( std::string* binding = std::get_if< std::string >( &draft.m_value ) )
    {
        if ( ImGui::BeginCombo( "##Value", binding->c_str() ) )
        {
            for ( auto const& layer : layers )
            {
                if ( ImGui::Selectable( layer.m_name.c_str(), *binding == layer.m_name ) )
                {
                    *binding = layer.m_name;
                    changed = true;
                }
            }
            ImGui::EndCombo();
        }
    }
    else if ( DrawParticleNumberText( input, FormatParticleRecipeValue( draft.m_value ) ) )
    {
        ParticleRecipeValue candidate;
        if ( ParseParticleRecipeValue( saved.m_value, input.m_text.data(), candidate, input.m_error ) )
        {
            draft.m_value = std::move( candidate );
            input.m_error.clear();
        }
        changed = true;
    }
    if ( DrawParticleReset( !EqualParticleRecipeValues( draft.m_value, saved.m_value ) || !input.m_error.empty() ) )
    {
        draft.m_value = saved.m_value;
        input = {};
        changed = true;
    }
    EndParticleNumber( input );
    return changed;
}

struct DesignerParticlePanel::State
{
    DesignerParticleDocument               m_document;
    DesignerParticleGraphPanel             m_graph;
    ParticleGraphSelection                 m_graphSelection { 0, ParticleGraphModule::Emitter };
    std::vector< ParticleEffectAssetInfo > m_assets;
    std::vector< ParticleLayerInputs >     m_inputs;
    std::vector< ParticleNumberInput >     m_recipeInputs;
    std::array< ParticleNumberInput, 4 >   m_previewNumberInputs;
    ParticlePreviewInputs                  m_previewInputs;
    std::vector< ParticleLayerCurveInputs > m_curveInputs;
    std::vector< std::string >             m_texturePaths;
    std::string                            m_pendingAssetId;
    std::string                            m_requestedAssetId;
    ParticlePreviewSession*                m_preview       = nullptr;
    size_t                                 m_selectedLayer = 0;
    std::string                            m_operationError;
    std::string                            m_validationError;
    DesignerParticlePublicationIssue       m_publicationIssue;
    size_t                                 m_issueLayer = 0;
    std::string                            m_textureCatalogError;
    bool                                   m_catalogReady        = false;
    bool                                   m_hasGame             = false;
    bool                                   m_isApplied           = false;
    bool                                   m_showConfirmation    = false;
    bool                                   m_focusDetails        = false;
    bool                                   m_stopPreview         = false;
    bool                                   m_previewAllLayers    = false;
    bool                                   m_movingAnchorPreview = false;
    bool                                   m_textureChoicesReady = false;

    //-----------------------------------------------------------------------------------------------
    void RefreshTextureChoices()
    {
        m_textureChoicesReady = true;
        m_textureCatalogError.clear();
        std::vector< std::string > paths;
        try
        {
            std::error_code error;
            std::filesystem::directory_iterator iterator( "Data/Textures/VFX", error );
            std::filesystem::directory_iterator const end;
            while ( !error && iterator != end )
            {
                std::error_code entryError;
                bool const regularFile = iterator->is_regular_file( entryError );
                if ( entryError )
                {
                    error = entryError;
                    break;
                }
                if ( regularFile && IsParticleTextureFile( iterator->path() ) )
                {
                    paths.push_back( iterator->path().generic_u8string() );
                }
                iterator.increment( error );
            }
            if ( error )
            {
                m_textureCatalogError = "Could not refresh VFX textures: " + error.message();
                return;
            }
        }
        catch ( std::exception const& error )
        {
            m_textureCatalogError = "Could not refresh VFX textures: " + std::string( error.what() );
            return;
        }
        std::sort( paths.begin(), paths.end() );
        m_texturePaths = std::move( paths );
    }

    //-----------------------------------------------------------------------------------------------
    bool DrawTexture( std::string& texture, std::string const& saved )
    {
        if ( !m_textureChoicesReady )
        {
            RefreshTextureChoices();
        }
        BeginParticleField( "Texture" );
        bool changed = false;
        char const* preview = texture.empty() ? "Select texture" : texture.c_str();
        if ( ImGui::BeginCombo( "##Value", preview ) )
        {
            if ( !texture.empty() && std::find( m_texturePaths.begin(), m_texturePaths.end(), texture ) == m_texturePaths.end() )
            {
                ImGui::Selectable( texture.c_str(), true );
                ImGui::SetItemDefaultFocus();
            }
            for ( std::string const& path : m_texturePaths )
            {
                bool const selected = texture == path;
                ImGui::PushID( path.c_str() );
                if ( ImGui::Selectable( path.c_str(), selected ) && !selected )
                {
                    texture = path;
                    changed = true;
                }
                if ( selected )
                {
                    ImGui::SetItemDefaultFocus();
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        if ( DrawParticleReset( texture != saved ) )
        {
            texture = saved;
            changed = true;
        }
        ImGui::PopID();
        if ( ImGui::Button( "Refresh textures" ) )
        {
            RefreshTextureChoices();
        }
        if ( !m_textureCatalogError.empty() )
        {
            DesignerUI::WrappedText( DesignerUI::Tone::Warning, m_textureCatalogError.c_str() );
        }
        return changed;
    }

    //-----------------------------------------------------------------------------------------------
    int CountInputErrors() const
    {
        int count = 0;
        for ( ParticleLayerInputs const& layer : m_inputs )
        {
            for ( ParticleNumberInput const& field : layer )
            {
                if ( !field.m_error.empty() )
                {
                    ++count;
                }
            }
        }
        for ( ParticleLayerCurveInputs const& layer : m_curveInputs )
        {
            count += CountParticleCurveInputErrors( layer.m_size );
            count += CountParticleCurveInputErrors( layer.m_alpha );
        }
        for ( auto const& input : m_recipeInputs )
        {
            if ( !input.m_error.empty() ) ++count;
        }
        return count;
    }

    //-----------------------------------------------------------------------------------------------
    bool HasChanges() const
    {
        return m_document.HasChanges() || CountInputErrors() > 0;
    }

    //-----------------------------------------------------------------------------------------------
    bool CanPreview() const
    {
        return m_document.IsLoaded() && CountInputErrors() == 0 && m_validationError.empty();
    }

    //-----------------------------------------------------------------------------------------------
    bool CanPublish() const
    {
        return CanPreview() && m_publicationIssue.m_error.empty();
    }

    //-----------------------------------------------------------------------------------------------
    void ReviewDraft()
    {
        m_validationError.clear();
        m_publicationIssue = {};
        if ( m_document.IsLoaded() )
        {
            m_document.Validate( m_validationError, &m_issueLayer, &m_publicationIssue );
        }
        m_isApplied = CanPublish() && m_document.IsApplied();
    }

    //-----------------------------------------------------------------------------------------------
    void ResetInputs()
    {
        m_recipeInputs.clear();
        m_recipeInputs.resize( m_document.GetDraftRecipe().m_parameters.size() );
        m_inputs.clear();
        m_inputs.resize( m_document.GetDraftLayers().size() );
        m_curveInputs.clear();
        m_curveInputs.resize( m_document.GetDraftLayers().size() );
        for ( size_t index = 0; index < m_curveInputs.size(); ++index )
        {
            DesignerParticleLayerDraft const& layer = m_document.GetDraftLayers()[ index ];
            m_curveInputs[ index ].m_size.resize( layer.m_sizeKeys.size() );
            m_curveInputs[ index ].m_alpha.resize( layer.m_alphaKeys.size() );
        }
        m_operationError.clear();
        ReviewDraft();
    }

    //-----------------------------------------------------------------------------------------------
    void LoadAsset( ParticleEffectAssetInfo const& asset )
    {
        DesignerParticleDocument candidate;
        m_operationError.clear();
        if ( !candidate.Load( asset.m_path, m_operationError ) )
        {
            return;
        }
        if ( candidate.GetAssetId() != asset.m_id )
        {
            m_operationError = "The file now identifies a different particle asset.";
            return;
        }
        size_t selection = 0;
        if ( asset.m_id == m_document.GetAssetId() && m_selectedLayer < m_document.GetDraftLayers().size() )
        {
            std::string const& previous = m_document.GetDraftLayers()[ m_selectedLayer ].m_name;
            for ( size_t index = 0; index < candidate.GetDraftLayers().size(); ++index )
            {
                if ( candidate.GetDraftLayers()[ index ].m_name == previous )
                {
                    selection = index;
                    break;
                }
            }
        }
        bool const sameAsset = asset.m_id == m_document.GetAssetId();
        ParticleGraphModule const module = sameAsset
            ? m_graphSelection.m_module : ParticleGraphModule::Emitter;
        if ( !sameAsset )
        {
            m_previewInputs = {};
            m_previewNumberInputs = {};
        }
        m_document       = std::move( candidate );
        m_selectedLayer  = selection;
        m_graphSelection = { static_cast< int >( selection ), module };
        if ( module == ParticleGraphModule::System || module == ParticleGraphModule::Parameters || m_document.GetDraftLayers().empty() )
        {
            if ( m_document.GetDraftLayers().empty() && !m_document.GetDraftRecipe().m_kind.empty() ) m_graphSelection.m_module = ParticleGraphModule::Parameters;
            m_graphSelection.m_layerIndex = -1;
        }
        ResetInputs();
        if ( m_preview )
        {
            m_preview->Stop();
        }
        else
        {
            m_stopPreview = true;
        }
    }

    //-----------------------------------------------------------------------------------------------
    void RefreshCatalog()
    {
        m_assets       = ParticleEffectDefinition::GetAssets();
        m_catalogReady = true;
        if ( HasChanges() || !m_pendingAssetId.empty() )
        {
            ReviewDraft();
            return;
        }
        if ( m_assets.empty() )
        {
            m_operationError = "No particle assets are loaded.";
            ReviewDraft();
            return;
        }
        std::string const preferred = m_document.IsLoaded() ? m_document.GetAssetId() : FROST_AOE_PARTICLE_EFFECT_ID;
        for ( ParticleEffectAssetInfo const& asset : m_assets )
        {
            if ( asset.m_id == preferred )
            {
                LoadAsset( asset );
                return;
            }
        }
        if ( m_document.IsLoaded() )
        {
            m_operationError = "The selected asset is missing from the particle catalog.";
            ReviewDraft();
            return;
        }
        LoadAsset( m_assets.front() );
    }

    //-----------------------------------------------------------------------------------------------
    void RequestLoad( ParticleEffectAssetInfo const& asset )
    {
        if ( !m_pendingAssetId.empty() || m_showConfirmation )
        {
            m_operationError = "Finish the pending particle action before opening another asset.";
            return;
        }
        if ( HasChanges() )
        {
            m_pendingAssetId   = asset.m_id;
            m_showConfirmation = true;
            return;
        }
        LoadAsset( asset );
    }

    //-----------------------------------------------------------------------------------------------
    void ProcessAssetRequest()
    {
        if ( m_requestedAssetId.empty() ) return;
        std::string const assetId = m_requestedAssetId;
        m_requestedAssetId.clear();
        if ( assetId == m_document.GetAssetId() ) return;
        if ( !m_pendingAssetId.empty() || m_showConfirmation )
        {
            m_operationError = "Finish the pending particle action before opening another asset.";
            return;
        }
        for ( ParticleEffectAssetInfo const& asset : m_assets )
        {
            if ( asset.m_id == assetId )
            {
                RequestLoad( asset );
                return;
            }
        }
        m_operationError = "The requested particle asset is unavailable. Your draft is retained.";
    }

    //-----------------------------------------------------------------------------------------------
    void CompletePendingSelection()
    {
        std::string const assetId = m_pendingAssetId;
        m_pendingAssetId.clear();
        m_showConfirmation = false;
        for ( ParticleEffectAssetInfo const& asset : m_assets )
        {
            if ( asset.m_id == assetId )
            {
                LoadAsset( asset );
                return;
            }
        }
        m_operationError = "The requested particle asset is unavailable. Your draft is retained.";
    }

    //-----------------------------------------------------------------------------------------------
    void ReloadSelectedAsset()
    {
        if ( !m_document.IsLoaded() )
        {
            RefreshCatalog();
            return;
        }
        m_assets = ParticleEffectDefinition::GetAssets();
        for ( ParticleEffectAssetInfo const& asset : m_assets )
        {
            if ( asset.m_id == m_document.GetAssetId() )
            {
                RequestLoad( asset );
                return;
            }
        }
        m_operationError = "The selected asset is missing from the particle catalog.";
    }

    //-----------------------------------------------------------------------------------------------
    void DrawConfirmation()
    {
        if ( m_showConfirmation )
        {
            ImGui::OpenPopup( "Unsaved particle draft" );
            m_showConfirmation = false;
        }
        if ( !ImGui::BeginPopupModal( "Unsaved particle draft", nullptr, ImGuiWindowFlags_AlwaysAutoResize ) )
        {
            return;
        }
        ImGui::TextUnformatted( "Discard your edits and load the particle XML?" );
        if ( ImGui::Button( "Discard and continue" ) )
        {
            CompletePendingSelection();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if ( ImGui::Button( "Cancel" ) )
        {
            m_pendingAssetId.clear();
            m_showConfirmation = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    //-----------------------------------------------------------------------------------------------
    void DrawObjectPicker()
    {
        ImGui::SetNextItemWidth( std::min( 300.f, ImGui::GetContentRegionAvail().x ) );
        char const* selected = m_document.IsLoaded() ? m_document.GetName().c_str() : "Select particle asset";
        if ( !ImGui::BeginCombo( "##ParticleAsset", selected ) )
        {
            return;
        }
        for ( ParticleEffectAssetInfo const& asset : m_assets )
        {
            bool const current = asset.m_id == m_document.GetAssetId();
            ImGui::PushID( asset.m_id.c_str() );
            if ( ImGui::Selectable( asset.m_name.c_str(), current ) && !current )
            {
                RequestLoad( asset );
            }
            if ( current )
            {
                ImGui::SetItemDefaultFocus();
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }

    //-----------------------------------------------------------------------------------------------
    void DrawActions()
    {
        bool const valid = CanPublish();
        ImGui::BeginDisabled( !valid || m_isApplied );
        if ( DesignerUI::PrimaryButton( "Apply to Game" ) )
        {
            m_operationError.clear();
            m_document.Apply( m_operationError );
            ReviewDraft();
        }
        ImGui::EndDisabled();
        PlaceParticleAction( "Save XML" );
        ImGui::BeginDisabled( !valid || !m_document.HasChanges() );
        if ( ImGui::Button( "Save XML" ) )
        {
            m_operationError.clear();
            if ( m_document.Save( m_operationError ) )
            {
                ResetInputs();
            }
        }
        ImGui::EndDisabled();
        PlaceParticleAction( "Discard" );
        ImGui::BeginDisabled( !HasChanges() );
        if ( ImGui::Button( "Discard" ) )
        {
            m_document.Discard();
            ResetInputs();
        }
        ImGui::EndDisabled();
        PlaceParticleAction( "Reload" );
        if ( ImGui::Button( "Reload" ) )
        {
            ReloadSelectedAsset();
        }
    }

    //-----------------------------------------------------------------------------------------------
    std::string LayerChanges( size_t index ) const
    {
        DesignerParticleLayerDraft const& draft = m_document.GetDraftLayers()[ index ];
        DesignerParticleLayerDraft const& saved = m_document.GetSavedLayers()[ index ];
        ParticleLayerInputs const& inputs       = m_inputs[ index ];
        std::string fields;
        if ( draft.m_burstCount != saved.m_burstCount || !inputs[ BurstCount ].m_error.empty() )
        {
            AddParticleChange( fields, "count" );
        }
        if ( draft.GetEmissionMode() != saved.GetEmissionMode() )
        {
            AddParticleChange( fields, "spawn mode" );
        }
        if ( draft.m_spawnRate != saved.m_spawnRate || !inputs[ SpawnRate ].m_error.empty() )
        {
            AddParticleChange( fields, "spawn rate" );
        }
        if ( draft.m_emissionDuration != saved.m_emissionDuration || !inputs[ EmissionDuration ].m_error.empty() )
        {
            AddParticleChange( fields, "emission duration" );
        }
        if ( draft.m_sizeRange != saved.m_sizeRange || !inputs[ MinimumSize ].m_error.empty() || !inputs[ MaximumSize ].m_error.empty() )
        {
            AddParticleChange( fields, "size" );
        }
        if ( draft.m_lifetimeRange != saved.m_lifetimeRange || !inputs[ MinimumLifetime ].m_error.empty() || !inputs[ MaximumLifetime ].m_error.empty() )
        {
            AddParticleChange( fields, "lifetime" );
        }
        bool colorsChanged = !( draft.m_startColor == saved.m_startColor ) || !( draft.m_endColor == saved.m_endColor );
        for ( size_t key = 0; key < draft.m_colorKeys.size(); ++key )
        {
            if ( !( draft.m_colorKeys[ key ].m_color == saved.m_colorKeys[ key ].m_color ) )
            {
                colorsChanged = true;
                break;
            }
        }
        if ( colorsChanged )
        {
            AddParticleChange( fields, "color" );
        }
        if ( draft.m_texturePath != saved.m_texturePath )
        {
            AddParticleChange( fields, "texture" );
        }
        if ( draft.m_blendMode != saved.m_blendMode )
        {
            AddParticleChange( fields, "blend" );
        }
        if ( draft.m_emissiveIntensity != saved.m_emissiveIntensity || !inputs[ EmissiveIntensity ].m_error.empty() )
        {
            AddParticleChange( fields, "emissive" );
        }
        if ( draft.m_motionMode != saved.m_motionMode )           AddParticleChange( fields, "motion mode" );
        if ( draft.m_renderMode != saved.m_renderMode )           AddParticleChange( fields, "render mode" );
        if ( draft.m_useLocalSpace != saved.m_useLocalSpace )     AddParticleChange( fields, "simulation space" );
        if ( draft.m_useLocalTransform != saved.m_useLocalTransform ) AddParticleChange( fields, "attachment transform" );
        for ( auto const& range : s_motionRanges )
        {
            if ( HasParticleRangeChanges( draft.*range.m_range, saved.*range.m_range, inputs, range.m_minimum, range.m_maximum ) )
            {
                AddParticleChange( fields, range.m_label );
            }
        }
        for ( auto const& ribbon : s_ribbonFloats )
        {
            if ( draft.*ribbon.m_value != saved.*ribbon.m_value || !inputs[ ribbon.m_field ].m_error.empty() )
            {
                AddParticleChange( fields, s_numberLabels[ ribbon.m_field ] );
            }
        }
        if ( draft.m_ribbonMaxPoints != saved.m_ribbonMaxPoints || !inputs[ RibbonMaxPoints ].m_error.empty() )
        {
            AddParticleChange( fields, s_numberLabels[ RibbonMaxPoints ] );
        }
        ParticleLayerCurveInputs const& curveInputs = m_curveInputs[ index ];
        if ( ParticleCurveHasChanges( draft.m_sizeKeys, saved.m_sizeKeys, curveInputs.m_size ) )
        {
            AddParticleChange( fields, "size curve" );
        }
        if ( ParticleCurveHasChanges( draft.m_alphaKeys, saved.m_alphaKeys, curveInputs.m_alpha ) )
        {
            AddParticleChange( fields, "alpha curve" );
        }
        return fields;
    }

    //-----------------------------------------------------------------------------------------------
    bool IsWholeEffectPreview() const
    {
        return m_previewAllLayers || m_document.GetDraftLayers().empty() || m_graphSelection.m_module == ParticleGraphModule::Parameters;
    }

    //-----------------------------------------------------------------------------------------------
    void RequestPreview()
    {
        if ( !m_preview || m_hasGame )
        {
            return;
        }
        if ( !CanPreview() || !PreviewInputsValid() )
        {
            m_preview->RequestStop();
            return;
        }

        ParticleEffectDefinition definition;
        m_operationError.clear();
        if ( !m_document.BuildPreview( definition, m_operationError ) )
        {
            m_preview->RequestStop();
            return;
        }

        m_movingAnchorPreview = false;
        auto const& layers = definition.GetLayers();
        for ( size_t index = 0; index < layers.size(); ++index )
        {
            auto const& config = layers[ index ].m_config;
            if ( ( m_previewAllLayers || index == m_selectedLayer ) && ( config.m_useLocalSpace || config.m_useLocalTransform ) )
            {
                m_movingAnchorPreview = true;
                break;
            }
        }
        if ( IsWholeEffectPreview() )
        {
            m_preview->RequestPlay( definition, m_previewInputs );
        }
        else
        {
            m_preview->RequestPlayLayer( definition, m_selectedLayer, m_previewInputs );
        }
    }

    //-----------------------------------------------------------------------------------------------
    void SelectLayer( size_t index )
    {
        if ( index >= m_document.GetDraftLayers().size() )
        {
            return;
        }
        bool const changed = m_selectedLayer != index || m_graphSelection.m_module == ParticleGraphModule::Parameters;
        m_selectedLayer  = index;
        m_graphSelection = { static_cast< int >( index ), ParticleGraphModule::Emitter };
        m_focusDetails   = true;
        if ( changed && !m_previewAllLayers )
        {
            RequestPreview();
        }
    }

    //-----------------------------------------------------------------------------------------------
    void DrawStructure()
    {
        if ( !m_document.GetDraftRecipe().m_kind.empty() )
        {
            if ( ImGui::Selectable( "Parameters", m_graphSelection.m_module == ParticleGraphModule::Parameters ) )
            {
                m_graphSelection = { -1, ParticleGraphModule::Parameters };
                m_focusDetails = true;
            }
        }
        DesignerUI::SectionTitle( "Layers" );
        auto const& layers = m_document.GetDraftLayers();
        for ( size_t index = 0; index < layers.size(); ++index )
        {
            ImGui::PushID( static_cast< int >( index ) );
            std::string const label = layers[ index ].m_name + ( LayerChanges( index ).empty() ? "###Layer" : " *###Layer" );
            if ( ImGui::Selectable( label.c_str(), m_selectedLayer == index ) )
            {
                SelectLayer( index );
            }
            ImGui::PopID();
        }
        ImGui::Spacing();
        DesignerUI::SectionTitle( "Preview" );
        DrawPreview();
    }

    //-----------------------------------------------------------------------------------------------
    bool DrawSpawn( DesignerParticleLayerDraft& draft, DesignerParticleLayerDraft const& saved, ParticleLayerInputs& inputs )
    {
        DesignerUI::SectionTitle( "Spawn" );
        BeginParticleField( "Mode" );
        ParticleEmissionMode mode = draft.GetEmissionMode();
        bool changed = SelectParticleChoice( mode, s_emissionChoices );
        if ( changed )
        {
            SetParticleEmissionMode( draft, saved, inputs, mode );
        }
        bool const emissionChanged = mode != saved.GetEmissionMode() || draft.m_burstCount != saved.m_burstCount ||
            draft.m_spawnRate != saved.m_spawnRate || draft.m_emissionDuration != saved.m_emissionDuration ||
            !inputs[ BurstCount ].m_error.empty() || !inputs[ SpawnRate ].m_error.empty() || !inputs[ EmissionDuration ].m_error.empty();
        if ( DrawParticleReset( emissionChanged ) )
        {
            ResetParticleEmission( draft, saved, inputs );
            changed = true;
        }
        ImGui::PopID();
        mode = draft.GetEmissionMode();
        bool const burst  = mode == ParticleEmissionMode::Burst;
        bool const finite = mode == ParticleEmissionMode::Rate;
        bool fieldReset = false;
        if ( burst || KeepParticleInputVisible( inputs[ BurstCount ] ) )
        {
            int& value = burst ? draft.m_burstCount : inputs.m_lastBurstCount;
            changed |= DrawParticleCount( BurstCount, inputs[ BurstCount ], value, saved.m_burstCount, &fieldReset );
            if ( fieldReset && burst && saved.m_burstCount == 0 )
            {
                ResetParticleEmission( draft, saved, inputs );
                return true;
            }
        }
        if ( !burst || KeepParticleInputVisible( inputs[ SpawnRate ] ) )
        {
            float& value = burst ? inputs.m_lastRate : draft.m_spawnRate;
            changed |= DrawParticleFloat( SpawnRate, inputs, value, saved.m_spawnRate, &fieldReset );
            if ( fieldReset && !burst && saved.m_spawnRate == 0.f )
            {
                ResetParticleEmission( draft, saved, inputs );
                return true;
            }
        }
        if ( finite || KeepParticleInputVisible( inputs[ EmissionDuration ] ) )
        {
            float& value = finite ? draft.m_emissionDuration : inputs.m_lastDuration;
            changed |= DrawParticleFloat( EmissionDuration, inputs, value, saved.m_emissionDuration, &fieldReset );
            if ( fieldReset && finite && saved.m_emissionDuration == 0.f )
            {
                ResetParticleEmission( draft, saved, inputs );
            }
        }
        return changed;
    }

    //-----------------------------------------------------------------------------------------------
    bool DrawMovement( DesignerParticleLayerDraft& draft, DesignerParticleLayerDraft const& saved, ParticleLayerInputs& inputs )
    {
        DesignerUI::SectionTitle( "Movement" );
        bool changed = DrawParticleChoice( "Motion mode", draft.m_motionMode, saved.m_motionMode, s_motionChoices );
        for ( auto const& field : s_motionRanges )
        {
            FloatRange& range = draft.*field.m_range;
            bool const needsAttention = KeepParticleInputVisible( inputs[ field.m_minimum ] ) || KeepParticleInputVisible( inputs[ field.m_maximum ] ) ||
                range.m_min > range.m_max || !std::isfinite( range.m_max - range.m_min );
            bool const radialHeight = field.m_minimum == MinimumSpawnOffsetZ && draft.m_motionMode == ParticleMotionMode::Radial;
            if ( field.m_mode == draft.m_motionMode || radialHeight || needsAttention )
            {
                changed |= DrawParticleRange( field.m_label, field.m_minimum, field.m_maximum, inputs, range, saved.*field.m_range );
            }
        }
        changed |= DrawParticleChoice( "Simulation space", draft.m_useLocalSpace, saved.m_useLocalSpace, s_spaceChoices );
        changed |= DrawParticleChoice( "Attachment transform", draft.m_useLocalTransform, saved.m_useLocalTransform, s_transformChoices );
        return changed;
    }

    //-----------------------------------------------------------------------------------------------
    bool DrawInitialize( DesignerParticleLayerDraft& draft, DesignerParticleLayerDraft const& saved, ParticleLayerInputs& inputs )
    {
        DesignerUI::SectionTitle( "Initialize" );
        bool changed = DrawParticleFloat( MinimumSize, inputs, draft.m_sizeRange.m_min, saved.m_sizeRange.m_min );
        changed |= DrawParticleFloat( MaximumSize, inputs, draft.m_sizeRange.m_max, saved.m_sizeRange.m_max );
        changed |= DrawParticleFloat( MinimumLifetime, inputs, draft.m_lifetimeRange.m_min, saved.m_lifetimeRange.m_min );
        changed |= DrawParticleFloat( MaximumLifetime, inputs, draft.m_lifetimeRange.m_max, saved.m_lifetimeRange.m_max );
        changed |= DrawMovement( draft, saved, inputs );
        return changed;
    }

    //-----------------------------------------------------------------------------------------------
    bool DrawUpdate( DesignerParticleLayerDraft& draft, DesignerParticleLayerDraft const& saved, ParticleLayerCurveInputs& inputs )
    {
        ParticleRenderMode const renderMode = draft.m_renderMode;
        bool changed = DrawParticleFloatCurve( "Size", draft.m_sizeKeys, saved.m_sizeKeys, inputs.m_size, false, renderMode );
        changed |= DrawParticleFloatCurve( "Alpha", draft.m_alphaKeys, saved.m_alphaKeys, inputs.m_alpha, true, renderMode );
        DesignerUI::SectionTitle( draft.m_colorKeys.empty() ? "Colors" : "Color over lifetime" );
        if ( draft.m_colorKeys.empty() )
        {
            changed |= DrawParticleColor( "Start color", draft.m_startColor, saved.m_startColor );
            changed |= DrawParticleColor( "End color", draft.m_endColor, saved.m_endColor );
        }
        for ( size_t index = 0; index < draft.m_colorKeys.size(); ++index )
        {
            ImGui::PushID( static_cast< int >( index ) );
            ParticleColorKeyframe& key = draft.m_colorKeys[ index ];
            std::string const label    = "Time " + ParticleNumberText( key.m_time );
            changed |= DrawParticleColor( label.c_str(), key.m_color, saved.m_colorKeys[ index ].m_color );
            ImGui::PopID();
        }
        return changed;
    }

    //-----------------------------------------------------------------------------------------------
    void DrawAssetDetails() const
    {
        DesignerUI::SectionTitle( "Particle system" );
        ImGui::TextWrapped( "Name: %s", m_document.GetName().c_str() );
        ImGui::TextWrapped( "Asset ID: %s", m_document.GetAssetId().c_str() );
        ImGui::TextWrapped( "File: %s", m_document.GetPath().c_str() );
        ImGui::Text( "Emitters: %zu", m_document.GetDraftLayers().size() );
    }

    //-----------------------------------------------------------------------------------------------
    bool DrawRenderDetails( DesignerParticleLayerDraft& draft, DesignerParticleLayerDraft const& saved, ParticleLayerInputs& inputs )
    {
        DesignerUI::SectionTitle( "Render" );
        bool changed = DrawParticleChoice( "Render mode", draft.m_renderMode, saved.m_renderMode, s_renderChoices );
        bool const isRibbon = draft.m_renderMode == ParticleRenderMode::Ribbon;
        for ( auto const& field : s_ribbonFloats )
        {
            if ( isRibbon || KeepParticleInputVisible( inputs[ field.m_field ] ) )
            {
                changed |= DrawParticleFloat( field.m_field, inputs, draft.*field.m_value, saved.*field.m_value );
            }
        }
        if ( isRibbon || KeepParticleInputVisible( inputs[ RibbonMaxPoints ] ) )
        {
            changed |= DrawParticleCount( RibbonMaxPoints, inputs[ RibbonMaxPoints ], draft.m_ribbonMaxPoints, saved.m_ribbonMaxPoints );
        }
        changed |= DrawTexture( draft.m_texturePath, saved.m_texturePath );
        changed |= DrawParticleBlend( draft.m_blendMode, saved.m_blendMode );
        changed |= DrawParticleFloat( EmissiveIntensity, inputs, draft.m_emissiveIntensity, saved.m_emissiveIntensity );
        return changed;
    }

    //-----------------------------------------------------------------------------------------------
    bool RecipeParameterChanged( size_t index ) const
    {
        auto const& draft = m_document.GetDraftRecipe().m_parameters;
        auto const& saved = m_document.GetSavedRecipe().m_parameters;
        if ( index >= draft.size() || index >= saved.size() || index >= m_recipeInputs.size() ) return false;
        return !EqualParticleRecipeValues( draft[ index ].m_value, saved[ index ].m_value ) || !m_recipeInputs[ index ].m_error.empty();
    }

    //-----------------------------------------------------------------------------------------------
    void DrawRecipeDetails()
    {
        auto& recipe = m_document.GetDraftRecipe();
        auto const& saved = m_document.GetSavedRecipe();
        DesignerUI::SectionTitle( "Parameters" );
        DesignerUI::Text( DesignerUI::Tone::Muted, recipe.m_kind.c_str() );
        if ( recipe.m_parameters.size() != saved.m_parameters.size() || recipe.m_parameters.size() != m_recipeInputs.size() )
        {
            DesignerUI::WrappedText( DesignerUI::Tone::Error, "Recipe parameter identities and counts are read-only." );
            return;
        }
        bool changed = false;
        char const* groups[] = { "Layers", "Timing", "Geometry", "Colors", "Behavior" };
        for ( int group = 0; group < 5; ++group )
        {
            bool present = false;
            for ( auto const& parameter : recipe.m_parameters ) present |= ParticleParameterGroup( parameter ) == group;
            if ( !present || !ImGui::CollapsingHeader( groups[ group ], ImGuiTreeNodeFlags_DefaultOpen ) ) continue;
            for ( size_t index = 0; index < recipe.m_parameters.size(); ++index )
            {
                auto& parameter = recipe.m_parameters[ index ];
                if ( ParticleParameterGroup( parameter ) != group ) continue;
                ImGui::PushID( parameter.m_name.c_str() );
                changed |= DrawParticleRecipeField( parameter, saved.m_parameters[ index ], m_recipeInputs[ index ], m_document.GetDraftLayers() );
                ImGui::PopID();
            }
        }
        if ( changed )
        {
            m_operationError.clear();
            ReviewDraft();
        }
        if ( !m_validationError.empty() ) DesignerUI::WrappedText( DesignerUI::Tone::Error, m_validationError.c_str() );
    }

    //-----------------------------------------------------------------------------------------------
    void DrawDetails()
    {
        m_focusDetails = false;
        if ( !m_document.IsLoaded() )
        {
            DesignerUI::Text( DesignerUI::Tone::Muted, "Select a particle asset." );
            return;
        }
        if ( m_graphSelection.m_module == ParticleGraphModule::Parameters )
        {
            DrawRecipeDetails();
            return;
        }
        if ( m_graphSelection.m_module == ParticleGraphModule::System )
        {
            DrawAssetDetails();
            return;
        }
        if ( m_selectedLayer >= m_document.GetDraftLayers().size() )
        {
            DesignerUI::Text( DesignerUI::Tone::Muted, "Select a particle layer." );
            return;
        }
        DesignerParticleLayerDraft& draft       = m_document.GetDraftLayers()[ m_selectedLayer ];
        DesignerParticleLayerDraft const& saved = m_document.GetSavedLayers()[ m_selectedLayer ];
        ParticleLayerInputs& inputs             = m_inputs[ m_selectedLayer ];
        ParticleGraphModule const module       = m_graphSelection.m_module;
        bool const overview                    = module == ParticleGraphModule::Emitter;
        ImGui::PushID( static_cast< int >( m_selectedLayer ) );
        DesignerUI::SectionTitle( draft.m_name.c_str() );
        bool changed = false;
        if ( overview || module == ParticleGraphModule::Spawn )
        {
            changed |= DrawSpawn( draft, saved, inputs );
        }
        if ( overview || module == ParticleGraphModule::Initialize )
        {
            changed |= DrawInitialize( draft, saved, inputs );
        }
        if ( overview || module == ParticleGraphModule::Update )
        {
            changed |= DrawUpdate( draft, saved, m_curveInputs[ m_selectedLayer ] );
        }
        if ( overview || module == ParticleGraphModule::Render )
        {
            changed |= DrawRenderDetails( draft, saved, inputs );
        }
        if ( changed )
        {
            m_operationError.clear();
            ReviewDraft();
        }
        if ( !m_validationError.empty() )
        {
            DesignerUI::WrappedText( DesignerUI::Tone::Error, m_validationError.c_str() );
        }
        if ( !m_publicationIssue.m_error.empty() )
        {
            DesignerUI::WrappedText( DesignerUI::Tone::Warning, m_publicationIssue.m_error.c_str() );
        }
        ImGui::PopID();
    }

    //-----------------------------------------------------------------------------------------------
    void DrawComposition()
    {
        if ( m_preview && !m_hasGame )
        {
            m_preview->SetVisible( true );
        }
        if ( !m_document.IsLoaded() )
        {
            DesignerUI::Text( DesignerUI::Tone::Muted, "Select a particle asset." );
            return;
        }
        ParticleGraphSelection selection = m_graphSelection;
        if ( !m_graph.Draw( m_document, !m_showConfirmation, selection ) )
        {
            return;
        }
        if ( selection.m_module != ParticleGraphModule::System && selection.m_module != ParticleGraphModule::Parameters )
        {
            if ( selection.m_layerIndex < 0 || static_cast< size_t >( selection.m_layerIndex ) >= m_document.GetDraftLayers().size() )
            {
                return;
            }
            SelectLayer( static_cast< size_t >( selection.m_layerIndex ) );
        }
        m_graphSelection = selection;
        m_focusDetails   = true;
    }

    //-----------------------------------------------------------------------------------------------
    bool PreviewInputsValid() const
    {
        std::string const& kind = m_document.GetDraftRecipe().m_kind;
        if ( kind == "Area" || kind == "WindAOE" || kind == "LightningAOE" )
        {
            return m_previewNumberInputs[ 0 ].m_error.empty() && m_previewInputs.m_areaRadius > 0.f;
        }
        if ( kind == "ActorAttachment" || kind == "WindDisplacement" )
        {
            return m_previewNumberInputs[ 1 ].m_error.empty() && m_previewNumberInputs[ 2 ].m_error.empty() &&
                   m_previewInputs.m_actorRadius > 0.f && m_previewInputs.m_actorHeight > 0.f;
        }
        if ( kind == "HitImpact" && IsWholeEffectPreview() )
        {
            return m_previewNumberInputs[ 3 ].m_error.empty() && m_previewInputs.m_hitDamage > 0.f;
        }
        return true;
    }

    //-----------------------------------------------------------------------------------------------
    bool DrawPreviewNumber( char const* label, size_t index, float& value, float defaultValue )
    {
        ParticleRecipeParameter draft { label, value };
        ParticleRecipeParameter saved { label, defaultValue };
        ParticleNumberInput& input = m_previewNumberInputs[ index ];
        bool const changed = DrawParticleRecipeField( draft, saved, input, m_document.GetDraftLayers() );
        value = std::get< float >( draft.m_value );
        if ( value <= 0.f && input.m_error.empty() )
        {
            input.m_error = "Enter a positive value.";
            DesignerUI::Text( DesignerUI::Tone::Error, input.m_error.c_str() );
        }
        return changed;
    }

    //-----------------------------------------------------------------------------------------------
    void DrawPreviewInputs()
    {
        std::string const& kind = m_document.GetDraftRecipe().m_kind;
        bool const area = kind == "Area" || kind == "WindAOE" || kind == "LightningAOE";
        bool const actor = kind == "ActorAttachment" || kind == "WindDisplacement";
        bool const hit = kind == "HitImpact" && IsWholeEffectPreview();
        if ( !( area || actor || hit ) || !ImGui::CollapsingHeader( "Preview inputs", ImGuiTreeNodeFlags_DefaultOpen ) )
        {
            return;
        }
        ParticlePreviewInputs const defaults;
        bool changed = false;
        if ( area )
        {
            changed |= DrawPreviewNumber( "Radius (m)", 0, m_previewInputs.m_areaRadius, defaults.m_areaRadius );
        }
        if ( actor )
        {
            changed |= DrawPreviewNumber( "Actor radius (m)", 1, m_previewInputs.m_actorRadius, defaults.m_actorRadius );
            changed |= DrawPreviewNumber( "Actor height (m)", 2, m_previewInputs.m_actorHeight, defaults.m_actorHeight );
        }
        if ( hit )
        {
            changed |= DrawPreviewNumber( "Damage", 3, m_previewInputs.m_hitDamage, defaults.m_hitDamage );
            BeginParticleField( "Critical" );
            changed |= ImGui::Checkbox( "##Critical", &m_previewInputs.m_critical );
            if ( DrawParticleReset( m_previewInputs.m_critical != defaults.m_critical ) )
            {
                m_previewInputs.m_critical = defaults.m_critical;
                changed = true;
            }
            ImGui::PopID();
        }
        if ( changed )
        {
            RequestPreview();
        }
    }

    //-----------------------------------------------------------------------------------------------
    void DrawPreview()
    {
        if ( !m_preview )
        {
            DesignerUI::Text( DesignerUI::Tone::Muted, "Particle preview unavailable." );
            return;
        }
        if ( !m_hasGame )
        {
            m_preview->SetVisible( true );
        }
        ParticlePreviewStatus const& status = m_preview->GetStatus();
        if ( !m_hasGame )
        {
            DrawPreviewInputs();
        }
        bool const valid = CanPreview() && PreviewInputsValid();
        ImGui::BeginDisabled( m_hasGame || !m_document.IsLoaded() );
        if ( ImGui::Checkbox( "All layers", &m_previewAllLayers ) )
        {
            RequestPreview();
        }
        ImGui::EndDisabled();

        std::string previewLabel = "Preview: ";
        if ( IsWholeEffectPreview() )
        {
            previewLabel += m_document.GetDraftRecipe().m_kind.empty() ? "All layers" : "Whole effect";
        }
        else if ( m_selectedLayer < m_document.GetDraftLayers().size() )
        {
            previewLabel += m_document.GetDraftLayers()[ m_selectedLayer ].m_name;
        }
        else
        {
            previewLabel += "None";
        }
        PlaceParticleAction( previewLabel.c_str() );
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted( previewLabel.c_str() );

        ImGui::BeginDisabled( m_hasGame || !valid );
        if ( DesignerUI::PrimaryButton( status.m_hasSnapshot ? "Replay" : "Preview" ) )
        {
            RequestPreview();
        }
        ImGui::EndDisabled();
        PlaceParticleAction( "Stop" );
        ImGui::BeginDisabled( m_hasGame || !status.m_hasSnapshot );
        if ( ImGui::Button( "Stop" ) )
        {
            m_preview->RequestStop();
        }
        ImGui::EndDisabled();
        if ( m_hasGame )
        {
            DesignerUI::Text( DesignerUI::Tone::Muted, "Stop the game to preview particles." );
            return;
        }
        if ( !valid && m_document.IsLoaded() )
        {
            DesignerUI::WrappedText( DesignerUI::Tone::Warning, "Fix the draft issues before previewing." );
        }
        if ( !status.m_error.empty() )
        {
            DesignerUI::WrappedText( DesignerUI::Tone::Error, status.m_error.c_str() );
        }
        if ( status.m_hasSnapshot )
        {
            if ( !status.m_assetName.empty() )
            {
                ImGui::Text( "Effect: %s", status.m_assetName.c_str() );
            }
            if ( m_movingAnchorPreview )
            {
                DesignerUI::Text( DesignerUI::Tone::Muted, "Moving anchor preview" );
            }
            ImGui::TextWrapped( "%s   %.2f s   %d particles   %d emitters", status.m_running ? "Playing" : "Finished",
                status.m_elapsedSeconds, status.m_particleCount, status.m_emitterCount );
            DrawParticleImage( *m_preview );
        }
    }

    //-----------------------------------------------------------------------------------------------
    void DrawChanges()
    {
        if ( !HasChanges() )
        {
            DesignerUI::Text( DesignerUI::Tone::Muted, "No unsaved changes." );
            return;
        }
        auto const& parameters = m_document.GetDraftRecipe().m_parameters;
        for ( size_t index = 0; index < parameters.size(); ++index )
        {
            if ( !RecipeParameterChanged( index ) ) continue;
            ImGui::PushID( static_cast< int >( index ) );
            std::string const label = "Parameters / " + ParticleParameterLabel( parameters[ index ].m_name );
            if ( ImGui::Selectable( label.c_str() ) )
            {
                m_graphSelection = { -1, ParticleGraphModule::Parameters };
                m_focusDetails = true;
            }
            ImGui::PopID();
        }
        auto const& layers = m_document.GetDraftLayers();
        for ( size_t index = 0; index < layers.size(); ++index )
        {
            std::string const fields = LayerChanges( index );
            if ( fields.empty() )
            {
                continue;
            }
            ImGui::PushID( static_cast< int >( index ) );
            std::string const label = layers[ index ].m_name + "   " + fields + "###ChangedLayer";
            if ( ImGui::Selectable( label.c_str() ) )
            {
                SelectLayer( index );
            }
            ImGui::PopID();
        }
    }

    //-----------------------------------------------------------------------------------------------
    int IssueCount() const
    {
        int count = CountInputErrors();
        if ( !m_validationError.empty() || !m_publicationIssue.m_error.empty() )
        {
            ++count;
        }
        if ( !m_operationError.empty() )
        {
            ++count;
        }
        if ( m_preview && !m_preview->GetStatus().m_error.empty() )
        {
            ++count;
        }
        return count;
    }

    //-----------------------------------------------------------------------------------------------
    void DrawCurveIssues( size_t layer, char const* channel, std::vector< ParticleCurveKeyInputs > const& inputs )
    {
        ImGui::PushID( channel );
        for ( size_t index = 0; index < inputs.size(); ++index )
        {
            ImGui::PushID( static_cast< int >( index ) );
            for ( int field = 0; field < 2; ++field )
            {
                ParticleNumberInput const& input = field == 0 ? inputs[ index ].m_time : inputs[ index ].m_value;
                if ( input.m_error.empty() )
                {
                    continue;
                }
                ImGui::PushID( field );
                std::string const label = m_document.GetDraftLayers()[ layer ].m_name + " / " + channel +
                    " key " + std::to_string( index + 1 ) + ( field == 0 ? " / Time (%)" : " / Value" );
                if ( ImGui::Selectable( label.c_str() ) )
                {
                    SelectLayer( layer );
                    m_graphSelection.m_module = ParticleGraphModule::Update;
                }
                DesignerUI::WrappedText( DesignerUI::Tone::Error, input.m_error.c_str() );
                ImGui::PopID();
            }
            ImGui::PopID();
        }
        ImGui::PopID();
    }

    //-----------------------------------------------------------------------------------------------
    void DrawIssues()
    {
        if ( IssueCount() == 0 )
        {
            DesignerUI::Text( DesignerUI::Tone::Muted, "No issues." );
            return;
        }
        for ( size_t index = 0; index < m_recipeInputs.size(); ++index )
        {
            auto const& error = m_recipeInputs[ index ].m_error;
            if ( error.empty() ) continue;
            std::string const label = "Parameters / " + ParticleParameterLabel( m_document.GetDraftRecipe().m_parameters[ index ].m_name );
            if ( ImGui::Selectable( label.c_str() ) )
            {
                m_graphSelection = { -1, ParticleGraphModule::Parameters };
                m_focusDetails = true;
            }
            DesignerUI::WrappedText( DesignerUI::Tone::Error, error.c_str() );
        }
        for ( size_t layer = 0; layer < m_inputs.size(); ++layer )
        {
            ImGui::PushID( static_cast< int >( layer ) );
            for ( int field = 0; field < NumberFieldCount; ++field )
            {
                std::string const& error = m_inputs[ layer ][ field ].m_error;
                if ( error.empty() )
                {
                    continue;
                }
                std::string const label = m_document.GetDraftLayers()[ layer ].m_name + " / " + s_numberLabels[ field ];
                if ( ImGui::Selectable( label.c_str() ) )
                {
                    SelectLayer( layer );
                    if ( field == EmissiveIntensity || field >= RibbonWidthStart )
                    {
                        m_graphSelection.m_module = ParticleGraphModule::Render;
                    }
                    else if ( field == BurstCount || field == SpawnRate || field == EmissionDuration )
                    {
                        m_graphSelection.m_module = ParticleGraphModule::Spawn;
                    }
                    else
                    {
                        m_graphSelection.m_module = ParticleGraphModule::Initialize;
                    }
                }
                DesignerUI::WrappedText( DesignerUI::Tone::Error, error.c_str() );
            }
            DrawCurveIssues( layer, "Size", m_curveInputs[ layer ].m_size );
            DrawCurveIssues( layer, "Alpha", m_curveInputs[ layer ].m_alpha );
            ImGui::PopID();
        }
        if ( !m_validationError.empty() || !m_publicationIssue.m_error.empty() )
        {
            bool const publication = !m_publicationIssue.m_error.empty();
            if ( m_issueLayer < m_document.GetDraftLayers().size() )
            {
                ParticleGraphModule const module = GameplayIssueModule( m_publicationIssue.m_kind );
                std::string const label = m_document.GetDraftLayers()[ m_issueLayer ].m_name + ParticleIssueSection( module );
                if ( ImGui::Selectable( label.c_str() ) )
                {
                    SelectLayer( m_issueLayer );
                    m_graphSelection.m_module = module;
                }
            }
            if ( m_issueLayer >= m_document.GetDraftLayers().size() && !m_document.GetDraftRecipe().m_kind.empty() )
            {
                if ( ImGui::Selectable( "Parameters / Validation" ) )
                {
                    m_graphSelection = { -1, ParticleGraphModule::Parameters };
                    m_focusDetails = true;
                }
            }
            DesignerUI::WrappedText( DesignerUI::Tone::Error, ( publication ? m_publicationIssue.m_error : m_validationError ).c_str() );
        }
        if ( !m_operationError.empty() )
        {
            DesignerUI::WrappedText( DesignerUI::Tone::Error, m_operationError.c_str() );
        }
        if ( m_preview && !m_preview->GetStatus().m_error.empty() )
        {
            DesignerUI::WrappedText( DesignerUI::Tone::Error, m_preview->GetStatus().m_error.c_str() );
        }
    }

    //-----------------------------------------------------------------------------------------------
    char const* RuntimeStatus() const
    {
        if ( !ParticleEffectDefinition::FindById( m_document.GetAssetId() ) )
        {
            return "Asset missing from Game.";
        }
        if ( !m_publicationIssue.m_error.empty() )
        {
            return "Preview only. See Issues.";
        }
        if ( !CanPreview() )
        {
            return "Draft invalid.";
        }
        return m_isApplied ? "Game matches draft." : "Game differs from draft.";
    }

    //-----------------------------------------------------------------------------------------------
    void DrawRuntime() const
    {
        if ( m_document.IsLoaded() )
        {
            ImGui::TextUnformatted( RuntimeStatus() );
            DesignerUI::WrappedText( DesignerUI::Tone::Muted, "Apply to Game updates future particle spawns." );
        }
    }

    //-----------------------------------------------------------------------------------------------
    void DrawXml() const
    {
        if ( !m_document.IsLoaded() )
        {
            return;
        }
        ImGui::TextWrapped( "%s", m_document.GetPath().c_str() );
        if ( !m_document.GetBackupPath().empty() )
        {
            ImGui::TextWrapped( "Last backup: %s", m_document.GetBackupPath().c_str() );
        }
        if ( !CanPreview() )
        {
            DesignerUI::WrappedText( DesignerUI::Tone::Warning, "Fix the draft issues to inspect its XML." );
            return;
        }
        std::string source;
        std::string error;
        if ( m_document.BuildXml( source, error ) )
        {
            ImGui::Separator();
            ImGui::TextUnformatted( source.c_str() );
        }
        else
        {
            DesignerUI::WrappedText( DesignerUI::Tone::Error, error.c_str() );
        }
    }

    //-----------------------------------------------------------------------------------------------
    void DrawStatus() const
    {
        if ( !m_operationError.empty() )
        {
            DesignerUI::WrappedText( DesignerUI::Tone::Error, m_operationError.c_str() );
            return;
        }
        if ( m_document.IsLoaded() )
        {
            std::string const disk = HasChanges() ? "XML modified." : "XML saved.";
            DesignerUI::Text( DesignerUI::Tone::Muted, ( disk + "  " + RuntimeStatus() ).c_str() );
        }
    }
};

//-----------------------------------------------------------------------------------------------
DesignerParticlePanel::DesignerParticlePanel()
    : m_state( std::make_unique< State >() )
{
}

//-----------------------------------------------------------------------------------------------
DesignerParticlePanel::~DesignerParticlePanel() = default;

//-----------------------------------------------------------------------------------------------
bool DesignerParticlePanel::HasChanges() const
{
    return m_state->HasChanges();
}

//-----------------------------------------------------------------------------------------------
bool DesignerParticlePanel::RequestSelectAsset( std::string const& assetId )
{
    if ( !assetId.empty() && assetId == GetSelectedAssetId() ) return true;
    if ( assetId.empty() )
    {
        m_state->m_operationError = "Choose an available particle asset.";
        return false;
    }
    if ( !m_state->m_requestedAssetId.empty() || !m_state->m_pendingAssetId.empty() || m_state->m_showConfirmation )
    {
        m_state->m_operationError = "Finish the pending particle action before opening another asset.";
        return false;
    }
    if ( m_state->m_catalogReady )
    {
        bool found = false;
        for ( ParticleEffectAssetInfo const& asset : m_state->m_assets )
        {
            if ( asset.m_id == assetId ) found = true;
        }
        if ( !found )
        {
            m_state->m_operationError = "The requested particle asset is unavailable. Your draft is retained.";
            return false;
        }
    }
    m_state->m_requestedAssetId = assetId;
    return true;
}

//-----------------------------------------------------------------------------------------------
std::string DesignerParticlePanel::GetSelectedAssetId() const
{
    return m_state->m_document.IsLoaded() ? m_state->m_document.GetAssetId() : "";
}

//-----------------------------------------------------------------------------------------------
void DesignerParticlePanel::BeginFrame( bool hasSession, ParticlePreviewSession* preview )
{
    m_state->m_hasGame = hasSession;
    m_state->m_preview = preview;
    if ( m_state->m_stopPreview && preview )
    {
        preview->Stop();
        m_state->m_stopPreview = false;
    }
    if ( !m_state->m_catalogReady )
    {
        m_state->RefreshCatalog();
    }
    m_state->ReviewDraft();
}

//-----------------------------------------------------------------------------------------------
void DesignerParticlePanel::DrawRegion( DesignerWorkspaceRegion region )
{
    ImGui::PushID( this );
    ImGui::PushID( m_state->m_document.GetAssetId().c_str() );
    switch ( region )
    {
        case DesignerWorkspaceRegion::Actions:      m_state->DrawActions();      break;
        case DesignerWorkspaceRegion::ObjectPicker: m_state->DrawObjectPicker(); break;
        case DesignerWorkspaceRegion::Structure:    m_state->DrawStructure();    break;
        case DesignerWorkspaceRegion::Composition:  m_state->DrawComposition();  break;
        case DesignerWorkspaceRegion::Details:      m_state->DrawDetails();      break;
        case DesignerWorkspaceRegion::Changes:      m_state->DrawChanges();      break;
        case DesignerWorkspaceRegion::Issues:       m_state->DrawIssues();       break;
        case DesignerWorkspaceRegion::Runtime:      m_state->DrawRuntime();      break;
        case DesignerWorkspaceRegion::XML:          m_state->DrawXml();          break;
        case DesignerWorkspaceRegion::Status:       m_state->DrawStatus();       break;
    }
    ImGui::PopID();
    ImGui::PopID();
}

//-----------------------------------------------------------------------------------------------
void DesignerParticlePanel::EndFrame()
{
    ImGui::PushID( this );
    m_state->ProcessAssetRequest();
    m_state->DrawConfirmation();
    ImGui::PopID();
    m_state->m_preview = nullptr;
}

//-----------------------------------------------------------------------------------------------
void DesignerParticlePanel::DetachSession()
{
    m_state->m_preview = nullptr;
    m_state->m_hasGame = false;
}

//-----------------------------------------------------------------------------------------------
void DesignerParticlePanel::RefreshResources()
{
    m_state->m_textureChoicesReady = false;
    m_state->RefreshCatalog();
}

//-----------------------------------------------------------------------------------------------
bool DesignerParticlePanel::WantsDetailsFocus() const
{
    return m_state->m_focusDetails;
}

//-----------------------------------------------------------------------------------------------
int DesignerParticlePanel::GetIssueCount() const
{
    return m_state->IssueCount();
}

//-----------------------------------------------------------------------------------------------
int DesignerParticlePanel::GetChangeCount() const
{
    int count = 0;
    for ( size_t index = 0; index < m_state->m_document.GetDraftLayers().size(); ++index )
    {
        if ( !m_state->LayerChanges( index ).empty() )
        {
            ++count;
        }
    }
    for ( size_t index = 0; index < m_state->m_document.GetDraftRecipe().m_parameters.size(); ++index )
    {
        if ( m_state->RecipeParameterChanged( index ) ) ++count;
    }
    return count;
}

//-----------------------------------------------------------------------------------------------
std::string DesignerParticlePanel::GetObjectName() const
{
    return m_state->m_document.IsLoaded() ? m_state->m_document.GetName() : "Particles";
}
