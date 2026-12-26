#ifndef LUX_SCRIPT_STATE_H
#define LUX_SCRIPT_STATE_H

// The part of a save file that retail SOMA keeps in its script variable buffers:
// members of every script object (map, entities, player, modules, effects), script
// variables and timers, and native state that the older save data classes lack.
//
// Loading needs a freshly loaded map whose entities have run their setup. The older
// save data is applied first (cLuxSavedMap::ToMap, cLuxPlayer_SaveData::ToPlayer),
// then LoadAll puts this on top.

#include "LuxBase.h"

#include <map>
#include <memory>

class cLuxMap;
class cLuxScriptObject;
class cLuxStateArchive;
class iLuxArea;
class iLuxEntity;
class iLuxProp;

/** One named block of cLuxStateArchive text. */
class cLuxSavedState : public iSerializable
{
	kSerializableClassInit(cLuxSavedState)
public:
	tString msName;
	tString msData;
};

typedef std::vector<cLuxSavedState> tLuxSavedStateList;

class cLuxScriptState
{
public:
	/** Appends the state of apMap, which must be the current map. abWholeGame: also of the player, the
	 *  modules and so on, for a save file. Without it only entities with full game save get state. */
	static void Save(cLuxMap *apMap, bool abWholeGame, tLuxSavedStateList &alstOut);

	/** For loading. The list is empty in saves made before this existed: see IsEmpty. */
	explicit cLuxScriptState(tLuxSavedStateList &alstStates);
	~cLuxScriptState();

	bool IsEmpty() const { return m_mapBlocks.empty(); }

	/** The entity of the loaded map that a saved entity became. NULL if there is none. */
	iLuxEntity* FindEntity(cLuxMap *apMap, int alSavedId) const;

	/** Removes entities the map file has but that were gone when the game was saved. */
	void DestroyMissingEntities(cLuxMap *apMap);

	void LoadAll(cLuxMap *apMap, bool abWholeGame);

	/** For a map change through a transfer area, with both maps loaded: gives each prop in the area of the
	 *  old map to the prop of the same name in the area of the new one, or makes it there if it is active. */
	static void TransferProps(cLuxMap *apFrom, iLuxArea *apFromArea, cLuxMap *apTo, iLuxArea *apToArea, const cMatrixf &a_mtxOldToNew);

	/** Sets the strings among the global script variables, for screens shown before the map is loaded. */
	void LoadGlobalStrings();

	/** Sets the player's Safe Mode before the map is loaded: monsters read it when they are set up. */
	void LoadExplorationMode();

private:
	class cLinks;

	struct cEntityName { tString msName; int mlType = 0; };

	static void SerializeEntity(cLuxStateArchive &ar, iLuxEntity *apEntity, cLinks &aLinks);
	static void SerializeMap(cLuxStateArchive &ar, cLuxMap *apMap);
	static void SerializeWorld(cLuxStateArchive &ar, cLuxMap *apMap);
	static void SerializeScript(cLuxStateArchive &ar, class asIScriptObject *apObject, cLinks &aLinks);

	/** Calls apFunc(name, archive) for every block that is not an entity. */
	template <class F> static void ForEachBlock(cLuxMap *apMap, bool abWholeGame, cLinks &aLinks, F aFunc);

	std::map<tString, tString> m_mapBlocks;
	std::map<int, cEntityName> m_mapEntities; // by saved id
};

#endif // LUX_SCRIPT_STATE_H
