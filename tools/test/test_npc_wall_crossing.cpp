#include "session.h"
#include "log.h"
#include "renderer.h"
#include "ui.h"
#include <citro2d.h>
#include <citro3d.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>

static bool syntheticStep(float height, bool expectStep)
{
 LoadedCell loaded;Session s;World& w=s.w;
 w.cells.resize(1);w.current=0;w.cells[0].interior=true;w.cells[0].live=&loaded;
 loaded.index=0;w.loaded.push_back(&loaded);w.refs.emplace_back();
 auto& r=w.refs[0];r.type="NPC_";r.cell=0;r.pos[0]=-25;r.pos[1]=r.pos[2]=0;
 auto& m=loaded.cell.collision;
 m.verts={-2000,-2000,0,2000,-2000,0,2000,2000,0,-2000,2000,0,
  10,-2000,height,2000,-2000,height,2000,2000,height,10,2000,height,
  10,-2000,0,10,2000,0};
 m.tris={0,1,2,0,2,3,4,5,6,4,6,7,8,4,7,8,7,9};
 m.originX=m.originY=-2000;m.cellSize=4000;m.nx=m.ny=1;
 m.cellStart={0,6};m.cellTris={0,1,2,3,4,5};m.stamp={0,0,0,0,0,0};
 w.pathPoints.resize(1);w.pathPoints[0].cell=0;w.pathPoints[0].pos[2]=height;r.path.push_back(0);
 bool moved=s.npcStep(0,loaded.cell,1,0,40,0);
 bool okay=expectStep ? moved && r.pos[0]>0 && r.pos[2]==height : !moved && r.pos[0]==-25 && r.pos[2]==0;
 printf("STEP height %.0f moved %d position %.3f %.3f expected %s %s\n",height,moved,r.pos[0],r.pos[2],expectStep?"climb":"blocked",okay?"PASS":"FAIL");
 w.loaded.clear();w.cells[0].live=nullptr;return okay;
}

// Uses the owner's converted GOTY geometry. No game assets are embedded here.
int main()
{
 const char* data=getenv("MW3DS_DATA"); if(!data)return 2;
 logInit();gfxInitDefault();C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);C2D_Init(4096);uiInit();rendererInit();
 Session s;s.autotest=true;
 if(!s.start(data,"Solstheim, Mortrag Glacier: Outer Ring",nullptr))return 3;
 World& w=s.w;int ref=-1;float nearest=1e30f;
 for(size_t i=0;i<w.refs.size();++i)
 {
  auto& r=w.refs[i];if(!w.active(i)||r.idLower!="bm_werewolf_maze1")continue;
  float d=hypotf(r.pos[0]-664.608f,r.pos[1]+1011.349f);
  if(d<nearest){nearest=d;ref=(int)i;}
 }
 if(ref<0)return 4;
 auto& r=w.refs[ref];
 // Cut point from normal npcMoveTo + gravity, seed 53, target route stage 14.
 r.pos[0]=-1145.171f;r.pos[1]=1300.686f;r.pos[2]=-203.130f;r.fitBox();
 float before[3]={r.pos[0],r.pos[1],r.pos[2]};
 float wallFrom[3]={r.pos[0],r.pos[1],r.pos[2]+102},wallTo[3]={-1169.136f,1272.078f,-210.878f+102},wallT;
 if(!collisionRaycast(w.here().collision,wallFrom,wallTo,&wallT))
 {printf("FAIL: the required maze wall is absent from this data fixture\n");return 5;}
 float dx=-1230-r.pos[0],dy=1067-r.pos[1],dist=hypotf(dx,dy);
 bool moved=s.npcStep(ref,w.here(),dx/dist,dy/dist,550.f/30,r.pos[2]);
 float a[3]={before[0],before[1],before[2]+70},b[3]={r.pos[0],r.pos[1],r.pos[2]+70};
 float t;u32 tri;
 bool crossed=collisionRaycast(w.here().collision,a,b,&t,&tri);
 printf("WALLSTEP moved %d before %.3f %.3f %.3f after %.3f %.3f %.3f crossed %d triangle %u\n",moved,before[0],before[1],before[2],r.pos[0],r.pos[1],r.pos[2],crossed,crossed?tri:~0u);
 if(crossed){printf("FAIL: collision resolution crossed a maze wall\n");return 1;}
 if(!syntheticStep(50,true)||!syntheticStep(80,true)||!syntheticStep(120,false))return 1;
 printf("PASS: collision resolution stays on its starting side of the wall\n");
 return 0;
}
