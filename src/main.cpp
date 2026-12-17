#include <M5Cardputer.h>
#include <Arduino.h>
#include <math.h>
#include <algorithm>
#include <esp_system.h>

// Aero Combat ADV — compact, procedural 3D flight game for M5Stack Cardputer ADV.
// This is an arcade-scale simulation optimized for a 240x135 screen and ESP32-S3.

static constexpr int SW = 240, SH = 135;
static constexpr float PI_F = 3.14159265358979f;
static constexpr float DEG = PI_F / 180.0f;
static constexpr int MAX_POLYS = 1800;

struct V3 { float x, y, z; };
struct P2 { int16_t x, y; };
struct Poly { P2 a,b,c; float depth; uint16_t color; };
struct Plane {
  V3 pos, vel;
  float yaw=0, pitch=0, roll=0;
  float throttle=0.62f, health=100;
  float flap=0, gear=0;
  bool alive=true, enemy=false, airliner=false;
  float aiTimer=0, fireTimer=0, chaffTimer=0;
  int model=0, team=0;
};
struct Missile { V3 pos, vel; int target=-1; float life=0; bool active=false, radar=false; int owner=0; };

static M5Canvas frame(&M5Cardputer.Display);
static Poly polys[MAX_POLYS];
static int polyCount=0;
static Plane player;
static Plane actors[7];
static int actorCount=0;
static Missile missiles[12];
static int missileStock=6, chaffStock=8;
static float chaffPulse=0, radarSweep=0, worldClock=0;
static bool menuOpen=true, gameStarted=false, menuDirty=true;
static int menuRow=0, modeIndex=0, planeIndex=0, difficulty=1, cameraMode=0, missileRadar=0;
static bool gearDown=true, flapsDown=false, targetLocked=false;
static int lockedTarget=-1, score=0, landingStatus=0;
static float frameDt=0.033f;
static uint32_t lastFrameMs=0;
static float terrainSeed=0;
static uint8_t prevKeys[128]={0};
static Keyboard_Class::KeysState keys;

static const char* planeNames[] = {
  "F-16C FALCON", "F-15C EAGLE", "F/A-18C HORNET", "F-22 RAPTOR",
  "SU-27 FLANKER", "SU-35 FLANKER-E", "MIG-29 FULCRUM", "JAS-39 GRIPEN",
  "MIRAGE 2000", "RAFALE", "EUROFIGHTER", "A-320 AIRLINER"
};
static const int planeCount = sizeof(planeNames)/sizeof(planeNames[0]);
static const char* modeNames[] = { "FREE FLIGHT", "AIR COMBAT", "INTERCEPT" };
static const uint16_t planeLiveries[] = {0xAEBF,0xC638,0x9DDF,0xBDF7,0x9EBF,0xAEBF,0xAEBF,0x3D7F,0xBDF7,0xAEBF,0xAEBF};
static const char* diffNames[] = { "EASY", "NORMAL", "ACE" };

