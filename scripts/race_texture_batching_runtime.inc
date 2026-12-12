static unsigned exp_batch_count,exp_batch_slots,exp_frame_batch_draws;
static unsigned exp_selected_format,exp_selected_mark;
static GLuint exp_textures[4];
static Vertices exp_vertices[32];
static TextureCoord exp_uv[32];
static ColorValues exp_colors[32];
static FogCoord exp_fog[32];
static void exp_retire_batch_state(void)
{
    exp_batch_enabled=exp_batch_count=exp_batch_slots=exp_selected=exp_selected_format=exp_selected_mark=0;
    exp_frame_batch_draws=0;
    memset(exp_textures,0,sizeof(exp_textures));
}
static void exp_batch_flush(void)
{
    if(!exp_batch_count)return;
    static const GLenum units[4]={GL_TEXTURE0,GL_TEXTURE4,GL_TEXTURE5,GL_TEXTURE6};
    GLint active,program,old[4];
    glGetIntegerv(GL_ACTIVE_TEXTURE,&active);
    glGetIntegerv(GL_CURRENT_PROGRAM,&program);
    const int program_changed=(GLuint)program!=g_shaderProgram;
    if(program_changed)glUseProgram(g_shaderProgram);
    nfs_hd_sync_uniform();
    GLenum active_unit=(GLenum)active;
    unsigned changed_bindings=0;
    for(unsigned i=0;i<exp_batch_slots;++i){
        if(active_unit!=units[i]){
            glActiveTexture(units[i]);
            active_unit=units[i];
        }
        glGetIntegerv(GL_TEXTURE_BINDING_2D,&old[i]);
        if((GLuint)old[i]!=exp_textures[i]){
            glBindTexture(GL_TEXTURE_2D,exp_textures[i]);
            changed_bindings|=1u<<i;
        }
    }
    glVertexAttribPointer(g_aPositionLoc,3,GL_FLOAT,GL_FALSE,0,exp_vertices);
    glVertexAttribPointer(g_aTexCoordLoc,4,GL_FLOAT,GL_FALSE,0,exp_uv);
    glVertexAttribPointer(g_aColorLoc,4,GL_UNSIGNED_BYTE,GL_TRUE,0,exp_colors);
    glVertexAttribPointer(g_aFogLoc,1,GL_UNSIGNED_BYTE,GL_TRUE,0,exp_fog);
    glDrawArrays(GL_TRIANGLES,0,exp_batch_count*3);
    ++exp_frame_batch_draws;
    glVertexAttribPointer(g_aPositionLoc,3,GL_FLOAT,GL_FALSE,0,g_vertices);
    glVertexAttribPointer(g_aTexCoordLoc,4,GL_FLOAT,GL_FALSE,0,g_textureCoord);
    glVertexAttribPointer(g_aColorLoc,4,GL_UNSIGNED_BYTE,GL_TRUE,0,g_colorValues);
    glVertexAttribPointer(g_aFogLoc,1,GL_UNSIGNED_BYTE,GL_TRUE,0,g_fogCoord);
    for(unsigned i=exp_batch_slots;i-- > 0;){
        if(!(changed_bindings&(1u<<i)))continue;
        if(active_unit!=units[i]){
            glActiveTexture(units[i]);
            active_unit=units[i];
        }
        glBindTexture(GL_TEXTURE_2D,(GLuint)old[i]);
    }
    if(active_unit!=(GLenum)active)glActiveTexture((GLenum)active);
    if(program_changed)glUseProgram((GLuint)program);
    exp_batch_count=exp_batch_slots=0;
}
static int exp_batch_capture(void)
{
    if(!exp_batch_enabled || !wideRace || raceWorldClip!=1 || !g_textureEnabled ||
       nfs_hd_selected || exp_selected_mark || nfs_horizon_selected_texture || !exp_selected ||
       (exp_selected_format!=GR_TEXFMT_RGB_565 && exp_selected_format!=GR_TEXFMT_ARGB_1555) ||
       g_trianglesCount==0 || g_trianglesCount>8)return 0;
    // Some front-end geometry tags can be set independently of the selected texture.
    for (unsigned triangle = 0; triangle < g_trianglesCount; ++triangle)
        for (unsigned vertex = 0; vertex < 3; ++vertex)
            if (g_textureCoord[triangle].vertex[vertex].r != 0.0f)
                return 0;

    unsigned slot=0;
    while(slot<exp_batch_slots && exp_textures[slot]!=exp_selected)++slot;
    if(slot==4 || exp_batch_count+g_trianglesCount>32){
        exp_batch_flush();
        slot=0;
    }
    if(slot==exp_batch_slots)exp_textures[exp_batch_slots++]=exp_selected;
    const unsigned start=exp_batch_count;
    const unsigned count=g_trianglesCount;
    memcpy(exp_vertices+start,g_vertices,count*sizeof(*g_vertices));
    memcpy(exp_uv+start,g_textureCoord,count*sizeof(*g_textureCoord));
    memcpy(exp_colors+start,g_colorValues,count*sizeof(*g_colorValues));
    memcpy(exp_fog+start,g_fogCoord,count*sizeof(*g_fogCoord));
    for(unsigned i=start;i<start+count;++i)
        for(unsigned v=0;v<3;++v)exp_uv[i].vertex[v].r=-1.f-(float)slot;
    exp_batch_count+=count;
    g_trianglesCount=0;
    return 1;
}
