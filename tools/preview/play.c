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
  }
void sceCtrlPeekBufferPositive(int a,SceCtrlData*p,int n){memset(p,0,sizeof*p);p->lx=p->ly=p->rx=p->ry=128; static int f;f++; if(!B.px)return; if(*B.menu){if(f>10&&f%4==0)p->buttons=picNow<0||ids[picNow]!=BM?SCE_CTRL_RIGHT:SCE_CTRL_CROSS;return;}

 static int test=-1,tf; static float hi,t0y; static int landed; float*X=B.px,*Z=B.pz,*Y=B.py;
 static const struct{const char*n;float x,z,y,yaw;int frames,mode;}T_[]={
  {"hold X on a mat (want about 5.1)",72,66,0,0,240,1},{"timed X on a mat (want about 10.3)",72,66,0,0,520,2},{"step on a mat, no X (want 0)",72,66,0,0,60,0},
  {"hold X on the floor, running (many small jumps)",46,88,0,PI,90,3},{"drop into foam, then hold X",64,86,5,0,150,4},{"slide",48,99,5,PI,200,5},{"climbing wall",96,95,0,0,150,6},{"leaning mat",62,55.6,2.5,PI,60,7},
  {"first ledge from the court",56,75,0,0,130,8},{"ledge 1 to 2",57,80,4.25,PI/2,150,9},{"ledge 2 to summit",65,80,8,PI/2,150,9},
  {"chased mid-court while bouncing",72,66,0,0,1500,11},{"chased on ledge 1",56,80,4.25,0,1500,10},{"chased on the summit",71.5,79.5,11.5,0,2400,10},{"chased on the gallery",70,101,5,0,1500,10},{"chased in foam",50,86,-1,0,1200,10},{"chased on ninja pad",84,90,-1,0,1200,10},{"chased behind the bar",70,102,0,0,1200,10}};
 int nT=sizeof T_/sizeof*T_; static float minD; static int jumps; static float lastV;
 if(test<0||tf>=T_[test].frames){ if(test>=0){printf("%-48s highest %.2f  ended %.1f,%.1f y%.2f  jumps %d",T_[test].n,hi,*X,*Z,*Y,jumps); if(T_[test].mode>=10)printf("  first bite after %.1fs",minD); printf("\n");fflush(stdout);}
   if(++test>=nT)exit(0); tf=0;hi=-9;jumps=0;minD=-1;*X=T_[test].x;*Z=T_[test].z;*Y=T_[test].y;*B.yaw=T_[test].yaw;*B.pitch=0;*B.health=100;memset(zed,0,sizeof zed);left=T_[test].mode>=10?6:0;spawnT=0;wave=3; *B.calm=T_[test].mode>=10?0:9; }
 int m=T_[test].mode; tf++; if(m<10){left=0;*B.calm=9;*B.health=100;} if(*Y>hi&&tf>3)hi=*Y; static float py_; if(*Y>py_+.05f&&!landed){jumps++;landed=1;} if(*Y<py_)landed=0; float vy_=*Y-py_; py_=*Y;
 if((m==1&&tf>2)||m==3||m==4)p->buttons|=SCE_CTRL_CROSS; if(m==4&&tf<40)p->buttons=0; if(m==3){p->buttons|=SCE_CTRL_CIRCLE;p->ly=0;}
 if(m==2&&(tf==2||(vy_<0&&*Y+vy_*3.2f<0)))p->buttons|=SCE_CTRL_CROSS; 
 if(m==5||m==6){p->ly=tf<(m==5?25:150)?0:128;} if(m==7){p->ly=0;p->buttons=0;}
 if(m==8){if(tf<20)p->buttons|=SCE_CTRL_CROSS;if(tf>12&&*Z<80)p->ly=40;}
 if(m==9){if(tf<20)p->buttons|=SCE_CTRL_CROSS;if(tf>8&&tf<150&&*X<(test==9?64:71.5f))p->ly=0;}
 if(m==11)p->buttons|=SCE_CTRL_CROSS; if(m>=10){if(getenv("LOUD")&&tf%150==0)for(int i=0;i<MAXZ;i++)if(zed[i].hp>0)printf("   t%.0f z%d %.1f,%.1f y%.1f flow %d air %.1f\n",tf/30.0,i,zed[i].x,zed[i].z,zed[i].y,flow[layerAt(zed[i].x,zed[i].z,zed[i].y)][(int)zed[i].x][(int)zed[i].z],zed[i].air); if(*B.health<99&&minD<0)minD=tf/30.0;if(minD>=0&&tf<T_[test].frames)tf=T_[test].frames;}
}

void vglSwapBuffers(int a){ static int nshot; if(glGetError())printf("GL error at %.1f\n",bt); static int cap_; if(cap_){cap_=0;static unsigned char px[960*544*4];glDisable(GL_RASTERIZER_DISCARD);glBindFramebuffer(GL_READ_FRAMEBUFFER,fbo);glBindFramebuffer(GL_DRAW_FRAMEBUFFER,rfb);glBlitFramebuffer(0,0,960,544,0,0,960,544,GL_COLOR_BUFFER_BIT,GL_NEAREST);glBindFramebuffer(GL_FRAMEBUFFER,rfb);glReadPixels(0,0,960,544,GL_RGBA,GL_UNSIGNED_BYTE,px);glBindFramebuffer(GL_FRAMEBUFFER,fbo);char n[200];snprintf(n,200,"%s%03d.png",outp,nshot++);png(n,960,544,px);printf("  shot %03d at %.1f verts %ld draws %ld\n",nshot-1,bt,st_v,st_d);}
 static long mv,md; if(st_v>mv){mv=st_v;md=st_d;printf("  peak verts %ld draws %ld at %.1f\n",mv,md,bt);} st_v=st_d=0;
 static double nx=3; if(bt>=nx){nx+=atof(getenv("EVERY"));cap_=1;} if(cap_)glDisable(GL_RASTERIZER_DISCARD);else glEnable(GL_RASTERIZER_DISCARD);}
int main(int c,char**v){outp=v[1];BM=atoi(v[2]);skill=c>3?atof(v[3]):1;shotf="/dev/null";return game_main();}
