"""Insert the optional local horizon preview at the renderer lifecycle boundaries."""

def add_horizon_preview_hooks(text):
    def insert(anchor, addition, *, before=False):
        nonlocal text
        if text.count(anchor) != 1:
            raise ValueError(f"Unexpected horizon renderer anchor: {anchor}")
        replacement = addition + anchor if before else anchor + addition
        text = text.replace(anchor, replacement, 1)

    insert('/* NFS_HD_MARK_END:shader-uniform */\n',
           '"uniform sampler2D uHorizonSampler;uniform float uHorizonActive;uniform vec4 uHorizonRect;"\n')
    insert('/* NFS_HD_MARK_BEGIN:shader-sample */',
           '"if(uHorizonActive>0.5){vec2 hu=vTexCoord.st/vTexCoord.q;'
           'sampled=texture2D(uHorizonSampler,uHorizonRect.xy+hu*uHorizonRect.zw);}"\n',
           before=True)
    insert('static GLenum g_blendFuncDFactor;',
           '\nstatic GLuint nfs_horizon_selected_texture;\n'
           '#include <SDL3/SDL_platform_defines.h>\n'
           '#ifdef SDL_PLATFORM_IOS\n'
           '#define NFS_HORIZON_BUNDLE_DEFAULT 1\n'
           '#else\n'
           '#define NFS_HORIZON_BUNDLE_DEFAULT 0\n'
           '#endif\n'
           '#include "HorizonGpuObserver.h"\n#include "HorizonAtlasPreview.h"')
    insert(' nfs_native_mark_gpu_created((uintptr_t)g_glCtx,g_shaderProgram);',
           '\n nfs_horizon_selected_texture=0;\n nfs_horizon_gpu_created();')
    insert(' nfs_native_mark_gpu_retired(g_glCtx && SDL_GL_GetCurrentContext()==g_glCtx);',
           ' nfs_horizon_atlas_retired(g_glCtx && SDL_GL_GetCurrentContext()==g_glCtx);\n'
           ' nfs_horizon_gpu_retired(g_glCtx && SDL_GL_GetCurrentContext()==g_glCtx);\n',
           before=True)
    insert(' nfs_native_mark_gpu_retired(0);',
           ' nfs_horizon_atlas_retired(0);\n nfs_horizon_gpu_retired(0);\n', before=True)
    insert('\n\tti->data=originalData;', '\n\tnfs_horizon_gpu_uploaded(ti);', before=True)
    insert('/* NFS_HD_MARK_BEGIN:selected */',
           'nfs_horizon_selected_texture=ti->size==128 && ti->fmt==GR_TEXFMT_ARGB_1555 ? ti->id : 0;\n',
           before=True)
    draw = 'glDrawArrays(GL_TRIANGLES, 0, g_trianglesCount * 3);'
    insert(draw, 'nfs_horizon_atlas_before();\n', before=True)
    insert(draw, '\n nfs_horizon_atlas_after();')
    return text

def enable_bundle_activation(text, name):
    """Keep desktop preview switches and enable discovery on iPadOS."""
    checks = {
        "HorizonGpuObserver.h": (
            "if(!nfs_horizon_gpu_enabled()||!nfs_horizon_gpu_generation",
            "if((!NFS_HORIZON_BUNDLE_DEFAULT&&!nfs_horizon_gpu_enabled()&&!nfs_horizon_gpu_atlas_requested())||!nfs_horizon_gpu_generation",
        ),
        "HorizonAtlasPreview.h": (
            "if(!nfs_horizon_atlas_wanted()||!g_textureEnabled",
            "if((!NFS_HORIZON_BUNDLE_DEFAULT&&!nfs_horizon_atlas_wanted())||!g_textureEnabled",
        ),
    }
    if name not in checks:
        return text
    original, replacement = checks[name]
    if text.count(original) != 1:
        raise ValueError(f"Unexpected horizon activation gate: {name}")
    text = text.replace(original, replacement)
    if name == "HorizonAtlasPreview.h":
        anchor = " GLint active=0,bound=0,program=0;"
        if text.count(anchor) != 1:
            raise ValueError("Unexpected horizon draw state query")
        text = text.replace(anchor, (
            " if(!nfs_horizon_selected_texture){errno=saved;return;}\n"
            " int tile=-1;\n"
            " int track=nfs_horizon_choose(nfs_horizon_gpu_receipts,(uintptr_t)g_glCtx,"
            "nfs_horizon_gpu_generation,nfs_horizon_selected_texture,&tile);\n"
            " if(track<0)"
            "{errno=saved;return;}\n" + anchor
        ))
        anchor = "if(active!=GL_TEXTURE0||program!=(GLint)g_shaderProgram)"
        if text.count(anchor) != 1:
            raise ValueError("Unexpected horizon draw identity check")
        text = text.replace(anchor,
            "if(active!=GL_TEXTURE0||program!=(GLint)g_shaderProgram||"
            "(GLuint)bound!=nfs_horizon_selected_texture)")
        old_lookup = (
            " int tile=-1;int track=nfs_horizon_choose(nfs_horizon_gpu_receipts,"
            "(uintptr_t)g_glCtx,nfs_horizon_gpu_generation,(uint32_t)bound,&tile);\n"
        )
        if text.count(old_lookup) != 1:
            raise ValueError("Unexpected horizon candidate lookup")
        text = text.replace(old_lookup, "")
    return text
