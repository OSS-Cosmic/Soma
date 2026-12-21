#include "EmissionProfileConfig.h"

#include <tinyxml2.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace emission {

namespace {

std::string Num(double f)
{
	char buf[40];
	snprintf(buf, sizeof(buf), "%.9g", f);
	return buf;
}

bool ToDouble(const std::string& s, double& f)
{
	char* pEnd = nullptr;
	f = strtod(s.c_str(), &pEnd);
	return pEnd != s.c_str() && *pEnd == 0;
}

// Field values as text, for the XML attributes.
std::string ToText(double f) { return Num(f); }
std::string ToText(int l) { return std::to_string(l); }
std::string ToText(bool b) { return b ? "true" : "false"; }
std::string ToText(const std::string& s) { return s; }
std::string ToText(const Vec3& v) { return Num(v.x) + " " + Num(v.y) + " " + Num(v.z); }

bool FromText(const std::string& s, double& f) { return ToDouble(s, f); }
bool FromText(const std::string& s, int& l)
{
	double f;
	if (ToDouble(s, f) == false || f != (int)f)
		return false;
	l = (int)f;
	return true;
}
bool FromText(const std::string& s, bool& b)
{
	if (s == "true" || s == "1") b = true;
	else if (s == "false" || s == "0") b = false;
	else return false;
	return true;
}
bool FromText(const std::string& s, std::string& out)
{
	out = s;
	return true;
}
bool FromText(const std::string& s, Vec3& v)
{
	return sscanf(s.c_str(), "%lf %lf %lf", &v.x, &v.y, &v.z) == 3;
}

// The one list of fields; loading, saving and listing all walk it.
template <class TLight, class V>
void VisitFields(TLight& a, V&& v)
{
	v("Emitter", "Origin", a.origin);
	v("Emitter", "Axis", a.axis);
	v("Emitter", "Shape", a.shape);
	v("Emitter", "Size", a.emitterSize);
	v("Emitter", "Radius", a.radius);
	v("Emitter", "Map", a.map);
	v("Emitter", "PassOnMiss", a.passOnMiss);
	v("Emitter", "TubeLength", a.tubeLength);
	v("Emitter", "EmitEnds", a.emitEnds);
	v("Emitter", "ReceiverDistance", a.receiverDistance);
	v("Emitter", "Layers", a.layers);
	v("Optics", "IOR", a.ior);
	v("Optics", "Roughness", a.roughness);
	v("Optics", "UseNormalMap", a.useNormalMap);
	v("Optics", "NormalStrength", a.normalStrength);
	v("Optics", "Tint", a.tint);
	v("Optics", "Transmission", a.transmission);
	v("Bake", "Mode", a.mode);
	v("Bake", "With", a.with);
	v("Bake", "Size", a.size);
	v("Bake", "Samples", a.samples);
	v("Bake", "SpotFov", a.spotFov);
	v("Bake", "Aspect", a.aspect);
	v("Bake", "Circular", a.circular);
}

bool Matches(const std::string& asPattern, const std::string& asName)
{
	if (asPattern.empty() == false && asPattern.back() == '*')
		return asName.compare(0, asPattern.size() - 1, asPattern, 0, asPattern.size() - 1) == 0;
	return asPattern == asName;
}

} // namespace

//////////////////////////////////////////////////////////////////////////

const std::vector<QualityPreset>& QualityPresets()
{
	static const std::vector<QualityPreset> vPresets = { { "Draft", 32, 2 }, { "Normal", 64, 3 }, { "High", 128, 4 }, { "Ultra", 256, 4 } };
	return vPresets;
}

const QualityPreset* FindPreset(const std::string& asName)
{
	for (const QualityPreset& preset : QualityPresets())
		if (asName == preset.name)
			return &preset;
	return nullptr;
}

const QualityPreset* PresetOf(const LightConfig& aLight)
{
	for (const QualityPreset& preset : QualityPresets())
		if (aLight.size == preset.size && aLight.samples == preset.samples)
			return &preset;
	return nullptr;
}

