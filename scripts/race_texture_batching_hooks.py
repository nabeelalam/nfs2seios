"""Generate opt-in GLES2 world texture batching with an original-shader fallback."""

from pathlib import Path
import re


def replace_once(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f"Unexpected race batching anchor: {old}")
    return text.replace(old, new, 1)


SHADER_SAMPLE = '"vec4 sampled = vec4(0.0);if (uTextureEnabled > 0.5 || uHdActive > 0.5) sampled = texture2D(uTextureSampler, vTexCoord.st / vTexCoord.q);"'

BATCH_SAMPLE = '''"vec4 sampled = vec4(0.0);if (uTextureEnabled > 0.5 || uHdActive > 0.5) {"
"vec2 uv=vTexCoord.st/vTexCoord.q;"
"if(vTexCoord.z < -3.5)sampled=texture2D(uBatch3,uv);"
"else if(vTexCoord.z < -2.5)sampled=texture2D(uBatch2,uv);"
"else if(vTexCoord.z < -1.5)sampled=texture2D(uBatch1,uv);"
"else sampled=texture2D(uTextureSampler,uv);}"'''

ORIGINAL_LINK = '''\t\tconst GLint fShaderLen = sizeof(g_fShaderSrc) - 1;

\t\tconst GLchar *vShaderSrc = g_vShaderSrc;
\t\tconst GLchar *fShaderSrc = g_fShaderSrc;

\t\tg_vShader = glCreateShader(GL_VERTEX_SHADER);
\t\tg_fShader = glCreateShader(GL_FRAGMENT_SHADER);

\t\tglShaderSource(g_vShader, 1, &vShaderSrc, &vShaderLen);
\t\tglShaderSource(g_fShader, 1, &fShaderSrc, &fShaderLen);

\t\tglCompileShader(g_vShader);
\t\tif (!checkShaderCompilation(g_vShader))
\t\t\treturn false;
\t\tglCompileShader(g_fShader);
\t\tif (!checkShaderCompilation(g_fShader))
\t\t\treturn false;

\t\tg_shaderProgram = glCreateProgram();

\t\tglAttachShader(g_shaderProgram, g_vShader);
\t\tglAttachShader(g_shaderProgram, g_fShader);

\t\tglLinkProgram(g_shaderProgram);
\t\tif (!checkShaderProgram(g_shaderProgram))
\t\t\treturn false;
'''

BATCH_LINK = '''        const GLchar *vShaderSrc = g_vShaderSrc;
        GLint textureUnits=0;
        glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS,&textureUnits);
        exp_batch_enabled = textureUnits >= 7;
        g_vShader = glCreateShader(GL_VERTEX_SHADER);
        glShaderSource(g_vShader,1,&vShaderSrc,&vShaderLen);
        glCompileShader(g_vShader);
        if(!checkShaderCompilation(g_vShader))return false;
        for(;;){
            const GLchar *fShaderSrc=exp_batch_enabled?exp_batch_fShaderSrc:g_fShaderSrc;
            const GLint len=(GLint)strlen(fShaderSrc);
            g_fShader=glCreateShader(GL_FRAGMENT_SHADER);
            glShaderSource(g_fShader,1,&fShaderSrc,&len);
            glCompileShader(g_fShader);
            if(checkShaderCompilation(g_fShader)){
                g_shaderProgram=glCreateProgram();
                glAttachShader(g_shaderProgram,g_vShader);
                glAttachShader(g_shaderProgram,g_fShader);
                glLinkProgram(g_shaderProgram);
                if(checkShaderProgram(g_shaderProgram))break;
                glDeleteProgram(g_shaderProgram);g_shaderProgram=0;
            }
            glDeleteShader(g_fShader);g_fShader=0;
            if(!exp_batch_enabled)return false;
            exp_batch_enabled=0;
        }'''


