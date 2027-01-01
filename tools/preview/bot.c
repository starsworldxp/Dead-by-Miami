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
static void hook(float*px,float*pz,float*py,float*yaw,float*pitch,int*menu,unsigned vbo,int*score,float*health,int*gun,float*calm,int*mags,int*res,int*dead);
#define PC_HOOK(a,b,c,d,e,f,g) hook(a,b,c,d,e,f,g,&score,&health,&gun,&calm,mags,res,&dead)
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
void sceCtrlSetSamplingMode(int a){} void sceCtrlPeekBufferPositive(int a,SceCtrlData*p,int n);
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

static struct{float*px,*pz,*py,*yaw,*pitch,*health;int*score,*gun,*menu,*mags,*res,*dead;float*calm;}B; static int bf,tgt=-1,BM,lastW=0,shotEvery,maxA,lastScore; static double bt,rT; static float hurtSum,lastH,skill,stuckT,qx,qz;
static unsigned short bflow[2][G][G];
static void goal(float x,float y,float z){int(*was)[G][G]=flow;pathfind(x,y,z);for(int l=0;l<2;l++)for(int i=0;i<G;i++)for(int j=0;j<G;j++)bflow[l][i][j]=flow[l][i][j];flow=was;pathCell=-1;}
static void hook(float*px,float*pz,float*py,float*yaw,float*pitch,int*menu,unsigned vbo,int*score,float*health,int*gun,float*calm,int*mags,int*res,int*dead){
 B.px=px;B.pz=pz;B.py=py;B.yaw=yaw;B.pitch=pitch;B.menu=menu;B.score=score;B.health=health;B.gun=gun;B.calm=calm;B.mags=mags;B.res=res;B.dead=dead;
 if(!bf++)return;
 if(*menu)return; bt+=1/30.0; int al=0;for(int i=0;i<MAXZ;i++)al+=zed[i].hp>0; if(al>maxA)maxA=al; if(*health<lastH-1)hurtSum+=lastH-*health; lastH=*health;
 if(wave!=lastW||*dead){printf("%6.1fs round %d starts; last took %.0fs, most at once %d, damage %.0f, score %d, perks %d%d%d%d forge %d guns %d%d%d%d%d bars %d crate %d\n",bt,wave,bt-rT,maxA,hurtSum,*score,perk[0],perk[1],perk[2],perk[3],upg[*gun],own[0],own[1],own[2],own[3],own[4],barN,crateAt);lastW=wave;rT=bt;maxA=0;hurtSum=0;fflush(stdout);}
 if(*dead||bt>atof(getenv("SECS"))){exit(0);} }
