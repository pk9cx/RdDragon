// OpenGL ES 3 backend entry points resolved via eglGetProcAddress.
namespace rddragon {
static decltype(&::glActiveTexture) p_glActiveTexture;
static decltype(&::glAttachShader) p_glAttachShader;
static decltype(&::glBindBuffer) p_glBindBuffer;
static decltype(&::glBindSampler) p_glBindSampler;
static decltype(&::glBindTexture) p_glBindTexture;
static decltype(&::glBindVertexArray) p_glBindVertexArray;
static decltype(&::glBlendEquation) p_glBlendEquation;
static decltype(&::glBlendEquationSeparate) p_glBlendEquationSeparate;
static decltype(&::glBlendFuncSeparate) p_glBlendFuncSeparate;
static decltype(&::glBufferData) p_glBufferData;
static decltype(&::glBufferSubData) p_glBufferSubData;
static decltype(&::glCompileShader) p_glCompileShader;
static decltype(&::glCreateProgram) p_glCreateProgram;
static decltype(&::glCreateShader) p_glCreateShader;
static decltype(&::glDeleteBuffers) p_glDeleteBuffers;
static decltype(&::glDeleteProgram) p_glDeleteProgram;
static decltype(&::glDeleteShader) p_glDeleteShader;
static decltype(&::glDeleteTextures) p_glDeleteTextures;
static decltype(&::glDeleteVertexArrays) p_glDeleteVertexArrays;
static decltype(&::glDetachShader) p_glDetachShader;
static decltype(&::glDisable) p_glDisable;
static decltype(&::glDrawElements) p_glDrawElements;
static decltype(&::glEnable) p_glEnable;
static decltype(&::glEnableVertexAttribArray) p_glEnableVertexAttribArray;
static decltype(&::glGenBuffers) p_glGenBuffers;
static decltype(&::glGenTextures) p_glGenTextures;
static decltype(&::glGenVertexArrays) p_glGenVertexArrays;
static decltype(&::glGetAttribLocation) p_glGetAttribLocation;
static decltype(&::glGetIntegerv) p_glGetIntegerv;
static decltype(&::glGetProgramInfoLog) p_glGetProgramInfoLog;
static decltype(&::glGetProgramiv) p_glGetProgramiv;
static decltype(&::glGetShaderInfoLog) p_glGetShaderInfoLog;
static decltype(&::glGetShaderiv) p_glGetShaderiv;
static decltype(&::glGetString) p_glGetString;
static decltype(&::glGetUniformLocation) p_glGetUniformLocation;
static decltype(&::glIsEnabled) p_glIsEnabled;
static decltype(&::glIsProgram) p_glIsProgram;
static decltype(&::glLinkProgram) p_glLinkProgram;
static decltype(&::glPixelStorei) p_glPixelStorei;
static decltype(&::glScissor) p_glScissor;
static decltype(&::glShaderSource) p_glShaderSource;
static decltype(&::glTexImage2D) p_glTexImage2D;
static decltype(&::glTexParameteri) p_glTexParameteri;
static decltype(&::glTexSubImage2D) p_glTexSubImage2D;
static decltype(&::glUniform1i) p_glUniform1i;
static decltype(&::glUniformMatrix4fv) p_glUniformMatrix4fv;
static decltype(&::glUseProgram) p_glUseProgram;
static decltype(&::glVertexAttribPointer) p_glVertexAttribPointer;
static decltype(&::glViewport) p_glViewport;
bool bindGL() {
#define BIND(n)                                                                                            \
    if (!(p_##n = reinterpret_cast<decltype(p_##n)>(eglGetProcAddress(#n))))                               \
    return false
    BIND(glActiveTexture);
    BIND(glAttachShader);
    BIND(glBindBuffer);
    BIND(glBindSampler);
    BIND(glBindTexture);
    BIND(glBindVertexArray);
    BIND(glBlendEquation);
    BIND(glBlendEquationSeparate);
    BIND(glBlendFuncSeparate);
    BIND(glBufferData);
    BIND(glBufferSubData);
    BIND(glCompileShader);
    BIND(glCreateProgram);
    BIND(glCreateShader);
    BIND(glDeleteBuffers);
    BIND(glDeleteProgram);
    BIND(glDeleteShader);
    BIND(glDeleteTextures);
    BIND(glDeleteVertexArrays);
    BIND(glDetachShader);
    BIND(glDisable);
    BIND(glDrawElements);
    BIND(glEnable);
    BIND(glEnableVertexAttribArray);
    BIND(glGenBuffers);
    BIND(glGenTextures);
    BIND(glGenVertexArrays);
    BIND(glGetAttribLocation);
    BIND(glGetIntegerv);
    BIND(glGetProgramInfoLog);
    BIND(glGetProgramiv);
    BIND(glGetShaderInfoLog);
    BIND(glGetShaderiv);
    BIND(glGetString);
    BIND(glGetUniformLocation);
    BIND(glIsEnabled);
    BIND(glIsProgram);
    BIND(glLinkProgram);
    BIND(glPixelStorei);
    BIND(glScissor);
    BIND(glShaderSource);
    BIND(glTexImage2D);
    BIND(glTexParameteri);
    BIND(glTexSubImage2D);
    BIND(glUniform1i);
    BIND(glUniformMatrix4fv);
    BIND(glUseProgram);
    BIND(glVertexAttribPointer);
    BIND(glViewport);
#undef BIND
    return true;
}
} // namespace rddragon
#define glActiveTexture rddragon::p_glActiveTexture
#define glAttachShader rddragon::p_glAttachShader
#define glBindBuffer rddragon::p_glBindBuffer
#define glBindSampler rddragon::p_glBindSampler
#define glBindTexture rddragon::p_glBindTexture
#define glBindVertexArray rddragon::p_glBindVertexArray
#define glBlendEquation rddragon::p_glBlendEquation
#define glBlendEquationSeparate rddragon::p_glBlendEquationSeparate
#define glBlendFuncSeparate rddragon::p_glBlendFuncSeparate
#define glBufferData rddragon::p_glBufferData
#define glBufferSubData rddragon::p_glBufferSubData
#define glCompileShader rddragon::p_glCompileShader
#define glCreateProgram rddragon::p_glCreateProgram
#define glCreateShader rddragon::p_glCreateShader
#define glDeleteBuffers rddragon::p_glDeleteBuffers
#define glDeleteProgram rddragon::p_glDeleteProgram
#define glDeleteShader rddragon::p_glDeleteShader
#define glDeleteTextures rddragon::p_glDeleteTextures
#define glDeleteVertexArrays rddragon::p_glDeleteVertexArrays
#define glDetachShader rddragon::p_glDetachShader
#define glDisable rddragon::p_glDisable
#define glDrawElements rddragon::p_glDrawElements
#define glEnable rddragon::p_glEnable
#define glEnableVertexAttribArray rddragon::p_glEnableVertexAttribArray
#define glGenBuffers rddragon::p_glGenBuffers
#define glGenTextures rddragon::p_glGenTextures
#define glGenVertexArrays rddragon::p_glGenVertexArrays
#define glGetAttribLocation rddragon::p_glGetAttribLocation
#define glGetIntegerv rddragon::p_glGetIntegerv
#define glGetProgramInfoLog rddragon::p_glGetProgramInfoLog
#define glGetProgramiv rddragon::p_glGetProgramiv
#define glGetShaderInfoLog rddragon::p_glGetShaderInfoLog
#define glGetShaderiv rddragon::p_glGetShaderiv
#define glGetString rddragon::p_glGetString
#define glGetUniformLocation rddragon::p_glGetUniformLocation
#define glIsEnabled rddragon::p_glIsEnabled
#define glIsProgram rddragon::p_glIsProgram
#define glLinkProgram rddragon::p_glLinkProgram
#define glPixelStorei rddragon::p_glPixelStorei
#define glScissor rddragon::p_glScissor
#define glShaderSource rddragon::p_glShaderSource
#define glTexImage2D rddragon::p_glTexImage2D
#define glTexParameteri rddragon::p_glTexParameteri
#define glTexSubImage2D rddragon::p_glTexSubImage2D
#define glUniform1i rddragon::p_glUniform1i
#define glUniformMatrix4fv rddragon::p_glUniformMatrix4fv
#define glUseProgram rddragon::p_glUseProgram
#define glVertexAttribPointer rddragon::p_glVertexAttribPointer
#define glViewport rddragon::p_glViewport
