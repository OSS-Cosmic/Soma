#ifndef LUX_GUI_CAMERA_TEXTURE_H
#define LUX_GUI_CAMERA_TEXTURE_H

// A picture of the current map taken by a second camera, for security monitors
// and the like (retail cLuxGuiCameraTexture, 0x10010be20). GUIs draw it by name
// with cImGuiGfx(name, eImGuiGfx_Special).
//
// The camera has its own viewport, which cScene renders before the game's. It
// is only visible in the frames where the picture is due: at most at the given
// frame rate, and only while some GUI uses the picture.

#include "LuxBase.h"

#include "graphics/Image.h"
#include "graphics/RISharedPointer.h"
#include "graphics/RITexture.h"
#include "scene/Viewport.h"
#include "system/Event.h"

namespace hpl {
	class cCamera;
	class iPostEffect;
	class cPostEffectComposite;
}
class iLuxEntity;
class cLuxMap;
class cLuxStateArchive;

class cLuxGuiCameraTexture
{
public:
	struct cCameraSettings
	{
		cVector2l mvSize = cVector2l(256, 256);
		int mlFrameRate = 30;
		float mfFOV = 1.0f; // radians
		float mfNear = 0.1f;
		float mfFar = 100.0f;
		int mlAttachedId = -1;
		cMatrixf m_mtxCamera = cMatrixf::Identity;
		void SerializeState(cLuxStateArchive &ar);
	};

	cLuxGuiCameraTexture(const tString& asName, cLuxMap* apMap, const cCameraSettings& aSettings);
	~cLuxGuiCameraTexture();
	cLuxGuiCameraTexture(const cLuxGuiCameraTexture&) = delete;

	/** At exit, once the GPU is idle: the frame deferral is no longer flushed. */
	void SetReleaseImmediately() { mbReleaseImmediately = true; }

	const tString& GetName() const { return msName; }
	cLuxMap* GetMap() const { return mpMap; }
	const cCameraSettings& GetSettings() const { return mSettings; }

	void SetCameraSettings(float afFOV, float afNear, float afFar);
	/** The camera looks along the matrix' negative z axis. Ends an attachment. */
	void SetMatrix(const cMatrixf& a_mtxCamera);
	/** Follows the entity, looking along its positive z axis (retail turns it by pi). */
	void SetAttachedTo(iLuxEntity* apEntity);

	/** Once per rendered frame, before the scene is drawn. */
	void Update();

private:
	bool CreateTarget();
	void ApplyMatrix(const cMatrixf& a_mtxCamera);

	tString msName;
	cLuxMap* mpMap;
	cCameraSettings mSettings;

	cCamera* mpCamera;
	cViewport* mpViewport;
	cPostEffectComposite* mpComposite;
	iPostEffect* mpToneMap;
	EventHandler<const WorldDrawCtx&> mPostDeliveryHandler;

	SharedResourceHandle<Image> mpImage;
	RISharedPointer<RITextureView> mAttachmentView;
	unsigned long mlLastRenderTime;
	bool mbReleaseImmediately;
};

#endif // LUX_GUI_CAMERA_TEXTURE_H
