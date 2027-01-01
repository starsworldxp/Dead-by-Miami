/* just enough of the Vita SDK and OpenGL for src/main.c to compile on a PC with no screen */
#pragma once
#include <stdio.h>
#include <stdlib.h>
typedef unsigned GLuint; typedef float GLfloat; typedef int SceUID; typedef unsigned SceSize; typedef unsigned long long SceUInt64;
#define glBindBuffer(...) ((void)0)
#define glBindTexture(...) ((void)0)
#define glBlendFunc(...) ((void)0)
#define glBufferData(...) ((void)0)
#define glClear(...) ((void)0)
#define glClearColor(...) ((void)0)
#define glColor4f(...) ((void)0)
#define glColorMask(...) ((void)0)
#define glColorPointer(...) ((void)0)
#define glCompressedTexImage2D(...) ((void)0)
#define glDeleteBuffers(...) ((void)0)
#define glDepthFunc(...) ((void)0)
#define glDepthMask(...) ((void)0)
#define glDisable(...) ((void)0)
#define glDisableClientState(...) ((void)0)
#define GL_UNSIGNED_SHORT 1
#define GL_ELEMENT_ARRAY_BUFFER 2
#define glDrawArrays(...) ((void)0)
#define glDrawElements(...) ((void)0)
#define sceGxmTransferFinish() ((void)0)
#define glEnable(...) ((void)0)
#define glEnableClientState(...) ((void)0)
#define glFinish(...) ((void)0)
#define glFogf(...) ((void)0)
#define glFogfv(...) ((void)0)
#define glFogi(...) ((void)0)
#define glGenBuffers(...) ((void)0)
#define glGenTextures(...) ((void)0)
#define glGetFloatv(...) ((void)0)
#define glLoadIdentity(...) ((void)0)
#define glMatrixMode(...) ((void)0)
#define glOrtho(...) ((void)0)
#define glPopMatrix(...) ((void)0)
#define glPushMatrix(...) ((void)0)
#define glRotatef(...) ((void)0)
#define glScalef(...) ((void)0)
#define glTexCoordPointer(...) ((void)0)
#define glTexEnvi(...) ((void)0)
#define glTexEnvf(...) ((void)0)
#define glActiveTexture(...) ((void)0)
#define glClientActiveTexture(...) ((void)0)
#define glTexImage2D(...) ((void)0)
#define glTexParameteri(...) ((void)0)
#define glTranslatef(...) ((void)0)
#define glVertexPointer(...) ((void)0)
#define gluLookAt(...) ((void)0)
#define gluPerspective(...) ((void)0)
#define vglInitExtended(...) ((void)0)
#define vglSwapBuffers(...) ((void)0)
enum { GL_ZERO_, GL_ARRAY_BUFFER, GL_TRUE, GL_FALSE, GL_BLEND, GL_COLOR_ARRAY, GL_VERTEX_ARRAY, GL_TEXTURE_COORD_ARRAY, GL_TRIANGLES, GL_QUADS, GL_FLOAT, GL_SHORT, GL_TEXTURE_2D };
#define sceKernelCreateThread(...) 0
#define sceKernelStartThread(...) 0
#define sceKernelGetProcessTimeWide() 0ull
#define sceAudioOutOpenPort(...) 0
#define sceAudioOutOutput(...) ((void)0)
enum { SCE_CTRL_CROSS = 1, SCE_CTRL_LTRIGGER, SCE_CTRL_RTRIGGER, SCE_CTRL_LEFT, SCE_CTRL_RIGHT, SCE_CTRL_UP };
