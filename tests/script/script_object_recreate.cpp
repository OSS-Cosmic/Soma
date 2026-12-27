// A script class instantiated again from the same compiled script, as the game
// does with its script modules on the way back to the main menu: the members
// start over, the script's own globals stay, and string commands reach the new
// object.

#include "impl/SqScript.h"
#include "impl/LowLevelSystemSDL.h"

#include <angelscript.h>

#include <cstdio>
#include <filesystem>
#include <fstream>

#include "utest.h"

UTEST_MAIN()

using namespace hpl;

namespace {
int glReport = 0;
int glAlive = 0;
void Report(int alX) { glReport = alX; }
void Alive(int alX) { glAlive += alX; }

const char *kScript = R"(
int glRuns = 0;
class cMenu
{
	cMenu()  { Alive(1); }
	~cMenu() { Alive(-1); }
	void ReadSaves() { mbHasSaves = true; ++glRuns; }
	void ReportSaves() { Report(mbHasSaves ? 1 : 0); }
	void ReportRuns() { Report(glRuns); }
	bool mbHasSaves = false;
}
)";
} // namespace

UTEST(ScriptObject, SecondObjectReplacesTheFirst)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "hpl_script_object_recreate.hps";
	std::ofstream(path) << kScript;

	asIScriptEngine *pEngine = asCreateScriptEngine();
	ASSERT_TRUE(pEngine != NULL);
	pEngine->RegisterGlobalFunction("void Report(int)", asFUNCTION(Report), asCALL_CDECL);
	pEngine->RegisterGlobalFunction("void Alive(int)", asFUNCTION(Alive), asCALL_CDECL);
	cScriptOutput output;
	{
		cSqScript script("menu", pEngine, &output, 1);
		ASSERT_TRUE(script.CreateFromFile(path.wstring()));

		ASSERT_TRUE(script.CreateScriptObject("cMenu"));
		script.Run("ReadSaves()");
		script.Run("ReportSaves()");
		EXPECT_EQ(1, glReport);

		for(int i=0; i<3; ++i)
		{
			ASSERT_TRUE(script.CreateScriptObject("cMenu"));
			pEngine->GarbageCollect();
			EXPECT_EQ(1, glAlive); // nothing holds on to the old one

			glReport = -1;
			script.Run("ReportSaves()");
			EXPECT_EQ(0, glReport); // a new object
			script.Run("ReadSaves()");
			script.Run("ReportRuns()");
			EXPECT_EQ(2 + i, glReport); // the script's globals stay
		}
	}
	pEngine->ShutDownAndRelease();
	EXPECT_EQ(0, glAlive);
	std::filesystem::remove(path);
}

// GameOverHandler: Reset() leaves the screen up while a checkpoint loads, so only
// the new object the load makes takes it down.
UTEST(ScriptObject, NewObjectClearsWhatResetSkips)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "hpl_script_object_game_over.hps";
	std::ofstream(path) << R"(
bool gbLoading = false;
class cGameOver
{
	void Die() { mbShowScreen = true; gbLoading = true; }
	void Reset() { if(gbLoading==false) mbShowScreen = false; }
	void LoadDone() { gbLoading = false; }
	void ReportScreen() { Report(mbShowScreen ? 1 : 0); }
	void ReportLoading() { Report(gbLoading ? 1 : 0); }
	bool mbShowScreen = false;
}
)";
	asIScriptEngine *pEngine = asCreateScriptEngine();
	ASSERT_TRUE(pEngine != NULL);
	pEngine->RegisterGlobalFunction("void Report(int)", asFUNCTION(Report), asCALL_CDECL);
	cScriptOutput output;
	{
		cSqScript script("gameover", pEngine, &output, 1);
		ASSERT_TRUE(script.CreateFromFile(path.wstring()));
		ASSERT_TRUE(script.CreateScriptObject("cGameOver"));
		script.Run("Die()");
		script.Run("Reset()");
		script.Run("ReportScreen()");
		EXPECT_EQ(1, glReport);

		ASSERT_TRUE(script.CreateScriptObject("cGameOver"));
		script.Run("ReportLoading()");
		EXPECT_EQ(1, glReport); // the load is still known to be running
		script.Run("LoadDone()");
		script.Run("ReportScreen()");
		EXPECT_EQ(0, glReport);
	}
	pEngine->ShutDownAndRelease();
	std::filesystem::remove(path);
}