const char* ShapeName(EmitterShape aShape)
{
	switch (aShape)
	{
	case EmitterShape::Sphere: return "Sphere";
	case EmitterShape::Rect: return "Rect";
	case EmitterShape::Ellipse: return "Ellipse";
	case EmitterShape::Box: return "Box";
	default: return "Disk";
	}
}

bool ParseShape(const std::string& asText, EmitterShape& aShape)
{
	for (EmitterShape shape : { EmitterShape::Disk, EmitterShape::Sphere, EmitterShape::Rect, EmitterShape::Ellipse, EmitterShape::Box })
		if (asText == ShapeName(shape))
		{
			aShape = shape;
			return true;
		}
	return false;
}

const char* RoleName(Role aRole)
{
	switch (aRole)
	{
	case Role::Occluder: return "Occluder";
	case Role::Glass: return "Glass";
	case Role::Ignore: return "Ignore";
	case Role::Emissive: return "Emissive";
	default: return "IllumMask";
	}
}

bool ParseRole(const std::string& asText, Role& aRole)
{
	for (Role r : { Role::Occluder, Role::Glass, Role::Ignore, Role::Emissive, Role::IllumMask })
		if (asText == RoleName(r))
		{
			aRole = r;
			return true;
		}
	return false;
}

std::vector<std::string> SplitNames(const std::string& asText)
{
	std::vector<std::string> vNames;
	for (size_t i = 0; i <= asText.size();)
	{
		const size_t lEnd = std::min(asText.find(',', i), asText.size());
		const size_t a = asText.find_first_not_of(" \t", i);
		if (a < lEnd)
		{
			const std::string sName = asText.substr(a, asText.find_last_not_of(" \t", lEnd - 1) + 1 - a);
			if (std::find(vNames.begin(), vNames.end(), sName) == vNames.end())
				vNames.push_back(sName);
		}
		i = lEnd + 1;
	}
	return vNames;
}

std::string FormatRanges(const std::vector<int>& avIndices)
{
	std::string s;
	for (size_t i = 0; i < avIndices.size();)
	{
		size_t j = i;
		while (j + 1 < avIndices.size() && avIndices[j + 1] == avIndices[j] + 1)
			++j;
		if (s.empty() == false)
			s += ' ';
		s += std::to_string(avIndices[i]);
		if (j > i)
			s += '-' + std::to_string(avIndices[j]);
		i = j + 1;
	}
	return s;
}

bool ParseRanges(const std::string& asText, std::vector<int>& avIndices)
{
	avIndices.clear();
	const char* p = asText.c_str();
	while (true)
	{
		while (*p == ' ' || *p == ',')
			++p;
		if (*p == 0)
			break;
		char* pEnd;
		long a = strtol(p, &pEnd, 10), b = a;
		if (pEnd == p || a < 0)
			return false;
		p = pEnd;
		if (*p == '-')
		{
			b = strtol(p + 1, &pEnd, 10);
			if (pEnd == p + 1 || b < a || b - a > 10000000)
				return false;
			p = pEnd;
		}
		for (long i = a; i <= b; ++i)
			avIndices.push_back((int)i);
	}
	std::sort(avIndices.begin(), avIndices.end());
	avIndices.erase(std::unique(avIndices.begin(), avIndices.end()), avIndices.end());
	return true;
}

std::vector<std::pair<std::string, std::string>> ListFields(const LightConfig& aLight)
{
	std::vector<std::pair<std::string, std::string>> vOut;
	VisitFields(aLight, [&](const char* asSection, const char* asKey, const auto& value) {
		vOut.emplace_back(std::string(asSection) + "." + asKey, ToText(value));
	});
	return vOut;
}

