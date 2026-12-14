#include "I18n.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstdarg>
#include <cstdio>

#include "cec/core/Terrain.h"
#include "cec/core/World.h"

namespace cec {
namespace editor {

namespace detail_i18n {

constexpr int kStrCount = static_cast<int>(Str::Count);

// 字符串表：索引与 Str 一一对应，新增语言在这里加一列即可。
const char* const kZh[kStrCount] = {
    // AppTitle
    "STG 地图编辑器",
    // TopFps
    "FPS %.0f  渲染 %.0f",
    // AppSubtitle
    "CreatorEngineCore Demo",
    // ButtonLanguage
    "EN",
    // ButtonShot
    "截图 F12",
    // ButtonLoad
    "读取",
    // ButtonSave
    "保存",

    // HeaderTools

    "工具",
    // ToolTerrain
    "地形",
    // ToolRegion
    "行政区",
    // ToolObject
    "物体",
    // ToolLight
    "光源",

    // HeaderScene

    "场景概览",
    // SceneGrid
    "网格  %d x %d  格（%.1f 米）",
    // SceneVerts
    "顶点  %d   地形范围  %.0f x %.0f 米",
    // SceneCounts
    "物体 %d   行政区 %d   点光源 %d",

    // HeaderRegions

    "行政区列表",
    // HeaderTips
    "操作提示",
    // TipOrbit
    "右键拖动：旋转视角",
    // TipPan
    "中键拖动：平移视角",
    // TipZoom
    "滚轮：缩放",
    // TipTool
    "1-4：切换工具",
    // TipBrush
    "Shift+笔刷：反向操作",
    // TipSave
    "Ctrl+Z 撤销 / Ctrl+S 保存",
    // TipDelete
    "Delete：删除选中对象",

    // StatusReady

    "就绪",
    // BottomCamera
    "目标 (%.0f, %.0f, %.0f)  距离 %.0f  俯仰 %.0f°  区域带 %.0f m  帧 %.1f ms",

    // HintTerrain

    "左键雕刻地形 · Shift 反向 · [ ] 调整笔刷",
    // HintRegion
    "左键绘制行政区 · Shift 擦除 · G 切换显示",
    // HintObject
    "左键放置物体 · 点击并拖动已放置对象",
    // HintLight
    "左键选中光源并拖动 · Shift+左键 新建点光源",
    // CursorPos
    "光标 (%.1f, %.2f, %.1f)",
    // RegionsHidden
    "行政区已隐藏 (G)",

    // HeaderSculpt

    "雕刻模式",
    // SculptRaise
    "抬升",
    // SculptLower
    "压低",
    // SculptSmooth
    "平滑",
    // SculptFlatten
    "压平",
    // SculptNoise
    "噪波",
    // SliderBrushRadius
    "笔刷半径",
    // SliderBrushStrength
    "笔刷强度",
    // ButtonGenerateHills
    "生成丘陵",
    // ButtonFlattenAll
    "全部压平",
    // ButtonUndo
    "撤销 (%d)",
    // CheckShowRegions
    "显示行政区划图层",
    // CheckShowGrid
    "显示编辑网格",
    // CheckAntiAlias
    "画面抗锯齿",
    // CursorHeight
    "光标高度 %.2f 米",
    // CursorOffTerrain
    "光标未落在地形上",
    // PeakHeight
    "最高点 %.1f 米",
    // StatusHillsGenerated
    "已生成随机丘陵",
    // StatusTerrainFlattened
    "地形已压平",

    // HeaderRegionLayer

    "行政区划图层",
    // ButtonNewRegion
    "＋ 新建行政区",
    // SliderRegionBrushRadius
    "笔刷半径",
    // HeaderPickRegion
    "选择绘制的行政区",
    // ButtonEraseBrush
    "擦除笔刷",
    // ButtonUndoPaint
    "撤销绘制",
    // StatusRegionCreated
    "新建行政区 %s",
    // StatusEraseBrush
    "已切换到擦除笔刷（区域 0）",

    // HeaderPrimitives

    "基础物体",
    // SliderPlaceSize
    "放置尺寸",
    // HeaderSelection
    "选中对象",
    // ButtonNoPlacement
    "不放置（仅选择 / 拖动）",
    // HintPickPlaceKind
    "先在上方选择要放置的物体类型",
    // HintObjectIdle
    "未选择放置类型 · 左键仅选中或拖动物体",
    // HintPlaceObject
    "左键点击地面放置物体",
    // HintDragObject
    "左键点击已放置对象可选中并拖动",
    // HintDeleteKey
    "Delete 删除选中对象",
    // HeaderSelected
    "选中 #%d %s",
    // SliderPosX
    "位置 X",
    // SliderPosZ
    "位置 Z",
    // SliderRotY
    "绕 Y 旋转",
    // SliderScale
    "缩放",
    // HeaderTransform
    "变换工具",
    // TransformMove
    "移动",
    // TransformRotate
    "旋转",
    // TransformScale
    "缩放",
    // HeaderPosition
    "位置（X / Y / Z）",
    // HeaderRotation
    "旋转角度（X / Y / Z）",
    // HeaderScale
    "缩放（X / Y / Z）",
    // HintGizmo
    "拖动坐标轴做变换 · Shift 吸附 · 也可直接改数值",
    // StatusObjectMoved
    "移动物体到 (%.2f, %.2f, %.2f)",
    // StatusObjectRotated
    "旋转 (%.1f°, %.1f°, %.1f°)",
    // StatusObjectScaled
    "缩放 (%.2f, %.2f, %.2f)",
    // UndoTransform
    "变换物体",
    // HeaderColor
    "颜色",
    // ButtonDeleteObject
    "删除选中对象",
    // StatusObjectDeleted
    "已删除选中对象",

    // PrimitiveCube

    "立方体",
    // PrimitiveSphere
    "球体",
    // PrimitiveCylinder
    "圆柱",
    // PrimitiveCone
    "圆锥",
    // PrimitivePyramid
    "棱锥",
    // PrimitiveTorus
    "圆环",

    // HeaderSun

    "太阳光",
    // SliderAzimuth
    "方位角",
    // SliderElevation
    "高度角",
    // SliderIntensity
    "强度",
    // HeaderSunTint
    "太阳色温",
    // HeaderPointLights
    "点光源 (%d)",
    // ButtonAddLight
    "添加光源",
    // ButtonDeleteLight
    "删除光源",
    // HeaderPickLight
    "选择光源",
    // SliderLightIntensity
    "强度",
    // SliderLightRadius
    "影响半径",
    // LightPosition
    "位置 (%.1f, %.1f, %.1f)",
    // CheckShowGizmos
    "显示光源与太阳方向",
    // StatusLightAdded
    "添加点光源 #%d",
    // StatusLightDeleted
    "已删除点光源",

    // StatusSculpt

    "雕刻 %s：修改 %d 个顶点，光标高度 %.2f 米",
    // StatusPaint
    "绘制 %s：本帧 %d 个格子",
    // StatusObjectSelected
    "选中物体 #%d",
    // StatusObjectPlaced
    "放置 %s #%d",
    // StatusLightMoved
    "移动点光源 #%d 到 (%.1f, %.1f, %.1f)",
    // StatusLightSelected
    "已选中点光源 #%d（按住拖动可移动）",
    // StatusNothingToUndo
    "没有可撤销的操作",
    // StatusUndone
    "已撤销：%s",
    // StatusSceneSaved
    "场景已保存：%s",
    // StatusSceneSaveFailed
    "保存失败：%s",
    // StatusSceneLoaded
    "场景已读取：%s",
    // StatusSceneLoadFailed
    "读取失败：%s",
    // StatusScreenshot
    "截图已输出：%s",
    // StatusSelectionObjectDeleted
    "已删除选中的物体",
    // StatusSelectionLightDeleted
    "已删除选中的点光源",
    // NameNone
    "无",

    // UndoSculpt

    "地形雕刻",
    // UndoPaintRegion
    "绘制行政区",
    // UndoPlaceObject
    "放置物体",
    // UndoDeleteObject
    "删除物体",
    // UndoGenerateHills
    "生成丘陵",
    // UndoFlattenAll
    "全部压平",
    // UndoAddLight
    "添加点光源",
    // UndoDeleteLight
    "删除点光源",
    // UndoMoveLight
    "移动点光源",
};

const char* const kEn[kStrCount] = {
    // AppTitle
    "STG Map Editor",
    // TopFps
    "FPS %.0f  render %.0f",
    // AppSubtitle
    "CreatorEngineCore Demo",
    // ButtonLanguage
    "中文",
    // ButtonShot
    "Shot F12",
    // ButtonLoad
    "Load",
    // ButtonSave
    "Save",

    // HeaderTools

    "Tools",
    // ToolTerrain
    "Terrain",
    // ToolRegion
    "Regions",
    // ToolObject
    "Objects",
    // ToolLight
    "Lights",

    // HeaderScene

    "Scene overview",
    // SceneGrid
    "Grid  %d x %d cells  (%.1f m)",
    // SceneVerts
    "Vertices  %d   Extent  %.0f x %.0f m",
    // SceneCounts
    "Objects %d   Regions %d   Lights %d",

    // HeaderRegions

    "Region list",
    // HeaderTips
    "Controls",
    // TipOrbit
    "Right drag: orbit",
    // TipPan
    "Middle drag: pan",
    // TipZoom
    "Wheel: zoom",
    // TipTool
    "1-4: switch tool",
    // TipBrush
    "Shift+brush: invert",
    // TipSave
    "Ctrl+Z undo / Ctrl+S save",
    // TipDelete
    "Delete: remove selection",

    // StatusReady

    "Ready",
    // BottomCamera
    "Target (%.0f, %.0f, %.0f)   Dist %.0f   Pitch %.0f deg   Band %.0f m   Frame %.1f ms",

    // HintTerrain

    "LMB sculpt · Shift invert · [ ] brush size",
    // HintRegion
    "LMB paint region · Shift erase · G toggle",
    // HintObject
    "LMB place object · click and drag to move",
    // HintLight
    "LMB pick light and drag · Shift+LMB new light",
    // CursorPos
    "Cursor (%.1f, %.2f, %.1f)",
    // RegionsHidden
    "Regions hidden (G)",

    // HeaderSculpt

    "Sculpt mode",
    // SculptRaise
    "Raise",
    // SculptLower
    "Lower",
    // SculptSmooth
    "Smooth",
    // SculptFlatten
    "Flatten",
    // SculptNoise
    "Noise",
    // SliderBrushRadius
    "Brush radius",
    // SliderBrushStrength
    "Brush strength",
    // ButtonGenerateHills
    "Generate hills",
    // ButtonFlattenAll
    "Flatten all",
    // ButtonUndo
    "Undo (%d)",
    // CheckShowRegions
    "Show region overlay",
    // CheckShowGrid
    "Show edit grid",
    // CheckAntiAlias
    "Anti-aliasing",
    // CursorHeight
    "Cursor height %.2f m",
    // CursorOffTerrain
    "Cursor is not over the terrain",
    // PeakHeight
    "Peak %.1f m",
    // StatusHillsGenerated
    "Random hills generated",
    // StatusTerrainFlattened
    "Terrain flattened",

    // HeaderRegionLayer

    "Region layer",
    // ButtonNewRegion
    "+ New region",
    // SliderRegionBrushRadius
    "Brush radius",
    // HeaderPickRegion
    "Region to paint",
    // ButtonEraseBrush
    "Erase brush",
    // ButtonUndoPaint
    "Undo paint",
    // StatusRegionCreated
    "New region %s",
    // StatusEraseBrush
    "Switched to erase brush (region 0)",

    // HeaderPrimitives

    "Primitives",
    // SliderPlaceSize
    "Place size",
    // HeaderSelection
    "Selection",
    // ButtonNoPlacement
    "No placement (select / drag only)",
    // HintPickPlaceKind
    "Pick a primitive above to place",
    // HintObjectIdle
    "No placement type · LMB selects or drags only",
    // HintPlaceObject
    "Left click the terrain to place",
    // HintDragObject
    "Left click an object to select and drag",
    // HintDeleteKey
    "Delete removes the selection",
    // HeaderSelected
    "Selected #%d %s",
    // SliderPosX
    "Position X",
    // SliderPosZ
    "Position Z",
    // SliderRotY
    "Rotate Y",
    // SliderScale
    "Scale",
    // HeaderTransform
    "Transform",
    // TransformMove
    "Move",
    // TransformRotate
    "Rotate",
    // TransformScale
    "Scale",
    // HeaderPosition
    "Position (X / Y / Z)",
    // HeaderRotation
    "Rotation (X / Y / Z)",
    // HeaderScale
    "Scale (X / Y / Z)",
    // HintGizmo
    "Drag an axis to transform · Shift snaps · or type values",
    // StatusObjectMoved
    "Moved object to (%.2f, %.2f, %.2f)",
    // StatusObjectRotated
    "Rotation (%.1f, %.1f, %.1f deg)",
    // StatusObjectScaled
    "Scale (%.2f, %.2f, %.2f)",
    // UndoTransform
    "Transform object",
    // HeaderColor
    "Color",
    // ButtonDeleteObject
    "Delete object",
    // StatusObjectDeleted
    "Object deleted",

    // PrimitiveCube

    "Cube",
    // PrimitiveSphere
    "Sphere",
    // PrimitiveCylinder
    "Cylinder",
    // PrimitiveCone
    "Cone",
    // PrimitivePyramid
    "Pyramid",
    // PrimitiveTorus
    "Torus",

    // HeaderSun

    "Sun",
    // SliderAzimuth
    "Azimuth",
    // SliderElevation
    "Elevation",
    // SliderIntensity
    "Intensity",
    // HeaderSunTint
    "Sun tint",
    // HeaderPointLights
    "Point lights (%d)",
    // ButtonAddLight
    "Add light",
    // ButtonDeleteLight
    "Delete light",
    // HeaderPickLight
    "Select light",
    // SliderLightIntensity
    "Intensity",
    // SliderLightRadius
    "Influence radius",
    // LightPosition
    "Position (%.1f, %.1f, %.1f)",
    // CheckShowGizmos
    "Show lights and sun",
    // StatusLightAdded
    "Added point light #%d",
    // StatusLightDeleted
    "Point light deleted",

    // StatusSculpt

    "Sculpt %s: %d vertices, height %.2f m",
    // StatusPaint
    "Paint %s: %d cells",
    // StatusObjectSelected
    "Selected object #%d",
    // StatusObjectPlaced
    "Placed %s #%d",
    // StatusLightMoved
    "Moved point light #%d to (%.1f, %.1f, %.1f)",
    // StatusLightSelected
    "Selected point light #%d (drag to move)",
    // StatusNothingToUndo
    "Nothing to undo",
    // StatusUndone
    "Undone: %s",
    // StatusSceneSaved
    "Scene saved: %s",
    // StatusSceneSaveFailed
    "Save failed: %s",
    // StatusSceneLoaded
    "Scene loaded: %s",
    // StatusSceneLoadFailed
    "Load failed: %s",
    // StatusScreenshot
    "Screenshot written: %s",
    // StatusSelectionObjectDeleted
    "Selected object deleted",
    // StatusSelectionLightDeleted
    "Selected point light deleted",
    // NameNone
    "None",

    // UndoSculpt

    "Sculpt terrain",
    // UndoPaintRegion
    "Paint region",
    // UndoPlaceObject
    "Place object",
    // UndoDeleteObject
    "Delete object",
    // UndoGenerateHills
    "Generate hills",
    // UndoFlattenAll
    "Flatten all",
    // UndoAddLight
    "Add point light",
    // UndoDeleteLight
    "Delete point light",
    // UndoMoveLight
    "Move point light",
};

static_assert(sizeof(kZh) / sizeof(kZh[0]) == static_cast<size_t>(kStrCount), "zh string table out of sync with Str");
static_assert(sizeof(kEn) / sizeof(kEn[0]) == static_cast<size_t>(kStrCount), "en string table out of sync with Str");

const char* const* tableFor(Lang lang) { return (lang == Lang::En) ? kEn : kZh; }

Lang g_language = Lang::Zh;

}  // namespace detail_i18n
using namespace detail_i18n;

void setLanguage(Lang lang) { g_language = lang; }

Lang language() { return g_language; }

const char* languageCode(Lang lang) { return (lang == Lang::En) ? "en" : "zh"; }

Lang parseLanguage(const std::string& code, Lang fallback) {
    if (code == "en" || code == "EN" || code == "en-US" || code == "en_US") return Lang::En;
    if (code == "zh" || code == "ZH" || code == "zh-CN" || code == "zh_CN") return Lang::Zh;
    return fallback;
}

Lang detectSystemLanguage() {
    // LANGID 低 10 位是主语言 ID，0x04 为中文。
    LANGID lang_id = GetUserDefaultUILanguage();
    return ((lang_id & 0x3ff) == 0x04) ? Lang::Zh : Lang::En;
}

const char* tr(Str id) {
    int index = static_cast<int>(id);
    if (index < 0 || index >= kStrCount) return "";
    return tableFor(g_language)[index];
}

std::string trf(Str id, ...) {
    char buffer[512];
    va_list args;
    va_start(args, id);
    vsnprintf(buffer, sizeof(buffer), tr(id), args);
    va_end(args);
    return std::string(buffer);
}

const char* pick(const char* zh, const char* en) { return (g_language == Lang::En) ? en : zh; }

Str sculptModeLabel(int mode) {
    switch (static_cast<core::SculptMode>(mode)) {
        case core::SculptMode::Raise: return Str::SculptRaise;
        case core::SculptMode::Lower: return Str::SculptLower;
        case core::SculptMode::Smooth: return Str::SculptSmooth;
        case core::SculptMode::Flatten: return Str::SculptFlatten;
        case core::SculptMode::Noise: return Str::SculptNoise;
    }
    return Str::SculptRaise;
}

const char* primitiveLabel(int kind) {
    switch (static_cast<core::PrimitiveKind>(kind)) {
        case core::PrimitiveKind::Cube: return tr(Str::PrimitiveCube);
        case core::PrimitiveKind::Sphere: return tr(Str::PrimitiveSphere);
        case core::PrimitiveKind::Cylinder: return tr(Str::PrimitiveCylinder);
        case core::PrimitiveKind::Cone: return tr(Str::PrimitiveCone);
        case core::PrimitiveKind::Pyramid: return tr(Str::PrimitivePyramid);
        case core::PrimitiveKind::Torus: return tr(Str::PrimitiveTorus);
    }
    return core::primitiveKindName(static_cast<core::PrimitiveKind>(kind));
}

}  // namespace editor
}  // namespace cec
