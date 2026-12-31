#include "editor/EditorContext.h"
#include "editor/EditorDiagnostics.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <locale>
#include <string>

#include "diagnostics/Log.h"
#include "i18n/I18n.h"
#include "render/Image.h"
#include "render/SceneRenderer.h"
#include "editor/EditorSession.h"
#include "editor/EditorViewState.h"
#include "editor/EditorStatus.h"
#include "editor/EditorPreferences.h"

namespace cec {
namespace editor {

EditorDiagnostics::Context::Context(EditorContext& ctx)
    :       session(ctx.session),
      status(ctx.status),
      view(ctx.view),
      window(ctx.window) {}

void EditorDiagnostics::bindContext(EditorContext& ctx) { ctx_.emplace(ctx); }
void EditorDiagnostics::exportRenderStats() {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    const std::string path =
        "render_stats_" + std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(now).count()) + ".csv";
    std::ofstream out(path);
    out.imbue(std::locale::classic());
    out << "viewport,frame,width,height,mode,draws,triangles,instances,lights,sun_maps,local_faces,readback_bytes,"
           "cpu_ms,gpu_ms,global_ms,near_ms,ground_ms,local_ms,scene_ms,ambient_ms,contact_ms,temporal_ms,bloom_ms,"
           "display_ms,resolve_ms,shadow_reused,shadow_redrawn,cold,projection,geometry,terrain,reassigned,forced,"
           "slot0_light,slot1_light,slot2_light,slot3_light,debug_slot,debug_selection,debug_score\n";
    auto write = [&](const char* name, const core::RenderProfile& stats) {
        out << name << ',' << stats.frame << ',' << stats.width << ',' << stats.height << ','
            << static_cast<int>(stats.mode) << ',' << stats.draws << ',' << stats.triangles << ',' << stats.instances
            << ',' << stats.lights << ',' << stats.sun_maps << ',' << stats.local_faces << ',' << stats.readback_bytes
            << ',' << stats.cpu_ms << ',';
        if (stats.gpu_ms >= 0.0) out << stats.gpu_ms;
        for (double ms : stats.pass_ms) {
            out << ',';
            if (stats.gpu_ms >= 0.0) out << ms;
        }
        const auto& sh = stats.shadows;
        out << ',' << sh.reused << ',' << sh.redrawn << ',' << sh.cold << ',' << sh.projection << ',' << sh.geometry
            << ',' << sh.terrain << ',' << sh.reassigned << ',' << sh.forced;
        for (int index : sh.lights) out << ',' << index;
        out << ',' << sh.debug_slot << ',' << static_cast<int>(sh.debug_selection) << ',' << sh.debug_score << '\n';
    };
    write("editor", ctx_->view.render_result_.profile);
    if (ctx_->session.play_window_.handle() && ctx_->session.play_render_result_.profile.frame) {
        write("play", ctx_->session.play_render_result_.profile);
    }
    out.close();
    ctx_->status.setStatus(out ? trf(Str::RenderSaved, path.c_str()) : std::string(tr(Str::RenderFailed)));
}

void EditorDiagnostics::exportScreenshot(const std::string& path) {
    if (core::writePngBgra(path, ctx_->window.surface(), ctx_->window.width(), ctx_->window.height()) == 0) {
        LOG_FILE_INFO("screenshot written: {}", path);
        ctx_->status.setStatus(trf(Str::StatusScreenshot, path.c_str()));
    } else {
        LOG_FILE_ERROR("failed to write screenshot {}", path);
    }
}
}  // namespace editor
}  // namespace cec