bool SetField(LightConfig& aLight, const std::string& asKey, const std::string& asValue, std::string& asError)
{
	int lState = 0; // 1 set, 2 bad value
	VisitFields(aLight, [&](const char* asSection, const char* asName, auto& value) {
		if (asKey == std::string(asSection) + "." + asName)
			lState = FromText(asValue, value) ? 1 : 2;
	});
	if (lState == 0)
		asError = "unknown field '" + asKey + "'";
	else if (lState == 2)
		asError = "bad value '" + asValue + "' for " + asKey;
	return lState == 1;
}

//////////////////////////////////////////////////////////////////////////

bool LoadLightConfig(const tinyxml2::XMLElement* apEmissionBake, LightConfig& aLight, std::string& asError)
{
	LightConfig light;
	// Settings saved before the glass mode existed baked a profile.
	light.mode = "Profile";
	auto attr = [](const tinyxml2::XMLElement* e, const char* n) -> std::string {
		const char* s = e->Attribute(n);
		return s ? s : "";
	};
	std::string sBad;
	VisitFields(light, [&](const char* asSection, const char* asKey, auto& value) {
		const tinyxml2::XMLElement* pSec = apEmissionBake->FirstChildElement(asSection);
		const char* s = pSec ? pSec->Attribute(asKey) : nullptr;
		if (s && FromText(s, value) == false)
			sBad = std::string(asSection) + "." + asKey;
	});
	if (sBad.empty() == false)
		return asError = "bad value for " + sBad, false;
	EmitterShape shape;
	if (light.shape != "auto" && ParseShape(light.shape, shape) == false)
		return asError = "bad emitter shape '" + light.shape + "'", false;
	if (light.mode != "Glass" && light.mode != "Profile" && light.mode != "Emissive")
		return asError = "bad bake mode '" + light.mode + "'", false;

	if (const tinyxml2::XMLElement* pFaces = apEmissionBake->FirstChildElement("Faces"))
		for (const tinyxml2::XMLElement* e = pFaces->FirstChildElement(); e; e = e->NextSiblingElement())
		{
			Role role;
			if (ParseRole(attr(e, "Role"), role) == false)
				return asError = "bad face role '" + attr(e, "Role") + "'", false;
			if (strcmp(e->Name(), "Rule") == 0)
			{
				if (role == Role::Emissive)
					return asError = "mark emissive triangles with an Override", false;
				FaceRule rule;
				rule.subMesh = attr(e, "SubMesh");
				rule.role = role;
				rule.threshold = e->DoubleAttribute("Threshold", 0.3);
				light.rules.push_back(rule);
			}
			else if (strcmp(e->Name(), "Override") == 0)
			{
				FaceOverride over;
				over.subMesh = attr(e, "SubMesh");
				over.role = role;
				if (role == Role::Emissive && e->Attribute("Strength"))
				{
					double strength;
					if (!ToDouble(attr(e, "Strength"), strength) || !(strength >= 0 && strength <= 65504))
						return asError = "emissive strength must be between 0 and 65504", false;
					over.strength = (float)strength;
				}
				over.triCount = e->IntAttribute("TriCount", -1);
				if (role == Role::IllumMask || ParseRanges(attr(e, "Triangles"), over.triangles) == false)
					return asError = "bad face override", false;
				light.overrides.push_back(over);
			}
		}
	aLight = light;
	return true;
}

