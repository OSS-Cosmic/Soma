"""Run the production SetPosition/SetMatrix on props with several bodies."""
from pathlib import Path
import os
import subprocess
import tempfile
ROOT=Path(__file__).resolve().parents[2]
SOURCE=Path(os.environ.get('LUX_ENTITY_REFLECT', ROOT/'soma/src/game/LuxEntityReflect.cpp'))
s=SOURCE.read_text()
def function(signature):
    start=s.index(signature)
    brace=s.index('{',start); depth=1; end=brace+1
    while depth:
        depth += (s[end]=='{')-(s[end]=='}'); end+=1
    return s[start:end]
fixture=r'''
#include <cassert>
#include <cmath>
#include <vector>
struct cVector3f {
 float x,y,z; cVector3f(float v=0):x(v),y(v),z(v){} cVector3f(float a,float b,float c):x(a),y(b),z(c){}
 cVector3f operator-(cVector3f b)const{return {x-b.x,y-b.y,z-b.z};}
 cVector3f operator+(cVector3f b)const{return {x+b.x,y+b.y,z+b.z};}
 bool operator==(const cVector3f &b)const{return x==b.x&&y==b.y&&z==b.z;}
};
// A turn about y followed by a move: enough of a rigid transform for this.
struct cMatrixf {
 float a=0; cVector3f t;
 cVector3f GetTranslation()const{return t;}
};
cVector3f Turn(float a,cVector3f v){return {std::cos(a)*v.x+std::sin(a)*v.z,v.y,-std::sin(a)*v.x+std::cos(a)*v.z};}
namespace cMath {
 cMatrixf MatrixMul(const cMatrixf &l,const cMatrixf &r){return {l.a+r.a,Turn(l.a,r.t)+l.t};}
 cMatrixf MatrixInverse(const cMatrixf &m){return {-m.a,Turn(-m.a,cVector3f(0)-m.t)};}
 cMatrixf MatrixScale(cVector3f){return {};}
}
using ScriptMatrix=cMatrixf;
struct iEntity3D {
 cMatrixf m;
 const cMatrixf &GetLocalMatrix(){return m;} cVector3f GetLocalPosition(){return m.t;}
 void SetMatrix(const cMatrixf &x){m=x;} void SetPosition(cVector3f v){m.t=v;}
};
struct iPhysicsBody:iEntity3D{};
struct iCharacterBody:iEntity3D{};
struct iLuxEntity {std::vector<iPhysicsBody> bodies; int main=0; iEntity3D mesh; iCharacterBody *character=nullptr;};
int GetBodyNum(iLuxEntity *e){return (int)e->bodies.size();}
iPhysicsBody *GetBody(iLuxEntity *e,int i){return &e->bodies[i];}
iPhysicsBody *GetMainBody(iLuxEntity *e){return e->bodies.empty()?nullptr:&e->bodies[e->main];}
iCharacterBody *MovedBodyOf(iLuxEntity *e){return e->character;}
iEntity3D *GetAttachEntity(iLuxEntity *e){return &e->mesh;}
cVector3f MeshScaleMulOf(iLuxEntity*){return 1;}
'''
main=r'''
bool Near(cVector3f a,cVector3f b,float e=1e-4f){return std::abs(a.x-b.x)<e&&std::abs(a.y-b.y)<e&&std::abs(a.z-b.z)<e;}
iLuxEntity Climber(int mainBody){
 iLuxEntity e; e.bodies.resize(2); e.main=mainBody;
 e.bodies[mainBody].m.t={6.25f,118.66f,89.75f}; e.bodies[1-mainBody].m.t={6.25f,120.53f,90.75f};
 return e;
}
int main(){
 for(int mainBody=0;mainBody<2;++mainBody){
  // The other body keeps its place relative to the main one, wherever that is in the list.
  iLuxEntity e=Climber(mainBody); iPhysicsBody &m=e.bodies[mainBody],&o=e.bodies[1-mainBody];
  const cVector3f gap=o.m.t-m.m.t;
  SetPosition(&e,{6.5f,-500,89.5f});
  assert(m.m.t==cVector3f(6.5f,-500,89.5f)); assert(Near(o.m.t-m.m.t,gap));
  // A long ride in small steps does not pull them apart.
  for(int i=0;i<20000;++i) SetPosition(&e,{6.25f+.03f*std::sin(i*.1f),118.66f-i*.03f,89.75f});
  assert(Near(o.m.t-m.m.t,gap,.02f));
  // A turn swings the other body around the main one.
  m.m={0,{6.25f,118.66f,89.75f}}; o.m={0,m.m.t+gap}; const float q=1.5707963f;
  SetMatrix(&e,{q,{1,2,3}});
  assert(m.m.t==cVector3f(1,2,3)&&m.m.a==q); assert(std::abs(o.m.a-q)<1e-4f);
  assert(Near(o.m.t,Turn(q,gap)+cVector3f(1,2,3)));
 }
 iLuxEntity one; one.bodies.resize(1); SetPosition(&one,{1,2,3}); assert(one.bodies[0].m.t==cVector3f(1,2,3));
 SetMatrix(&one,{.5f,{4,5,6}}); assert(one.bodies[0].m.a==.5f&&one.bodies[0].m.t==cVector3f(4,5,6));
 iLuxEntity none; SetPosition(&none,{1,2,3}); assert(none.mesh.m.t==cVector3f(1,2,3));
 iCharacterBody c; iLuxEntity agent=Climber(0); agent.character=&c; SetPosition(&agent,{1,2,3});
 assert(c.m.t==cVector3f(1,2,3)&&agent.bodies[0].m.t.y==118.66f);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    src=Path(tmp)/'test.cpp'; exe=Path(tmp)/'test'
    src.write_text(fixture+function('void SetMatrix(iLuxEntity *e')+'\n'+function('void SetPosition(iLuxEntity *e')+main)
    subprocess.run(['c++','-std=c++17','-fsanitize=address,undefined',str(src),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('prop SetPosition/SetMatrix: OK')