def add_race_texture_batching(text):
    shader_start = text.index("const char g_fShaderSrc[]")
    shader_end = text.index("const char g_vShaderDispSrc[]", shader_start)
    original_shader = text[shader_start:shader_end]
    alternate = replace_once(original_shader, "g_fShaderSrc[]", "exp_batch_fShaderSrc[]")
    sampler = '"uniform sampler2D uTextureSampler;"'
    alternate = replace_once(alternate, sampler, sampler + '\n'
        '"uniform sampler2D uBatch1;uniform sampler2D uBatch2;uniform sampler2D uBatch3;"')
    alternate = replace_once(alternate, SHADER_SAMPLE, BATCH_SAMPLE)
    text = text[:shader_end] + alternate + text[shader_end:]

    load = "static inline BOOL loadShaders()"
    text = replace_once(text, load,
        "static unsigned exp_batch_enabled, exp_selected;\nstatic void exp_retire_batch_state(void);\n" + load)
    text = replace_once(text, ORIGINAL_LINK, BATCH_LINK)
    uniform = '\t\tglUniform1i(glGetUniformLocation(g_shaderProgram, "uTextureSampler"), 0);'
    text = replace_once(text, uniform, uniform + """
        if (exp_batch_enabled) {
            glUniform1i(glGetUniformLocation(g_shaderProgram, "uBatch1"), 4);
            glUniform1i(glGetUniformLocation(g_shaderProgram, "uBatch2"), 5);
            glUniform1i(glGetUniformLocation(g_shaderProgram, "uBatch3"), 6);
        }""")
    destroy = "static void destroyContext()\n{"
    text = replace_once(text, destroy, destroy + "\n    exp_retire_batch_state();")
    draw = "static inline void drawTriangles()\n{"
    runtime = Path(__file__).with_name("race_texture_batching_runtime.inc").read_text(encoding="utf-8")
    text = replace_once(text, draw, runtime + "\n" + draw + "\n    exp_batch_flush();")

    present = "    if(presented)nfs_frame_presented_with_content(sdlWin,swapCallNs,content);"
    text = replace_once(text, present, """    if (presented) {
        nfs_frame_presented_with_content(sdlWin,swapCallNs,content);
        if (content == NFS_FRAME_RACE_WORLD)
            nfs_note_race_texture_batches(exp_batch_enabled ? 4u : 0u, exp_frame_batch_draws);
    }
    exp_frame_batch_draws = 0;""")

    # Uploads and presentation can replace texture unit zero behind TexSource.
    for operation in ("static void uploadTexture(TextureInfo *ti)",
                      "static BOOL presentFrontSurface(void)"):
        entry = operation + "\n{"
        text = replace_once(text, entry, entry + "\n    exp_selected = 0;")

    # Every other native call is a conservative barrier for deferred geometry.
    start = text.index("REALIGN STDCALL void native_grAlphaBlendFunction(")
    pattern = re.compile(r"^REALIGN STDCALL [^\n]+? (native_\w+)\([^\n]*\)\s*\{", re.M)
    def fence(match):
        if match[1] in {"native_grDrawTriangle", "native_grTexSource"}:
            return match[0]
        return match[0] + "\n    exp_batch_flush();"
    fenced, count = pattern.subn(fence, text[start:])
    if count != 44:
        raise ValueError(f"Unexpected native Glide entry point count: {count}")
    text = text[:start] + fenced

    source = "TextureInfo *ti = &g_textures[startAddress >> 2];\n\tdrawTriangles();\n\tglBindTexture(GL_TEXTURE_2D, ti->id);"
    text = replace_once(text, source, """TextureInfo *ti = &g_textures[startAddress >> 2];
    if (info->format == GR_TEXFMT_P_8 || !exp_batch_capture()) drawTriangles();
    exp_selected = info->format == ti->fmt ? ti->id : 0;
    exp_selected_format = ti->fmt;
    glBindTexture(GL_TEXTURE_2D, ti->id);""")

    mark = ("nfs_native_mark_gpu_selected(startAddress,ti->id,ti->size,"
            "nfs_mark_encoding,ti->hdDigits);")
    return replace_once(text, mark, """
    const int mark_binding = nfs_native_mark_gpu_find(
        startAddress, ti->id, ti->size, nfs_mark_encoding, ti->hdDigits);
    exp_selected_mark = mark_binding >= 0;
    nfs_native_mark_gpu_select_binding(mark_binding);""")
