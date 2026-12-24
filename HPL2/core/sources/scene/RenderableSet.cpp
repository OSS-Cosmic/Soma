/*
 * Copyright © 2009-2020 Frictional Games
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * Amnesia: The Dark Descent is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "scene/RenderableSet.h"
#include "system/Trace.h"

#include "graphics/Renderable.h"
#include "graphics/Mesh.h"
#include "scene/MeshEntity.h"
#include "scene/SubMeshEntity.h"
#include "math/BoundingVolume.h"

#include <algorithm>
#include <cassert>
#include <cmath>

namespace hpl {

	//-----------------------------------------------------------------------

	void cRenderableSet::Add(iRenderable *apObject)
	{
		HPL_Assert(apObject);
		cBoundingVolume *pBV = apObject->GetBoundingVolume();
		mvAabbs.push_back({ cMath::ToFloat3(pBV->GetMin()), cMath::ToFloat3(pBV->GetMax()) });
		mvObjects.push_back(apObject);
		// Skinned meshes use the parent's bone bounds. Particles, lights and
		// billboards can also change size without a transform notification.
		const bool rigid = apObject->GetRenderType() == eRenderableType_SubMesh &&
			!static_cast<cSubMeshEntity*>(apObject)->GetMeshEntity()->GetMesh()->GetSkeleton();
		mvBoundsVersions.push_back({apObject->GetTransformUpdateCount(), rigid});
	}

	//-----------------------------------------------------------------------

	void cRenderableSet::Remove(iRenderable *apObject)
	{
		if(apObject==NULL) return;

		auto it = std::find(mvObjects.begin(), mvObjects.end(), apObject);
		if(it == mvObjects.end()) return;
		const size_t lIdx = it - mvObjects.begin();
		int lLast = (int)mvObjects.size()-1;
		if(lIdx != lLast)
		{
			mvObjects[lIdx] = mvObjects[lLast];
			mvAabbs[lIdx] = mvAabbs[lLast];
			mvBoundsVersions[lIdx] = mvBoundsVersions[lLast];
		}
		mvObjects.pop_back();
		mvAabbs.pop_back();
		mvBoundsVersions.pop_back();
	}

	//-----------------------------------------------------------------------

	void cRenderableSet::UpdateBeforeRendering()
	{
		if(mbCompiled) return;

		RefreshAabbs();
	}

	//-----------------------------------------------------------------------

	void cRenderableSet::Compile()
	{
		RefreshAabbs();
		mbCompiled = true;
	}

	//-----------------------------------------------------------------------

	void cRenderableSet::RefreshAabbs()
	{
		for(size_t i=0, n=mvObjects.size(); i<n; ++i)
		{
			auto &version = mvBoundsVersions[i];
			if(version.rigid)
			{
				const int transform = mvObjects[i]->GetTransformUpdateCount();
				if(version.transform == transform) continue;
				version.transform = transform;
			}
			cBoundingVolume *pBV = mvObjects[i]->GetBoundingVolume();
			mvAabbs[i].mvMin = cMath::ToFloat3(pBV->GetMin());
			mvAabbs[i].mvMax = cMath::ToFloat3(pBV->GetMax());
		}
	}

	//-----------------------------------------------------------------------

	bool cRenderableSet::GetBounds(cVector3f &avMin, cVector3f &avMax) const
	{
		// One bad box must not decide the result: the physics world is sized from
		// it, and NaN there drops every body from collision. ml::min can't filter
		// it, NEON returns NaN where SSE returns the second operand.
		auto isFinite = [](const ml::float3 &v) {
			return std::isfinite((float)v.x) && std::isfinite((float)v.y) && std::isfinite((float)v.z);
		};
		bool bFound = false;
		ml::float3 vMin, vMax;
		for(size_t i=0; i<mvAabbs.size(); ++i)
		{
			// Lights have no collision, and a directional one reaches 2 km.
			if(mvObjects[i]->GetRenderType() == eRenderableType_Light) continue;
			const cAabb &aabb = mvAabbs[i];
			if(!isFinite(aabb.mvMin) || !isFinite(aabb.mvMax)) continue;
			vMin = bFound ? ml::min(vMin, aabb.mvMin) : aabb.mvMin;
			vMax = bFound ? ml::max(vMax, aabb.mvMax) : aabb.mvMax;
			bFound = true;
		}
		if(!bFound) return false;
		avMin = cVector3f(vMin.x, vMin.y, vMin.z);
		avMax = cVector3f(vMax.x, vMax.y, vMax.z);
		return true;
	}

	//-----------------------------------------------------------------------
}
