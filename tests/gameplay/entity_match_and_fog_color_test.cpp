// FindEntity (saved id -> entity of the loaded map) and the fog colour's lower
// limit, compiled out of the game sources by run_entity_match_and_fog_color_test.py.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>

#define CHECK(x) do { if(!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::exit(1); } } while(0)

typedef std::string tString;
struct iLuxEntity
{
	int mlID; tString msName; int mlType; bool mbDestroy = false;
	int GetID() const { return mlID; }
	const tString& GetName() const { return msName; }
	int GetEntityType() const { return mlType; }
	bool GetDestroyMe() const { return mbDestroy; }
};
struct cLuxMap
{
	std::map<int, iLuxEntity> m_map;
	void Add(int alID, const tString& asName, int alType=0) { m_map[alID] = {alID, asName, alType}; }
	iLuxEntity* GetEntityByID(int alID) { auto it = m_map.find(alID); return it == m_map.end() ? NULL : &it->second; }
	iLuxEntity* GetEntityByName(const tString& asName) { for(auto& it : m_map) if(it.second.msName == asName) return &it.second; return NULL; }
};
struct cLuxScriptState
{
	struct cSavedEntity { tString msName; int mlType; };
	std::map<int, cSavedEntity> m_mapEntities;
	iLuxEntity* FindEntity(cLuxMap *apMap, int alSavedId) const;
};

struct cColor { float r, g, b, a; cColor(float r, float g, float b, float a) : r(r), g(g), b(b), a(a) {} };
struct float3 { float x, y, z; };

#include "entity_match_and_fog_color_functions.inc"

int main()
{
	// A tool makes two hud objects with one name; the tool uses the second.
	cLuxScriptState state;
	state.m_mapEntities = {{16, {"Tool_HudObject", 0}}, {17, {"Tool_HudObject", 0}}, {5, {"Lamp", 0}}, {6, {"Door", 0}}};
	cLuxMap map;
	CHECK(state.FindEntity(&map, 16) == NULL);
	map.Add(16, "Tool_HudObject");
	CHECK(state.FindEntity(&map, 16)->mlID == 16);
	CHECK(state.FindEntity(&map, 17) == NULL); // to be created, not merged with 16
	map.Add(17, "Tool_HudObject");
	CHECK(state.FindEntity(&map, 17)->mlID == 17);

	// The map file was changed after the save: the name still finds the entity,
	// also when its new id was another entity's.
	map.Add(6, "Lamp");
	map.Add(40, "Door");
	CHECK(state.FindEntity(&map, 5)->mlID == 6);
	CHECK(state.FindEntity(&map, 6)->mlID == 40);
	map.Add(40, "Door", 3);
	CHECK(state.FindEntity(&map, 6) == NULL);
	CHECK(state.FindEntity(&map, 99) == NULL);

	// Black water still lets light through, evenly; other colours are kept.
	const cColor black = ClampFogColor(cColor(0, 0, 0, 0.5f));
	const float3 absorption = FogAbsorption(black);
	CHECK(black.a == 0.5f && black.r > 0 && black.r < 1/255.0f);
	CHECK(std::abs(absorption.x - 1/3.0f) < 1e-3f && absorption.x == absorption.y && absorption.y == absorption.z);
	const cColor water = ClampFogColor(cColor(3/255.0f, 7/255.0f, 5/255.0f, 1));
	CHECK(water.r == 3/255.0f && water.g == 7/255.0f && water.b == 5/255.0f);
	return 0;
}
