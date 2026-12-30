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

}  // namespace

int main() {
    Ui ui;
    InputState input;
    testClipAndHit(ui, input);
    testEmptyClipStillBlocks(ui, input);
    testLayoutTraversal(ui);
    testScrollView(input);
    testInputDrawPhases(ui);
    std::printf("ui node check: %d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
