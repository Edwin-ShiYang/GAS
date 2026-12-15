#pragma once

#include "Engine/Math/Vec2.hpp"
#include "Engine/Math/Vec3.hpp"

bool DoesDiscOverlapMeleeSector( Vec2 const& targetCenter, float targetRadius, Vec2 const& origin, Vec2 const& forward, float range, float angleDegrees );
bool DoesHorizontalSphereSweepOverlapZCylinder( Vec3 const& start, Vec3 const& end, float sphereRadius, Vec2 const& cylinderCenter, float cylinderRadius, float cylinderMinZ, float cylinderMaxZ );
