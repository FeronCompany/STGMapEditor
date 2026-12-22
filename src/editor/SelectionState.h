#pragma once

namespace cec {
namespace editor {

// 选中状态：对象、光源、太阳、天空互斥，统一由本类维护不变量。
class SelectionState {
public:
    int selected_object_id_ = 0;
    int selected_light_ = -1;
    bool sun_selected_ = false;
    bool sky_selected_ = false;

    void clear() {
        selected_object_id_ = 0;
        selected_light_ = -1;
        sun_selected_ = false;
        sky_selected_ = false;
    }
    void selectObject(int id) {
        selected_object_id_ = id;
        selected_light_ = -1;
        sun_selected_ = false;
        sky_selected_ = false;
    }
    void selectLight(int index) {
        selected_light_ = index;
        selected_object_id_ = 0;
        sun_selected_ = false;
        sky_selected_ = false;
    }
    void selectSun() {
        sun_selected_ = true;
        selected_object_id_ = 0;
        selected_light_ = -1;
        sky_selected_ = false;
    }
    void selectSky() {
        sky_selected_ = true;
        selected_object_id_ = 0;
        selected_light_ = -1;
        sun_selected_ = false;
    }
    void clearObjectAndLight() {
        selected_object_id_ = 0;
        selected_light_ = -1;
    }
};

}  // namespace editor
}  // namespace cec