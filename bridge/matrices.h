#pragma once
#include <GLES/gl.h>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

// API 37 gfxstream rejects GL_MODELVIEW_MATRIX via glGetFloatv. Mirror only
// commands accepted by GL, in column-major order, with one stack per unit.
struct Matrices {
    using Matrix=std::array<GLfloat,16>;
    static constexpr Matrix identity{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    struct Stack {
        Matrix top=identity;
        std::vector<Matrix> saved;
        void multiply(const Matrix &right) {
            Matrix out{};
            for(int col=0;col<4;++col)
                for(int row=0;row<4;++row)
                    for(int k=0;k<4;++k)
                        out[col*4+row]+=top[k*4+row]*right[col*4+k];
            top=out;
        }
    };
    GLenum mode=GL_MODELVIEW;
    Stack model,projection;
    std::array<Stack,32> textures;
    Stack &current(unsigned unit) {
        if(mode==GL_TEXTURE) return textures[unit];
        return mode==GL_PROJECTION ? projection : model;
    }
    const Matrix &get(GLenum query,unsigned unit) const {
        if(query==GL_TEXTURE_MATRIX) return textures[unit].top;
        return query==GL_PROJECTION_MATRIX ? projection.top : model.top;
    }
    void update(std::string_view name,const uint32_t *a,unsigned unit,const uint8_t *mem) {
        if(name=="glMatrixMode") {mode=a[0];return;}
        auto &stack=current(unit);
        if(name=="glLoadIdentity") {stack.top=identity;return;}
        if(name=="glPushMatrix") {stack.saved.push_back(stack.top);return;}
        if(name=="glPopMatrix") {
            if(!stack.saved.empty()) {
                stack.top=stack.saved.back();
                stack.saved.pop_back();
            }
            return;
        }
        Matrix m=identity;
        auto fixed=[&](int i){return std::bit_cast<int32_t>(a[i])/65536.f;};
        auto number=[&](int i){return name.back()=='x' ? fixed(i) : std::bit_cast<float>(a[i]);};
        if(name=="glLoadMatrixf" || name=="glMultMatrixf") {
            std::memcpy(m.data(),mem+a[0],sizeof(m));
            if(name=="glLoadMatrixf") {stack.top=m;return;}
        } else if(name=="glTranslatex" || name=="glTranslatef") {
            m[12]=number(0);m[13]=number(1);m[14]=number(2);
        } else if(name=="glScalef") {
            m[0]=number(0);m[5]=number(1);m[10]=number(2);
        } else if(name=="glRotatex" || name=="glRotatef") {
            float x=number(1),y=number(2),z=number(3);
            float length=std::sqrt(x*x+y*y+z*z);
            if(length==0) return;
            x/=length;y/=length;z/=length;
            float angle=number(0)*0.017453292519943295f;
            float c=std::cos(angle),s=std::sin(angle),u=1-c;
            m={x*x*u+c, x*y*u+z*s, x*z*u-y*s, 0,
               x*y*u-z*s, y*y*u+c, y*z*u+x*s, 0,
               x*z*u+y*s, y*z*u-x*s, z*z*u+c, 0,
               0,0,0,1};
        } else if(name=="glFrustumx" || name=="glOrthox") {
            float l=fixed(0),r=fixed(1),b=fixed(2),t=fixed(3),n=fixed(4),f=fixed(5);
            if(name=="glFrustumx") {
                m[0]=2*n/(r-l);m[5]=2*n/(t-b);
                m[8]=(r+l)/(r-l);m[9]=(t+b)/(t-b);m[10]=-(f+n)/(f-n);
                m[11]=-1;m[14]=-2*f*n/(f-n);m[15]=0;
            } else {
                m[0]=2/(r-l);m[5]=2/(t-b);m[10]=-2/(f-n);
                m[12]=-(r+l)/(r-l);m[13]=-(t+b)/(t-b);m[14]=-(f+n)/(f-n);
            }
        } else return;
        stack.multiply(m);
    }
};
