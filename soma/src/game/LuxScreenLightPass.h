#ifndef LUX_SCREEN_LIGHT_PASS_H
#define LUX_SCREEN_LIGHT_PASS_H

// Downsamples a prop screen's GUI texture into the tiny blurred image its area
// light uses as source texture. One program shared by all screens.

#include "LuxBase.h"

#include "graphics/Image.h"
#include "graphics/RIProgram.h"
#include "graphics/RISharedPointer.h"
#include "graphics/RITextureView.h"

/** The light's source texture of one screen. */
struct cLuxScreenLightTarget
{
	SharedResourceHandle<Image> mpImage;
	RISharedPointer<RITextureView> mAttachmentView;
	uint32_t mlWidth = 0;
	uint32_t mlHeight = 0;
	bool mbWritten = false;

	bool Create(uint32_t alSourceWidth, uint32_t alSourceHeight);
	/** Keeps the resources alive until the frames in flight retire. */
	void Defer();
};

class cLuxScreenLightPass
{
public:
	cLuxScreenLightPass();
	/** The GPU must be idle. */
	~cLuxScreenLightPass();

	/** Call outside any render pass, with apSource in the shader resource state. */
	void Render(Image* apSource, cLuxScreenLightTarget& aTarget);

private:
	RIProgram mProgram;
};

#endif // LUX_SCREEN_LIGHT_PASS_H
