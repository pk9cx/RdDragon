// The launcher's virtual GLES library exposes only part of the API. Resolve
// functions through EGL when opening the panel to keep the material loader independent.
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include "panel.hpp"
#include "gl_bindings.hpp"
#include "backends/imgui_impl_opengl3.cpp"

namespace rddragon {
// The backend changes unpack alignment for font uploads. Preserve
// the game's texture transfer settings as well.
void renderDrawData() {
    GLint alignment = 0, row = 0, skipX = 0, skipY = 0, pbo = 0;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
    glGetIntegerv(GL_UNPACK_ROW_LENGTH, &row);
    glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &skipX);
    glGetIntegerv(GL_UNPACK_SKIP_ROWS, &skipY);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &pbo);
    if (pbo)
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    if (skipX)
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    if (skipY)
        glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, row);
    if (skipX)
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, skipX);
    if (skipY)
        glPixelStorei(GL_UNPACK_SKIP_ROWS, skipY);
    if (pbo)
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, pbo);
}
} // namespace rddragon
