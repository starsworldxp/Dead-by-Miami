/* build: gcc -DGAME='"x.c"'.  usage: harness outprefix shots.txt ; shot: name map x z py yawdeg pitchdeg flags(1=zombies,2=menu view) */
#define _GNU_SOURCE
#include <vitaGL.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <string.h>
#include <time.h>
#include <zlib.h>
static unsigned long long rs=1;
int pc_rand(void){rs=rs*6364136223846793005ULL+1;return (int)((rs>>32)&0x7fffffff);} void pc_srand(unsigned s){rs=s;}
#include <stdlib.h>
#define rand pc_rand
#define srand pc_srand
#define main game_main
static void PC_HOOK(float*,float*,float*,float*,float*,int*,unsigned);
#ifdef BK_DIR
#define PREVIEW PC_HOOK
#endif
#define sceGxmTransferFinish() ((void)0)
static int faceBase=-1;
#define SHOWFACES if(faceBase>=0){int b=faceBase;pitch=-0.02f;yaw=0;for(int i=0;i<6;i++){Actor*a=addActor(b+i,px+(2.5f-i)*0.42f,py-0.06f,pz+1.15f,PI+0.5f*((i&1)?1:-0.2f),0);a->lod=0;}}
#include GAME
#undef main
long st_v,st_d; static GLuint fbo,rb[2],rfb,rrb; static const char*outp,*shotf; static int shotI=-1,shotFr; static struct{char n[40];int m,fl;float x,z,y,a,p;}S_[200];static int nS; static int cur=-1;
static unsigned long long clk; unsigned long long sceKernelGetProcessTimeWide(void){return clk+=getenv("FPS60")?16667:33333;}
void sceCtrlSetSamplingMode(int a){} void sceCtrlPeekBufferPositive(int a,SceCtrlData*p,int n){memset(p,0,sizeof*p);p->lx=p->ly=p->rx=p->ry=128;}
void gluPerspective(double f,double a,double n,double r){double t=n*tan(f*3.14159265358979/360);glFrustum(-t*a,t*a,-t,t,n,r);}
void gluLookAt(double ex,double ey,double ez,double cx,double cy,double cz,double ux,double uy,double uz){
 double f[3]={cx-ex,cy-ey,cz-ez},l=sqrt(f[0]*f[0]+f[1]*f[1]+f[2]*f[2]);for(int i=0;i<3;i++)f[i]/=l;
 double s[3]={f[1]*uz-f[2]*uy,f[2]*ux-f[0]*uz,f[0]*uy-f[1]*ux};l=sqrt(s[0]*s[0]+s[1]*s[1]+s[2]*s[2]);for(int i=0;i<3;i++)s[i]/=l;
 double u[3]={s[1]*f[2]-s[2]*f[1],s[2]*f[0]-s[0]*f[2],s[0]*f[1]-s[1]*f[0]};
 double m[16]={s[0],u[0],-f[0],0,s[1],u[1],-f[1],0,s[2],u[2],-f[2],0,0,0,0,1};glMultMatrixd(m);glTranslated(-ex,-ey,-ez);}
void vglInitExtended(int a,int w,int h,int b,int ms){
 EGLDisplay d=((PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT"))(EGL_PLATFORM_SURFACELESS_MESA,0,0);
 eglInitialize(d,0,0);eglBindAPI(EGL_OPENGL_API);EGLContext c=eglCreateContext(d,0,EGL_NO_CONTEXT,0);
 if(!eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,c)){fprintf(stderr,"egl fail %x\n",eglGetError());exit(1);}
 fprintf(stderr,"%s\n",glGetString(GL_RENDERER));
 glGenFramebuffers(1,&fbo);glGenFramebuffers(1,&rfb);glGenRenderbuffers(2,rb);glGenRenderbuffers(1,&rrb);
 glBindFramebuffer(GL_FRAMEBUFFER,rfb);glBindRenderbuffer(GL_RENDERBUFFER,rrb);glRenderbufferStorage(GL_RENDERBUFFER,GL_RGBA8,960,544);glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,rrb);
 glBindFramebuffer(GL_FRAMEBUFFER,fbo);glBindRenderbuffer(GL_RENDERBUFFER,rb[0]);glRenderbufferStorageMultisample(GL_RENDERBUFFER,4,GL_RGBA8,960,544);glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,rb[0]);
 glBindRenderbuffer(GL_RENDERBUFFER,rb[1]);glRenderbufferStorageMultisample(GL_RENDERBUFFER,4,GL_DEPTH24_STENCIL8,960,544);glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_STENCIL_ATTACHMENT,GL_RENDERBUFFER,rb[1]);
 if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE){fprintf(stderr,"fbo\n");exit(1);} glViewport(0,0,w,h);glEnable(GL_DEPTH_TEST);
 FILE*f=fopen(shotf,"r");while(fscanf(f,"%39s %d %f %f %f %f %f %d",S_[nS].n,&S_[nS].m,&S_[nS].x,&S_[nS].z,&S_[nS].y,&S_[nS].a,&S_[nS].p,&S_[nS].fl)==8)nS++;fclose(f);}
