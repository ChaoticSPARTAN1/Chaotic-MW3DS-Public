#include "session.h"
#include "log.h"
#include <cmath>
#include <cstdio>

static int checks;
#define CHECK(c) do { ++checks; if (!(c)) { std::printf("FAIL: %s\n", #c); return 1; } } while (0)

static void plane(CollisionMesh& mesh, float x, float y, float z)
{
	mesh.verts = {x-1000,y-1000,z, x+1000,y-1000,z, x+1000,y+1000,z, x-1000,y+1000,z};
	mesh.tris = {0,1,2,0,2,3}; mesh.originX=x-1000; mesh.originY=y-1000;
	mesh.cellSize=2000; mesh.nx=mesh.ny=1;
	mesh.cellStart={0,2}; mesh.cellTris={0,1}; mesh.stamp={0,0};
}

int main()
{
	logInit();
	for (int sign : {-1,1}) for (int direction=0; direction<4; ++direction)
	{
		LoadedCell owner, support;
		Session session; World& world=session.w;
		world.cells.resize(2); world.current=0; owner.index=0; support.index=1;
		int gx=sign*2, gy=sign*3, dx=direction==0 ? -1 : direction==1 ? 1 : 0;
		int dy=direction==2 ? -1 : direction==3 ? 1 : 0;
		for (int i=0;i<2;++i)
		{
			LevelCell& cell=world.cells[i];cell.interior=false;cell.refsLoaded=true;
			cell.name=cell.file="border_floor_"+std::to_string(i);
			cell.gx=gx+(i ? dx : 0);cell.gy=gy+(i ? dy : 0);
			world.gridIndex[((long long)cell.gx<<32)^(unsigned)cell.gy]=i;
		}
		world.cells[0].live=&owner;world.loaded.push_back(&owner);
		float x=dx<0 ? gx*8192.0f-16 : dx>0 ? (gx+1)*8192.0f+16 : (gx+.5f)*8192;
		float y=dy<0 ? gy*8192.0f-16 : dy>0 ? (gy+1)*8192.0f+16 : (gy+.5f)*8192;
		plane(owner.cell.collision,x,y,-95);plane(support.cell.collision,x,y,1054);
		world.game.actors.resize(1);
		for(int& attr:world.game.actors[0].attributes)attr=50;
		for(int& skill:world.game.actors[0].skills)skill=30;
		world.refs.emplace_back();Ref& actor=world.refs[0];
		actor.id=actor.idLower="border walker";actor.type="NPC_";actor.cell=actor.actor=actor.cellActor=0;
		actor.pos[0]=x;actor.pos[1]=y;actor.pos[2]=1054;
		actor.health=actor.healthMax=1000;actor.fatigue=actor.fatigueMax=200;
		owner.cell.actors.resize(1);owner.cell.actors[0].pos[2]=1054;
		world.loadedActors.push_back(0);
		CHECK(world.gridCell((int)floorf(x/8192),(int)floorf(y/8192))==1);
		CHECK(world.active(0));
		session.actorGravity(.1f);
		std::printf("BORDERFLOOR sign %d direction %d z %.3f waiting %d falling %d\n",sign,direction,actor.pos[2],actor.waitingForFloor,actor.falling);
		CHECK(actor.waitingForFloor && !actor.falling && actor.pos[2]==1054);
		for(int frame=0;frame<10;++frame)session.actorGravity(.1f);
		CHECK(actor.pos[2]==1054 && actor.health==1000 && owner.cell.actors[0].pos[2]==1054);
		// The owning cell remains unchanged while support arrives across its boundary.
		world.cells[1].live=&support;world.loaded.push_back(&support);actor.floorCheck=0;
		session.actorGravity(.1f);
		CHECK(!actor.waitingForFloor && !actor.falling && actor.pos[2]==1054);
		// A real removed platform still causes the ordinary fall and damage.
		support.cell.collision.active=false;actor.floorCheck=0;
		session.actorGravity(.1f);
		CHECK(!actor.waitingForFloor && actor.falling && actor.pos[2]<1054);
		for(int frame=0;frame<30;++frame)session.actorGravity(.1f);
		CHECK(!actor.falling && actor.pos[2]==-95);
		CHECK(actor.health<1000 && actor.health>0 && owner.cell.actors[0].pos[2]==-95);
		world.loaded.clear();world.cells[0].live=world.cells[1].live=nullptr;
	}
	logExit();std::printf("PASS: %d cross-border actor floor checks\n",checks);
}
