#pragma once

#include <string>

namespace cec {
namespace editor {

// 语言代码（如 "zh"、"en"），对应 locales 目录中的语言配置文件。
using Lang = std::string;

enum class Str {
    AppTitle,
    TopFps,
    AppSubtitle,
    ButtonLanguage,
    ButtonShot,
    ButtonLoad,
    ButtonSave,
    ButtonAbout,

    HeaderTools,
    ToolTerrain,
    ToolRegion,
    ToolObject,
    ToolLight,

    HeaderScene,
    SceneGrid,
    SceneVerts,
    SceneCounts,

    HeaderRegions,
    HeaderTips,
    TipOrbit,
    TipPan,
    TipZoom,
    TipTool,
    TipBrush,
    TipSave,
    TipDelete,

    StatusReady,
    BottomCamera,

    HintTerrain,
    HintRegion,
    HintObject,
    HintLight,
    CursorPos,
    RegionsHidden,

    HeaderSculpt,
    SculptRaise,
    SculptLower,
    SculptSmooth,
    SculptFlatten,
    SculptNoise,
    SliderBrushRadius,
    SliderBrushStrength,
    ButtonGenerateHills,
    ButtonFlattenAll,
    ButtonUndo,
    CheckShowRegions,
    CheckShowGrid,
    CheckAntiAlias,
    CursorHeight,
    CursorOffTerrain,
    PeakHeight,
    StatusHillsGenerated,
    StatusTerrainFlattened,

    HeaderRegionLayer,
    ButtonNewRegion,
    SliderRegionBrushRadius,
    HeaderPickRegion,
    ButtonEraseBrush,
    ButtonUndoPaint,
    StatusRegionCreated,
    StatusEraseBrush,
    ButtonDeleteRegion,
    StatusRegionDeleted,

    HeaderPrimitives,
    CategoryCustom,
    HintNoCustomObjects,
    SliderPlaceSize,
    HeaderSelection,
    ButtonNoPlacement,
    HintPickPlaceKind,
    HintObjectIdle,
    HintPlaceObject,
    HintDragObject,
    HintDeleteKey,
    HeaderSelected,
    SliderPosX,
    SliderPosZ,
    SliderRotY,
    SliderScale,
    HeaderTransform,
    TransformMove,
    TransformRotate,
    TransformScale,
    HeaderPosition,
    HeaderRotation,
    HeaderScale,
    HintGizmo,
    StatusObjectMoved,
    StatusObjectRotated,
    StatusObjectScaled,
    UndoTransform,
    HeaderColor,
    ButtonDeleteObject,
    StatusObjectDeleted,

    PrimitiveCube,
    PrimitiveSphere,
    PrimitiveCylinder,
    PrimitiveCone,
    PrimitivePyramid,
    PrimitiveTorus,

    HeaderSun,
    SliderAzimuth,
    SliderElevation,
    SliderIntensity,
    HeaderSunTint,
    HeaderPointLights,
    ButtonAddLight,
    ButtonDeleteLight,
    HeaderPickLight,
    SliderLightIntensity,
    SliderLightRadius,
    LightPosition,
    CheckShowGizmos,
    StatusLightAdded,
    StatusLightDeleted,
    StatusLightRotated,

    StatusSculpt,
    StatusPaint,
    StatusObjectSelected,
    StatusObjectPlaced,
    StatusPlaceRotate,
    StatusLightMoved,
    StatusLightSelected,
    StatusNothingToUndo,
    StatusUndone,
    StatusSceneSaved,
    StatusSceneSaveFailed,
    StatusSceneLoaded,
    StatusSceneLoadFailed,
    StatusScreenshot,
    StatusSelectionObjectDeleted,
    StatusSelectionLightDeleted,
    NameNone,

    UndoSculpt,
    UndoPaintRegion,
    UndoPlaceObject,
    UndoDeleteObject,
    UndoGenerateHills,
    UndoFlattenAll,
    UndoAddLight,
    UndoDeleteLight,
    UndoMoveLight,
    UndoTransformLight,
    UndoAdjustSun,
    HeaderRgb,
    HeaderObjectList,
    MoreObjects,
    HeaderRegionName,
    HeaderObjectName,
    HeaderLightName,
    StatusNameEmpty,
    StatusNameDuplicate,
    StatusRenamed,
    UndoRenameObject,
    UndoRenameLight,
    UndoResizeLight,
    StatusLightRadius,
    HintLightGizmo,
    HintPlaceLight,
    StatusPlacementCancelled,
    HeaderProjectMaps,
    HeaderMapName,
    ButtonNewMap,
    ButtonDeleteMap,
    DefaultProjectName,
    DefaultMapName,
    MapNamePrefix,
    StatusProjectSaved,
    StatusProjectSaveFailed,
    StatusProjectLoaded,
    StatusProjectLoadFailed,
    StatusMapCreated,
    StatusMapDeleted,
    StatusMapSwitched,
    StatusLastMapNotDeletable,
    ConfirmDeleteTitle,
    ConfirmCancel,
    ConfirmDelete,
    ConfirmDeleteMap,
    ConfirmNoUndoHint,
    AboutTitle,
    AboutProductLabel,
    AboutVersionLabel,
    AboutDeveloperLabel,
    AboutEngineLabel,
    AboutDescription,
    ButtonClose,
    MenuWindow,
    DockEmptyHint,
    MenuFile,
    MenuNewProject,
    MenuSaveAs,
    StatusProjectCreated,
    DialogLoadFailedTitle,
    DialogLoadFailedPath,
    DialogLoadFailedHint,
    ButtonOk,

    LightTypePoint,
    LightTypeSpot,
    LightTypeDirectional,
    HeaderLightType,
    HeaderLightDirection,
    SliderLightCone,
    SliderLightAttenuation,
    SliderLightDistance,
    StatusLightDirection,
    StatusSunDirection,

    ButtonSettings,
    SettingsTitle,
    SettingsShortcuts,
    SettingsResetDefaults,
    SettingsPressKey,

    ShortcutSave,
    ShortcutLoad,
    ShortcutUndo,
    ShortcutDelete,
    ShortcutToolTerrain,
    ShortcutToolRegion,
    ShortcutToolObject,
    ShortcutToggleRegions,
    ShortcutToggleLightGizmos,
    ShortcutToggleContours,
    ShortcutBrushShrink,
    ShortcutBrushGrow,
    ShortcutFocus,
    ShortcutScreenshot,
    ShortcutToggleLanguage,
    SettingsGeneral,
    SettingsAntialias,
    ProjectNameLabel,
    DialogEmptyHint,

    Count
};

// 重新扫描 locales 目录并加载全部语言配置文件。
void reload();
int languageCount();
const char* languageId(int index);
const char* languageName(int index);
int currentLanguageIndex();
void setLanguageByIndex(int index);

void setLanguage(const Lang& lang);
const Lang& language();
std::string languageCode(const Lang& lang);
bool languageIsChinese();
Lang parseLanguage(const std::string& code, const Lang& fallback);
// 跟随系统 UI 语言匹配已加载语言，否则回退到英文或首个可用语言。
Lang detectSystemLanguage();

const char* tr(Str id);
// 与 tr 相同，但支持 printf 风格格式化（文案里的 %d / %.1f 等）。
std::string trf(Str id, ...);
// 少量第三方提供的名字（如枚举名）走这里按语言二选一。
const char* pick(const char* zh, const char* en);

const char* primitiveLabel(int kind);
Str sculptModeLabel(int mode);

}  // namespace editor
}  // namespace cec