void SaveLightConfig(tinyxml2::XMLElement* apLightElement, const LightConfig& aLight)
{
	while (tinyxml2::XMLElement* pOld = apLightElement->FirstChildElement("EmissionBake"))
		apLightElement->DeleteChild(pOld);
	tinyxml2::XMLElement* pBake = apLightElement->InsertNewChildElement("EmissionBake");
	VisitFields(aLight, [&](const char* asSection, const char* asKey, const auto& value) {
		tinyxml2::XMLElement* pSec = pBake->FirstChildElement(asSection);
		if (pSec == nullptr)
			pSec = pBake->InsertNewChildElement(asSection);
		pSec->SetAttribute(asKey, ToText(value).c_str());
	});
	tinyxml2::XMLElement* pFaces = pBake->InsertNewChildElement("Faces");
	for (const FaceRule& rule : aLight.rules)
	{
		tinyxml2::XMLElement* e = pFaces->InsertNewChildElement("Rule");
		e->SetAttribute("SubMesh", rule.subMesh.c_str());
		e->SetAttribute("Role", RoleName(rule.role));
		if (rule.role == Role::IllumMask)
			e->SetAttribute("Threshold", Num(rule.threshold).c_str());
	}
	for (const FaceOverride& over : aLight.overrides)
	{
		if (over.triangles.empty())
			continue;
		tinyxml2::XMLElement* e = pFaces->InsertNewChildElement("Override");
		e->SetAttribute("SubMesh", over.subMesh.c_str());
		e->SetAttribute("TriCount", over.triCount);
		e->SetAttribute("Role", RoleName(over.role));
		if (over.role == Role::Emissive)
			e->SetAttribute("Strength", Num(over.strength).c_str());
		e->SetAttribute("Triangles", FormatRanges(over.triangles).c_str());
	}
}

//////////////////////////////////////////////////////////////////////////

void ResolveRoles(const LightConfig& aLight, const std::vector<SubMeshInfo>& avSubMeshes,
				  std::vector<std::vector<TriRole>>& avRoles, std::vector<std::string>& avWarnings)
{
	avRoles.assign(avSubMeshes.size(), {});
	for (size_t i = 0; i < avSubMeshes.size(); ++i)
	{
		TriRole role;
		for (const FaceRule& rule : aLight.rules)
			if (Matches(rule.subMesh, avSubMeshes[i].name))
			{
				role.role = rule.role;
				role.threshold = (float)rule.threshold;
			}
		avRoles[i].assign(avSubMeshes[i].triCount, role);
	}
	for (const FaceOverride& over : aLight.overrides)
	{
		bool bFound = false;
		for (size_t i = 0; i < avSubMeshes.size(); ++i)
		{
			if (avSubMeshes[i].name != over.subMesh)
				continue;
			bFound = true;
			if (over.triCount >= 0 && over.triCount != avSubMeshes[i].triCount)
				avWarnings.push_back("submesh '" + over.subMesh + "' had " + std::to_string(over.triCount) +
									 " triangles when its faces were flagged and has " + std::to_string(avSubMeshes[i].triCount) +
									 " now: the " + RoleName(over.role) + " overrides may be on the wrong faces");
			for (int tri : over.triangles)
				if (tri >= 0 && tri < avSubMeshes[i].triCount)
				{
					avRoles[i][tri].role = over.role;
					avRoles[i][tri].strength = over.strength;
				}
		}
		if (bFound == false)
			avWarnings.push_back("face override names submesh '" + over.subMesh + "', which the mesh does not have");
	}
}

void SetOverride(LightConfig& aLight, const std::string& asSubMesh, int alTriCount, int alTriangle, const Role* apRole, float strength)
{
	if (!apRole || *apRole != Role::Emissive) strength = 1;
	auto& groups = aLight.overrides;
	for (auto& group : groups)
	{
		if (group.subMesh != asSubMesh) continue;
		group.triCount = alTriCount;
		auto& ids = group.triangles;
		auto at = std::lower_bound(ids.begin(), ids.end(), alTriangle);
		if (at != ids.end() && *at == alTriangle) ids.erase(at);
	}
	auto target = std::find_if(groups.begin(), groups.end(), [&](const FaceOverride& group) {
		return apRole && group.subMesh == asSubMesh && group.role == *apRole && group.strength == strength;
	});
	if (apRole)
	{
		if (target == groups.end())
		{
			groups.push_back({asSubMesh, alTriCount, *apRole, {}, strength});
			target = groups.end() - 1;
		}
		auto& ids = target->triangles;
		ids.insert(std::lower_bound(ids.begin(), ids.end(), alTriangle), alTriangle);
	}
	groups.erase(std::remove_if(groups.begin(), groups.end(), [](const FaceOverride& group) {
		return group.triangles.empty();
	}), groups.end());
}

} // namespace emission
