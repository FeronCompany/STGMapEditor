#include <cstdio>
#include <memory>

#include "ui/Ui.h"
#include "ui/UiNode.h"
#include "ui/UiScrollView.h"

namespace {

using cec::core::InputState;
using cec::core::Ui;
using cec::core::UiClipNode;
using cec::core::UiGroupNode;
using cec::core::UiNode;
using cec::core::UiScrollView;

int failures = 0;

void check(bool condition, const char* name) {
    if (condition) {
        std::printf("[ ok ] %s\n", name);
        return;
    }
    ++failures;
    std::printf("[FAIL] %s\n", name);
}

class BoundsNode : public UiNode {
public:
    BoundsNode(int x, int y, int w, int h) { setBounds(x, y, w, h); }
};

class LayoutProbe : public BoundsNode {
public:
    LayoutProbe(int x, int y, int w, int h) : BoundsNode(x, y, w, h) {}
    int layouts = 0;
    int child_x = -1;

protected:
    void layoutSelf() override {
        ++layouts;
        if (!children().empty()) child_x = children()[0]->x();
    }
};

class ClickProbeNode : public UiNode {
public:
    int input_clicks = 0;
    int draw_clicks = 0;

protected:
    void drawSelf(Ui& ui) override {
        if (!ui.button(900001, 4, 4, 32, 20, "probe")) return;
        if (ui.isInputPhase()) ++input_clicks;
        if (ui.isDrawPhase()) ++draw_clicks;
    }
};

class SplitProbeNode : public UiNode {
public:
    int input_hits = 0;
    int draw_hits = 0;
    int fallback_draw_hits = 0;

protected:
    void drawSelf(Ui& ui) override {
        (void)ui;
        ++draw_hits;
    }
    void inputSelf(Ui& ui) override {
        (void)ui;
        ++input_hits;
    }
};

class FallbackProbeNode : public UiNode {
public:
    int draw_hits = 0;

protected:
    void drawSelf(Ui& ui) override {
        (void)ui;
        ++draw_hits;
    }
};

void testClipAndHit(Ui& ui, InputState& input) {
    unsigned char pixels[64 * 64 * 4] = {};
    input.mouse.x = 40;
    input.mouse.y = 20;
    ui.beginFrame(pixels, 64, 64, input, nullptr);
    check(ui.mouseOver(0, 0, 64, 64), "unclipped mouse inside rect hits");
    ui.pushClipRect(0, 0, 32, 32);
    check(!ui.mouseOver(0, 0, 64, 64), "clip rejects mouse inside rect but outside viewport");
    ui.popClipRect();
    check(ui.mouseOver(0, 0, 64, 64), "pop restores unclipped state");
    ui.pushClipRect(0, 0, 50, 50);
    check(ui.mouseOver(0, 0, 64, 64), "mouse inside clip hits overlapping rect");
    ui.pushClipRect(30, 30, 20, 20);
    check(!ui.mouseOver(0, 0, 64, 64), "nested clip intersects and rejects outside");
    ui.popClipRect();
    check(ui.mouseOver(0, 0, 64, 64), "pop restores unclipped state");
    ui.endFrame();
}

void testEmptyClipStillBlocks(Ui& ui, InputState& input) {
    unsigned char pixels[32 * 32 * 4] = {};
    input.mouse.x = 5;
    input.mouse.y = 5;
    ui.beginFrame(pixels, 32, 32, input, nullptr);
    ui.pushClipRect(0, 0, 10, 10);
    ui.pushClipRect(20, 20, 10, 10);
    check(!ui.mouseOver(0, 0, 32, 32), "empty intersection blocks hit");
    ui.popClipRect();
    check(ui.mouseOver(0, 0, 32, 32), "restore clip after empty intersection");
    ui.popClipRect();
    ui.endFrame();
}

void testLayoutTraversal(Ui& ui) {
    unsigned char pixels[32 * 32 * 4] = {};
    InputState input;
    ui.beginFrame(pixels, 32, 32, input, nullptr);
    UiGroupNode root;
    root.setBounds(4, 6, 20, 22);
    LayoutProbe* child = static_cast<LayoutProbe*>(root.addChild(std::make_unique<LayoutProbe>(0, 5, 8, 9)));
    root.layout();
    check(child->layouts == 1, "layout traverses children");
    UiClipNode clip;
    clip.setBounds(1, 2, 10, 11);
    LayoutProbe* clipped = static_cast<LayoutProbe*>(clip.addChild(std::make_unique<LayoutProbe>(0, 5, 8, 9)));
    clip.layout();
    check(clipped->layouts == 1, "clip container lays out children");
    ui.endFrame();
}

void testScrollView(InputState& input) {
    UiScrollView view;
    view.setBounds(0, 0, 40, 20);
    view.setContentHeight(100.0f);
    view.setRowStep(10.0f);
    input.mouse.x = 10;
    input.mouse.y = 10;
    input.mouse.wheel = -1;
    view.update(input, 0.0f);
    check(view.scroll() == 10.0f, "scroll view owns wheel scrolling");
    input.mouse.x = 100;
    view.update(input, 0.0f);
    check(view.scroll() == 10.0f, "scroll view ignores wheel outside its viewport");
    view.setScroll(1000.0f);
    check(view.scroll() == 80.0f, "scroll view clamps to content height");
    view.setContentHeight(10.0f);
    check(view.scroll() == 0.0f, "scroll view clamps when content shrinks");

    UiScrollView horizontal;
    horizontal.setHorizontal(true);
    horizontal.setBounds(0, 0, 40, 20);
    horizontal.setContentWidth(100.0f);
    horizontal.setRowStep(10.0f);
    input.mouse.x = 10;
    input.mouse.y = 10;
    input.mouse.wheel = -1;
    horizontal.update(input, 0.0f);
    check(horizontal.scroll() == 10.0f, "horizontal scroll view owns wheel scrolling");
    horizontal.setScroll(1000.0f);
    check(horizontal.scroll() == 60.0f, "horizontal scroll view clamps to content width");
    horizontal.setContentWidth(10.0f);
    check(horizontal.scroll() == 0.0f, "horizontal scroll view clamps when content shrinks");

    UiScrollView consumer;
    consumer.setBounds(0, 0, 40, 20);
    consumer.setContentHeight(200.0f);
    input.mouse.x = 10;
    input.mouse.y = 10;
    input.mouse.wheel = -1;
    input.wheel_consumed = false;
    consumer.update(input, 0.0f);
    check(input.wheel_consumed, "update phase marks wheel consumed over scroll view");
    input.wheel_consumed = false;
    input.mouse.x = 100;
    consumer.update(input, 0.0f);
    check(!input.wheel_consumed, "scroll view does not consume wheel outside viewport");
    input.mouse.x = 10;
    input.mouse.wheel = 0;
    input.wheel_consumed = false;
    consumer.update(input, 0.0f);
    check(!input.wheel_consumed, "scroll view ignores empty wheel events");
}

void testHorizontalScrollBar(Ui& ui) {
    unsigned char pixels[128 * 64 * 4] = {};
    InputState input;
    UiScrollView view;
    view.setHorizontal(true);
    view.setHorizontalBarThickness(4);
    view.setBounds(8, 10, 80, 22);
    view.setContentWidth(200.0f);
    view.setContentHeight(20.0f);
    const auto beginInput = [&](bool left, bool pressed, int x, int y) {
        input.mouse.x = x;
        input.mouse.y = y;
        input.mouse.left = left;
        input.mouse.left_pressed = pressed;
        input.mouse.left_released = false;
        ui.beginInputFrame(pixels, 128, 64, input, nullptr);
    };
    // 轨道 x=8..83, y=28..31；内容宽度 200、视口 80 ⇒ 滑块宽 30、行程 46、最大滚动 120。
    beginInput(true, true, 30, 30);  // 落在起点滑块 x=8..37 内，抓取偏移 22
    view.input(ui);
    check(view.draggingScrollBar(), "horizontal bar press grabs the thumb in input phase");
    check(ui.wantsHandCursor(), "horizontal bar press sets hand cursor in input phase");
    check(view.scroll() == 0.0f, "pressing the thumb at rest keeps the scroll position");
    ui.beginDrawPass();
    view.draw(ui);
    view.draw(ui);
    ui.endFrame();
    check(view.scroll() == 0.0f && view.draggingScrollBar(), "draw passes do not mutate drag state");

    beginInput(true, false, 100, 30);  // 向右拖过头，钳制到行程末端
    view.input(ui);
    check(view.draggingScrollBar(), "hold-drag continues in input phase");
    check(view.scroll() == 120.0f, "dragging past the track clamps to maximum scroll");
    ui.beginDrawPass();
    view.draw(ui);
    view.draw(ui);
    ui.endFrame();
    check(view.scroll() == 120.0f && view.draggingScrollBar(), "draw passes keep the dragged scroll position");

    beginInput(false, false, 100, 30);
    view.input(ui);
    check(!view.draggingScrollBar(), "releasing the mouse ends the bar drag in input phase");
    check(view.scroll() == 120.0f, "release keeps the scroll position");
    ui.endFrame();

    beginInput(true, true, 30, 30);  // 末端滑块在 x=54..83，点击轨道空白处
    view.input(ui);
    check(view.draggingScrollBar(), "clicking the track starts a drag");
    const float centered = view.scroll();
    check(centered > 0.0f && centered < 120.0f, "clicking the track centers the thumb at the cursor");
    ui.beginDrawPass();
    view.draw(ui);
    ui.endFrame();

    beginInput(false, false, 30, 30);  // 先释放上一个拖动
    view.input(ui);
    check(!view.draggingScrollBar(), "releasing the track click ends that drag");
    beginInput(true, true, 2, 2);  // 视口外
    view.input(ui);
    check(!view.draggingScrollBar(), "pressing outside the viewport does not grab the bar");
    ui.endFrame();

    beginInput(true, true, 20, 30);  // 命中滑块后拖出视口
    view.input(ui);
    check(view.draggingScrollBar(), "pressing the thumb again grabs it");
    beginInput(true, false, 120, 30);
    view.input(ui);
    check(view.draggingScrollBar(), "dragging continues after the pointer leaves the viewport");
    check(view.scroll() == 120.0f, "leaving the viewport clamps the dragged thumb to the end");
    beginInput(false, false, 120, 30);
    view.input(ui);
    check(!view.draggingScrollBar(), "release outside the viewport still ends the drag");
    ui.endFrame();

    InputState no_bar_input;
    UiScrollView short_view;
    short_view.setHorizontal(true);
    short_view.setBounds(8, 10, 80, 22);
    short_view.setContentWidth(40.0f);
    no_bar_input.mouse.x = 30;
    no_bar_input.mouse.y = 30;
    no_bar_input.mouse.left = true;
    no_bar_input.mouse.left_pressed = true;
    ui.beginInputFrame(pixels, 128, 64, no_bar_input, nullptr);
    short_view.input(ui);
    check(!short_view.draggingScrollBar(), "hidden horizontal bar cannot be grabbed");
    ui.endFrame();
}
void testInputDrawPhases(Ui& ui) {
    unsigned char pixels[64 * 64 * 4] = {};
    InputState input;
    input.mouse.x = 10;
    input.mouse.y = 10;
    ClickProbeNode node;
    node.setBounds(0, 0, 64, 64);

    input.mouse.left = true;
    input.mouse.left_pressed = true;
    ui.beginInputFrame(pixels, 64, 64, input, nullptr);
    check(ui.isInputPhase() && !ui.isDrawPhase(), "input frame marks input phase");
    node.input(ui);
    ui.beginDrawPass();
    check(!ui.isInputPhase() && ui.isDrawPhase(), "draw pass marks draw phase");
    node.draw(ui);
    ui.endFrame();
    check(node.input_clicks == 0 && node.draw_clicks == 0, "button press does not click before release");

    input.mouse.left = false;
    input.mouse.left_pressed = false;
    input.mouse.left_released = true;
    ui.beginInputFrame(pixels, 64, 64, input, nullptr);
    node.input(ui);
    ui.beginDrawPass();
    node.draw(ui);
    ui.endFrame();
    check(node.input_clicks == 1, "button click is consumed in input phase");
    check(node.draw_clicks == 0, "draw phase does not report the click again");

    unsigned char blank[64 * 64 * 4] = {};
    InputState paint_input;
    ui.beginInputFrame(blank, 64, 64, paint_input, nullptr);
    ui.fill(0, 0, 64, 64, cec::core::rgba(255, 0, 0, 255));
    check(blank[2] == 0, "input phase suppresses pixel writes");
    ui.beginDrawPass();
    ui.fill(0, 0, 64, 64, cec::core::rgba(255, 0, 0, 255));
    check(blank[2] == 255 && blank[0] == 0, "draw phase writes pixels");
    ui.endFrame();
}

void testInputSelfDispatch(Ui& ui) {
    unsigned char pixels[32 * 32 * 4] = {};
    InputState input;
    SplitProbeNode split;
    split.setBounds(0, 0, 32, 32);
    ui.beginInputFrame(pixels, 32, 32, input, nullptr);
    split.input(ui);
    check(split.input_hits == 1 && split.draw_hits == 0, "input frame calls inputSelf instead of drawSelf");
    ui.beginDrawPass();
    split.draw(ui);
    check(split.input_hits == 1 && split.draw_hits == 1, "draw pass calls drawSelf only");
    ui.endFrame();

    FallbackProbeNode fallback;
    fallback.setBounds(0, 0, 32, 32);
    ui.beginInputFrame(pixels, 32, 32, input, nullptr);
    fallback.input(ui);
    check(fallback.draw_hits == 1, "nodes without inputSelf reuse drawSelf for input");
    ui.beginDrawPass();
    fallback.draw(ui);
    check(fallback.draw_hits == 2, "fallback node draws again in draw pass");
    ui.endFrame();
}

}  // namespace

int main() {
    Ui ui;
    InputState input;
    testClipAndHit(ui, input);
    testEmptyClipStillBlocks(ui, input);
    testLayoutTraversal(ui);
    testScrollView(input);
    testHorizontalScrollBar(ui);
    testInputDrawPhases(ui);
    testInputSelfDispatch(ui);
    std::printf("ui node check: %d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