static void wr32(unsigned char*p,unsigned v){p[0]=v>>24;p[1]=v>>16;p[2]=v>>8;p[3]=v;}
static void chunk(FILE*f,const char*t,unsigned char*d,unsigned n){unsigned char b[4];wr32(b,n);fwrite(b,1,4,f);unsigned c=crc32(crc32(0,(void*)t,4),d,n);fwrite(t,1,4,f);fwrite(d,1,n,f);wr32(b,c);fwrite(b,1,4,f);}
static void png(const char*n,int w,int h,unsigned char*px){unsigned char*r=malloc((w*3+1)*h);for(int y=0;y<h;y++){r[y*(w*3+1)]=0;for(int x=0;x<w;x++)memcpy(r+y*(w*3+1)+1+x*3,px+((h-1-y)*w+x)*4,3);}
 uLongf z=compressBound((w*3+1)*h);unsigned char*o=malloc(z);compress2(o,&z,r,(w*3+1)*h,3);FILE*f=fopen(n,"wb");fwrite("\x89PNG\r\n\x1a\n",1,8,f);unsigned char H[13]={0};wr32(H,w);wr32(H+4,h);H[8]=8;H[9]=2;chunk(f,"IHDR",H,13);chunk(f,"IDAT",o,z);chunk(f,"IEND",o,0);fclose(f);free(r);free(o);}
static void paths(void){static const float P[][4]={{72,20,0},{66,40,0},{64,48,0},{79,52,0},{72,60,0},{72,58,-3},{72,74,-3},{80,82,-3},{90,63,-3},{100,62,-3},{100,40,0},{44,90,0},{70,28,3.2},{78,40,3.2},{66,42,3.2},{76,48,3.2},{62,48,3.2},{58,80,3.2},{65,90,3.2},{75,93,3.2},{70,102,3.2},{86,103,3.2},{70,88,0},{70,101,0},{62,106,0},{72,126,0}};
 pathfind(startX,0,startZ);for(int i=0;i<sizeof P/sizeof*P;i++){int l=layerAt(P[i][0],P[i][1],P[i][2]);fprintf(stderr,"%g,%g y%g: layer %d floor %.2f dist %d\n",P[i][0],P[i][1],P[i][2],l,floorL(P[i][0],P[i][1],l),flow[l][(int)P[i][0]][(int)P[i][1]]);}
 int cnt=0;for(int l=0;l<2;l++)for(int i=0;i<G;i++)for(int j=0;j<G;j++)cnt+=flow[l][i][j]>0;fprintf(stderr,"cells %d\n",cnt);}
