#ifndef LUX_ACTIVE_INPUT_DEVICE_H
#define LUX_ACTIVE_INPUT_DEVICE_H

// Which device the player is using: the controller, or keyboard and mouse. The last
// one really used wins. Presses count when they go down, so a held key does not fight
// a held stick; the thresholds keep stick drift and a bumped desk from counting.
// Standard library only: unit tested without the engine.

#include <cmath>

class cLuxActiveInputDevice
{
public:
	static constexpr int kAxisNum = 6;	// two sticks, two triggers

	bool IsGamepad() const { return mbGamepad; }

	void KeyboardMousePressed()
	{
		// A stick held meanwhile has to move from where it is now.
		if(mbGamepad) for(cAxis& axis : mvAxes) axis.mfFrom = axis.mfValue;
		mbGamepad = false;
	}
	void GamepadPressed() { mbGamepad = true; }

	/** Movement since the last call, in pixels. */
	void MouseMoved(float afX, float afY, float afTimeStep)
	{
		// The net movement: a sensor that jitters on the spot adds up to nothing.
		mfMouseX += afX;
		mfMouseY += afY;
		mfMouseTime += afTimeStep;
		if(mfMouseX * mfMouseX + mfMouseY * mfMouseY >= kMouseDistance * kMouseDistance) KeyboardMousePressed();
		else if(mfMouseTime < kMouseWindow) return;
		mfMouseX = mfMouseY = mfMouseTime = 0;
	}

	void GamepadAxis(int alAxis, float afValue)
	{
		if(alAxis < 0 || alAxis >= kAxisNum) return;
		cAxis& axis = mvAxes[alAxis];
		axis.mfValue = afValue;
		// Where an axis is first seen, or rests, is where it moves from.
		if(axis.mbKnown == false || std::fabs(afValue) <= kAxisMin)
		{
			axis.mbKnown = true;
			axis.mfFrom = afValue;
			return;
		}
		if(std::fabs(afValue - axis.mfFrom) < kAxisChange) return;
		axis.mfFrom = afValue;
		mbGamepad = true;
	}

	void GamepadRemoved()
	{
		mbGamepad = false;
		for(cAxis& axis : mvAxes) axis = cAxis();
	}

private:
	static constexpr float kMouseDistance = 4.0f;
	static constexpr float kMouseWindow = 0.25f;
	static constexpr float kAxisMin = 0.3f;
	static constexpr float kAxisChange = 0.1f;

	struct cAxis { bool mbKnown = false; float mfFrom = 0, mfValue = 0; };

	bool mbGamepad = false;
	float mfMouseX = 0, mfMouseY = 0, mfMouseTime = 0;
	cAxis mvAxes[kAxisNum];
};

// A stick used as four direction keys in menus.
class cLuxMenuStick
{
public:
	void Update(float afX, float afY)
	{
		const bool bHori = std::fabs(afX) > std::fabs(afY);
		const float fValue = bHori ? afX : afY;
		const int lX = bHori ? (fValue > 0 ? 1 : -1) : 0;
		const int lY = bHori ? 0 : (fValue > 0 ? 1 : -1);
		// Easier to hold than to press, so it does not flicker at the edge.
		const bool bHeld = lX == mlX && lY == mlY;
		const bool bDown = std::fabs(fValue) >= (bHeld ? kRelease : kPress);
		mlX = bDown ? lX : 0;
		mlY = bDown ? lY : 0;
	}
	int GetX() const { return mlX; }	// 1 is right
	int GetY() const { return mlY; }	// 1 is down

private:
	static constexpr float kPress = 0.5f;
	static constexpr float kRelease = 0.35f;
	int mlX = 0, mlY = 0;
};

#endif // LUX_ACTIVE_INPUT_DEVICE_H
