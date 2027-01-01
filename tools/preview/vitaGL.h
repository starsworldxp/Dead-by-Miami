#pragma once
#define GL_GLEXT_PROTOTYPES
#include <GL/gl.h>
#include <GL/glext.h>
#include <stdio.h>
typedef int SceUID; typedef unsigned SceSize; typedef unsigned long long SceUInt64;
#define SCE_GXM_MULTISAMPLE_4X 2
extern long st_v, st_d; 
void vglInitExtended(int,int,int,int,int); void vglSwapBuffers(int);
void gluPerspective(double,double,double,double); void gluLookAt(double,double,double,double,double,double,double,double,double);
static inline void pcDA(GLenum m,GLint f,GLsizei n){ st_v+=n; st_d++; glDrawArrays(m,f,n);}
static inline void pcDE(GLenum m,GLsizei n,GLenum t,const void*p){ st_v+=n; st_d++; glDrawElements(m,n,t,p);}
#define glDrawArrays pcDA
#define glDrawElements pcDE
int pc_rand(void); void pc_srand(unsigned);
#define glFogf(a,b) glFogf(a,(a)==GL_FOG_DENSITY?(b)*1.2011f:(b))  /* vitaGL's exp2 fog is log2(e) stronger */