/*FACES*/
static struct timespec bt0;
static void PC_HOOK(float*px,float*pz,float*py,float*yaw,float*pitch,int*menu,unsigned vbo){
 if(shotI<0){for(int v=0;v<LOOKS;v+=7)for(int l=0;l<3;l++){int n=0,u=0;for(int p=0;p<PARTS;p++)n+=mesh[v][l][p].count,u+=mesh[v][l][p].verts;fprintf(stderr,"look %d lod %d: %d idx %d verts\n",v,l,n,u);}fprintf(stderr,"people total %d\n",mesh[LOOKS-1][2][PARTS-1].first);}
 if(shotI<0||shotFr>=4){ if(++shotI>=nS)exit(0); shotFr=0; if(S_[shotI].m!=cur){struct timespec a,b;clock_gettime(CLOCK_MONOTONIC,&a);load(cur=S_[shotI].m,vbo);glFinish();clock_gettime(CLOCK_MONOTONIC,&b);if(getenv("PATHS"))paths(); fprintf(stderr,"load map %d: %.0f ms\n",cur,(b.tv_sec-a.tv_sec)*1e3+(b.tv_nsec-a.tv_nsec)*1e-6);} }
 faceBase=S_[shotI].fl&8?(int)S_[shotI].p:-1; *menu=S_[shotI].fl>>1&1; clockT=*menu?S_[shotI].a:20; *px=S_[shotI].x;*pz=S_[shotI].z;*py=S_[shotI].y;*yaw=S_[shotI].a*PI/180;*pitch=S_[shotI].p*PI/180;
 if(S_[shotI].fl&4){*px=startX+S_[shotI].x;*pz=startZ+S_[shotI].z;}
 memset(zed,0,sizeof zed); if(S_[shotI].fl&1)for(int i=0;i<5;i++){float d=4+i*2.2f,o=(i%3-1)*0.35f;zed[i].x=*px+sinf(*yaw+o)*d;zed[i].z=*pz+cosf(*yaw+o)*d;zed[i].yaw=*yaw+PI;zed[i].hp=5;zed[i].t=i;zed[i].y=*py;}

 if(S_[shotI].fl&16){ /* a line of cats: walking, running, pouncing, striking, fallen, crouching */
  for(int i=0;i<6;i++){Zombie*e=&zed[i];float o=(i-2.5f)*1.5f,d=getenv("CATD")?atof(getenv("CATD")):3.4f;if(getenv("CATD"))o*=0.55f;e->x=*px+sinf(*yaw)*d+cosf(*yaw)*-o;e->z=*pz+cosf(*yaw)*d+sinf(*yaw)*o;e->y=*py;e->hp=5;e->t=3+i*1.3f;e->yaw=*yaw+PI+(S_[shotI].fl&32?1.35f:(i-2.5f)*0.25f+0.45f);
   catS[i].x=e->x;catS[i].z=e->z;catS[i].phase=0.15f+i*0.1f;catS[i].spd=i==0?1.6f:i==1?5:0;catS[i].run=i==1;if(i==2)e->leap=0.30f;if(i==3){e->atk=0.72f;e->bit=1;}if(i==4){e->hp=0;e->die=DIE-1;e->counted=1;}if(i==5)e->leap=0.70f;if(getenv("FACE")){e->y=*py+0.55f;e->leap=0;e->atk=0;e->hp=5;e->die=0;e->counted=0;catS[i].spd=1;catS[i].run=0;e->yaw=*yaw+PI+(i%3-1)*0.5f*atof(getenv("FACE"));}}}
 shotFr++; st_v=st_d=0;}
void vglSwapBuffers(int a){ if(glGetError())fprintf(stderr,"GL error\n"); if(shotFr==4){static unsigned char px[960*544*4];glBindFramebuffer(GL_READ_FRAMEBUFFER,fbo);glBindFramebuffer(GL_DRAW_FRAMEBUFFER,rfb);glBlitFramebuffer(0,0,960,544,0,0,960,544,GL_COLOR_BUFFER_BIT,GL_NEAREST);glBindFramebuffer(GL_FRAMEBUFFER,rfb);glReadPixels(0,0,960,544,GL_RGBA,GL_UNSIGNED_BYTE,px);glBindFramebuffer(GL_FRAMEBUFFER,fbo);char n[200];snprintf(n,200,"%s%s.png",outp,S_[shotI].n);png(n,960,544,px);fprintf(stderr,"%-12s verts %7ld draws %4ld world %d shad %d spill %d\n",S_[shotI].n,st_v,st_d,worldN,shadN,spillN);} }
int main(int c,char**v){outp=v[1];shotf=v[2];return game_main();}