static inline V3 v3(float x,float y,float z){ return {x,y,z}; }
static inline V3 add(V3 a,V3 b){ return {a.x+b.x,a.y+b.y,a.z+b.z}; }
static inline V3 sub(V3 a,V3 b){ return {a.x-b.x,a.y-b.y,a.z-b.z}; }
static inline V3 mul(V3 a,float s){ return {a.x*s,a.y*s,a.z*s}; }
static inline float dot(V3 a,V3 b){ return a.x*b.x+a.y*b.y+a.z*b.z; }
static inline V3 cross(V3 a,V3 b){ return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
static inline float len(V3 a){ return sqrtf(dot(a,a)); }
static inline V3 norm(V3 a){ float l=len(a); return l>0.0001f?mul(a,1.0f/l):v3(0,0,0); }
static inline float clampf(float x,float a,float b){ return x<a?a:(x>b?b:x); }
static inline float wrapPi(float a){ while(a>PI_F)a-=2*PI_F; while(a<-PI_F)a+=2*PI_F; return a; }
static inline float approach(float a,float b,float step){ return a<b?fminf(a+step,b):fmaxf(a-step,b); }

static uint32_t hash32(uint32_t x) {
  x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16; return x;
}
static float hash01(int x,int z) {
  uint32_t h=hash32((uint32_t)(x*73856093U) ^ (uint32_t)(z*19349663U) ^ (uint32_t)terrainSeed);
  return (h & 0x00ffffff) / 16777215.0f;
}
static float groundAt(float x,float z) {
  float broad = sinf((x+terrainSeed)*0.0016f)*18.0f + cosf((z-terrainSeed)*0.00115f)*24.0f;
  float hills = sinf(x*0.0042f + z*0.0018f)*7.0f + cosf(z*0.0035f-x*0.001f)*5.0f;
  return broad+hills;
}
static bool keyDown(char c) {
  if(c>='a'&&c<='z') { for(char k:keys.word) if(k==c || k==(char)(c-'a'+'A')) return true; }
  else for(char k:keys.word) if(k==c) return true;
  return false;
}
static bool keyPressed(char c) {
  bool d=keyDown(c); bool p=d && !prevKeys[(uint8_t)c]; prevKeys[(uint8_t)c]=d; return p;
}
static bool anyMenuKey(char c) { return keyPressed(c); }

static V3 rotateLocal(V3 p,const Plane& a) {
  float cr=cosf(a.roll), sr=sinf(a.roll);
  float cp=cosf(a.pitch), sp=sinf(a.pitch);
  float cy=cosf(a.yaw), sy=sinf(a.yaw);
  V3 r={p.x*cr-p.y*sr,p.x*sr+p.y*cr,p.z};
  V3 q={r.x,r.y*cp-r.z*sp,r.y*sp+r.z*cp};
  return {q.x*cy+q.z*sy,q.y,-q.x*sy+q.z*cy};
}
static V3 forwardOf(const Plane& p) { return norm(rotateLocal(v3(0,0,1),p)); }
static V3 rightOf(const Plane& p) { return norm(rotateLocal(v3(1,0,0),p)); }
static V3 upOf(const Plane& p) { return norm(rotateLocal(v3(0,1,0),p)); }

static V3 camPos, camR, camU, camF;
static void setupCamera() {
  V3 f=forwardOf(player), r=rightOf(player), u=upOf(player);
  if(cameraMode==0) { camPos=sub(add(player.pos,mul(u,3.0f)),mul(f,44.0f)); camF=norm(sub(add(player.pos,mul(f,10.0f)),camPos)); }
  else if(cameraMode==1) { camPos=add(add(player.pos,mul(u,1.3f)),mul(f,2.1f)); camF=f; }
  else {
    float a=worldClock*0.22f;
    camPos=add(player.pos,v3(sinf(a)*34.0f,10.0f,-cosf(a)*34.0f));
    camF=norm(sub(player.pos,camPos));
  }
  camR=norm(cross(v3(0,1,0),camF));
  if(len(camR)<0.1f) camR=v3(1,0,0);
  camU=norm(cross(camF,camR));
  if(cameraMode!=1) { // keep the camera bank visible, but limit roll for a readable HUD
    float c=cosf(player.roll*0.42f),s=sinf(player.roll*0.42f);
    V3 rr=add(mul(camR,c),mul(camU,s));
    V3 uu=add(mul(camU,c),mul(camR,-s)); camR=rr; camU=uu;
  }
}
static bool project(V3 w,P2 &p,float &z) {
  V3 d=sub(w,camPos); float x=dot(d,camR), y=dot(d,camU); z=dot(d,camF);
  if(z<2.0f) return false;
  float focal=106.0f;
  p.x=(int16_t)(SW*0.5f + x*focal/z);
  p.y=(int16_t)(SH*0.47f - y*focal/z);
  return p.x>-80 && p.x<SW+80 && p.y>-100 && p.y<SH+100;
}
static void tri3(V3 a,V3 b,V3 c,uint16_t col) {
  if(polyCount>=MAX_POLYS) return;
  P2 pa,pb,pc; float za,zb,zc;
  if(!project(a,pa,za)||!project(b,pb,zb)||!project(c,pc,zc)) return;
  polys[polyCount++]={pa,pb,pc,(za+zb+zc)/3.0f,col};
}
static void quad3(V3 a,V3 b,V3 c,V3 d,uint16_t col) { tri3(a,b,c,col); tri3(a,c,d,col); }
static void drawPolys() {
  // Far to near painter sort. The capped polygon list keeps memory bounded.
  std::sort(polys, polys+polyCount, [](const Poly& a,const Poly& b){ return a.depth>b.depth; });
  for(int i=0;i<polyCount;i++) frame.fillTriangle(polys[i].a.x,polys[i].a.y,polys[i].b.x,polys[i].b.y,polys[i].c.x,polys[i].c.y,polys[i].color);
  polyCount=0;
}

static uint16_t shade(uint16_t c,int k) {
  int r=((c>>11)&31)*k/100, g=((c>>5)&63)*k/100, b=(c&31)*k/100;
  return (uint16_t)((r<<11)|(g<<5)|b);
}
static void renderTerrain() {
  // Coarse terrain strips with seeded hills and valleys.
  for(int iz=0;iz<8;iz++) {
    float z0=player.pos.z+80.0f+iz*95.0f, z1=z0+95.0f;
    for(int ix=-5;ix<5;ix++) {
      float x0=player.pos.x+ix*95.0f, x1=x0+95.0f;
      V3 a=v3(x0,groundAt(x0,z0),z0), b=v3(x1,groundAt(x1,z0),z0);
      V3 c=v3(x1,groundAt(x1,z1),z1), d=v3(x0,groundAt(x0,z1),z1);
      uint16_t c0=((ix+iz)&1)?0x2D86:0x3568;
      quad3(a,b,c,d,c0);
    }
  }
  // A low polygon ridge line on the far horizon.
  for(int i=0;i<12;i++) {
    float x=player.pos.x+(i-6)*210.0f, z=player.pos.z+900.0f+(i%3)*40.0f;
    float h=groundAt(x,z)+65.0f+hash01(i,9)*65.0f;
    V3 base=v3(x,groundAt(x,z),z), peak=v3(x,h,z+35.0f);
    tri3(base,v3(x-150,groundAt(x-150,z),z),peak,0x52B0);
    tri3(base,peak,v3(x+150,groundAt(x+150,z),z),0x438C);
  }
}
static void renderBuildings() {
  // Massive 22x20 generated downtown, deterministic per world tile.
  const float cx=420.0f, cz=780.0f, spacing=74.0f;
  int gx0=(int)floorf((player.pos.x-cx)/spacing), gz0=(int)floorf((player.pos.z-cz)/spacing);
  for(int gz=gz0-7;gz<=gz0+12;gz++) for(int gx=gx0-12;gx<=gx0+12;gx++) {
    float x=cx+gx*spacing, z=cz+gz*spacing;
    float dx=x-player.pos.x, dz=z-player.pos.z;
    if(dx*dx+dz*dz>1700.0f*1700.0f) continue;
    // Leave a clear approach corridor for the short urban runway.
    if(fabsf(x-100.0f)<68.0f && fabsf(z-780.0f)<420.0f) continue;
    float r=hash01(gx+1200,gz-1200);
    if(r<0.76f) continue; // only the closest representative blocks are drawn; city extends beyond the horizon
    float w=15.0f+r*17.0f, d=15.0f+hash01(gx+12,gz+99)*20.0f;
    float h=28.0f+powf(hash01(gx-88,gz+77),2.0f)*235.0f;
    float y=groundAt(x,z);
    V3 p[8]={v3(x-w,y,z-d),v3(x+w,y,z-d),v3(x+w,y,z+d),v3(x-w,y,z+d),
             v3(x-w,y+h,z-d),v3(x+w,y+h,z-d),v3(x+w,y+h,z+d),v3(x-w,y+h,z+d)};
    uint16_t base=(h>170)?0x7BDE:(h>90?0x5AD6:0x422C);
    quad3(p[0],p[1],p[5],p[4],shade(base,76));
    quad3(p[1],p[2],p[6],p[5],shade(base,92));
    quad3(p[2],p[3],p[7],p[6],shade(base,68));
    quad3(p[3],p[0],p[4],p[7],shade(base,82));
    quad3(p[4],p[5],p[6],p[7],0xBDF7);
  }
}
static void renderAirport() {
  // Two long concrete runways, markings, taxiways and a perimeter apron.
  float x=-560.0f, z=760.0f, y=groundAt(x,z)+1.2f;
  quad3(v3(x-68,y,z-580),v3(x+68,y,z-580),v3(x+68,y,z+580),v3(x-68,y,z+580),0x7BEF);
  quad3(v3(x-22,y+0.3f,z-540),v3(x+22,y+0.3f,z-540),v3(x+22,y+0.3f,z+540),v3(x-22,y+0.3f,z+540),0x5AEB);
  for(int i=0;i<13;i++) {
    float zz=z-510+i*82;
    quad3(v3(x-1.6f,y+0.8f,zz),v3(x+1.6f,y+0.8f,zz),v3(x+1.6f,y+0.8f,zz+35),v3(x-1.6f,y+0.8f,zz+35),0xFFFF);
  }
  float x2=-345.0f;
  quad3(v3(x2-35,y,z-390),v3(x2+35,y,z-390),v3(x2+35,y,z+390),v3(x2-35,y,z+390),0x6B4D);
  quad3(v3(x-180,y+0.2f,z-90),v3(x2+40,y+0.2f,z-90),v3(x2+40,y+0.2f,z+90),v3(x-180,y+0.2f,z+90),0x6B4D);
}


static void renderCityRunway() {
  // Short urban runway bordered by the outer downtown blocks.
  float x=100.0f, z=780.0f, y=groundAt(x,z)+1.4f;
  quad3(v3(x-42,y,z-365),v3(x+42,y,z-365),v3(x+42,y,z+365),v3(x-42,y,z+365),0x6B4D);
  quad3(v3(x-18,y+0.4f,z-345),v3(x+18,y+0.4f,z-345),v3(x+18,y+0.4f,z+345),v3(x-18,y+0.4f,z+345),0x4A69);
  for(int i=0;i<9;i++) {
    float zz=z-320+i*78;
    quad3(v3(x-1.6f,y+0.8f,zz),v3(x+1.6f,y+0.8f,zz),v3(x+1.6f,y+0.8f,zz+31),v3(x-1.6f,y+0.8f,zz+31),0xFFFF);
  }
  // Threshold bars at both ends.
  for(int side=-1;side<=1;side+=2) for(int j=-2;j<=2;j++) {
    float xx=x+j*7.0f, zz=z+side*330.0f;
    quad3(v3(xx-2,y+0.9f,zz-8),v3(xx+2,y+0.9f,zz-8),v3(xx+2,y+0.9f,zz+8),v3(xx-2,y+0.9f,zz+8),0xFFFF);
  }
}

static void drawAircraft(const Plane& a) {
  if(!a.alive) return;
  auto W=[&](V3 p){ return add(a.pos,rotateLocal(p,a)); };
  const bool air=a.airliner || a.model==11;
  float scale=air?1.9f:1.0f;
  uint16_t body=air?0xFFFF:(a.enemy?0xFBA0:planeLiveries[a.model%11]);
  uint16_t wing=air?0xCE79:(a.enemy?0xF980:shade(planeLiveries[a.model%11],78));
  float fus=air?7.2f:3.3f, span=air?16.0f:8.0f;
  // Fuselage as a segmented low-poly diamond tube.
  V3 nose=v3(0,0,fus*1.55f), tail=v3(0,0,-fus*1.2f);
  V3 l1=v3(-0.75f*scale,-0.45f*scale,fus*0.65f), r1=v3(0.75f*scale,-0.45f*scale,fus*0.65f);
  V3 l2=v3(-0.75f*scale,0.42f*scale,-fus*0.7f), r2=v3(0.75f*scale,0.42f*scale,-fus*0.7f);
  V3 top=v3(0,0.66f*scale,-fus*0.2f), bot=v3(0,-0.55f*scale,-fus*0.1f);
  tri3(W(nose),W(l1),W(top),body); tri3(W(nose),W(top),W(r1),shade(body,90));
  tri3(W(nose),W(bot),W(l1),shade(body,66)); tri3(W(nose),W(r1),W(bot),shade(body,74));
  tri3(W(tail),W(l2),W(top),shade(body,78)); tri3(W(tail),W(top),W(r2),shade(body,82));
  tri3(W(tail),W(bot),W(l2),shade(body,62)); tri3(W(tail),W(r2),W(bot),shade(body,70));
  // Main swept wings and animated trailing flaps.
  V3 wl,wr,wle,wre;
  bool deltaWing=!air && (a.model==7 || a.model==8 || a.model==9 || a.model==10);
  if(deltaWing) {
    // Gripen / Mirage / Rafale / Typhoon family: broad triangular delta planform.
    wl=v3(-span,0,fus*0.78f); wr=v3(span,0,fus*0.78f);
    wle=v3(-span*0.17f,0,-fus*1.05f); wre=v3(span*0.17f,0,-fus*1.05f);
  } else {
    // F-series and Flanker family: swept trapezoid wing.
    float sweep=(a.model==4 || a.model==5 || a.model==6)?1.12f:1.0f;
    wl=v3(-span,0,-fus*0.22f*sweep); wr=v3(span,0,-fus*0.22f*sweep);
    wle=v3(-span*0.28f,0,-fus*0.92f); wre=v3(span*0.28f,0,-fus*0.92f);
  }
  tri3(W(v3(0,0,0.4f)),W(wl),W(wle),wing); tri3(W(v3(0,0,0.4f)),W(wre),W(wr),wing);
  tri3(W(wl),W(v3(0,0,0.4f)),W(wle),shade(wing,78)); tri3(W(wre),W(v3(0,0,0.4f)),W(wr),shade(wing,82));
  if(a.flap>0.05f) {
    float f=1.0f+a.flap*0.55f;
    tri3(W(v3(-span*0.78f,-0.15f,-fus*0.38f)),W(v3(-span*0.2f,-0.15f,-fus*0.95f*f)),W(v3(-span*0.2f,-0.15f,-fus*0.95f)),0xD6BA);
    tri3(W(v3(span*0.78f,-0.15f,-fus*0.38f)),W(v3(span*0.2f,-0.15f,-fus*0.95f)),W(v3(span*0.2f,-0.15f,-fus*0.95f*f)),0xD6BA);
  }
  // Tailplanes and vertical fin.
  tri3(W(v3(0,0,-fus*0.8f)),W(v3(-span*0.42f,0,-fus*1.15f)),W(tail),shade(wing,82));
  tri3(W(tail),W(v3(span*0.42f,0,-fus*1.15f)),W(v3(0,0,-fus*0.8f)),wing);
  tri3(W(v3(0,0,-fus*0.65f)),W(v3(0,air?2.0f:2.4f,-fus*0.95f)),W(v3(0,0,-fus*1.3f)),shade(body,80));
  // Engine nacelles / exhausts.
  if(!air) {
    tri3(W(v3(-1.0f,-0.15f,-fus*0.85f)),W(v3(-0.45f,-0.15f,-fus*1.35f)),W(v3(-0.1f,-0.1f,-fus*0.9f)),0x39E7);
    tri3(W(v3(1.0f,-0.15f,-fus*0.85f)),W(v3(0.1f,-0.1f,-fus*0.9f)),W(v3(0.45f,-0.15f,-fus*1.35f)),0x39E7);
  }
  // Landing gear: nose strut and two main struts/wheels, visible when extended.
  if(a.gear>0.15f) {
    float g=a.gear;
    V3 ng=W(v3(0,-1.15f*g,fus*0.55f));
    V3 nl=W(v3(-0.18f,-1.55f*g,fus*0.55f)), nr=W(v3(0.18f,-1.55f*g,fus*0.55f));
    tri3(ng,nl,nr,0xCE79);
    V3 ml=W(v3(-2.2f,-1.45f*g,-fus*0.15f)), mr=W(v3(2.2f,-1.45f*g,-fus*0.15f));
    tri3(W(v3(-2.2f,0,-fus*0.15f)),ml,W(v3(-2.2f,-1.7f*g,-fus*0.15f)),0xBDF7);
    tri3(W(v3(2.2f,0,-fus*0.15f)),W(v3(2.2f,-1.7f*g,-fus*0.15f)),mr,0xBDF7);
    // wheels rendered as tiny low-poly dark blocks
    tri3(ml,W(v3(-2.55f,-1.55f*g,-fus*0.15f)),W(v3(-2.2f,-1.85f*g,-fus*0.15f)),0x18C3);
    tri3(mr,W(v3(2.2f,-1.85f*g,-fus*0.15f)),W(v3(2.55f,-1.55f*g,-fus*0.15f)),0x18C3);
  }
  // Airliner cabin windows as a short row of dark dots along the visible fuselage.
  if(air) for(int i=0;i<7;i++) {
    float z=fus*0.56f-i*1.65f;
    V3 p=W(v3(-0.72f,0.25f,z)); P2 s; float dep;
    if(project(p,s,dep)) frame.fillCircle(s.x,s.y,1,0x39FF);
  }
}
static void renderMissiles() {
  for(auto &m:missiles) if(m.active) {
    V3 e=add(m.pos,mul(norm(m.vel),2.4f));
    P2 a,b; float za,zb;
    if(project(m.pos,a,za)&&project(e,b,zb)) frame.drawLine(a.x,a.y,b.x,b.y,m.radar?0xF800:0xFFE0);
  }
}

static void initActor(Plane &a,int i,bool airline) {
  a=Plane(); a.airliner=airline; a.model=airline?11:(i%11); a.enemy=!airline; a.team=airline?2:1;
  if(airline) {
    a.pos=v3(-560.0f+(i%2)*22.0f,220.0f+(i%3)*24.0f,player.pos.z+2200.0f+i*170.0f);
    a.yaw=PI_F; a.vel=v3(0,0,-34.0f); a.throttle=0.52f; a.gear=0; a.flap=0.12f;
  } else {
    float ang=i*2.35f+0.7f;
    a.pos=add(player.pos,v3(cosf(ang)*520.0f,80.0f+(i%2)*70.0f,sinf(ang)*540.0f));
    a.yaw=atan2f(player.pos.x-a.pos.x,player.pos.z-a.pos.z); a.vel=mul(forwardOf(a),75.0f);
    a.throttle=0.72f; a.model=(planeIndex+i+4)%11;
  }
}
static void spawnWorld() {
  player=Plane(); player.model=planeIndex; player.pos=v3(0,480,-850); player.yaw=0; player.vel=v3(0,0,95); player.throttle=0.58f;
  player.gear=1; player.flap=0.15f; gearDown=true; flapsDown=false;
  actorCount=modeIndex==0?2:(modeIndex==1?5:6);
  for(int i=0;i<actorCount;i++) initActor(actors[i],i, i>=actorCount-2);
  for(auto &m:missiles)m.active=false;
  missileStock=6; chaffStock=8; score=0; landingStatus=0; lockedTarget=-1; targetLocked=false;
  cameraMode=0; worldClock=0; gameStarted=true; menuOpen=false;
}

static void updatePlayer(float dt) {
  const float throttleRate=0.35f;
  // User-requested Cardputer ADV controls: P/L throttle, E/S pitch, A/D roll.
  if(keyDown('p')) player.throttle=clampf(player.throttle+throttleRate*dt,0,1);
  if(keyDown('l')) player.throttle=clampf(player.throttle-throttleRate*dt,0,1);
  float speed=len(player.vel);
  float rollInput=(keyDown('a')?1.0f:0.0f)-(keyDown('d')?1.0f:0.0f);
  // Positive pitch rotates the nose down in this coordinate system.
  float pitchInput=(keyDown('e')?1.0f:0.0f)-(keyDown('s')?1.0f:0.0f);
  // J/K remain available for optional rudder/yaw control.
  float yawInput=(keyDown('k')?1.0f:0.0f)-(keyDown('j')?1.0f:0.0f);
  const bool wheelBrake=keyDown('b');
  const bool airBrake=keyDown('h');
  player.roll=clampf(player.roll+rollInput*1.55f*dt,-1.22f,1.22f);
  player.roll=approach(player.roll,0, (fabsf(rollInput)<0.1f?0.34f:0.04f)*dt);
  player.pitch=clampf(player.pitch+pitchInput*0.78f*dt,-0.62f,0.68f);
  player.pitch=approach(player.pitch,0,(fabsf(pitchInput)<0.1f?0.06f:0.01f)*dt);
  player.yaw=wrapPi(player.yaw+yawInput*0.62f*dt+sinf(player.roll)*0.48f*dt);
  float stall=clampf((72.0f-speed)/50.0f,0,1);
  float lift=(speed*speed*0.0017f)*(1.0f+player.flap*0.28f);
  if(player.gear>0.5f) lift*=0.86f;
  float thrust=player.throttle*42.0f;
  // H deploys aerodynamic speed brakes; B applies wheel braking near the ground.
  float drag=0.012f*speed+player.gear*7.0f+player.flap*5.0f+(airBrake?28.0f:0.0f);
  V3 f=forwardOf(player), u=upOf(player);
  V3 accel=add(mul(f,thrust-drag),mul(u,lift-12.0f));
  accel.y-=9.5f+stall*22.0f;
  player.vel=add(player.vel,mul(accel,dt));
  float heightAboveGround=player.pos.y-groundAt(player.pos.x,player.pos.z);
  if(wheelBrake && gearDown && heightAboveGround<18.0f) {
    // Strongly slow horizontal movement while rolling on or just above a runway.
    float brakeFactor=clampf(1.0f-2.8f*dt,0.0f,1.0f);
    player.vel.x*=brakeFactor;
    player.vel.z*=brakeFactor;
  }
  float maxSpeed=245.0f;
  if(len(player.vel)>maxSpeed) player.vel=mul(norm(player.vel),maxSpeed);
  player.vel=mul(player.vel,clampf(1.0f-0.012f*dt,0.96f,1.0f));
  player.pos=add(player.pos,mul(player.vel,dt));
  // Basic downtown collision: high-rise volumes are solid, while the urban runway corridor stays clear.
  int bgx=(int)roundf((player.pos.x-420.0f)/74.0f), bgz=(int)roundf((player.pos.z-780.0f)/74.0f);
  float bx=420.0f+bgx*74.0f, bz=780.0f+bgz*74.0f;
  bool runwayCorridor=(fabsf(bx-100.0f)<68.0f && fabsf(bz-780.0f)<420.0f);
  float br=hash01(bgx+1200,bgz-1200);
  if(!runwayCorridor && br>=0.76f) {
    float bw=15.0f+br*17.0f, bd=15.0f+hash01(bgx+12,bgz+99)*20.0f;
    float bh=28.0f+powf(hash01(bgx-88,bgz+77),2.0f)*235.0f;
    if(fabsf(player.pos.x-bx)<bw && fabsf(player.pos.z-bz)<bd && player.pos.y<groundAt(bx,bz)+bh) {
      player.health=0; landingStatus=3;
    }
  }
  float ground=groundAt(player.pos.x,player.pos.z)+2.5f;
  if(player.pos.y<ground) {
    float vspd=player.vel.y;
    bool nearMainRunway=(player.pos.x>-650&&player.pos.x<-400&&player.pos.z>100&&player.pos.z<1420);
    bool nearCityRunway=(player.pos.x>58&&player.pos.x<142&&player.pos.z>400&&player.pos.z<1160);
    bool nearRunway=nearMainRunway||nearCityRunway;
    if(gearDown && speed<95 && fabsf(vspd)<8 && fabsf(player.roll)<0.25f && nearRunway) {
      landingStatus=1; score+=250; player.vel.y=0; player.pos.y=ground; player.throttle=0.0f;
    } else if(nearRunway && gearDown && speed<110 && fabsf(vspd)<7 && player.pos.y<ground+8) {
      landingStatus=2; player.vel.y=0; player.pos.y=ground; player.vel.x*=0.85f; player.vel.z*=0.85f;
    } else { landingStatus=3; player.health=0; }
  } else if(landingStatus==1 || landingStatus==2) landingStatus=0;
}
static void updateAI(float dt) {
  for(int i=0;i<actorCount;i++) {
    Plane &a=actors[i]; if(!a.alive)continue;
    a.aiTimer+=dt; a.fireTimer-=dt; a.chaffTimer-=dt;
    if(a.airliner) {
      float targetX=-560.0f, targetZ=760.0f;
      float targetY=groundAt(targetX,targetZ)+7.0f;
      V3 target=v3(targetX,targetY,targetZ);
      V3 delta=sub(target,a.pos);
      float runwayDist=len(delta), horizontal=sqrtf(delta.x*delta.x+delta.z*delta.z);
      float desiredYaw=atan2f(delta.x,delta.z);
      a.yaw=wrapPi(a.yaw+clampf(wrapPi(desiredYaw-a.yaw),-0.22f*dt,0.22f*dt));
      a.pitch=clampf(atan2f(delta.y,fmaxf(40.0f,horizontal)),-0.20f,0.10f);
      if(runwayDist<620){a.gear=approach(a.gear,1,dt*0.9f);a.flap=approach(a.flap,0.95f,dt*0.55f);}
      else {a.gear=approach(a.gear,0,dt*0.5f);a.flap=approach(a.flap,0.12f,dt*0.4f);}
      a.vel=mul(forwardOf(a),a.gear>0.5f?52.0f:88.0f);
      a.pos=add(a.pos,mul(a.vel,dt));
      if(runwayDist<32.0f && a.pos.y<targetY+13.0f) {
        a.pos.y=targetY+1.5f; a.pitch=0; a.flap=1.0f; a.gear=1.0f;
        a.vel=mul(forwardOf(a),24.0f);
      }
      if(a.pos.z<120.0f || a.pos.z>1900.0f) { a.pos=v3(targetX,220.0f+(i%3)*24.0f,player.pos.z+2200.0f+i*170.0f); a.yaw=PI_F; a.pitch=-0.12f; a.gear=0; a.flap=0.12f; }
    } else {
      V3 to=sub(player.pos,a.pos); float dist=len(to); V3 dir=norm(to);
      float desiredYaw=atan2f(dir.x,dir.z); float yawErr=wrapPi(desiredYaw-a.yaw);
      float skill=difficulty==0?0.55f:(difficulty==1?0.9f:1.25f);
      a.yaw=wrapPi(a.yaw+clampf(yawErr,-0.42f*skill*dt,0.42f*skill*dt));
      float desiredPitch=clampf((player.pos.y-a.pos.y)*0.0015f,-0.34f,0.34f);
      a.pitch=approach(a.pitch,desiredPitch,dt*0.22f*skill);
      a.roll=clampf(-yawErr*0.65f,-0.9f,0.9f);
      float spd=difficulty==0?72.0f:(difficulty==1?88.0f:105.0f);
      a.vel=mul(forwardOf(a),spd); a.pos=add(a.pos,mul(a.vel,dt));
      if(dist<720 && fabsf(yawErr)<0.32f && a.fireTimer<=0 && modeIndex!=0) {
        a.fireTimer=(difficulty==2?4.0f:(difficulty==1?6.0f:8.5f));
        int chance=difficulty==2?62:(difficulty==1?42:24);
        if(random(0,100)<chance) {
          for(auto &m:missiles) if(!m.active) {
            m.active=true; m.pos=add(a.pos,mul(forwardOf(a),5.0f));
            m.vel=add(a.vel,mul(forwardOf(a),34.0f)); m.target=-1; m.life=8.5f;
            m.radar=(difficulty>0); m.owner=1; break;
          }
        }
      }
      if(dist>1000) { float ang=(float)i*1.71f+worldClock*0.04f; a.pos=add(player.pos,v3(cosf(ang)*760,100+sinf(ang)*120,sinf(ang)*760)); }
    }
  }
}
static void updateMissiles(float dt) {
  for(auto &m:missiles) if(m.active) {
    m.life-=dt;
    if(m.life<=0){m.active=false;continue;}
    if(m.owner==0) {
      if(m.target>=0 && m.target<actorCount && actors[m.target].alive) {
        V3 to=norm(sub(actors[m.target].pos,m.pos));
        m.vel=add(mul(m.vel,0.93f),mul(to,m.radar?105.0f:92.0f)); m.vel=mul(norm(m.vel),m.radar?155.0f:135.0f);
        if(len(sub(actors[m.target].pos,m.pos))<24) { actors[m.target].alive=false; m.active=false; score+=100; }
      }
    } else {
      // Incoming AI missile. Chaff breaks its track and leaves it flying past.
      if(chaffPulse>0.0f) m.target=-2;
      if(m.target!=-2) {
        V3 to=norm(sub(player.pos,m.pos));
        m.vel=add(mul(m.vel,0.94f),mul(to,m.radar?95.0f:78.0f));
        m.vel=mul(norm(m.vel),m.radar?138.0f:118.0f);
        if(len(sub(player.pos,m.pos))<22.0f) { player.health-=m.radar?18.0f:13.0f; m.active=false; }
      } else {
        m.vel=add(mul(m.vel,0.98f),v3((float)random(-20,21),(float)random(-8,9),(float)random(-20,21)));
      }
    }
    m.pos=add(m.pos,mul(m.vel,dt));
  }
}

static void findTarget() {
  lockedTarget=-1; float best=1.0e9f;
  for(int i=0;i<actorCount;i++) if(actors[i].alive&&!actors[i].airliner) {
    V3 d=sub(actors[i].pos,player.pos); float dist=len(d); float angle=acosf(clampf(dot(norm(d),forwardOf(player)),-1,1));
    float maxAngle=missileRadar?0.55f:0.36f;
    if(dist<(missileRadar?1150:800)&&angle<maxAngle&&dist<best){best=dist;lockedTarget=i;}
  }
  targetLocked=lockedTarget>=0;
}
static void fireMissile() {
  if(missileStock<=0||!targetLocked)return;
  for(auto &m:missiles) if(!m.active) {
    m.active=true; m.pos=add(player.pos,mul(forwardOf(player),5));
    m.vel=add(player.vel,mul(forwardOf(player),55)); m.target=lockedTarget; m.life=11.0f; m.radar=missileRadar; m.owner=0; missileStock--; break;
  }
}
static void updateGame(float dt) {
  worldClock+=dt; radarSweep+=dt*1.8f; chaffPulse=fmaxf(0,chaffPulse-dt);
  updatePlayer(dt); updateAI(dt); findTarget(); updateMissiles(dt);
  if(player.health<=0||landingStatus==3) { menuOpen=true; menuRow=3; }
}

static void drawRadar() {
  int x=SW-58,y=7,w=51,h=39;
  frame.fillRect(x-2,y-2,w+4,h+4,0x0000); frame.drawRect(x,y,w,h,0x07E0);
  frame.drawLine(x+w/2,y+2,x+w/2,y+h-2,0x03A0); frame.drawLine(x+2,y+h/2,x+w-2,y+h/2,0x03A0);
  frame.drawCircle(x+w/2,y+h/2,12,0x03A0); frame.drawPixel(x+w/2,y+h/2,0xFFFF);
  for(int i=0;i<actorCount;i++) if(actors[i].alive) {
    V3 d=sub(actors[i].pos,player.pos); float fwd=dot(d,forwardOf(player)), side=dot(d,rightOf(player));
    int px=x+w/2+(int)(side*0.024f), py=y+h/2-(int)(fwd*0.024f);
    if(px>=x+2&&px<x+w-2&&py>=y+2&&py<y+h-2) frame.fillCircle(px,py,actors[i].airliner?2:2,actors[i].airliner?0xFFE0:0xF800);
  }
  frame.drawString("RDR",x+1,y+h+1,1);
}
static void drawHUD() {
  char b[48];
  frame.fillRect(0,0,SW,10,0x0000);
  snprintf(b,sizeof(b),"SPD %03d  ALT %04d",(int)len(player.vel),(int)player.pos.y);
  frame.setTextColor(0xFFFF); frame.drawString(b,3,1,1);
  drawRadar();
  // Heading tape and compact pitch ladder.
  int cx=SW/2, cy=55;
  frame.drawLine(cx-10,cy,cx-3,cy,0xFFE0); frame.drawLine(cx+3,cy,cx+10,cy,0xFFE0); frame.drawLine(cx,cy-5,cx,cy+5,0xFFE0);
  frame.drawLine(cx-33,cy+14,cx-13,cy+14,0xBDF7); frame.drawLine(cx+13,cy+14,cx+33,cy+14,0xBDF7);
  frame.drawString("+",cx-2,cy-19,1);
  int heading=(int)(player.yaw*57.2958f+360)%360;
  snprintf(b,sizeof(b),"HDG %03d %s",heading,modeNames[modeIndex]); frame.drawString(b,3,12,1);
  snprintf(b,sizeof(b),"THR %02d%%",(int)(player.throttle*100)); frame.drawString(b,3,23,1);
  snprintf(b,sizeof(b),"HULL %d",(int)player.health); frame.drawString(b,3,34,1);
  if(targetLocked) frame.drawString("LOCK",cx-12,cy-33,1);
  else frame.drawString("SEARCH",cx-20,cy-33,1);
  if(chaffPulse>0) frame.drawString("CHAFF",cx-18,cy+22,1);
  bool missileWarning=false; for(auto &m:missiles) if(m.active&&m.owner==1&&m.target!=-2) missileWarning=true;
  if(missileWarning) frame.drawString("MISSILE WARN",86,78,1);
  if(landingStatus==1) frame.drawString("LANDING OK +250",70,67,1);
  else if(landingStatus==2) frame.drawString("TOUCHDOWN",83,67,1);
  else if(landingStatus==3) frame.drawString("CRASH - GEAR / SPEED",61,67,1);
  if(player.pos.y<120) frame.drawString("LOW ALT",90,10,1);
  frame.fillRect(0,SH-13,SW,13,0x0000);
  snprintf(b,sizeof(b),"C CHAFF:%d  X %s  M MENU  V CAM",chaffStock,missileRadar?"RADAR":"IR");
  frame.drawString(b,3,SH-11,1);
  snprintf(b,sizeof(b),"MSL:%d FLP:%s G:%s B:%s H:%s",missileStock,
           flapsDown?"DN":"UP",gearDown?"DN":"UP",
           keyDown('b')?"ON":"OFF",keyDown('h')?"ON":"OFF");
  frame.drawString(b,3,SH-22,1);
}
static void drawCockpit() {
  if(cameraMode!=1)return;
  // Cockpit coaming and instrument strip (vector geometry, no imported textures).
  frame.fillTriangle(0,SH-1,0,SH-35,65,SH-1,0x18E3);
  frame.fillTriangle(SW,SH-1,SW,SH-35,SW-65,SH-1,0x18E3);
  frame.fillRect(55,SH-14,130,14,0x10A2);
  frame.drawRect(57,SH-13,126,11,0x7BEF);
  frame.drawLine(120,SH-30,120,SH-17,0xFFE0);
  frame.drawString("HUD",109,SH-29,1);
}
static void drawMenu() {
  frame.fillRect(0,0,SW,SH,0x0000);
  frame.drawRect(8,5,SW-16,SH-10,0x07E0);
  frame.setTextColor(0xFFFF);
  frame.drawString("AERO COMBAT  /  ADV",22,10,2);
  frame.drawString("3D FLIGHT + COMBAT SIM",42,28,1);
  const int yy=47;
  for(int i=0;i<4;i++) {
    if(i==menuRow) frame.fillRect(17,yy+i*16,SW-34,14,0x0320);
    char row[56];
    if(i==0) snprintf(row,sizeof(row),"MODE: %s",modeNames[modeIndex]);
    else if(i==1) snprintf(row,sizeof(row),"AIRCRAFT: %s",planeNames[planeIndex]);
    else if(i==2) snprintf(row,sizeof(row),"AI SKILL: %s",diffNames[difficulty]);
    else snprintf(row,sizeof(row),"START MISSION  >");
    frame.setTextColor(i==menuRow?0xFFFF:0xBDF7); frame.drawString(row,23,yy+i*16,1);
  }
  frame.setTextColor(0x07E0);
  frame.drawString("ENTER / SPACE / G0 = START",28,115,1);
  frame.drawString(",/. MOVE   A/D CHANGE   M BACK",25,125,1);
}

static void menuInput() {
  // Use ,/. for menu movement so S remains the in-flight pitch-up control.
  if(keyPressed('.') || keys.down) menuRow=(menuRow+1)%4;
  if(keyPressed(',') || keys.up) menuRow=(menuRow+3)%4;
  if(keyPressed('a')) {
    if(menuRow==0)modeIndex=(modeIndex+2)%3;
    if(menuRow==1)planeIndex=(planeIndex+planeCount-1)%planeCount;
    if(menuRow==2)difficulty=(difficulty+2)%3;
  }
  if(keyPressed('d')) {
    if(menuRow==0)modeIndex=(modeIndex+1)%3;
    if(menuRow==1)planeIndex=(planeIndex+1)%planeCount;
    if(menuRow==2)difficulty=(difficulty+1)%3;
  }
  // Accept the keyboard Enter key, Space, or the Cardputer ADV top G0 button.
  bool confirm=keys.enter || keys.space || M5Cardputer.BtnA.wasPressed();
  // Confirm always launches with the currently selected mode, aircraft and difficulty.
  // This makes the ADV's OK/G0 button useful immediately, even before moving to START.
  if(confirm) spawnWorld();
  if(keyPressed('m')||keys.del||keys.esc) { if(gameStarted)menuOpen=false; }
}
static void renderScene() {
  frame.fillScreen(0x4D7F);
  // Sky separator and simple clouds.
  frame.fillRect(0,0,SW,65,0x4D7F);
  for(int i=0;i<5;i++) {
    int x=(i*67+(int)(worldClock*8))%270-15; int y=18+(i*13)%26;
    frame.fillCircle(x,y,5,0xBDF7); frame.fillCircle(x+6,y-2,4,0xDFFF);
  }
  setupCamera(); renderTerrain(); renderAirport(); renderCityRunway(); renderBuildings();
  for(int i=0;i<actorCount;i++) drawAircraft(actors[i]);
  drawAircraft(player);
  for(auto &m:missiles) if(m.active) {
    P2 p; float z; if(project(m.pos,p,z)) frame.fillCircle(p.x,p.y,2,m.radar?0xF800:0xFFE0);
  }
  drawPolys();
  // Missile trails, cockpit frame and the 2D instruments are drawn after world geometry.
  renderMissiles(); drawCockpit(); drawHUD();
}

void setup() {
  auto cfg=M5.config();
  M5Cardputer.begin(cfg,true);
  // Cardputer and Cardputer ADV use rotation 0 for the native 240x135 landscape panel.
  M5Cardputer.Display.setRotation(0);
  M5Cardputer.Display.setBrightness(160);
  frame.setColorDepth(16);
  frame.createSprite(SW,SH);
  frame.setTextSize(1);
  frame.setTextColor(0xFFFF);
  randomSeed(esp_random()); terrainSeed=(float)esp_random();
  player.model=planeIndex;
}
void loop() {
  uint32_t start=millis();
  M5Cardputer.update();
  keys=M5Cardputer.Keyboard.keysState();
  float dt=clampf((start-lastFrameMs)*0.001f,0.008f,0.055f);
  lastFrameMs=start;
  if(menuOpen) menuInput();
  else {
    if(keyPressed('m')||keys.del||keys.esc) menuOpen=true;
    if(keyPressed('v')) cameraMode=(cameraMode+1)%3;
    if(keyPressed('g')) gearDown=!gearDown;
    if(keyPressed('f')) flapsDown=!flapsDown;
    if(keyPressed('x')) missileRadar=!missileRadar;
    if(keyPressed('c')&&chaffStock>0) {chaffStock--;chaffPulse=0.8f;for(auto &m:missiles)if(m.active&&m.owner==1)m.target=-2;for(int i=0;i<actorCount;i++)if(actors[i].enemy)actors[i].fireTimer+=1.2f;}
    if(keyPressed(' ')) fireMissile();
    player.gear=approach(player.gear,gearDown?1.0f:0.0f,dt*2.0f);
    player.flap=approach(player.flap,flapsDown?1.0f:0.10f,dt*1.5f);
    updateGame(dt);
  }
  if(menuOpen) drawMenu(); else renderScene();
  frame.pushSprite(0,0);
  uint32_t spent=millis()-start; if(spent<24)delay(24-spent);
}
