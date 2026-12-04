"""Opt-in texture batching for the GLES2 race world."""


def add_race_texture_batching(text):
    def replace(old,new):
        nonlocal text
        if text.count(old) != 1:
            raise ValueError(f"Unexpected race batching anchor: {old}")
        text=text.replace(old,new,1)
    anchor='"uniform sampler2D uTextureSampler;"\n\t"uniform sampler2D uHdTextureSampler;"'
    replace(anchor,'"uniform sampler2D uTextureSampler;" "uniform sampler2D uBank0,uBank1,uBank2,uBank3;uniform float uBankActive;" "\\n#ifdef NFS_BANK_EIGHT\\n" "uniform sampler2D uBank4,uBank5,uBank6,uBank7;" "\\n#endif\\n"\n\t"uniform sampler2D uHdTextureSampler;"')
    anchor='"vec4 sampled = vec4(0.0);if (uTextureEnabled > 0.5 || uHdActive > 0.5) sampled = texture2D(uTextureSampler, vTexCoord.st / vTexCoord.q);"'
    replace(anchor,''' "vec4 sampled = vec4(0.0);vec2 uv=vTexCoord.st/vTexCoord.q;"
 "if(uTextureEnabled>0.5 || uHdActive>0.5){"
 "if(uBankActive<0.5)sampled=texture2D(uTextureSampler,uv);"
 "else if(vTexCoord.z<0.5)sampled=texture2D(uBank0,uv);"
 "else if(vTexCoord.z<1.5)sampled=texture2D(uBank1,uv);"
 "else if(vTexCoord.z<2.5)sampled=texture2D(uBank2,uv);"
 "\\n#ifdef NFS_BANK_EIGHT\\n"
 "else if(vTexCoord.z<3.5)sampled=texture2D(uBank3,uv);"
 "else if(vTexCoord.z<4.5)sampled=texture2D(uBank4,uv);"
 "else if(vTexCoord.z<5.5)sampled=texture2D(uBank5,uv);"
 "else if(vTexCoord.z<6.5)sampled=texture2D(uBank6,uv);"
 "else sampled=texture2D(uBank7,uv);"
 "\\n#else\\n"
 "else sampled=texture2D(uBank3,uv);"
 "\\n#endif\\n"
 "}"
''')
    replace('static GLuint g_vShader, g_fShader, g_shaderProgram;', '''static GLuint g_vShader, g_fShader, g_shaderProgram;
static GLuint raceBankTextures[8],raceBankSelected;
static unsigned raceBankCapacity;
static unsigned raceBankCount,raceBankWorld,raceBankAllowed;
static GLint raceBankUniform=-1;
''')
    replace('glShaderSource(g_fShader, 1, &fShaderSrc, &fShaderLen);', '''GLint units=0;
        glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS,&units);
#ifdef GLES2
        raceBankCapacity=units>=12?8:4;
#else
        raceBankCapacity=4;
#endif
        if(raceBankCapacity==8){
            const GLchar prefix[]="#define NFS_BANK_EIGHT 1\\n";
            const GLchar *shaderParts[]={prefix,fShaderSrc};
            const GLint shaderLengths[]={sizeof(prefix)-1,fShaderLen};
            glShaderSource(g_fShader,2,shaderParts,shaderLengths);
        }else glShaderSource(g_fShader,1,&fShaderSrc,&fShaderLen);''')
    anchor='\tglUniform1i(glGetUniformLocation(g_shaderProgram, "uTextureSampler"), 0);'
    replace(anchor,anchor+'''
        raceBankCount=0;raceBankWorld=0;raceBankSelected=0;raceBankAllowed=0;
        raceBankUniform=glGetUniformLocation(g_shaderProgram,"uBankActive");
        raceBankAllowed=units>=8 && raceBankUniform>=0;
        const char *bankNames[]={"uBank0","uBank1","uBank2","uBank3","uBank4","uBank5","uBank6","uBank7"};
        for(unsigned i=0;i<raceBankCapacity;++i)glUniform1i(glGetUniformLocation(g_shaderProgram,bankNames[i]),i+4);
''')
    anchor='nfs_horizon_atlas_before();'
    replace(anchor,'''if(raceBankCount){
    for(unsigned i=0;i<raceBankCount;++i){
        glActiveTexture(GL_TEXTURE0+i+4);
        glBindTexture(GL_TEXTURE_2D,raceBankTextures[i]);
    }
    glActiveTexture(GL_TEXTURE0);
    glUniform1f(raceBankUniform,1.0f);
}else nfs_horizon_atlas_before();''')
    anchor=' nfs_horizon_atlas_after();'
    replace(anchor,''' if(raceBankCount){glUniform1f(raceBankUniform,0.0f);raceBankCount=0;}
 else nfs_horizon_atlas_after();''')
    anchor='    if(world)raceWorldDrawSeen=1;'
    replace(anchor,anchor+'''
    if(raceBankAllowed && raceBankWorld!=(unsigned)world){
        drawTriangles();raceBankWorld=(unsigned)world;raceBankSelected=0;
    }
''')
    anchor='    raceWorldDrawSeen=0;\n    nfs_adaptive_race_release_target();'
    replace(anchor,'''    if(raceBankCount)drawTriangles();
    raceBankWorld=0;raceBankSelected=0;
'''+anchor)
    anchor='\tconst GrVertex *grVertices[3] = {a, b, c};'
    replace(anchor,'''    int textureSlot=-1;
    if(raceBankAllowed && raceBankWorld && raceBankSelected && g_textureEnabled && !hdDigit){
        if(g_trianglesCount && !raceBankCount)drawTriangles();
        unsigned i=0;
        while(i<raceBankCount && raceBankTextures[i]!=raceBankSelected)++i;
        if(i==raceBankCapacity){drawTriangles();i=0;}
        if(i==raceBankCount)raceBankTextures[raceBankCount++]=raceBankSelected;
        textureSlot=(int)i;
    }else if(raceBankCount)drawTriangles();
'''+anchor)
    replace('g_textureCoord[g_trianglesCount].vertex[i].r = (float)hdDigit;','g_textureCoord[g_trianglesCount].vertex[i].r = (float)(textureSlot>=0?textureSlot:hdDigit);')
    mark_begin = '/* NFS_HD_MARK_BEGIN:selected */'
    mark_end = '/* NFS_HD_MARK_END:selected */'
    for marker in (mark_begin, mark_end):
        if text.count(marker) != 1:
            raise ValueError("Unexpected mark-selection hook")
    mark_start = text.index(mark_begin) + len(mark_begin)
    mark_stop = text.index(mark_end, mark_start)
    mark = text[mark_start:mark_stop]
    call = 'nfs_native_mark_gpu_selected(startAddress,ti->id,ti->size,nfs_mark_encoding,ti->hdDigits);'
    if mark.count(call) != 1:
        raise ValueError("Unexpected mark-selection call")
    mark_probe = mark.replace(call, 'const int markBinding = nfs_native_mark_gpu_find(startAddress,ti->id,ti->size,nfs_mark_encoding,ti->hdDigits);')
    replace(mark, '\n nfs_native_mark_gpu_select_binding(markBinding);\n')
    anchor='TextureInfo *ti = &g_textures[startAddress >> 2];\n\tdrawTriangles();\n\tglBindTexture(GL_TEXTURE_2D, ti->id);'
    replace(anchor,'''TextureInfo *ti = &g_textures[startAddress >> 2];''' + mark_probe + '''
    GLuint selected=0;
    if(markBinding<0 && raceBankAllowed && raceBankWorld && g_textureEnabled && ti->id && !ti->hdDigits &&
       info->format!=GR_TEXFMT_P_8 && ti->fmt!=GR_TEXFMT_P_8){
        int tile=-1;
        if(nfs_horizon_choose(nfs_horizon_gpu_receipts,(uintptr_t)g_glCtx,nfs_horizon_gpu_generation,ti->id,&tile)<0)
            selected=ti->id;
    }
    if(!raceBankCount || !selected)drawTriangles();
    raceBankSelected=selected;
    glBindTexture(GL_TEXTURE_2D,ti->id);''')
    # Invalidate eligibility before any upload can change the selected texture.
    anchor = "/* NFS_HD_MARK_BEGIN:download */"
    replace(anchor, "raceBankSelected=0;\n" + anchor)
    # A line draw can have a different shader interpretation of the packed vertices.
    anchor = "REALIGN STDCALL void native_grDrawLine(const GrVertex *a, const GrVertex *b)\n{"
    replace(anchor, anchor + "\n    if(raceBankCount)drawTriangles();")
    anchor = "    if(presented)nfs_frame_presented_with_content(sdlWin,swapCallNs,content);"
    replace(anchor, anchor + "\n    raceBankWorld=0;raceBankSelected=0;")
    return text
