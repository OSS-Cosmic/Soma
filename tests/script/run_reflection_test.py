#!/usr/bin/env python3
"""Run the AngelScript probe against an existing Linux release build."""
import argparse
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
BUILD = HERE.parents[1] / "build-premake"
KNOWN_SKIPS = {
    "cCamera|const cMatrixf& GetRotationMatrix()",
    "cCamera|const cMatrixf& GetMatrix()",
    *(f"{owner}|const cMatrixf& GetOnLoadTransform()" for owner in
      ("cLuxArea", "cLuxLiquidArea", "cLuxProp", "iLuxEntity", "cLuxAgent", "cLuxCritter")),
}


def build_probe(tmp):
    # Reuse the game's exact include paths, defines, objects and library order.
    commands = subprocess.check_output(
        ["make", "-f", "Soma.make", "-Bn", "verbose=1", "config=release"],
        cwd=BUILD, text=True).splitlines()
    compile_args = shlex.split(next(line for line in commands if line.startswith("g++ ")
                                    and line.endswith('/Hpl3ScriptRegister.cpp"')))
    link = shlex.split(next(line for line in commands if line.startswith("g++ -o ")))
    obj = tmp / "probe.o"
    exe = tmp / "probe"
    subprocess.run([*compile_args[:compile_args.index("-o")], "-I../soma/src/game",
                    "-g0", "-o", obj, "-c", HERE / "reflection_test.cpp"], cwd=BUILD, check=True)
    subprocess.run([*link[:2], exe, obj, *(arg for arg in link[3:] if not arg.endswith("/Main.o"))],
                   cwd=BUILD, check=True)
    return exe


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dump-api", type=Path, help="write sorted method and global declarations")
    parser.add_argument("--dump-stubs", type=Path, help="write sorted compatibility stubs")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        tmp = Path(directory)
        env = dict(os.environ, HPL_LIST_STUBS="1",
                   LD_LIBRARY_PATH=str(BUILD / "soma/Release/libs"))
        output = subprocess.check_output([build_probe(tmp)], cwd=tmp, env=env, text=True)
        log = (tmp / "hpl.log").read_text().splitlines()

    api = sorted(line[4:] for line in output.splitlines() if line.startswith("API "))
    stubs = sorted({line.split("stub: ", 1)[1] for line in log if line.startswith("[hpl3 script] stub: ")})
    skipped = {line.split("skipped: ", 1)[1] for line in log if line.startswith("[hpl3 script]   skipped: ")}
    if not api or not stubs:
        raise SystemExit("Missing script registration diagnostics")
    # The vent sequence and underwater maps need these bindings to dispatch to the game.
    for owner, signature in (
        ("cWorld", "void SetFogUnderwater("),
        ("cWorld", "int GetEnvironmentParticleNum("),
        ("cWorld", "cEnvironmentParticles@ GetEnvironmentParticles("),
        ("cEnvironmentParticles", "void SetGravityVelocity("),
        ("cEnvironmentParticles", "void SetWindVelocity("),
        ("cEnvironmentParticles", "void SetSpotLight("),
        ("cWorld", "void SetSecondaryFogColor("),
        ("cWorld", "void SetFogSkyboxTexture("),
        ("cWorld", "iTexture@ GetFogSkyboxTexture("),
        ("GLOBAL", "iTexture@ cResources_CreateTextureCubeMap("),
        ("GLOBAL", "cLuxInputHandler@ cLux_GetInputHandler("),
        ("cLuxInputHandler", "void SetRumble("),
        ("iGamepad", "void SetRumble("),
        ("GLOBAL", "void cLux_IncUnderwaterEffectUserCount("),
        ("GLOBAL", "void cLux_DecUnderwaterEffectUserCount("),
        ("GLOBAL", "bool cLux_HasUnderwaterEffectUsers("),
        ("GLOBAL", "bool cLux_GetUnderwaterEffectsActive("),
        ("GLOBAL", "void cLux_SetUnderwaterEffectsActive("),
        ("cLuxMap", "bool GetIsUnderwater("),
        ("cLuxMap", "void SetIsUnderwater("),
        ("cLuxMap", "bool IsActive("),
        ("GLOBAL", "cLuxStateMachine@ cLux_CreateEntityComponent_StateMachine("),
        ("cLuxStateMachine", "void ChangeState("),
        ("GLOBAL", "cLuxPathfinder@ cLux_CreateEntityComponent_Pathfinder("),
        ("cLuxPathfinder", "void MoveTo("),
        ("cLuxPathfinder", "void StartTrack("),
        ("cLuxPathfinder", "cAINode@ GetNodeFromName("),
        ("cLuxCharMover", "void SetSpeedState("),
        ("cLuxAgent", "float GetDistanceToPlayer("),
        ("cLuxAgent", "float GetAngleToPlayer2D("),
        ("cLuxCharMover", "void TurnToPos("),
        ("cLuxCharMover", "void SetUseMoveStateAnimations("),
        ("cLuxCharMover", "bool GetUseMoveStateAnimations("),
        ("cLuxAgent", "bool PlayerIsDetected("),
        ("cLuxAgent", "bool GetPlayerIsInLineOfSight("),
        ("cLuxCharMover", "int PlayAnimation("),
        ("cLuxMap", "iLuxEntityComponent@ GetEntityComponent("),
        ("GLOBAL", "cLuxAgent@ cLux_ToAgent("),
        ("cLuxAgent", "void SetSensesActive("),
        ("cLuxAgent", "bool GetSensesActive("),
        ("GLOBAL", "cVector3f cMath_MatrixToEulerAngles("),
        # 03_03 elevator: Cath tool pickup, light dimming, depth labels, probe distance.
        ("GLOBAL", "void Tool_PickUp("),
        ("GLOBAL", "void Tool_SetAutoHideAfterPickup("),
        ("GLOBAL", "void Tool_SetHighlightActive("),
        ("GLOBAL", "tString Tool_GetHandAnimationSuffix("),
        ("GLOBAL", "void Light_SetBrightness("),
        ("GLOBAL", "tWString cString_ReplaceStringToW("),
        ("GLOBAL", "int cString_GetLastCharPos("),
        ("iLuxEntity", "void SetVarFloat("),
        ("iLuxEntity", "float GetVarFloat("),
        ("cLuxProp", "float GetVarFloat("),
        # Prop and entity helpers used by the map scripts.
        ("GLOBAL", "void Prop_RotateToSpeed("),
        ("GLOBAL", "void Prop_StopMovement("),
        ("GLOBAL", "void Prop_DisableCollisionUntilOutsidePlayer("),
        ("GLOBAL", "void Readable_SetCloseCallback("),
        ("GLOBAL", "void Entity_SetCollide("),
        ("GLOBAL", "void Entity_SetCollideCharacter("),
        ("GLOBAL", "bool Entity_RemoveCollideCallback("),
        ("GLOBAL", "void Entity_AddTorque("),
        ("GLOBAL", "void Entity_AddForceFromEntity("),
        ("GLOBAL", "void Entity_AddImpulseFromEntity("),
        ("GLOBAL", "void Entity_WakeUp("),
        ("GLOBAL", "void Entity_SetAutoSleep("),
        ("GLOBAL", "cVector3f Entity_GetDeltaToEntity("),
        ("GLOBAL", "bool Entity_PlayerIsInFront("),
        ("GLOBAL", "cVector3f Entity_GetBodyOffset("),
        ("GLOBAL", "void Entity_SetVarVector3f("),
        ("GLOBAL", "cVector3f Entity_GetVarVector3f("),
        ("GLOBAL", "void Entity_Connect("),
        ("GLOBAL", "iLuxEntity@ Entity_CreateAtEntity("),
        ("GLOBAL", "void Entity_SetAnimationRelativeTimePosition("),
        ("GLOBAL", "void Entity_PlayProcAnimation("),
        ("GLOBAL", "void Entity_SetReflectionVisibility("),
        ("GLOBAL", "void Billboard_SetReflectionVisibility("),
        ("GLOBAL", "void FogArea_SetVisible("),
        ("GLOBAL", "void FogArea_SetVisibleInReflection("),
        ("GLOBAL", "void ParticleSystem_SetColor("),
        ("GLOBAL", "bool ParticleSystem_Exists("),
        ("GLOBAL", "bool Map_GetParticleSystemArray("),
        ("GLOBAL", "float Light_GetBrightness("),
        ("GLOBAL", "bool cLux_CheckLineOfSight("),
        ("GLOBAL", "cLuxLiquidArea@ cLux_ToLiquidArea("),
        ("cLuxProp", "void MoveLinearTo("),
        ("cLuxProp", "void MoveAngularTo("),
        ("cLuxProp", "void RotateAtSpeed("),
        ("cLuxProp", "void StopMove("),
        ("cLuxProp", "bool IsMoving("),
        ("cLuxProp", "bool GetInteractionDisabled("),
        ("cLuxProp", "bool CheckIsOnScreen("),
        ("cLuxProp", "bool GetIsDoor("),
        ("cLuxProp", "iLight@ GetLightFromName("),
        ("cLuxLiquidArea", "void MoveLinearTo("),
        ("cLuxLiquidArea", "void StopMove("),
        ("cLuxMap", "void SetTimerUserVarString("),
        ("cLuxMap", "const tString& GetTimerUserVarString("),
        ("cLuxMap", "int IncTimerUserVarInt("),
        ("cLuxMap", "float GetTimerUserVarFloat("),
        ("cMeshEntity", "void ProcPlayFadeToName("),
        # Monster AI.
        ("GLOBAL", "cLuxSoundListener@ cLux_CreateEntityComponent_SoundListener("),
        ("GLOBAL", "cLuxLightSensor@ cLux_CreateEntityComponent_LightSensor("),
        ("GLOBAL", "cLuxForceEmitter@ cLux_CreateEntityComponent_ForceEmitter("),
        ("GLOBAL", "cLuxBarkMachine@ cLux_CreateEntityComponent_BarkMachine("),
        ("GLOBAL", "cLuxEdgeGlow@ cLux_CreateEntityComponent_EdgeGlow("),
        ("cLuxSoundListener", "void SetHearRadius("),
        ("cLuxBarkMachine", "void ChangeState("),
        ("cLuxEdgeGlow", "void SetAlpha("),
        ("cLuxMap", "void BroadcastSoundHeardEvent("),
        ("cLuxAgent", "void BroadcastMessage("),
        ("cSoundEntity", "void SetParam("),
        ("cSoundEntity", "float GetParam("),
        ("cLuxCharMover", "void SetSpeedState_TurnMaxSpeed("),
        ("cLuxCharMover", "void SetSpeedState_ForwardAcc("),
        ("cLuxCharMover", "void SetMaxBackwardSpeed("),
        ("cLuxCharMover", "void SetDirection("),
        ("cLuxCharMover", "void TurnToAngles("),
        ("cLuxCharMover", "void TurnInstantlyToPos("),
        ("cLuxCharMover", "void SetBankingActive("),
        ("cLuxCharMover", "void SetUse3DMovement("),
        ("cLuxCharMover", "void SetupIdleExtra("),
        ("cLuxCharMover", "void SetWalkAnimName("),
        ("cLuxPathfinder", "cAINode@ GetNodeAtPos("),
        ("cLuxPathfinder", "cAINode@ GetNodeInPosLOS("),
        ("cLuxPathfinder", "bool BuildPathNodeArrayToPos("),
        ("cLuxPathfinder", "cAINode@ GetPathNodeArrayNode("),
        ("cLuxAgent", "cVector3f GetPlayerHeadPos("),
        ("cLuxAgent", "void SetCheckForDoors("),
        ("cLuxAgent", "void SetAlignEntityWithGroundRay("),
        ("cLuxAgent", "void SetAutoDisableWhenOutOfSightActive("),
        ("cLuxAgent", "float GetDistanceToGround("),
        ("cLuxAgent", "void GetEntityIsInPlayerLineOfSight("),
        ("cLuxCritter", "cVector3f GetPlayerFeetPos("),
        ("cLuxCritter", "bool GetPlayerIsInLineOfSight("),
        ("iCharacterBody", "void SetRoll("),
        # Saved games.
        ("GLOBAL", "cLuxSaveHandler@ cLux_GetSaveHandler("),
        ("cLuxSaveHandler", "bool AutoSave("),
        ("cLuxSaveHandler", "bool HasLoadError("),
        ("cLuxSaveHandler", "bool GetSaveFiles("),
        ("cLuxSaveHandler", "void DeleteSaveFile("),
        ("cLuxSaveHandler", "void SaveGameToFile("),
        ("cLuxSaveHandler", "void LoadGameFromFile("),
        ("cLuxSaveHandler", "void DelayedSaveGameToFile("),
        ("cLuxSaveHandler", "void DelayedLoadGameFromFile("),
        ("cLuxSaveHandler", "bool IsDoneLoadingHeader("),
        ("cLuxSaveHandler", "void ContinueLoading("),
        ("cLuxSaveHandler", "bool IsDoneLoadingSavedGame("),
        ("cLuxSaveHandler", "void StartLoadedGame("),
        # World effects and collide groups.
        ("cWorld", "cLightDirectional@ GetDirectionalLight("),
        ("cWorld", "void SetDirectionalLightActive("),
        ("cWorld", "bool GetDirectionalLightActive("),
        ("cLightDirectional", "void SetDirection("),
        ("cLightDirectional", "const cVector3f& GetDirection("),
        ("cLightDirectional", "void SetAmbientColorSky("),
        ("cLightDirectional", "const cColor& GetAmbientColorGround("),
        ("cWorld", "void SetSkyBoxBrightness("),
        ("cWorld", "float GetSkyBoxBrightness("),
        ("cWorld", "const cColor& GetSkyBoxColor("),
        ("cWorld", "void SetTerrainActive("),
        ("cLuxMap", "uint GetCollideFlag("),
        ("cLuxMap", "void SetPlayerTerrainCollision("),
        ("cEnvironmentParticles", "void AddClipArea("),
        ("cEnvironmentParticles", "void RemoveClipArea("),
        ("GLOBAL", "iXmlDocument@ cResources_LoadXmlDocument("),
        ("GLOBAL", "void cResources_DestroyXmlDocument("),
        ("GLOBAL", "tWString cString_GetDecodedString("),
        ("iXmlDocument", "cXmlElement@ GetFirstElement("),
        ("iXmlDocument", "const tString& GetValue("),
        ("iXmlNode", "cXmlElement@ ToElement("),
        ("cXmlElement", "cXmlNodeListIterator@ GetChildIterator("),
        ("cXmlElement", "tString GetAttributeString("),
        ("cXmlElement", "cXmlText@ GetFirstText("),
        ("cXmlText", "const tString& GetValue("),
        ("cXmlNodeListIterator", "iXmlNode@ Next("),
        # Sounds, triggers, monsters, monitors and on-screen text that used to be silent stubs.
        ("GLOBAL", "bool cLux_PlayGuiSoundDataEx("),
        ("cLuxSoundscapeHandler", "const tString& GetCurrentSoundPrefix("),
        ("cWorld", "cSoundEntityIterator@ GetSoundEntityIterator("),
        ("cSoundEntity", "void FadeVolumeMul("),
        ("GLOBAL", "float cSound_GetMusicVolumeMul("),
        ("GLOBAL", "void cSound_FadeMusicVolumeMul("),
        ("GLOBAL", "bool cMath_CheckPlaneLineIntersection("),
        ("GLOBAL", "bool cMath_CheckPointInBVIntersection("),
        ("GLOBAL", "void cLux_Exit("),
        ("cLuxAgent", "void DoDamageBox("),
        ("iPhysicsWorld", "bool CheckShapeWorldCollision("),
        ("cLuxMusicHandler", "void AddDynamicTrack("),
        ("cLuxMusicHandler", "void RemoveDynamicTrack("),
        ("cLuxMap", "bool GetTimersNamed("),
        ("cLuxGuiHandler", "void CreateCameraTexture("),
        ("cLuxGuiHandler", "void AttachCameraTextureToEntity("),
        ("cLuxProp", "cLensFlare@ GetLensFlareFromName("),
        ("cWorld", "cLensFlareIterator@ GetLensFlareIterator("),
        ("cLuxInputHandler", "void LoadKeyConfig("),
        ("cLuxInputHandler", "bool IsYAxisInverted("),
        ("cConfigFile", "void EraseValue("),
        ("cAINodeContainer", "cAINodeIterator@ GetNodeIterator("),
        ("iFontData", "void GetWordWrapRows("),
        ("cGuiSet", "void DrawFontEx("),
        ("GLOBAL", "float cLux_GetStringDuration("),
        ("GLOBAL", "void cLux_GetTextCatAndEntryFromString("),
        ("cLuxArea", "void SetForceLookAtCheck("),
        ("cScriptStringSet", "int Count("),
        # Map transfers, tentacles, and materials and text boxes made by scripts.
        ("GLOBAL", "void cLux_PreloadMap("),
        ("GLOBAL", "bool cLux_IsStreamingMap("),
        ("GLOBAL", "cLuxMap@ cLux_GetPreloadMap("),
        ("GLOBAL", "bool cLux_MapChangeIsTransfer("),
        ("cLuxProp", "void SetAllowMapTransfer("),
        ("cWorld", "iRopeEntity@ CreateRopeEntity("),
        ("cWorld", "void DestroyRopeEntity("),
        ("iRopeEntity", "void SetMaterial("),
        ("iRopeEntity", "void SetScriptableIsSaved("),
        ("iPhysicsRope", "void SetPhysicsActive("),
        ("iPhysicsRope", "void UpdateConstraints("),
        ("iPhysicsRope", "cVerletParticle@ GetParticle("),
        ("GLOBAL", "cMaterial@ cResources_CreateMaterial("),
        ("cSubMeshEntity", "void SetCustomMaterial("),
        ("cGuiSet", "cWidgetTextBox@ CreateWidgetTextBox("),
    ):
        prefix = "" if owner == "GLOBAL" else owner + "::"
        if (not any(line.startswith(f"{owner} {signature}") for line in api)
                or any(line.startswith(prefix + signature) for line in stubs)):
            raise SystemExit(f"Missing native binding for {prefix}{signature}")
    if skipped - KNOWN_SKIPS:
        raise SystemExit(f"New invalid declarations: {sorted(skipped - KNOWN_SKIPS)}")
    for line in log:
        if line.startswith("[hpl3 script] unimplemented:"):
            raise SystemExit(line)
    for path, lines in ((args.dump_api, api), (args.dump_stubs, stubs)):
        if path:
            path.write_text("\n".join(lines) + "\n")
    print(f"Reflection passed with {len(api)} methods and globals, {len(stubs)} stubs, "
          f"{len(skipped)} known skips")


if __name__ == "__main__":
    main()
