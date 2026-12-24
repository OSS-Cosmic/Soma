#pragma once

// Normal kinetic energy in the centre-of-mass frame. Newton uses zero
// mass for an immovable body, so use the other body's mass in that case.
inline float LuxImpactEnergy(float a, float b, float speed)
{
	if(speed <= 0) return 0;
	const float mass = a == 0 ? b : b == 0 ? a : a * b / (a + b);
	return 0.5f * mass * speed * speed;
}

// A prop with break data breaks when its health runs out.
inline bool LuxBreaksAtHealth(bool hasBreakData, float health)
{
	return hasBreakData && health <= 0;
}