void sceCtrlPeekBufferPositive(int a,SceCtrlData*p,int n){memset(p,0,sizeof*p);p->lx=p->ly=p->rx=p->ry=128; static int f;f++; if(!B.px)return; if(*B.menu){if(f>10&&f%4==0)p->buttons=picNow<0||ids[picNow]!=BM?SCE_CTRL_RIGHT:SCE_CTRL_CROSS;return;}
 float x=*B.px,z=*B.pz,y=*B.py; Zombie*best=0;float bd=1e9,near1=1e9; for(int i=0;i<MAXZ;i++)if(zed[i].hp>0){float dx=zed[i].x-x,dz=zed[i].z-z,d=sqrtf(dx*dx+dz*dz);if(d<near1)near1=d; int vis=1;for(float k=.5;k<d;k+=.5)if(floorAt(x+dx*k/d,z+dz*k/d)>y+1.4f)vis=0; if(vis&&fabsf(zed[i].y-y)<2&&d<bd){bd=d;best=&zed[i];}}
 float mx=0,mz=0; /* world move */
 /* shopping */
 static float gx,gy,gz; static int want=0; if(f%30==0){want=0; if(near1>6||*B.calm>0){ for(int i=0;i<barN&&!want;i++){int k=bar_[i].kind; if((k==P_FORGE?!upg[*B.gun]:k>=W_MP7?!own[wallGun[k-W_MP7]]:!perk[k])&&*B.score>=barCost[k]){gx=bar_[i].x+sinf(bar_[i].yaw)*1.1f;gz=bar_[i].z+cosf(bar_[i].yaw)*1.1f;gy=bar_[i].y;want=1;}}
   if(!want&&crateAt>=0&&(crateT!=0||(*B.score>=950&&*B.score<8000&&!own[2]))){want=2;gx=chest[crateAt].x;gz=chest[crateAt].z+1.2f;gy=chest[crateAt].y;}
   for(int i=0;i<5;i++)if(drop[i].t>0){want=3;gx=drop[i].x;gz=drop[i].z;gy=drop[i].y;}
   if(B.res[*B.gun]<40&&*B.score>=250){float bb=1e9;for(int i=0;i<chestN;i++)if(i!=crateAt&&!chest[i].open){float d=hypotf(chest[i].x-x,chest[i].z-z);if(d<bb){bb=d;gx=chest[i].x;gz=chest[i].z+1.2f;gy=chest[i].y;want=4;}}}
   if(want)goal(gx,gy,gz);}}
 if(want){ if(hypotf(gx-x,gz-z)<1.0f){mx=gx-x;mz=gz-z;if(f%8==0&&(want!=2||crateT<=0))p->buttons|=SCE_CTRL_SQUARE;} else {int l=layerAt(x,z,y),bi=-1,bv=bflow[l][(int)x][(int)z];if(!bv)bv=99999;for(int i=0;i<8;i++){int a=(int)(x+.5f*0+sinf(i*PI/4)*1.0f),b=(int)(z+cosf(i*PI/4)*1.0f);if(a<1||b<1||a>=G-1||b>=G-1)continue;int v=bflow[l][a][b];if(v&&v<bv){bv=v;bi=i;}}if(bi>=0){mx=floorf(x+sinf(bi*PI/4))+.5f-x;mz=floorf(z+cosf(bi*PI/4))+.5f-z;}} }
 if(near1<5.5f){float bs=-1e9;int bi=-1;for(int i=0;i<16;i++){float sx=sinf(i*PI/8),sz=cosf(i*PI/8),s=0;int k;for(k=1;k<=7;k++){float f2=floorAt(x+sx*k*.7f,z+sz*k*.7f);if(f2>y+.5f||f2<y-1)break;}s=k*1.0f;for(int j=0;j<MAXZ;j++)if(zed[j].hp>0){float d=hypotf(zed[j].x-x-sx*2.5f,zed[j].z-z-sz*2.5f);s-=9/(d*d+.3f);}if(s>bs){bs=s;bi=i;}}mx=sinf(bi*PI/8);mz=cosf(bi*PI/8);if(near1<3)p->buttons|=SCE_CTRL_CIRCLE;}
 float l=hypotf(mx,mz),s=sinf(*B.yaw),c=cosf(*B.yaw); if(l>0.05f){mx/=l;mz/=l; float fw=mx*s+mz*c,st=mx*-c+mz*s; p->ly=128-fw*120;p->lx=128+st*120;}
 if(best){float ty=atan2f(best->x-x,best->z-z)-*B.yaw;while(ty>PI)ty-=2*PI;while(ty<-PI)ty+=2*PI; float jit=sinf(f*.13f)*0.03f*skill; ty+=jit; float e=fmaxf(-1,fminf(1,ty*2.6f)); p->rx=128-(e<0?-1:1)*sqrtf(fabsf(e))*120; float tp=atan2f(best->y+(BM==3?0.75f:1.35f)-(y+1.7f),bd)-*B.pitch; e=fmaxf(-1,fminf(1,tp*3)); p->ry=128-(e<0?-1:1)*sqrtf(fabsf(e))*120; if(bd<1.9f&&f%20==0)p->buttons|=SCE_CTRL_RIGHT; if(fabsf(ty)<0.35f/fmaxf(1,bd)+0.02f&&bd<30&&best->rise<=0)p->buttons|=SCE_CTRL_RTRIGGER;}
 else if(want&&l>0.05f){float ty=atan2f(mx,mz)-*B.yaw;while(ty>PI)ty-=2*PI;while(ty<-PI)ty+=2*PI;p->rx=128-fmaxf(-1,fminf(1,ty*2))*100;}
 if(B.mags[*B.gun]<8&&B.res[*B.gun]>0&&near1>6&&!want&&f%8==0)p->buttons|=SCE_CTRL_SQUARE;
 if(B.mags[*B.gun]==0&&B.res[*B.gun]==0&&f%10==0)p->buttons|=SCE_CTRL_TRIANGLE;
}

void vglSwapBuffers(int a){ static int nshot; if(glGetError())printf("GL error at %.1f\n",bt); static int cap_; if(cap_){cap_=0;static unsigned char px[960*544*4];glDisable(GL_RASTERIZER_DISCARD);glBindFramebuffer(GL_READ_FRAMEBUFFER,fbo);glBindFramebuffer(GL_DRAW_FRAMEBUFFER,rfb);glBlitFramebuffer(0,0,960,544,0,0,960,544,GL_COLOR_BUFFER_BIT,GL_NEAREST);glBindFramebuffer(GL_FRAMEBUFFER,rfb);glReadPixels(0,0,960,544,GL_RGBA,GL_UNSIGNED_BYTE,px);glBindFramebuffer(GL_FRAMEBUFFER,fbo);char n[200];snprintf(n,200,"%s%03d.png",outp,nshot++);png(n,960,544,px);printf("  shot %03d at %.1f verts %ld draws %ld\n",nshot-1,bt,st_v,st_d);}
 static long mv,md; if(st_v>mv){mv=st_v;md=st_d;printf("  peak verts %ld draws %ld at %.1f\n",mv,md,bt);} st_v=st_d=0;
 static double nx=3; if(bt>=nx){nx+=atof(getenv("EVERY"));cap_=1;} if(cap_)glDisable(GL_RASTERIZER_DISCARD);else glEnable(GL_RASTERIZER_DISCARD);}
int main(int c,char**v){outp=v[1];BM=atoi(v[2]);skill=c>3?atof(v[3]):1;shotf="/dev/null";return game_main();}
