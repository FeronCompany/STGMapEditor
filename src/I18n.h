#pragma once

#include <string>

namespace cec {
namespace editor {

// 目前支持中文 / 英文两套文案，后续加语言只需在 I18n.cpp 的字符串表里加一列。
enum class Lang { Zh = 0, En };

enum class Str {
    AppTitle,
    TopFps,
    AppSubtitle,
    ButtonLanguage,
    ButtonShot,
    ButtonLoad,
    ButtonSave,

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

    HeaderPrimitives,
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

    StatusSculpt,
    StatusPaint,
    StatusObjectSelected,
    StatusObjectPlaced,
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

    Count
};

void setLanguage(Lang lang);
Lang language();
const char* languageCode(Lang lang);
Lang parseLanguage(const std::string& code, Lang fallback);
// 跟随系统 UI 语言：中文系统 → 中文，其余 → 英文。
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
