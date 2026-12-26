#ifndef HPL_UNDERGROWTH_H
#define HPL_UNDERGROWTH_H

#include "graphics/Graphics.h"
#include "graphics/Renderable.h"
#include "graphics/Material.h"
#include "resources/ResourceBase.h"
#include "scene/UndergrowthScatter.h"

#include <functional>
#include <memory>
#include <vector>

namespace tinyxml2 { class XMLElement; }

namespace hpl {

	class cResources;
	class cVertexBuffer;
	class cWorld;

	// One plant as the vertex shader reads it (StandardRaster.slang).
	struct cUndergrowthInstance
	{
		float mvPosition[3], mfPad0;
		float mvRotation[4];	// quaternion x y z w
		float mvSize[3], mfPad1;
		float mvColor[3], mfRandom;	// linear tint
		float mvUp[3], mfSubDivision;
	};
	static_assert(sizeof(cUndergrowthInstance) == 80);

	class cUndergrowthMaterial
	{
	public:
		bool Load(const tString& asFile, cResources* apResources, cGraphics* apGraphics);

		cUndergrowthPlantRules mRules;
		float mfAlignToSlope = 0;
		cVector2f mvSubDivisions = cVector2f(1, 1);
		SharedResourceHandle<cMaterial> mpMaterial;
		// The base mesh with its parts merged. uv.z holds the wind weight.
		std::unique_ptr<cVertexBuffer> mpMesh;
		cVector3f mvMeshMin = cVector3f(0), mvMeshMax = cVector3f(0);
	};

	class cUndergrowth;

	// All plants of one material in one grid cell: a single instanced draw.
	class cUndergrowthCell : public iRenderable
	{
	public:
		cUndergrowthCell(cUndergrowth* apOwner, cUndergrowthMaterial* apMaterial, unsigned int alFirst,
						 unsigned int alCount, const cVector3f& avMin, const cVector3f& avMax);

		tString GetEntityType() override { return "cUndergrowthCell"; }
		cMaterial* GetMaterial() override { return mpUndergrowthMaterial->mpMaterial.Get(); }
		cVertexBuffer* GetVertexBuffer() override { return mpUndergrowthMaterial->mpMesh.get(); }
		eRenderableType GetRenderType() override { return eRenderableType_Undergrowth; }
		int GetMatrixUpdateCount() override { return GetTransformUpdateCount(); }
		cMatrixf* GetModelMatrix(cFrustum* apFrustum) override { return NULL; }
		bool UpdateGraphicsForViewport(cFrustum* apFrustum, float afFrameTime) override;
		bool GetInstanceDraw(cRenderableInstanceDraw& aDraw) const override;

	private:
		cUndergrowth* mpOwner;
		cUndergrowthMaterial* mpUndergrowthMaterial;
		unsigned int mlFirst, mlCount;
	};

	// SOMA <Undergrowth>: plants scattered over the terrain. Display only: no
	// collision, no shadows and not part of the ray-traced scene, as in retail.
	class cUndergrowth
	{
	public:
		cUndergrowth(cWorld* apWorld, cGraphics* apGraphics) : mpWorld(apWorld), mpGraphics(apGraphics) {}
		~cUndergrowth();

		// afHeight takes height-map coordinates (1 per vertex) and returns metres.
		void Load(tinyxml2::XMLElement* apTerrain, cResources* apResources, float afMapSizeX, float afMapSizeZ,
				  float afUnitSize, const std::function<float(float, float)>& afHeight);

		const std::vector<std::unique_ptr<cUndergrowthCell>>& GetCells() const { return mvCells; }
		size_t GetPlantNum() const { return mvInstances.size(); }
		float GetFadeStart() const { return mfFadeStart; }
		float GetFadeEnd() const { return mfFadeEnd; }
		cWorld* GetWorld() const { return mpWorld; }
		RIBuffer* GetInstanceBuffer();

	private:
		cWorld* mpWorld;
		cGraphics* mpGraphics;
		float mfFadeStart = 0, mfFadeEnd = 0;
		std::vector<std::unique_ptr<cUndergrowthMaterial>> mvMaterials;
		std::vector<std::unique_ptr<cUndergrowthCell>> mvCells;
		std::vector<cUndergrowthInstance> mvInstances;
		RISharedPointer<RIBuffer> mInstanceBuffer;
	};
}
#endif
