// Check the four quadrants independently, including vertex color modulation.
static int sample(int x,int y,int r,int g,int b) {
    GLubyte pixel[4]={0};
    glReadPixels(x,y,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel);
    int dr=pixel[0]-r,dg=pixel[1]-g,db=pixel[2]-b;
    return dr*dr+dg*dg+db*db<100;
}

static unsigned state_test(void) {
    glClearColor(0,0,1,1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    if(!glIsEnabled(GL_SCISSOR_TEST)) return 50;
    glScissor(0,0,32,64);
    glColorMask(GL_TRUE,GL_FALSE,GL_FALSE,GL_FALSE);
    glClearColor(1,1,0,1);
    glClear(GL_COLOR_BUFFER_BIT);
    glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    glDisable(GL_SCISSOR_TEST);
    if(glIsEnabled(GL_SCISSOR_TEST)) return 55;
    glFlush();
    if(!sample(16,16,255,0,255) || !sample(48,16,0,0,255)) return 51;
    glAlphaFunc(GL_GREATER,0.25f);
    glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glClearDepthf(1);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LEQUAL);
    glDepthRangef(0,1);
    glStencilFunc(GL_ALWAYS,0,255);
    glStencilMask(255);
    glStencilOp(GL_KEEP,GL_KEEP,GL_REPLACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glShadeModel(GL_SMOOTH);
    glPolygonOffset(1,1);
    glLineWidth(1);
    glPointSize(1);
    glPointParameterf(GL_POINT_SIZE_MIN,1);
    glHint(GL_PERSPECTIVE_CORRECTION_HINT,GL_NICEST);
    if(glGetError()) return 52;
    const GLfloat color[]={0.25f,0.5f,0.75f,1},plane[]={1,0,0,0};
    glClipPlanef(GL_CLIP_PLANE0,plane);
    glFogf(GL_FOG_DENSITY,0.5f);
    glFogfv(GL_FOG_COLOR,color);
    glLightf(GL_LIGHT0,GL_CONSTANT_ATTENUATION,1);
    glMaterialf(GL_FRONT_AND_BACK,GL_SHININESS,8);
    glNormal3f(0,0,1);
    glColor4f(1,1,1,1);
    glTexEnvf(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_MODULATE);
    glTexEnvfv(GL_TEXTURE_ENV,GL_TEXTURE_ENV_COLOR,color);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrthox(0,4*65536,0,2*65536,-65536,65536);
    GLfloat ortho[16];
    glGetFloatv(GL_PROJECTION_MATRIX,ortho);
    if(glGetError() || ortho[0]!=0.5f || ortho[5]!=1 || ortho[12]!=-1) return 53;
    return 0;
}

static unsigned material_test(void) {
    const GLfloat identity[]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    glMatrixMode(GL_PROJECTION);
    glLoadMatrixf(identity);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glMultMatrixf(identity);
    GLfloat model[16];
    GLint viewport[4];
    glGetFloatv(GL_MODELVIEW_MATRIX,model);
    glGetIntegerv(GL_VIEWPORT,viewport);
    for(int i=0;i<16;++i) if(model[i]!=identity[i]) return 40;
    if(viewport[0] || viewport[1] || viewport[2]!=64 || viewport[3]!=64) return 41;
    glPushMatrix();
    glTranslatef(2,-3,4);
    glRotatef(90,0,0,2);
    glScalef(2,3,4);
    glGetFloatv(GL_MODELVIEW_MATRIX,model);
    const GLfloat expected[]={0,2,0,0, -3,0,0,0, 0,0,4,0, 2,-3,4,1};
    for(int i=0;i<16;++i) {
        float delta=model[i]-expected[i];
        if(!(delta>-0.0001f && delta<0.0001f)) return 45;
    }
    glPopMatrix();
    glGetFloatv(GL_MODELVIEW_MATRIX,model);
    for(int i=0;i<16;++i) if(model[i]!=identity[i]) return 46;
    glClearColor(1,0,1,1);
    glClear(GL_COLOR_BUFFER_BIT);
    const struct Vertex {GLfloat xy[2],uv[2]; GLubyte color[4];} quad[]={
        {{-1,-1},{0,0},{128,192,64,255}}, {{1,-1},{1,0},{128,192,64,255}},
        {{-1, 1},{0,1},{128,192,64,255}}, {{1, 1},{1,1},{128,192,64,255}}
    };
    GLubyte pattern[16];
    FILE *asset=fopen("/sdcard/gameloft/games/sandstorm/pattern.rgba","rb");
    if(!asset) return 25;
    int ok=fgetc(asset)=='R' && fseek(asset,4,SEEK_SET)==0 &&
           fread(pattern,1,sizeof(pattern),asset)==sizeof(pattern) && fgetc(asset)==EOF;
    fclose(asset);
    if(!ok) return 26;
    if(fopen("/sdcard/gameloft/games/sandstorm/../pattern.rgba","rb")) return 27;
    const GLushort indices[]={0,1,2, 1,3,2};
    GLuint texture,buffer;
    glGenTextures(1,&texture);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D,texture);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexParameterf(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,2,2,0,GL_RGBA,GL_UNSIGNED_BYTE,pattern);
    glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_MODULATE);
    glEnable(GL_TEXTURE_2D);
    glGenBuffers(1,&buffer);
    glBindBuffer(GL_ARRAY_BUFFER,buffer);
    glBufferData(GL_ARRAY_BUFFER,sizeof(quad),quad,GL_STATIC_DRAW);
    glVertexPointer(2,GL_FLOAT,sizeof(*quad),0);
    glColorPointer(4,GL_UNSIGNED_BYTE,sizeof(*quad),(void*)offsetof(struct Vertex,color));
    glClientActiveTexture(GL_TEXTURE0);
    glTexCoordPointer(2,GL_FLOAT,sizeof(*quad),(void*)offsetof(struct Vertex,uv));
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glBindBuffer(GL_ARRAY_BUFFER,0);
    glClientActiveTexture(GL_TEXTURE1);
    glTexCoordPointer(2,GL_FLOAT,0,quad);
    void *uv=0;
    glClientActiveTexture(GL_TEXTURE0);
    glGetPointerv(GL_TEXTURE_COORD_ARRAY_POINTER,&uv);
    if(uv!=(void*)offsetof(struct Vertex,uv)) return 16;
    glDrawElements(GL_TRIANGLES,6,GL_UNSIGNED_SHORT,indices);
    if(glGetError()) return 17;
    if(!sample(16,16,128,0,0)) return 18;
    if(!sample(48,16,0,192,0)) return 19;
    if(!sample(16,48,0,0,64)) return 20;
    if(!sample(48,48,128,192,64)) return 21;
    glDisableClientState(GL_COLOR_ARRAY);
    // Sample a framebuffer copy after clearing the original target.
    glCopyTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,0,0,64,64,0);
    glClear(GL_COLOR_BUFFER_BIT);
    glColor4ub(255,255,255,255);
    glDrawElements(GL_TRIANGLES,6,GL_UNSIGNED_SHORT,indices);
    if(glGetError() || !sample(48,48,128,192,64) || !sample(16,16,128,0,0)) return 42;
    // At alignment 4 a single RGB565 texel occupies two bytes plus row padding.
    const GLushort packed[]={0xf800,0x001f,0x07e0,0};
    glPixelStorei(GL_UNPACK_ALIGNMENT,4);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGB,1,2,0,GL_RGB,GL_UNSIGNED_SHORT_5_6_5,packed);
    glDrawElements(GL_TRIANGLES,6,GL_UNSIGNED_SHORT,indices);
    if(glGetError() || !sample(16,16,255,0,0) || !sample(16,48,0,255,0)) return 43;
    glPixelStorei(GL_UNPACK_ALIGNMENT,2);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGB,1,2,0,GL_RGB,GL_UNSIGNED_SHORT_5_6_5,packed);
    glDrawElements(GL_TRIANGLES,6,GL_UNSIGNED_SHORT,indices);
    glPixelStorei(GL_UNPACK_ALIGNMENT,4);
    if(glGetError() || !sample(16,48,0,0,255)) return 44;
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisable(GL_TEXTURE_2D);
    glDeleteTextures(1,&texture);

    // Same geometry with guest-memory normals. A reversed surface must go dark.
    const GLfloat black[]={0,0,0,1},white[]={4,1,32,1},direction[]={0,0,1,0};
    const GLfloat diffuse[]={0.25f,0.75f,0.5f,1};
    const GLfloat front[]={0,0,1, 0,0,1, 0,0,1, 0,0,1};
    const GLfloat back[]={0,0,-1, 0,0,-1, 0,0,-1, 0,0,-1};
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT,black);
    glLightfv(GL_LIGHT0,GL_POSITION,direction);
    glLightfv(GL_LIGHT0,GL_DIFFUSE,white);
    glMaterialfv(GL_FRONT_AND_BACK,GL_DIFFUSE,diffuse);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glEnableClientState(GL_NORMAL_ARRAY);
    glNormalPointer(GL_FLOAT,0,front);
    glDrawArrays(GL_TRIANGLE_STRIP,0,4);
    if(glGetError() || !sample(32,32,64,191,128)) return 22;
    glNormalPointer(GL_FLOAT,0,back);
    glDrawArrays(GL_TRIANGLE_STRIP,0,4);
    if(glGetError() || !sample(32,32,0,0,0)) return 23;
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisable(GL_LIGHT0);
    glDisable(GL_LIGHTING);
    glDeleteBuffers(1,&buffer);
    return glGetError() ? 24 : 0;
}
